// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Clicks on the slide, the selection's outline, the slide's menu, dragging
// items and setting image widths. See slide-editing.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "slide-editing.hpp"
#include "source-pane.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

/// How the selection is drawn on the slide. An image gets a width handle
/// and a movable block can be dragged; `across` means its siblings are
/// side-by-side columns.
struct SlideEditing::SelectionShape
{
  QString name;
  std::vector<QRectF> rects;
  bool outline{false};
  bool image{false};
  bool movable{false};
  bool across{false};
};

SlideEditing::SlideEditing(WindowCore& core, SlideView* slide) : core_{core}, slide_{slide}
{
  slide_->on_click = [this](double x, double y) { on_slide_click(x, y); };
  slide_->on_escape = [this] {
    const std::optional<session::Selection>& selection = core_.current_selection();
    if (selection)
      core_.select(session::widen(*selection), true);
  };
  slide_->on_double_click = [this] { on_double_click(); };
  slide_->on_context = [this](QPoint at) { slide_menu(at); };
  // Delete or Backspace removes the selected item, or the selected frame
  // after asking.
  for (const QKeySequence& key : {QKeySequence{Qt::Key_Delete}, QKeySequence{Qt::Key_Backspace}})
  {
    auto* shortcut = new QShortcut{key, slide_};
    shortcut->setContext(Qt::WidgetShortcut);
    QObject::connect(shortcut, &QShortcut::activated, shortcut, [this] { delete_on_slide(); });
  }
  slide_->on_drop = [this](QPointF at) { drop_block(at); };
  slide_->on_width = [this](double x) { resize_selected(x); };
  in_place = new InPlaceEdit{slide_};
  in_place->on_commit = [this] { commit_in_place(); };
  in_place->on_cancel = [this] { cancel_in_place(); };
}

void SlideEditing::page_drawn(const pdf::Image& image)
{
  page_size_ = image.page;
  page_anchors = image.anchors;
  page_words.clear();
  for (const pdf::Word& word : image.words)
    page_words.push_back(
      {word.text, word.box.left, word.box.top, word.box.right, word.box.bottom, word.size, word.font});
  words_page = core_.current_page();
  // For tests: how often the title is drawn, and the middle of the first.
  const auto titles = titles_on_page();
  slide_->setProperty("titles", static_cast<int>(titles.size()));
  // For tests: each word and the middle of its box, "word x y" in points.
  QStringList words;
  for (const session::WordBox& b : page_words)
    words << QString{"%1 %2 %3"}.arg(qstr(b.text), QString::number((b.left + b.right) / 2),
                                     QString::number((b.top + b.bottom) / 2));
  slide_->setProperty("words", words);
  slide_->setProperty("locatable", clicks_located());
  if (!titles.empty())
  {
    const session::WordBox& first = titles.front().front();
    slide_->setProperty("titleX", (first.left + first.right) / 2);
    slide_->setProperty("titleY", (first.top + first.bottom) / 2);
  }
  if (const auto subtitles = titles_on_page(true); !subtitles.empty())
  {
    const session::WordBox& first = subtitles.front().front();
    slide_->setProperty("subtitleX", (first.left + first.right) / 2);
    slide_->setProperty("subtitleY", (first.top + first.bottom) / 2);
  }
  const std::optional<session::Selection>& selection = core_.current_selection();
  if (selection && (selection->level == session::Level::title || selection->level == session::Level::subtitle))
    redraw_selection();
}

void SlideEditing::forget_words() { words_page = 0; }

const pdf::Size& SlideEditing::page_size() const { return page_size_; }

void SlideEditing::forget_size() { page_size_ = {}; }

void SlideEditing::end_in_place()
{
  if (!in_place->isVisible())
    return;
  commit_in_place();
  in_place->close_quietly();
}

void SlideEditing::drop_in_place()
{
  in_place->on_commit = {};
  in_place->on_cancel = {};
  in_place->close_quietly();
}

const session::FrameItem* SlideEditing::frame_item(std::size_t n) const
{ return kit::frame_item(core_.deck_frames(), n); }

std::size_t SlideEditing::frame_shown() const { return kit::frame_of(core_.deck_frames(), core_.current_page()); }

void SlideEditing::redraw_selection()
{
  // Selecting the same selection again redraws it and tells the pane, as
  // any selection does.
  core_.select(core_.current_selection(), false);
}

void SlideEditing::on_double_click()
{
  // The click it ends was not located: nothing is known to edit.
  if (click_waits)
  {
    core_.say(tr("Clicks are located once the current build is done."), 3000);
    return;
  }
  start_in_place();
}

