// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Editing text in place over the slide. See slide-editing.hpp.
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
#include "source-pane.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

/// The page's words drawn in an area, in lines from the top, with the
/// fonts and sizes they use.
struct SlideEditing::DrawnLines
{
  std::vector<QRectF> line_boxes;
  std::vector<double> sizes;
  std::map<std::string, int> fonts;
};

/// The editor's font, where its text goes on the page, a line's height and
/// the distance between lines there (in points), and the slide's scale.
struct SlideEditing::EditorFit
{
  QFont font;
  QRectF text_area;
  double line_height{0};
  double pitch{0};
  double scale{1};
};

namespace
{

/// The indent before the line at `begin` of `bytes`, if it is only spaces
/// and tabs and every later line of `text` with text starts with it.
std::string shared_indent(std::string_view bytes, std::size_t begin, const std::string& text)
{
  std::size_t start = std::min(begin, bytes.size());
  while (start > 0 && (bytes[start - 1] == ' ' || bytes[start - 1] == '\t'))
    --start;
  std::string indent;
  if (start == 0 || bytes[start - 1] == '\n')
    indent = std::string{bytes.substr(start, begin - start)};
  bool all = !indent.empty();
  for (std::size_t nl = text.find('\n'); all && nl != std::string::npos; nl = text.find('\n', nl + 1))
  {
    const std::string_view line = std::string_view{text}.substr(nl + 1, text.find('\n', nl + 1) - (nl + 1));
    if (line.find_first_not_of(" \t") != std::string_view::npos && !line.starts_with(indent))
      all = false;
  }
  return all ? indent : std::string{};
}

/// `written` with `indent` taken off the lines after its first that have
/// text.
std::string without_indent(std::string written, const std::string& indent)
{
  if (indent.empty())
    return written;
  std::string kept;
  std::size_t from = 0;
  for (std::size_t nl = written.find('\n'); nl != std::string::npos; nl = written.find('\n', from))
  {
    kept.append(written, from, nl + 1 - from);
    from = nl + 1;
    if (std::string_view{written}.substr(from).starts_with(indent) &&
        written.find_first_not_of(" \t", from) < written.find('\n', from))
      from += indent.size();
  }
  kept.append(written, from);
  return kept;
}

/// `typed` with `indent` put back on each line after its first that has
/// text, those typed new among them.
std::string with_indent(const std::string& typed, const std::string& indent)
{
  std::string indented;
  std::size_t from = 0;
  for (std::size_t nl = typed.find('\n'); nl != std::string::npos; nl = typed.find('\n', from))
  {
    indented.append(typed, from, nl + 1 - from);
    from = nl + 1;
    if (typed.find_first_not_of(" \t", from) < typed.find('\n', from))
      indented += indent;
  }
  indented.append(typed, from);
  return indented;
}

} // namespace

void SlideEditing::start_in_place()
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::optional<session::Selection>& selection = core_.current_selection();
  // A reference of the bibliography: edited where the pane shows it.
  if (clicked_citation && core_.source_part().narrowed())
  {
    core_.source_part().editor()->setFocus();
    return;
  }
  if (!selection || !snap || !snap->source)
    return;
  const session::Selection& selected = *selection;
  editing_datum.reset();
  editing_cell.reset();
  editing_label = false;
  in_place_centred = false;
  // An area picked is one `editing` was set for.
  const std::optional<QRectF> area = pick_edited(selected);
  if (!area || !editing)
    return;
  const session::Selection& edited = *editing;
  // The words drawn there, in lines, give where the text starts after its
  // bullet, a line's height and the spacing. An area's box spans every
  // line, so its height is no font size.
  const DrawnLines drawn = area->isNull() ? DrawnLines{} : lines_within(*area);
  // In the slide's colors there: its lines, and the ground around them.
  QRectF coloured = *area;
  for (const QRectF& l : drawn.line_boxes)
    coloured = coloured.united(l.adjusted(-4, -4, 4, 4));
  in_place_ground = drawn_colours(slide_->image(), page_size_, coloured);
  EditorFit fit = fit_editor(*area, drawn, selected);
  const auto [as_source, code] = edited_as(edited);
  // Source is edited as written, from the left.
  in_place_centred = in_place_centred && !as_source;
  set_editor_kind(fit, as_source, code);
  place_editor(fit, drawn);
  fill_editor(edited, as_source, code);
  show_editor(drawn, as_source);
}

