// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Where things are drawn on the slide, worked out from SyncTeX's areas and
// the page's words. See slide-editing.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "format-part.hpp"
#include "slide-editing.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

std::vector<session::Found> SlideEditing::titles_on_page(bool subtitle) const
{
  if (words_page != core_.current_page())
    return {};
  const session::FrameItem* f = frame_item(frame_shown());
  if (f == nullptr)
    return {};
  const std::optional<Span>& which = subtitle ? f->entry->view.subtitle : f->entry->view.title;
  if (!which)
    return {};
  const auto phrase = session::title_words(text(*which, f->entry->bytes));
  std::vector<session::Found> all = session::find_words(page_words, phrase);
  // A title stands alone on its lines, so the same words inside an item's
  // "General Objectives" are not it. Alone means no other word on the line
  // within a line's height.
  auto alone = [&](const session::Found& found) {
    for (const session::WordBox& line : found)
      for (const session::WordBox& b : page_words)
      {
        const double middle = (b.top + b.bottom) / 2;
        if (middle < line.top || middle > line.bottom)
          continue;
        if (b.left >= line.left - 0.5 && b.right <= line.right + 0.5)
          continue; // one of its own
        const double gap = b.right <= line.left ? line.left - b.right : b.left - line.right;
        if (gap < line.bottom - line.top)
          return false;
      }
    return true;
  };
  std::vector<session::Found> kept;
  for (session::Found& found : all)
    if (alone(found))
      kept.push_back(std::move(found));
  if (!kept.empty() || all.empty())
    return kept;
  // None alone (a title run into other words by the theme): the largest.
  auto height = [](const session::Found& found) { return found.front().bottom - found.front().top; };
  return {*std::ranges::max_element(all, {}, height)};
}

std::optional<beamer::BlockPath> SlideEditing::title_page_block(std::size_t frame) const
{
  const session::FrameItem* f = frame_item(frame);
  if (f == nullptr)
    return std::nullopt;
  const auto& blocks = f->entry->view.blocks;
  for (std::size_t i = 0; i < blocks.size(); ++i)
    if (blocks[i].kind == BlockKind::generated)
      return beamer::BlockPath{i};
  return std::nullopt;
}

/// Today as `\today` writes it in English, Beamer's default: "November 25,
/// 2026". A deck in another language writes it through babel, and its date
/// is then found only once written out.
QString SlideEditing::today_as_tex()
{ return QLocale{QLocale::English}.toString(QDate::currentDate(), "MMMM d, yyyy"); }

/// Whether the title page shows the day the deck is built, because the
/// date is unset or is \today.
bool SlideEditing::is_today(const beamer::Setting& s)
{ return s.key == "date" && (!s.set || s.value == "\\today" || s.value == "\\today{}"); }

std::optional<session::CellOnPage> SlideEditing::table_cell_at() const
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  const std::optional<session::Selection>& selection = core_.current_selection();
  if (!selection || !last_click || words_page != core_.current_page())
    return std::nullopt;
  const Block* table = session::selected_table(frames, *selection);
  const session::FrameItem* f = frame_item(selection->frame);
  if (table == nullptr || f == nullptr)
    return std::nullopt;
  // The whole page's words, since SyncTeX says nothing of a tabular or
  // gives one row. `cell_at` tells the table's words from the rest.
  return session::cell_at(f->entry->bytes, *table, page_words, last_click->x(), last_click->y());
}