namespace
{

/// Whether frame `frame` reads the same in `then` as in `now`, so a click on
/// its page built from `then` finds the same frame and block in `now`.
bool frame_unchanged(const beamer::Outline& then, const beamer::Outline& now, std::size_t frame)
{
  if (frame == 0 || then.frames != now.frames)
    return false;
  auto nth = [frame](const beamer::Outline& o) -> const beamer::OutlineEntry* {
    std::size_t n = 0;
    for (const beamer::OutlineEntry& e : o.entries)
      if (e.kind == beamer::OutlineKind::frame && ++n == frame)
        return &e;
    return nullptr;
  };
  const beamer::OutlineEntry* a = nth(then);
  const beamer::OutlineEntry* b = nth(now);
  return a != nullptr && b != nullptr && a->file != nullptr && b->file != nullptr && *a->file == *b->file &&
         text(a->span, a->bytes) == text(b->span, b->bytes);
}

} // namespace

// A click on a slide from an older build is located when its frame reads as
// it does now. Otherwise a double-click just after an edit finds no text.
bool SlideEditing::shows_current_frame() const
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  if (!snap || !snap->shown || !snap->source || !snap->shown->source)
    return false;
  const session::Result& r = *snap->shown;
  return r.source == snap->source || frame_unchanged(r.source->outline, snap->source->outline, frame_shown());
}

bool SlideEditing::clicks_located() const { return shows_current_frame() && core_.snapshot()->shown->locator; }

void SlideEditing::on_slide_click(double x, double y)
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::vector<session::FrameItem>& generated = core_.generated_frames();
  last_click = QPointF{x, y};
  last_click_block.reset();
  clicked_citation = false;
  click_waits = false;
  if (!snap || !snap->shown)
    return;
  // A click in a cell of the selected table keeps the table selected. An
  // empty cell gives SyncTeX nothing to find, so a double-click there would
  // otherwise edit something else.
  if (table_cell_at())
    return;
  const session::Result& r = *snap->shown;
  const bool current = shows_current_frame();
  if (click_citation(x, y))
    return;
  // A frame a section hook made is not written where it shows, so the pane
  // shows the hook.
  if (const session::FrameItem* g = session::generated_at(generated, core_.current_page());
      g != nullptr && r.source == snap->source)
  {
    core_.select(std::nullopt, false);
    core_.show_hook_in_pane(*g);
    return;
  }
  if (current && click_title(QPointF{x, y}))
    return;
  if (!clicks_located())
  {
    // Nothing kept from a click before: its frame is what was clicked.
    click_waits = true;
    slide_->setProperty("located", QString{});
    core_.select(frame_shown() > 0 ? std::optional{session::Selection{frame_shown(), session::Level::frame, {}}}
                                   : std::nullopt,
                 false);
    core_.say(tr("Clicks are located once the current build is done."), 3000);
    return;
  }
  click_located(x, y);
}

bool SlideEditing::click_citation(double x, double y)
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const session::Result& r = *snap->shown;
  // A bibliography entry is shown in its .bib. biblatex marks each entry
  // with an anchor, the nearest above the click being the one clicked;
  // BibTeX's entries are .bbl lines that SyncTeX traces.
  std::string key;
  if (words_page == core_.current_page())
  {
    const pdf::Anchor* above = nullptr;
    for (const pdf::Anchor& a : page_anchors)
      if (a.y <= y + 2 && (above == nullptr || a.y > above->y))
        above = &a;
    if (above != nullptr)
      key = std::string{session::anchor_key(above->name)};
  }
  if (key.empty() && r.source == snap->source && r.locator)
    key = compile::citation_at(*r.locator, core_.current_page(), x, y).value_or("");
  if (key.empty())
    return false;
  core_.select(std::nullopt, false);
  clicked_citation = true;
  citation_key = key;
  if (core_.open_citation_in_pane(key))
    core_.say(tr("The reference %1, in the deck's bibliography; double-click to edit it there.").arg(qstr(key)), 5000);
  else
    core_.say(tr("No .bib file of the deck's has the reference %1.").arg(qstr(key)), 6000);
  return true;
}

bool SlideEditing::click_title(QPointF at)
{
  // The theme draws the title and subtitle where SyncTeX cannot place
  // them, so their words locate them.
  for (const bool sub : {false, true})
    for (const session::Found& found : titles_on_page(sub))
      for (const session::WordBox& line : found)
        if (line.left <= at.x() && at.x() <= line.right && line.top <= at.y() && at.y() <= line.bottom)
        {
          slide_->setProperty("located", QString{});
          if (!core_.source_part().pane_modified())
            core_.open_frame_in_pane(frame_shown());
          core_.select(session::Selection{frame_shown(), sub ? session::Level::subtitle : session::Level::title, {}},
                       true);
          return true;
        }
  // TeX draws a title page's title, author and the rest where \titlepage
  // is, but SyncTeX may place them on the frame's last line.
  if (const auto tp = title_page_block(frame_shown()); tp && title_datum_at(at))
  {
    slide_->setProperty("located", QString{});
    if (!core_.source_part().pane_modified())
      core_.open_frame_in_pane(frame_shown());
    core_.select(session::Selection{frame_shown(), session::Level::block, *tp}, true);
    core_.say(tr("The deck's title data: double-click one to edit it."), 4000);
    return true;
  }
  return false;
}