std::optional<QRectF> SlideEditing::pick_edited(const session::Selection& selection)
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  // Of an item shown in steps, the part double-clicked. Each part is its
  // own text in the source, edited over where it is drawn.
  session::Selection target = selection;
  if (last_click_block && selection.level == session::Level::block && last_click_block->frame == selection.frame &&
      last_click_block->block.size() > selection.block.size() &&
      std::ranges::equal(selection.block, std::span{last_click_block->block}.first(selection.block.size())) &&
      session::in_place(frames, *last_click_block))
    target = *last_click_block;
  const auto at = session::in_place(frames, target);
  // A title page selected, and the click on one of the deck's data.
  const bool on_title_page =
    selection.level == session::Level::block && last_click && title_page_block(selection.frame) == selection.block;
  const auto label = label_at_click();
  if (const auto label_text = label ? session::label_in_place(frames, selection) : std::nullopt)
  {
    // A block's title, drawn by the theme in its bar, or an item's label is
    // its own text, edited where it is drawn.
    editing = selection;
    editing_label = true;
    editing_text = label_text->text;
    return *label;
  }
  if (const auto datum = !at && on_title_page ? title_datum_at(*last_click) : std::nullopt)
    return pick_datum(selection, *datum);
  if (const auto cell = !at ? table_cell_at() : std::nullopt)
    return pick_cell(selection, *cell);
  if (!at)
  {
    edit_in_pane(selection);
    return std::nullopt;
  }
  editing = target;
  editing_text = at->text;
  return edited_area(selection, target);
}

QRectF SlideEditing::pick_datum(const session::Selection& selection, const std::pair<std::size_t, QRectF>& datum)
{
  // The deck's title, author and the rest are edited where the title page
  // draws them, in the root file, as the sidebar would.
  editing = selection;
  editing_datum = std::pair{core_.format_sidebar().generation(), datum.first};
  // The page shows today's date for \today or no date; left as is, nothing
  // is written (commit_in_place).
  const beamer::Setting& shown = core_.format_sidebar().settings()[datum.first];
  editing_text = is_today(shown) ? today_as_tex().toStdString() : shown.value;
  return datum.second;
}

QRectF SlideEditing::pick_cell(const session::Selection& selection, const session::CellOnPage& cell)
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  // A table's cell is edited where it is drawn, as the sidebar's grid does.
  const session::FrameItem* f = frame_item(selection.frame);
  const Block* table = session::selected_table(frames, selection);
  editing = selection;
  editing_cell = std::pair{cell.row, cell.cell};
  editing_text = std::string{text(table->rows[cell.row][cell.cell].content, f->entry->bytes)};
  return QRectF{QPointF{cell.left, cell.top}, QPointF{cell.right, cell.bottom}};
}

void SlideEditing::edit_in_pane(const session::Selection& selection)
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  // No text of its own: the source pane, at its source, has the keyboard.
  if (!core_.source_part().pane_modified())
    if (const auto src = session::selected_source(frames, selection))
      core_.source_part().pane_select(src->file, src->span);
  core_.source_part().editor()->setFocus();
  // A listing whose options let TeX into its code is drawn unlike its
  // source, so the source is edited.
  const session::FrameItem* f = frame_item(selection.frame);
  const Block* b = f != nullptr && selection.level == session::Level::block
                     ? session::block_at(f->entry->view.blocks, selection.block)
                     : nullptr;
  core_.say(b != nullptr && b->kind == BlockKind::listing
              ? tr("This listing lets TeX into its code, so it is not drawn as written; "
                   "edit it in the source.")
              : tr("This has no text of its own here; edit it in the source."),
            6000);
}