std::optional<std::pair<std::size_t, QRectF>> SlideEditing::title_datum_at(QPointF at) const
{
  const std::vector<beamer::Setting>& format_settings = core_.format_sidebar().settings();
  for (std::size_t i = 0; i < format_settings.size(); ++i)
  {
    const beamer::Setting& s = format_settings[i];
    if (s.target != beamer::Target::deck || s.entry->role != beamer::Role::title_data)
      continue;
    // The date unset, or \today: the title page shows the day it was built,
    // as Beamer writes it, so a new deck's date can be clicked too.
    const bool today = is_today(s);
    if (!s.set && !today)
      continue;
    const std::vector<std::string> phrase = session::title_words(today ? today_as_tex().toStdString() : s.value);
    for (const session::Found& found : session::find_words(page_words, phrase))
    {
      QRectF area;
      for (const session::WordBox& l : found)
        area = area.united(QRectF{QPointF{l.left, l.top}, QPointF{l.right, l.bottom}});
      if (area.adjusted(-2, -2, 2, 2).contains(at))
        return std::pair{i, area};
    }
  }
  return std::nullopt;
}

namespace
{

/// Words as boxes, one per drawn line; words overlapping in height share one.
std::vector<QRectF> word_lines(std::span<const session::WordBox> words, std::span<const std::size_t> which)
{
  std::vector<QRectF> lines;
  for (const std::size_t i : which)
  {
    const session::WordBox& b = words[i];
    const QRectF r{QPointF{b.left, b.top}, QPointF{b.right, b.bottom}};
    auto same =
      std::ranges::find_if(lines, [&](const QRectF& l) { return r.top() < l.bottom() && l.top() < r.bottom(); });
    if (same == lines.end())
      lines.push_back(r);
    else
      *same = same->united(r);
  }
  return lines;
}

bool starts_with_path(std::span<const std::size_t> path, std::span<const std::size_t> prefix)
{ return path.size() >= prefix.size() && std::ranges::equal(path.first(prefix.size()), prefix); }

} // namespace

SlideEditing::PagePieces SlideEditing::page_pieces() const
{
  PagePieces out;
  if (words_page != core_.current_page())
    return out;
  const session::FrameItem* f = frame_item(frame_shown());
  if (f == nullptr)
    return out;
  // Not the title's words: an item of the same words would be found there.
  std::vector<QRectF> titles;
  for (const bool sub : {false, true})
    for (const session::Found& found : titles_on_page(sub))
      for (const session::WordBox& line : found)
        titles.emplace_back(QPointF{line.left, line.top}, QPointF{line.right, line.bottom});
  for (const session::WordBox& b : page_words)
  {
    const QPointF middle{(b.left + b.right) / 2, (b.top + b.bottom) / 2};
    if (std::ranges::none_of(titles, [&](const QRectF& t) { return t.contains(middle); }))
      out.words.push_back(b);
  }
  out.pieces = session::pieces_on_page(f->entry->bytes, f->entry->view.blocks, out.words);
  return out;
}

std::optional<session::PieceOnPage> SlideEditing::piece_at(QPointF at) const
{
  const PagePieces drawn_here = page_pieces();
  std::optional<session::PieceOnPage> best;
  for (const session::PieceOnPage& p : drawn_here.pieces)
  {
    const auto lines = word_lines(drawn_here.words, p.words);
    const bool hit = std::ranges::any_of(lines, [&](const QRectF& l) { return l.adjusted(-2, -2, 2, 2).contains(at); });
    if (hit && (!best || p.path.size() > best->path.size()))
      best = p;
  }
  if (best)
    return best;
  // Else the nearest on the same line, not far off: an enumerated item "1"
  // is found at its number, the same word drawn just before it.
  double nearest = 0;
  for (const session::PieceOnPage& p : drawn_here.pieces)
    for (const QRectF& l : word_lines(drawn_here.words, p.words))
    {
      if (at.y() < l.top() - 1 || at.y() > l.bottom() + 1)
        continue;
      const double distance = at.x() < l.left() ? l.left() - at.x() : std::max(0.0, at.x() - l.right());
      if (distance < 3 * l.height() && (!best || distance < nearest))
      {
        best = p;
        nearest = distance;
      }
    }
  return best;
}