void SlideEditing::click_located(double x, double y)
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const session::Result& r = *snap->shown;
  // The clicked word, when the words are this page's, settles a line the
  // marks on either side disagree on.
  std::string word;
  if (words_page == core_.current_page())
    for (const session::WordBox& b : page_words)
      if (x >= b.left && x <= b.right && y >= b.top && y <= b.bottom)
        word = b.text;
  const auto place = compile::locate(*r.locator, r.source->outline, core_.current_page(), x, y, word);
  slide_->setProperty("located",
                      place ? QString{"%1:%2"}.arg(from_path(place->file.filename()), QString::number(place->line))
                            : QString{});
  if (!place)
  {
    core_.select(std::nullopt, false);
    return;
  }
  const std::size_t frame = place->frame.value_or(frame_shown());
  const session::FrameItem* f = frame_item(frame);
  const bool in_frame = f != nullptr && f->entry->file != nullptr && *f->entry->file == place->file;
  if (!core_.source_part().pane_modified())
  {
    if (in_frame)
      core_.open_frame_in_pane(frame);
    else
      core_.open_file_in_pane(place->file);
  }
  if (in_frame && !place->theme && select_clicked(QPointF{x, y}, *place, frame, *f))
    return;
  // The theme's bars select the frame. A line outside any block (in an
  // \input file, say) is outlined, and the frame selected.
  core_.select(frame > 0 ? std::optional{session::Selection{frame, session::Level::frame, {}}} : std::nullopt, false);
  // A line of the build shown: the source read may have others there.
  if (r.source == snap->source)
    core_.source_part().pane_show_line(place->file, place->line);
  if (place->theme)
    return;
  slide_->set_page_outline(false);
  std::vector<QRectF> rects;
  for (const compile::Area& a :
       compile::drawn(*r.locator, r.source->outline, frame, place->file, place->line, place->line))
    if (a.page == core_.current_page())
      rects.emplace_back(QPointF{a.left, a.top}, QPointF{a.right, a.bottom});
  slide_->set_highlights(std::move(rects));
}

bool SlideEditing::select_clicked(QPointF at, const compile::Place& place, std::size_t frame,
                                  const session::FrameItem& f)
{
  const Block* block = session::block_at(f.entry->view.blocks, place.block);
  if (block != nullptr && frame == frame_shown())
    if (const auto below = block_below(at, frame, place.block))
    {
      last_click_block = session::Selection{frame, session::Level::block, *below};
      core_.select(session::Selection{frame, session::Level::block, *below}, true);
      return true;
    }
  if (block != nullptr)
  {
    last_click_block = session::Selection{frame, session::Level::block, place.block};
    core_.select(
      session::Selection{frame, session::Level::block, session::selectable(f.entry->view.blocks, place.block)}, true);
    return true;
  }
  // No block where SyncTeX says: in a frame written as `\frame{…}`, every
  // line is its closing brace's. The text drawn there is found by its words.
  if (frame == frame_shown())
    if (const auto piece = piece_at(at))
    {
      last_click_block = session::Selection{frame, session::Level::block, piece->path};
      core_.select(
        session::Selection{frame, session::Level::block, session::selectable(f.entry->view.blocks, piece->path)}, true);
      return true;
    }
  return false;
}