QRectF SlideEditing::edited_area(const session::Selection& selection, const session::Selection& target) const
{
  // A title drawn twice is edited over the larger copy, the frame's own
  // rather than the headline; other text over every line it covers.
  if (selection.level == session::Level::title || selection.level == session::Level::subtitle)
  {
    QRectF area;
    for (const QRectF& r : selection_rects)
      if (r.height() > area.height())
        area = r;
    return area;
  }
  // Of an item, where its own text is: not its nested list too.
  session::Selection where = target;
  if (const session::FrameItem* f = frame_item(target.frame); f != nullptr)
    if (const Block* b = session::block_at(f->entry->view.blocks, target.block);
        b != nullptr && b->kind == BlockKind::item)
      if (const Block* own = beamer::content_block(*b); own != nullptr && own != b)
        where.block.push_back(static_cast<std::size_t>(own - b->children.data()));
  std::vector<QRectF> rects = block_rects(where);
  if (rects.empty())
    rects = target.block == selection.block ? selection_rects : block_rects(target);
  return bounds(rects);
}

SlideEditing::DrawnLines SlideEditing::lines_within(const QRectF& area) const
{
  DrawnLines out;
  const QRectF within = area.adjusted(-1, -1, 1, 1);
  std::vector<QRectF> words;
  for (const session::WordBox& b : page_words)
  {
    const QRectF r{QPointF{b.left, b.top}, QPointF{b.right, b.bottom}};
    if (!within.contains(r.center()))
      continue;
    words.push_back(r);
    if (b.size > 0)
      out.sizes.push_back(b.size);
    if (!b.font.empty())
      ++out.fonts[b.font];
  }
  // An empty cell takes the size, font and line of the words beside it in
  // its row.
  if (words.empty() && editing_cell)
    if (const auto row = row_beside(within, out))
      words.emplace_back(QPointF{area.left(), row->top()}, QPointF{area.right(), row->bottom()});
  std::ranges::sort(words, {}, &QRectF::top);
  for (const QRectF& r : words)
  {
    const double middle = r.center().y();
    auto same =
      std::ranges::find_if(out.line_boxes, [&](const QRectF& l) { return l.top() <= middle && middle <= l.bottom(); });
    if (same == out.line_boxes.end())
      out.line_boxes.push_back(r);
    else
      *same = same->united(r);
  }
  std::ranges::sort(out.line_boxes, {}, &QRectF::top);
  return out;
}

std::optional<QRectF> SlideEditing::row_beside(const QRectF& within, DrawnLines& out) const
{
  QRectF row;
  for (const session::WordBox& b : page_words)
  {
    const double middle = (b.top + b.bottom) / 2;
    if (middle < within.top() || middle > within.bottom())
      continue;
    const QRectF r{QPointF{b.left, b.top}, QPointF{b.right, b.bottom}};
    row = row.united(r);
    if (b.size > 0)
      out.sizes.push_back(b.size);
    if (!b.font.empty())
      ++out.fonts[b.font];
  }
  if (row.isNull())
    return std::nullopt;
  return row;
}

SlideEditing::EditorFit SlideEditing::fit_editor(const QRectF& area, const DrawnLines& drawn,
                                                 const session::Selection& selection)
{
  EditorFit fit;
  fit.scale = slide_->scale();
  fit.font = in_place->font();
  if (!drawn.line_boxes.empty())
  {
    fit_to_lines(fit, area, drawn.line_boxes, selection);
  }
  else if (!area.isNull())
  {
    fit.text_area = area;
    // A line's height is the selection's shortest outline. Without one, or
    // in an empty cell whose area is its one-line row, it is the area's.
    const double line = selection_rects.empty() || editing_cell
                          ? area.height()
                          : std::ranges::min(selection_rects, {}, &QRectF::height).height();
    fit.font.setPixelSize(std::max(9, static_cast<int>(std::lround(line * fit.scale * 1.1))));
  }
  // The slide's own font and size, when the PDF names them, so typed text
  // wraps about where the slide's does. Math uses other fonts, so the font
  // most words use wins.
  if (!drawn.sizes.empty())
  {
    std::vector<double> sizes = drawn.sizes;
    std::ranges::sort(sizes);
    const double points = sizes[sizes.size() / 2];
    std::string most;
    int count = 0;
    for (const auto& [name, n] : drawn.fonts)
      if (n > count)
      {
        most = name;
        count = n;
      }
    fit.font = slide_font(core_.tex_search(core_.current_settings()), most, points * fit.scale, fit.font);
    // One line has no spacing to measure, so LaTeX's own, about 1.2 times
    // the size, is used.
    if (fit.pitch <= 0)
      fit.pitch = points * 1.2;
  }
  return fit;
}