std::optional<QRectF> SlideEditing::label_at_click() const
{
  const std::optional<session::Selection>& selection = core_.current_selection();
  if (!selection || selection->level != session::Level::block || !last_click || frame_shown() != selection->frame)
    return std::nullopt;
  const PagePieces drawn_here = page_pieces();
  for (const session::PieceOnPage& p : drawn_here.pieces)
  {
    if (!p.label || p.path != selection->block)
      continue;
    const QRectF all = bounds(word_lines(drawn_here.words, p.words));
    if (all.adjusted(-3, -3, 3, 3).contains(*last_click))
      return all;
  }
  return std::nullopt;
}

namespace
{

/// The first piece of the frame's text near and below `at`, other than
/// block `named`'s own, and the top of its line. Null when none.
std::pair<const session::PieceOnPage*, double> piece_below(std::span<const session::WordBox> words,
                                                           std::span<const session::PieceOnPage> pieces, QPointF at,
                                                           const beamer::BlockPath& named)
{
  const session::PieceOnPage* next = nullptr;
  double next_top = 0;
  for (const session::PieceOnPage& p : pieces)
  {
    if (starts_with_path(p.path, named))
      continue;
    for (const QRectF& l : word_lines(words, p.words))
    {
      if (l.top() <= at.y() || l.top() - at.y() > 4 * l.height())
        continue;
      if (next == nullptr || l.top() < next_top)
      {
        next = &p;
        next_top = l.top();
      }
    }
  }
  return {next, next_top};
}

/// The top of the highest word between `bottom` and `next_top` that is
/// none of the frame's text: a bar the theme draws between two blocks.
std::optional<double> bar_between(std::span<const session::WordBox> words, std::span<const session::PieceOnPage> pieces,
                                  double bottom, double next_top)
{
  std::set<std::size_t> anyone;
  for (const session::PieceOnPage& p : pieces)
    anyone.insert(p.words.begin(), p.words.end());
  std::optional<double> bar;
  for (std::size_t i = 0; i < words.size(); ++i)
  {
    const session::WordBox& b = words[i];
    if (anyone.contains(i) || b.top <= bottom || b.bottom > next_top)
      continue;
    if (!bar || b.top < *bar)
      bar = b.top;
  }
  return bar;
}

/// Where a block's own text is on the page, and the room to leave round its
/// letters.
struct OwnWords
{
  std::vector<std::size_t> own;
  std::set<std::size_t> anyone;
  QRectF mine;
  double line{0};
  double pad{0};
};

OwnWords own_words(std::span<const session::WordBox> words, std::span<const session::PieceOnPage> pieces,
                   std::span<const std::size_t> block)
{
  OwnWords out;
  for (const session::PieceOnPage& p : pieces)
  {
    out.anyone.insert(p.words.begin(), p.words.end());
    if (starts_with_path(p.path, block))
      out.own.insert(out.own.end(), p.words.begin(), p.words.end());
  }
  if (out.own.empty())
    return out;
  std::vector<double> heights;
  for (const QRectF& l : word_lines(words, out.own))
  {
    out.mine = out.mine.united(l);
    heights.push_back(l.height());
  }
  std::ranges::sort(heights);
  out.line = heights[heights.size() / 2];
  // Room round its letters: SyncTeX's boxes end at the baseline, and an
  // outline there cuts through the line.
  out.pad = std::max(1.5, out.line * 0.15);
  return out;
}

/// The top of the next block's title bar inside `area`, if any. It is a
/// line below the block's own words that is none of the frame's text, set
/// apart, with more of the frame's text below it.
std::optional<double> bar_below(std::span<const session::WordBox> words, const OwnWords& own, const QRectF& area)
{
  std::optional<double> cut;
  for (std::size_t i = 0; i < words.size(); ++i)
  {
    if (own.anyone.contains(i))
      continue;
    const session::WordBox& b = words[i];
    const double x = (b.left + b.right) / 2;
    const double y = (b.top + b.bottom) / 2;
    if (x < area.left() || x > area.right() || y <= own.mine.bottom() || y > area.bottom())
      continue;
    if (b.top - own.mine.bottom() < own.line * 0.5)
      continue;
    bool followed = false;
    for (const std::size_t k : own.anyone)
      if (words[k].top >= b.bottom && !std::ranges::contains(own.own, k))
        followed = true;
    if (followed && (!cut || b.top < *cut))
      cut = b.top;
  }
  return cut;
}

/// Fits the top and bottom of `kept` to the block's letters with a little
/// room, not below `bottom`. With `words_only`, SyncTeX's extra is dropped.
void fit_to_letters(std::vector<QRectF>& kept, const OwnWords& own, double bottom, bool words_only)
{
  auto top_most = std::ranges::min_element(kept, {}, [](const QRectF& q) { return q.top(); });
  top_most->setTop(words_only ? own.mine.top() - own.pad : std::min(top_most->top(), own.mine.top() - own.pad));
  auto low_most = std::ranges::max_element(kept, {}, [](const QRectF& q) { return q.bottom(); });
  const double low = std::min(own.mine.bottom() + own.pad, bottom);
  low_most->setBottom(words_only ? std::max(low, top_most->top() + 1) : std::max(low_most->bottom(), low));
}

/// SyncTeX's areas of a block (`rects`) from its own first words on, where
/// those are found on the page inside them.
std::vector<QRectF> from_first_words(std::vector<QRectF> rects, std::span<const session::WordBox> page,
                                     std::span<const std::string> words)
{
  const QRectF all = bounds(rects);
  for (const session::Found& found : session::find_words(page, words.first(std::min<std::size_t>(words.size(), 4))))
  {
    const session::WordBox& first = found.front();
    const QPointF middle{(first.left + first.right) / 2, (first.top + first.bottom) / 2};
    if (!all.adjusted(-1, -1, 1, 1).contains(middle))
      continue;
    const double top = first.top - 1;
    std::vector<QRectF> kept;
    for (QRectF q : rects)
    {
      if (q.bottom() <= top)
        continue;
      if (q.top() < top)
        q.setTop(top);
      kept.push_back(q);
    }
    return kept;
  }
  return rects;
}

/// SyncTeX's areas of a block (`rects`) down to its own last words, found
/// where they end or on the line below.
void to_last_words(std::vector<QRectF>& rects, std::span<const session::WordBox> page,
                   std::span<const std::string> words)
{
  const QRectF area = bounds(rects);
  const double line = std::max(1.0, rects.back().height());
  for (const session::Found& found : session::find_words(page, words.last(std::min<std::size_t>(words.size(), 4))))
  {
    const session::WordBox& first = found.front();
    if (first.bottom < area.top() || first.top > area.bottom() + line)
      continue;
    // The lowest box grows down to take them in: one box, not a second
    // stacked under it.
    auto lowest = std::ranges::max_element(rects, {}, [](const QRectF& q) { return q.bottom(); });
    for (const session::WordBox& l : found)
      if (l.bottom > lowest->bottom())
      {
        lowest->setBottom(l.bottom);
        lowest->setRight(std::max(lowest->right(), l.right));
      }
    return;
  }
}

} // namespace