SlideEditing::SelectionShape SlideEditing::selection_shape() const
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::optional<session::Selection>& selection = core_.current_selection();
  using session::Level;
  SelectionShape shape;
  if (!selection)
    return shape;
  // Drawn only on its own frame's slides, from a build of the reading on
  // show; otherwise the areas would be of other bytes.
  const bool here = snap && snap->shown && frame_shown() == selection->frame;
  switch (selection->level)
  {
    case Level::frame:
      shape.name = "frame";
      shape.outline = here;
      break;
    case Level::title:
    case Level::subtitle:
      shape.name = selection->level == Level::title ? "title" : "subtitle";
      if (here)
        for (const session::Found& found : titles_on_page(selection->level == Level::subtitle))
          for (const session::WordBox& line : found)
            shape.rects.emplace_back(QPointF{line.left, line.top}, QPointF{line.right, line.bottom});
      break;
    case Level::block:
    {
      QStringList path;
      for (const std::size_t i : selection->block)
        path << QString::number(i + 1);
      shape.name = "block " + path.join('.');
      if (!here)
        break;
      const session::FrameItem* f = frame_item(selection->frame);
      const Block* block = f != nullptr ? session::block_at(f->entry->view.blocks, selection->block) : nullptr;
      shape.rects = block_rects(*selection);
      shape.image = block != nullptr && block->kind == BlockKind::image;
      const std::vector<session::FrameItem>& frames = core_.deck_frames();
      shape.movable = session::movable(frames, *selection, -1) || session::movable(frames, *selection, 1);
      if (selection->block.size() >= 2)
      {
        const beamer::BlockPath up(selection->block.begin(), selection->block.end() - 1);
        const Block* holder = session::block_at(f->entry->view.blocks, up);
        shape.across = holder != nullptr && holder->kind == BlockKind::columns;
      }
      break;
    }
  }
  return shape;
}

void SlideEditing::draw_selection()
{
  SelectionShape shape = selection_shape();
  slide_->setProperty("selection", shape.name);
  slide_->set_page_outline(shape.outline);
  // An image selected has a handle for its width; a block that moves can
  // be dragged.
  slide_->set_handle(shape.image && !shape.rects.empty());
  slide_->set_draggable(shape.movable && !shape.rects.empty(), shape.across);
  selection_rects = shape.rects;
  const QRectF area = bounds(shape.rects);
  slide_->setProperty("selectionLeft", area.left());
  slide_->setProperty("selectionTop", area.top());
  slide_->setProperty("selectionRight", area.right());
  slide_->setProperty("selectionBottom", area.bottom());
  slide_->setProperty("selectionBoxes", static_cast<int>(shape.rects.size()));
  slide_->set_highlights(std::move(shape.rects));
}

void SlideEditing::copy_selected_source()
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  const std::optional<session::Selection>& selection = core_.current_selection();
  if (!snap || !snap->source || !selection)
    return;
  const auto at = session::selected_source(frames, *selection);
  if (!at)
    return;
  const auto it = snap->source->deck.files.find(at->file);
  if (it != snap->source->deck.files.end())
    QGuiApplication::clipboard()->setText(qstr(text(at->span, it->second.bytes)));
}

namespace
{

/// The file `\includegraphics{written}` shows, beside the root file or in a
/// `\graphicspath` folder. Without an extension, graphicx's first that exists.
std::optional<fs::path> image_file(const session::Source& source, std::string_view written)
{
  if (written.empty())
    return std::nullopt;
  const fs::path dir = source.deck.root.parent_path();
  std::vector<fs::path> folders{dir};
  if (const auto it = source.deck.files.find(source.deck.root); it != source.deck.files.end())
  {
    static const QRegularExpression paths{R"(\\graphicspath\s*\{((?:\s*\{[^{}]*\})+)\s*\})"};
    static const QRegularExpression one{R"(\{([^{}]*)\})"};
    const QRegularExpressionMatch m = paths.match(qstr(it->second.bytes));
    if (m.hasMatch())
      for (auto each = one.globalMatch(m.captured(1)); each.hasNext();)
        folders.push_back(dir / to_path(each.next().captured(1)));
  }
  const fs::path name = to_path(qstr(written));
  std::error_code ec;
  for (const fs::path& folder : folders)
  {
    const fs::path at = name.is_absolute() ? name : folder / name;
    if (name.has_extension() && fs::is_regular_file(at, ec))
      return at.lexically_normal();
    for (const char* ext : {".pdf", ".png", ".jpg", ".jpeg", ".eps"})
    {
      fs::path with = at;
      with += ext;
      if (fs::is_regular_file(with, ec))
        return with.lexically_normal();
    }
  }
  return std::nullopt;
}

} // namespace

void SlideEditing::slide_menu(QPoint at)
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::optional<session::Selection>& selection = core_.current_selection();
  if (!snap || !snap->source)
    return;
  using session::Level;
  auto* menu = new QMenu{slide_};
  menu->setObjectName("slideMenu");
  menu->setAttribute(Qt::WA_DeleteOnClose);
  const std::size_t n = frame_shown();
  // A reference clicked: its own, first.
  if (clicked_citation && !citation_key.empty())
  {
    const std::string key = citation_key;
    menu_action(menu, tr("Show Entry in Source"), "slideMenuEntry", [this, key] {
      if (core_.open_citation_in_pane(key))
        core_.source_part().editor()->setFocus(Qt::OtherFocusReason);
    });
    menu_action(menu, tr("Copy Key"), "slideMenuCopyKey", [key] { QGuiApplication::clipboard()->setText(qstr(key)); });
    menu->addSeparator();
  }
  const bool on_selection = selection && n > 0 && selection->frame == n && selection->level != Level::frame;
  if (on_selection)
  {
    menu_for_selection(menu, *selection);
    menu->addSeparator();
  }
  menu_for_frame(menu, n);
  menu->addSeparator();
  reuse_action(menu, "presentFromHere");
  // With what is selected, among its copies; else here.
  if (!on_selection)
    copy_slide_action(menu);
  menu->popup(at);
}