void SlideEditing::fit_to_lines(EditorFit& fit, const QRectF& area, const std::vector<QRectF>& line_boxes,
                                const session::Selection& selection)
{
  std::vector<double> heights;
  for (const QRectF& l : line_boxes)
  {
    heights.push_back(l.height());
    fit.text_area = fit.text_area.united(l);
  }
  std::ranges::sort(heights);
  fit.line_height = heights[heights.size() / 2];
  if (line_boxes.size() > 1)
    fit.pitch = (line_boxes.back().top() - line_boxes.front().top()) / static_cast<double>(line_boxes.size() - 1);
  // A line's words reach from the tallest letter to the lowest: about
  // nine tenths of the font's size.
  fit.font.setPixelSize(std::max(9, static_cast<int>(std::lround(fit.line_height * fit.scale * 1.1))));
  // Out to the area's right edge, where the slide wraps, or near the page's
  // edge for a title. A little more, as Qt sets a font a touch wider than TeX.
  double right = std::max(fit.text_area.right(), area.right());
  if ((selection.level == session::Level::title || selection.level == session::Level::subtitle) && page_size_.width > 0)
    right = std::max(right, page_size_.width - 8);
  fit.text_area.setRight(
    std::min(right + fit.text_area.width() * 0.04, page_size_.width > 0 ? page_size_.width : right + 1e6));
  // A title page's datum gets room to the page's edges, both ways when the
  // page centers it as most themes do. Otherwise every word typed past the
  // first line's width wraps.
  if (editing_datum && page_size_.width > 0)
  {
    in_place_centred = std::abs(line_boxes.front().center().x() - page_size_.width / 2) < page_size_.width * 0.05;
    if (in_place_centred)
      fit.text_area.setLeft(8);
    fit.text_area.setRight(page_size_.width - 8);
  }
  else if (selection.level == session::Level::block)
  {
    centre_if_centred(fit, line_boxes);
  }
}

void SlideEditing::centre_if_centred(EditorFit& fit, const std::vector<QRectF>& line_boxes)
{
  if (page_size_.width <= 0 || page_words.empty())
    return;
  // The frame's margin is where its leftmost words start. Centered lines
  // sit about the page's middle with the first well in from the margin, as
  // a full line of a paragraph also would.
  const double margin = std::ranges::min(page_words, {}, &session::WordBox::left).left;
  const double middle = page_size_.width / 2;
  const bool centred =
    margin < middle &&
    std::ranges::all_of(
      line_boxes, [&](const QRectF& l) { return std::abs(l.center().x() - middle) < page_size_.width * 0.03; }) &&
    line_boxes.front().left() > margin + page_size_.width * 0.05;
  if (!centred)
    return;
  in_place_centred = true;
  fit.text_area.setLeft(margin);
  fit.text_area.setRight(page_size_.width - margin);
}

std::pair<bool, bool> SlideEditing::edited_as(const session::Selection& edited) const
{
  // Math, or text holding math or an environment, is edited as source. The
  // slide's words are a formula's pieces and made a box too small for it,
  // so the source gets the pane's font, the lines as written and a box to
  // fit them, placed where the slide has the math.
  bool as_source = editing_text.find('$') != std::string::npos || editing_text.find("\\[") != std::string::npos ||
                   editing_text.find("\\(") != std::string::npos || editing_text.find("\\begin{") != std::string::npos;
  bool code = false;
  if (!editing_datum && !editing_cell && !editing_label && edited.level == session::Level::block)
    if (const session::FrameItem* f = frame_item(edited.frame); f != nullptr)
      if (const Block* b = session::block_at(f->entry->view.blocks, edited.block); b != nullptr)
      {
        code = b->kind == BlockKind::listing;
        as_source = as_source || b->kind == BlockKind::math || code;
      }
  return {as_source, code};
}