std::optional<beamer::BlockPath> SlideEditing::block_below(QPointF at, std::size_t frame,
                                                           const beamer::BlockPath& named) const
{
  // SyncTeX gives the next block's title bar to the line before it, so a
  // click below this outline may belong to the next block.
  const std::vector<QRectF> rects = block_rects(session::Selection{frame, session::Level::block, named});
  if (rects.empty())
    return std::nullopt;
  double bottom = 0;
  for (const QRectF& q : rects)
  {
    if (q.adjusted(-2, -2, 2, 2).contains(at))
      return std::nullopt;
    bottom = std::max(bottom, q.bottom());
  }
  if (at.y() <= bottom)
    return std::nullopt;
  const PagePieces drawn_here = page_pieces();
  const auto [next, next_top] = piece_below(drawn_here.words, drawn_here.pieces, at, named);
  if (next == nullptr)
    return std::nullopt;
  // Only a bar between the two, with the click nearer it than the block
  // above, moves the click on; the room under a block stays its own.
  const std::optional<double> bar = bar_between(drawn_here.words, drawn_here.pieces, bottom, next_top);
  if (!bar || at.y() < (bottom + *bar) / 2)
    return std::nullopt;
  // The block where the two paths part: the next block itself, not the
  // item inside it.
  std::size_t common = 0;
  while (common < named.size() && common < next->path.size() && named[common] == next->path[common])
    ++common;
  if (common >= next->path.size())
    return std::nullopt;
  return beamer::BlockPath(next->path.begin(), next->path.begin() + static_cast<std::ptrdiff_t>(common) + 1);
}