QAction* SlideEditing::menu_action(QMenu* in, const QString& text, const char* name, std::function<void()> act)
{
  QAction* a = in->addAction(text, slide_, std::move(act));
  a->setObjectName(name);
  return a;
}

void SlideEditing::reuse_action(QMenu* in, const char* name)
{
  // The menus' own actions, their keys shown, where there is one.
  if (auto* a = core_.window().findChild<QAction*>(name))
    in->addAction(a);
}

void SlideEditing::copy_slide_action(QMenu* menu)
{
  menu_action(menu, tr("Copy Slide as Image"), "slideMenuCopyImage",
              [this] { QGuiApplication::clipboard()->setImage(slide_->image()); });
}

void SlideEditing::menu_for_selection(QMenu* menu, const session::Selection& s)
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  const bool block = s.level == session::Level::block;
  // Grouped by what is done. Actions that do not apply are left out, not
  // dimmed.
  if (session::in_place(frames, s).has_value() || session::selected_table(frames, s) != nullptr)
    menu_action(menu, tr("Edit Text"), "slideMenuEdit", [this] { start_in_place(); });
  if (block)
  {
    menu_action(menu, tr("Slides It Appears On…"), "slideMenuAppear", [this] { show_appearing_field(); });
    menu_change_to(menu, s);
    menu_align(menu, s);
  }
  menu_for_image(menu, s);
  if (block)
    menu_for_block(menu, s);
  menu->addSeparator();
  menu_action(menu, tr("Copy as LaTeX"), "slideMenuCopy", [this] { copy_selected_source(); });
  copy_slide_action(menu);
  menu_action(menu, tr("Show in Source"), "slideMenuSource", [this, s] {
    core_.select(s, true);
    core_.source_part().editor()->setFocus(Qt::OtherFocusReason);
  });
}

void SlideEditing::menu_change_to(QMenu* menu, const session::Selection& s)
{
  // The kind of block holding what was clicked, since a click on a block's
  // words selects its paragraph.
  std::optional<session::Selection> holder;
  std::optional<std::pair<session::FormatTarget, beamer::Setting>> kind;
  for (session::Selection up = s; !up.block.empty(); up.block.pop_back())
    if (kind = setting_for(up, "block.kind"); kind)
    {
      holder = up;
      break;
    }
  if (!kind || !holder || kind->second.source_only)
    return;
  QMenu* to = menu->addMenu(tr("Change To"));
  to->setObjectName("slideMenuKind");
  for (const std::string& choice : kind->second.choices)
  {
    const QString label = choice == "block"          ? tr("Block")
                          : choice == "alertblock"   ? tr("Alert Block")
                          : choice == "exampleblock" ? tr("Example Block")
                                                     : qstr(choice);
    QAction* a =
      to->addAction(label, slide_, [this, up = *holder, choice] { set_from_menu(up, "block.kind", choice); });
    a->setObjectName(QString{"slideMenuKind:%1"}.arg(qstr(choice)));
    a->setCheckable(true);
    a->setChecked(kind->second.set && kind->second.value == choice);
  }
}

void SlideEditing::menu_align(QMenu* menu, const session::Selection& s)
{
  // The selected block's alignment, or that of the nearest holder that can
  // be aligned, such as an item's list.
  std::optional<session::Selection> holder;
  std::optional<std::pair<session::FormatTarget, beamer::Setting>> align;
  for (session::Selection up = s; !up.block.empty(); up.block.pop_back())
    if (align = setting_for(up, "block.align"); align)
    {
      holder = up;
      break;
    }
  if (!align || !holder)
    return;
  QMenu* to = menu->addMenu(tr("Align"));
  to->setObjectName("slideMenuAlign");
  const std::optional<std::string> now =
    align->second.set ? std::optional<std::string>{align->second.value} : std::nullopt;
  std::vector<std::optional<std::string>> choices{std::nullopt};
  for (const std::string& c : align->second.choices)
    choices.emplace_back(c);
  for (const std::optional<std::string>& choice : choices)
  {
    QAction* a = to->addAction(align_words(choice.value_or("")), slide_, [this, up = *holder, choice, now] {
      if (choice != now)
        core_.align_block(up, choice);
    });
    a->setObjectName(QString{"slideMenuAlign:%1"}.arg(qstr(choice.value_or("default"))));
    a->setCheckable(true);
    a->setChecked(choice == now);
  }
}