void SlideEditing::set_editor_kind(EditorFit& fit, bool as_source, bool code)
{
  in_place->set_code(code);
  in_place->setProperty("code", code);
  take_down_code_hint();
  if (code)
  {
    code_hint = tr("Return starts a new line; %1 or a click outside keeps the change, Esc throws it away.")
                  .arg(QKeySequence{Qt::CTRL | Qt::Key_Return}.toString(QKeySequence::NativeText));
    core_.say(code_hint, 8000);
  }
  if (as_source)
  {
    // The pane's fixed-width font, enlarged toward the slide's size up to
    // twice the pane's, so the source reads at the slide's scale.
    const QFont slide_sized = fit.font;
    fit.font = source_font(core_.current_settings().editing.source_font_size);
    const double pane_pixels = QFontInfo{fit.font}.pixelSize();
    const double slide_pixels = slide_sized.pixelSize() > 0 ? slide_sized.pixelSize() * 0.85 : 0.0;
    if (slide_pixels > pane_pixels)
      fit.font.setPixelSize(static_cast<int>(std::lround(std::min(slide_pixels, pane_pixels * 2))));
    fit.pitch = 0;
  }
  in_place->set_as_source(as_source);
  in_place->setProperty("asSource", as_source);
}

void SlideEditing::place_editor(const EditorFit& fit, const DrawnLines& drawn)
{
  in_place->setFont(fit.font);
  in_place->set_pitch(fit.pitch * fit.scale);
  in_place->setProperty("pitch", fit.pitch * fit.scale);
  // For tests: what the slide showed of it.
  in_place->setProperty("lines", static_cast<int>(drawn.line_boxes.size()));
  in_place->setProperty("lineHeight", fit.line_height * fit.scale);
  in_place->setProperty("textLeft", fit.text_area.isNull() ? -1.0 : slide_->to_widget(fit.text_area).left());
  // Its text where the slide's was: the border and a pixel around it.
  const int pad = InPlaceEdit::border + 1;
  QRectF box = fit.text_area.isNull() ? QRectF{} : slide_->to_widget(fit.text_area);
  if (box.isNull())
    box = QRectF{slide_->width() * 0.15, slide_->height() * 0.4, slide_->width() * 0.7, 0};
  box = box.adjusted(-pad, -pad, pad + 2, pad);
  if (box.width() < 120)
    box.setWidth(120);
  in_place->set_base(box.toAlignedRect().intersected(slide_->rect()));
  in_place->set_bounds(page_size_.width > 0 && page_size_.height > 0
                         ? slide_->to_widget(QRectF{0, 0, page_size_.width, page_size_.height}).toAlignedRect()
                         : QRect{});
}

void SlideEditing::fill_editor(const session::Selection& edited, bool as_source, bool code)
{
  // Source is shown and written back as written; as runs, a typed backslash
  // would become text. A listing's last newline, the line \end stands on,
  // is hidden and put back.
  in_place_as_source = as_source;
  in_place_newline = false;
  in_place_indent.clear();
  if (in_place_colours == nullptr)
  {
    in_place_colours = new TexHighlighter{nullptr, PaneColors{}};
    in_place_colours->setParent(in_place);
  }
  in_place_colours->setDocument(nullptr);
  if (as_source)
  {
    fill_as_source(edited, code);
  }
  else
  {
    // Over the slide's own words: in its colors there.
    in_place->set_ground(in_place_ground.first, in_place_ground.second);
    in_place->set_runs(session::read_runs(editing_text));
  }
}

void SlideEditing::fill_as_source(const session::Selection& edited, bool code)
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  // An indent shared by every line with text is taken off while editing
  // and put back when written.
  if (!code && !editing_datum && !editing_cell && !editing_label)
    if (const auto at = session::in_place(frames, edited))
      if (const session::FrameItem* f = frame_item(edited.frame); f != nullptr)
        in_place_indent = shared_indent(f->entry->bytes, at->span.begin, editing_text);
  QString shown = qstr(without_indent(editing_text, in_place_indent));
  in_place_newline = shown.endsWith(u'\n');
  if (in_place_newline)
    shown.chop(1);
  // Source takes the source pane's theme colors and TeX coloring.
  const PaneColors c =
    pane_colors(core_.current_settings().appearance.theme, core_.current_settings().appearance.syntax,
                core_.appearance_is_dark(), QGuiApplication::palette());
  in_place->set_ground(c.background, c.text);
  // Plain, not the format the last edit of the slide's words left.
  in_place->setCurrentCharFormat(QTextCharFormat{});
  if (!code)
  {
    in_place_colours->set_colors(c);
    in_place_colours->setDocument(in_place->document());
  }
  in_place->setPlainText(shown);
  in_place->document()->clearUndoRedoStacks();
  in_place->document()->setModified(false);
}