std::vector<QRectF> SlideEditing::block_rects(const session::Selection& s) const
{
  std::vector<QRectF> rects = synctex_rects(s);
  if (s.level != session::Level::block || frame_shown() != s.frame)
    return rects;
  const PagePieces drawn_here = page_pieces();
  const OwnWords own = own_words(drawn_here.words, drawn_here.pieces, s.block);
  if (own.own.empty())
    return rects;
  // Not null: page_pieces found words only on the page of a frame it knows.
  const session::FrameItem& f = *frame_item(s.frame);
  // In a frame written as \frame{…}, SyncTeX's areas are the closing
  // brace's, not the block's: its words alone.
  if (f.entry->view.command_form)
    rects.clear();
  if (rects.empty())
  {
    // No areas (none from SyncTeX, or cleared above): the outline is its own words.
    rects.push_back(own.mine.adjusted(-own.pad, -own.pad, own.pad, own.pad));
    return rects;
  }
  const QRectF area = bounds(rects);
  // The next block's title bar, which SyncTeX gives to the line before,
  // cuts the outline a little below the block's own letters.
  const std::optional<double> cut = bar_below(drawn_here.words, own, area);
  const double bottom = cut ? own.mine.bottom() + own.pad : area.bottom();
  std::vector<QRectF> kept;
  for (QRectF q : rects)
  {
    if (q.top() >= bottom)
      continue;
    q.setBottom(std::min(q.bottom(), bottom));
    kept.push_back(q);
  }
  if (kept.empty())
    return rects;
  // A paragraph or an item is nothing but its words, so its outline fits
  // them with the same room round each, whatever SyncTeX adds.
  const Block* block = session::block_at(f.entry->view.blocks, s.block);
  const bool words_only = block != nullptr && (block->kind == BlockKind::text || block->kind == BlockKind::item);
  fit_to_letters(kept, own, bottom, words_only);
  return kept;
}

std::vector<QRectF> SlideEditing::synctex_rects(const session::Selection& s) const
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  std::vector<QRectF> rects;
  if (!snap || !snap->shown || s.level != session::Level::block)
    return rects;
  const session::Result& r = *snap->shown;
  const session::FrameItem* f = frame_item(s.frame);
  const Block* block = f != nullptr ? session::block_at(f->entry->view.blocks, s.block) : nullptr;
  if (block == nullptr || !r.locator || r.source != snap->source)
    return rects;
  for (const compile::Area& a : compile::drawn(*r.locator, r.source->outline, s.frame, *block))
    if (a.page == core_.current_page())
      rects.emplace_back(QPointF{a.left, a.top}, QPointF{a.right, a.bottom});
  if (rects.empty())
    return rects;
  // SyncTeX gives a paragraph's last line to the source line that ends it,
  // so an item's area takes in the last line of the one before. Its own
  // first words mark where it starts.
  const auto own = session::in_place(frames, s);
  if (!own)
    return rects;
  const std::vector<std::string> words = session::title_words(own->text);
  if (words.empty())
    return rects;
  rects = from_first_words(std::move(rects), page_words, words);
  if (rects.empty())
    return rects;
  // Likewise its own last line goes to the next item, so its last words
  // mark where it ends.
  to_last_words(rects, page_words, words);
  return rects;
}

} // namespace deck::app