void SlideEditing::menu_for_image(QMenu* menu, const session::Selection& s)
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const session::FrameItem* in_frame = frame_item(s.frame);
  const Block* picture = s.level == session::Level::block && in_frame != nullptr
                           ? session::block_at(in_frame->entry->view.blocks, s.block)
                           : nullptr;
  if (picture == nullptr || picture->kind != BlockKind::image)
    return;
  menu->addSeparator();
  menu_action(menu, tr("Replace Image…"), "slideMenuReplaceImage", [this, s] { replace_picture(s); });
  bool sized = false;
  for (const std::string_view id : {"image.width", "image.height", "image.scale"})
    if (const auto size = setting_for(s, id); size && size->second.set)
      sized = true;
  menu_action(menu, tr("Reset Size"), "slideMenuResetSize", [this, s] { reset_picture_size(s); })->setEnabled(sized);
  const std::optional<fs::path> file = image_file(*snap->source, text(picture->content, in_frame->entry->bytes));
  menu_action(menu, reveal_label(), "slideMenuRevealImage", [this, file] {
    if (file)
      core_.reveal(*file);
  })->setEnabled(file.has_value());
}

void SlideEditing::replace_picture(const session::Selection& s)
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  if (!snap || !snap->source)
    return;
  const fs::path deck_dir = snap->source->deck.root.parent_path();
  const QString chosen =
    core_.window_options().choose_image
      ? core_.window_options().choose_image()
      : QFileDialog::getOpenFileName(&core_.window(), tr("A picture in place of this one"), from_path(deck_dir),
                                     tr("Images (*.png *.jpg *.jpeg *.pdf *.eps)"));
  if (chosen.isEmpty())
    return;
  auto placed = session::picture_in_deck(deck_dir, to_path(chosen));
  if (!placed)
  {
    core_.say(library_message(placed.error()), 6000);
    return;
  }
  auto change = session::replace_image(session::format_target(*snap->source, frames, s), placed->generic_string());
  if (!change)
  {
    core_.say(library_message(change.error()), 6000);
    return;
  }
  core_.deck_session()->edit(snap->source->revision, std::move(*change));
}

void SlideEditing::reset_picture_size(const session::Selection& s)
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  if (!core_.deck_session() || !snap || !snap->source)
    return;
  auto change = session::reset_image_size(session::format_target(*snap->source, frames, s));
  if (!change)
  {
    core_.say(library_message(change.error()), 6000);
    return;
  }
  core_.deck_session()->edit(snap->source->revision, std::move(*change));
}

void SlideEditing::menu_for_block(QMenu* menu, const session::Selection& s)
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  menu->addSeparator();
  // These move actions are the menu's own, so the Edit menu's are not
  // dimmed with them at the ends.
  if (session::movable(frames, s, -1) || session::movable(frames, s, 1))
    for (const int step : {-1, 1})
    {
      QAction* a =
        menu_action(menu, step < 0 ? tr("Move Up") : tr("Move Down"),
                    step < 0 ? "slideMenuMoveUp" : "slideMenuMoveDown", [this, step] { core_.move_selected(step); });
      if (const QAction* global = core_.window().findChild<QAction*>(step < 0 ? "moveUp" : "moveDown"))
        a->setShortcut(global->shortcut());
      a->setShortcutContext(Qt::WidgetShortcut);
      a->setEnabled(session::movable(frames, s, step));
    }
  // What TeX makes (a title page) is neither copied nor taken out.
  if (session::written_block(frames, s))
  {
    menu_action(menu, tr("Duplicate"), "slideMenuDuplicate",
                [this, s] { core_.make(session::duplicate_selected(core_.deck_frames(), s)); });
    QAction* del = menu_action(menu, tr("Delete"), "slideMenuDelete", [this] { delete_on_slide(); });
    del->setShortcut(QKeySequence{Qt::Key_Backspace});
    del->setShortcutContext(Qt::WidgetShortcut);
  }
  menu->addSeparator();
  menu_insert_before(menu);
  QMenu* after = menu->addMenu(tr("Insert After"));
  after->setObjectName("slideMenuInsert");
  for (const char* name : {"insertItem", "insertBullets", "insertNumbers", "insertText", "insertBlock",
                           "insertEquation", "insertColumns", "insertTable", "insertCode"})
    reuse_action(after, name);
  if (auto* shapes = core_.window().findChild<QMenu*>("insertShape"))
    after->addMenu(shapes);
  reuse_action(after, "insertImage");
}