void SlideEditing::show_editor(const DrawnLines& drawn, bool as_source)
{
  in_place->set_centred(in_place_centred);
  in_place->show();
  in_place->fit();
  // Its first line's letters go where the slide's are, for prose only;
  // math source is not drawn line for line.
  if (!drawn.line_boxes.empty() && !as_source)
  {
    const double top = slide_->to_widget(QRectF{drawn.line_boxes.front()}).top();
    in_place->align_first_line(top);
    in_place->setProperty("textTop", top);
  }
  // Prose is selected whole to be typed over; in source the cursor goes to
  // the end.
  if (as_source)
    in_place->moveCursor(QTextCursor::End);
  else
    in_place->selectAll();
  in_place->raise();
  in_place->setFocus();
  // Otherwise the outline would show around the editor.
  slide_->set_highlights({});
}

void SlideEditing::take_down_code_hint()
{
  // Only while it is still what the status bar says: a later message stays.
  if (!code_hint.isEmpty() && core_.window().statusBar()->currentMessage() == code_hint)
    core_.window().statusBar()->clearMessage();
  code_hint.clear();
}

void SlideEditing::commit_in_place()
{
  take_down_code_hint();
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::optional<session::Selection> what = std::exchange(editing, std::nullopt);
  const auto datum = std::exchange(editing_datum, std::nullopt);
  slide_->setFocus();
  redraw_selection(); // its outline again
  if (!what || !snap || !snap->source || !core_.deck_session())
    return;
  // What was typed, as TeX; untouched, the text as it was, byte for byte.
  const bool modified = in_place->document()->isModified();
  std::string typed = !modified            ? editing_text
                      : in_place_as_source ? in_place->toPlainText().toStdString() + (in_place_newline ? "\n" : "")
                                           : session::write_runs(in_place->runs());
  // The indent goes back on each later line with text, typed lines included.
  if (modified && in_place_as_source && !in_place_indent.empty())
    typed = with_indent(typed, in_place_indent);
  if (datum)
  {
    // Unchanged, nothing is written; otherwise an unset date shown as
    // today's would become that day for good.
    if (!modified)
      return;
    // A title-page datum: through the sidebar's setting, which knows the
    // root file.
    core_.format_sidebar().apply_setting(datum->first, datum->second, typed);
    return;
  }
  if (std::exchange(editing_label, false))
    commit_label(*what, typed);
  else if (const auto cell = std::exchange(editing_cell, std::nullopt))
    commit_cell(*what, *cell, typed);
  else
    commit_text(*what, typed);
}

void SlideEditing::commit_label(const session::Selection& what, const std::string& typed)
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  // A block's label: made only over the text it opened with, as below.
  const auto now = session::label_in_place(frames, what);
  if (!now || now->text != editing_text)
  {
    core_.say(tr("The text changed while you were editing it; nothing was changed."), 6000);
    return;
  }
  core_.send_edit(session::edit_label(frames, what, typed));
}

void SlideEditing::commit_cell(const session::Selection& what, std::pair<std::size_t, std::size_t> cell,
                               const std::string& typed)
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  // A table's cell: made only over the text it opened with, as below.
  const Block* table = session::selected_table(frames, what);
  const session::FrameItem* f = frame_item(what.frame);
  const auto [row, k] = cell;
  if (table == nullptr || f == nullptr || row >= table->rows.size() || k >= table->rows[row].size() ||
      text(table->rows[row][k].content, f->entry->bytes) != editing_text)
  {
    core_.say(tr("The text changed while you were editing it; nothing was changed."), 6000);
    return;
  }
  core_.send_edit(session::edit_cell(frames, what, row, k, typed));
}

void SlideEditing::commit_text(const session::Selection& what, const std::string& typed)
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  // If the pane or an outside change altered the text meanwhile, this edit
  // is not made over it.
  const auto now = session::in_place(frames, what);
  if (!now || now->text != editing_text)
  {
    core_.say(tr("The text changed while you were editing it; nothing was changed."), 6000);
    return;
  }
  core_.send_edit(session::edit_in_place(frames, what, typed));
}

void SlideEditing::cancel_in_place()
{
  take_down_code_hint();
  editing.reset();
  editing_datum.reset();
  editing_cell.reset();
  editing_label = false;
  redraw_selection();
  slide_->setFocus();
}

} // namespace deck::app