void SlideEditing::menu_insert_before(QMenu* menu)
{
  // The Insert menu's entries as actions of this menu's own, which insert
  // before the selected block; the window's insert after.
  using enum session::Insert;
  static constexpr std::array<std::pair<const char*, session::Insert>, 16> kinds{{
    {"insertItem", item},
    {"insertBullets", bullets},
    {"insertNumbers", numbers},
    {"insertText", text},
    {"insertBlock", block},
    {"insertEquation", equation},
    {"insertColumns", columns},
    {"insertTable", table},
    {"insertCode", code},
    {"insertRectangle", rectangle},
    {"insertRoundedRectangle", rounded_rectangle},
    {"insertCircle", circle},
    {"insertArrow", arrow},
    {"insertLine", line},
    {"insertDiagram", diagram},
    {"insertImage", image},
  }};
  QMenu* before = menu->addMenu(tr("Insert Before"));
  before->setObjectName("slideMenuInsertBefore");
  auto add = [this](QMenu* in, const QAction* like) {
    const auto it = std::ranges::find(kinds, like->objectName(), [](const auto& k) { return QString{k.first}; });
    if (it == kinds.end())
      return;
    QAction* a = menu_action(in, like->text(), "", [this, what = it->second] { core_.insert_before(what); });
    a->setObjectName(QString{"slideMenuBefore:%1"}.arg(like->objectName()));
  };
  for (const auto& [name, what] : kinds)
  {
    if (what == image)
    {
      // Shapes in their own submenu before Image, as in the Insert menu.
      if (const auto* shapes = core_.window().findChild<QMenu*>("insertShape"))
      {
        QMenu* shapes_before = before->addMenu(shapes->title());
        shapes_before->setObjectName("slideMenuBeforeShape");
        for (const auto those = shapes->actions(); const QAction* shape : those)
          if (shape->isSeparator())
            shapes_before->addSeparator();
          else
            add(shapes_before, shape);
      }
    }
    if (what >= rectangle && what <= diagram)
      continue;
    if (const auto* like = core_.window().findChild<QAction*>(name))
      add(before, like);
  }
}

void SlideEditing::show_appearing_field()
{
  // Shows the Format sidebar's field once the sidebar is made for this
  // selection.
  if (auto* show_format = core_.window().findChild<QAction*>("showFormat");
      show_format != nullptr && !show_format->isChecked())
    show_format->trigger();
  QTimer::singleShot(0, slide_, [this] {
    for (const auto those = core_.window().findChildren<QLineEdit*>(); auto* field : those)
      if (field->objectName().startsWith(QLatin1String{"format:overlay."}) && field->isVisible())
      {
        field->setFocus(Qt::OtherFocusReason);
        field->selectAll();
        return;
      }
    core_.say(tr("This has no setting for the slides it appears on."), 5000);
  });
}

void SlideEditing::menu_for_frame(QMenu* menu, std::size_t n)
{
  const std::vector<session::FrameItem>& generated = core_.generated_frames();
  const std::optional<session::Selection>& selection = core_.current_selection();
  using session::Level;
  if (n > 0)
  {
    // The frame's actions go in a submenu when an item is selected, so its
    // Duplicate and Delete are not taken for the item's.
    const bool item = selection && selection->frame == n && selection->level != Level::frame;
    QMenu* in = menu;
    if (item)
    {
      in = menu->addMenu(tr("Frame"));
      in->setObjectName("slideMenuFrame");
    }
    menu_action(in, item ? tr("Show in Source") : tr("Show Frame in Source"), "slideMenuFrameSource", [this, n] {
      core_.select(session::Selection{n, Level::frame, {}}, true);
      core_.open_frame_in_pane(n);
      core_.source_part().editor()->setFocus(Qt::OtherFocusReason);
    });
    reuse_action(in, "insertFrame");
    menu_action(in, tr("New Section Before…"), "slideMenuNewSection", [this, n] { core_.new_section_before(n, 1); });
    menu_action(in, tr("New Subsection Before…"), "slideMenuNewSubsection",
                [this, n] { core_.new_section_before(n, 2); });
    reuse_action(in, "duplicateFrame");
    reuse_action(in, "deleteFrameAction");
  }
  else if (const session::FrameItem* g = session::generated_at(generated, core_.current_page());
           g != nullptr && g->entry->file != nullptr)
  {
    // Found again when chosen: a new reading may have come meanwhile.
    menu_action(menu, tr("Show in Source"), "slideMenuSource", [this] {
      if (const session::FrameItem* now = session::generated_at(core_.generated_frames(), core_.current_page());
          now != nullptr && now->entry->file != nullptr)
      {
        core_.show_hook_in_pane(*now);
        core_.source_part().editor()->setFocus(Qt::OtherFocusReason);
      }
    });
  }
}

void SlideEditing::delete_on_slide()
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  const std::optional<session::Selection>& selection = core_.current_selection();
  if (!snap || !snap->source || !selection)
    return;
  if (selection->level == session::Level::block)
    core_.make(session::delete_selected(frames, *selection));
  else if (selection->level == session::Level::frame && selection->frame > 0)
    core_.ask_delete_frame(selection->frame);
}

std::optional<std::pair<session::FormatTarget, beamer::Setting>> SlideEditing::setting_for(const session::Selection& s,
                                                                                           std::string_view id) const
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  if (!snap || !snap->source)
    return std::nullopt;
  session::FormatTarget t = session::format_target(*snap->source, frames, s);
  for (beamer::Setting& setting : beamer::settings(t.at))
    if (setting.entry != nullptr && setting.entry->id == id)
      return std::pair{std::move(t), std::move(setting)};
  return std::nullopt;
}

void SlideEditing::set_from_menu(const session::Selection& s, std::string_view id, std::optional<std::string> value)
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  if (!core_.deck_session() || !snap || !snap->source)
    return;
  // Found again now: a new reading may have come since the menu opened.
  const auto found = setting_for(s, id);
  if (!found)
  {
    core_.say(tr("This cannot be changed here any more."), 5000);
    return;
  }
  if (value.has_value() == found->second.set && (!value || *value == found->second.value))
    return;
  auto change =
    session::format_edit(found->first, found->second, value ? std::optional<std::string_view>{*value} : std::nullopt);
  if (!change)
  {
    core_.say(library_message(change.error()), 6000);
    return;
  }
  core_.deck_session()->edit(snap->source->revision, std::move(*change));
}

std::optional<std::pair<double, double>> SlideEditing::drawn_between(const session::Result& r, std::size_t frame,
                                                                     const Block& b, bool across) const
{
  std::optional<std::pair<double, double>> out;
  for (const compile::Area& a : compile::drawn(*r.locator, r.source->outline, frame, b))
    if (a.page == core_.current_page())
    {
      const double low = across ? a.left : a.top;
      const double high = across ? a.right : a.bottom;
      out = out ? std::pair{std::min(out->first, low), std::max(out->second, high)} : std::pair{low, high};
    }
  return out;
}

void SlideEditing::drop_block(QPointF at)
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  const std::optional<session::Selection>& selection = core_.current_selection();
  if (!snap || !snap->source || !snap->shown || !selection || selection->level != session::Level::block ||
      selection->block.empty())
    return;
  const session::Result& r = *snap->shown;
  const session::FrameItem* f = frame_item(selection->frame);
  if (f == nullptr || !r.locator || r.source != snap->source)
    return;
  beamer::BlockPath parent = selection->block;
  const std::size_t from = parent.back();
  parent.pop_back();
  const Block* holder = parent.empty() ? nullptr : session::block_at(f->entry->view.blocks, parent);
  if (!parent.empty() && holder == nullptr)
    return;
  const std::span<const Block> siblings =
    holder != nullptr ? std::span{holder->children} : std::span{f->entry->view.blocks};
  const bool across = holder != nullptr && holder->kind == BlockKind::columns;
  const double where = across ? at.x() : at.y();
  // Before the first sibling drawn here whose middle is past the drop, or
  // after them all. Siblings not drawn on this slide are skipped.
  std::size_t before = siblings.size();
  for (std::size_t k = 0; k < siblings.size(); ++k)
    if (const auto span = drawn_between(r, selection->frame, siblings[k], across);
        span && (span->first + span->second) / 2 > where)
    {
      before = k;
      break;
    }
  if (before == from || before == from + 1)
    return;
  core_.make(session::move_block_to(frames, selection->frame, parent, from, before));
}

void SlideEditing::resize_selected(double x)
{
  const std::shared_ptr<const session::Snapshot>& snap = core_.snapshot();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  const std::optional<session::Selection>& selection = core_.current_selection();
  if (!snap || !snap->source || !core_.deck_session() || selection_rects.empty())
    return;
  const QRectF area = bounds(selection_rects);
  const double width = std::max(4.0, x - area.left());
  const auto change =
    session::resize_image(session::format_target(*snap->source, frames, selection), width / area.width(), width);
  if (!change)
  {
    core_.say(library_message(change.error()), 6000);
    return;
  }
  core_.deck_session()->edit(snap->source->revision, std::move(*change));
}

} // namespace deck::app
