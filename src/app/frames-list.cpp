// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The frames list. See frames-list.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "frames-list.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

namespace
{

// A section row's level, 1 for a section and 2 for a subsection, so that its
// menu can name it.
constexpr int section_level_role = Qt::UserRole + 11;

/// Renames a section's row in place. The editor holds the title as written,
/// without the row's "§ ", and gives a new title to `renamed`, since the row
/// is drawn again from the deck.
class SectionTitleDelegate : public QStyledItemDelegate
{
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  std::function<void(std::size_t, const QString&)> renamed;

  void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
                            const QModelIndex& index) const override
  {
    // Over the title alone, where it is drawn, as Finder renames a file:
    // the row's "§ " stays in view.
    QStyleOptionViewItem o = option;
    initStyleOption(&o, index);
    const QString shown = index.data(Qt::DisplayRole).toString();
    const QString lead = shown.left(shown.indexOf(QString::fromUtf8("§ ")) + 2);
    const QWidget* view = o.widget;
    const int margin =
      view != nullptr ? view->style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, view) + 1 : 3;
    QRect r = o.rect;
    r.setLeft(r.left() + margin + o.fontMetrics.horizontalAdvance(lead) - 3);
    editor->setGeometry(r);
  }
  void setEditorData(QWidget* editor, const QModelIndex& index) const override
  {
    auto* line = qobject_cast<QLineEdit*>(editor);
    if (line == nullptr)
    {
      QStyledItemDelegate::setEditorData(editor, index);
      return;
    }
    if (const QVariant font = index.data(Qt::FontRole); font.isValid())
      line->setFont(font.value<QFont>()); // a section's bold
    line->setText(index.data(section_title_role).toString());
    line->selectAll();
  }
  void setModelData(QWidget* editor, QAbstractItemModel*, const QModelIndex& index) const override
  {
    auto* line = qobject_cast<QLineEdit*>(editor);
    if (line != nullptr && renamed && line->text() != index.data(section_title_role).toString())
      renamed(index.data(section_role).toULongLong(), line->text());
  }
};

} // namespace

FramesList::FramesList(WindowCore& core, QWidget* parent) : core_{core}
{
  // Left: frames and files, switched as the Format sidebar's pages are,
  // on the window's own ground from top to bottom (style_panes).
  sidebar_ = new QWidget{parent};
  sidebar_->setObjectName("sidebar");
  auto* left_tabs = new QTabWidget{sidebar_};
  left_tabs->setObjectName("sidebarTabs");
  frames_ = new FramesTree{sidebar_};
  frames_->setObjectName("frames");
  frames_->setHeaderHidden(true);
  frames_->setIconSize(QSize{thumb_width / 2, thumb_width * 9 / 32});
  files_ = new Hinted<QTreeWidget>{sidebar_};
  files_->setObjectName("files");
  files_->setHeaderHidden(true);
  files_->setContextMenuPolicy(Qt::CustomContextMenu);
  QObject::connect(files_, &QWidget::customContextMenuRequested, files_, [this](QPoint at) { files_menu(at); });
  QWidget* frames_page = build_frames_page();
  frames_->setContextMenuPolicy(Qt::CustomContextMenu);
  QObject::connect(frames_, &QWidget::customContextMenuRequested, frames_,
                   [this](const QPoint& pos) { frames_menu(pos); });
  // Delete or Backspace in the list: the section on its row; else the
  // selected frame, asked first.
  for (const QKeySequence& key : {QKeySequence{Qt::Key_Delete}, QKeySequence{Qt::Key_Backspace}})
  {
    auto* shortcut = new QShortcut{key, frames_};
    shortcut->setContext(Qt::WidgetShortcut);
    QObject::connect(shortcut, &QShortcut::activated, shortcut, [this] {
      const QTreeWidgetItem* row = frames_->currentItem();
      if (const std::size_t k = row != nullptr ? row->data(0, section_role).toULongLong() : 0; k > 0)
        delete_section(k);
      else if (const std::size_t n = core_.selected_frame(); n > 0)
        core_.ask_delete_frame(n);
    });
  }
  build_section_editing();
  frames_page->setObjectName("framesPage");
  left_tabs_ = left_tabs;
  left_tabs->addTab(frames_page, tr("Frames"));
  left_tabs->addTab(files_, tr("Files"));
  lay_out_sidebar(left_tabs);
  // A frame dragged between two others is moved there.
  frames_->on_drop = [this](QTreeWidgetItem* moved, int before_row) { frame_dropped(moved, before_row); };
  frames_->on_empty_click = [this] { core_.choose_deck(); };
  files_->on_empty_click = [this] { core_.choose_deck(); };
  connect_lists();
}

QWidget* FramesList::build_frames_page()
{
  // The Frames list with a bar under it: + for a new frame, after the
  // selected one; held down or right-clicked, before or after. One plain
  // button: Qt's split button drew a box and a loose arrow on macOS.
  auto* frames_page = new QWidget{sidebar_};
  auto* frames_column = new QVBoxLayout{frames_page};
  frames_column->setContentsMargins(0, 0, 0, 0);
  frames_column->setSpacing(0);
  frames_column->addWidget(frames_, 1);
  auto* frames_bar = new QWidget{frames_page};
  frames_bar->setObjectName("framesBar");
  auto* frames_bar_row = new QHBoxLayout{frames_bar};
  frames_bar_row->setContentsMargins(4, 2, 4, 2);
  frames_bar->setStyleSheet("#framesBar { border-top: 1px solid palette(mid); }"
                            "QToolButton#addFrame { border: none; border-radius: 4px; padding: 0px;"
                            "  min-width: 24px; max-width: 24px; min-height: 22px; max-height: 22px;"
                            "  font-size: 17px; }"
                            "QToolButton#addFrame:hover { background: palette(midlight); }"
                            "QToolButton#addFrame:pressed { background: palette(mid); }"
                            "QToolButton#addFrame::menu-indicator { image: none; width: 0px; }");
  build_add_frame(frames_bar);
  frames_bar_row->addWidget(add_frame_);
  frames_bar_row->addStretch(1);
  frames_column->addWidget(frames_bar);
  return frames_page;
}

void FramesList::build_add_frame(QWidget* frames_bar)
{
  add_frame_ = new QToolButton{frames_bar};
  add_frame_->setObjectName("addFrame");
  add_frame_->setText("+");
  add_frame_->setToolTip(tr("New frame after the selected one (⌘⇧N)\nHold, or right-click, for before or after"));
  add_frame_->setAutoRaise(true);
  add_frame_->setFocusPolicy(Qt::NoFocus);
  add_frame_->setPopupMode(QToolButton::DelayedPopup);
  add_frame_->setContextMenuPolicy(Qt::CustomContextMenu);
  auto* add_menu = new QMenu{add_frame_};
  add_menu
    ->addAction(tr("New Frame Before"), add_menu,
                [this] {
                  if (const std::size_t n = core_.selected_frame(); n > 0)
                    core_.new_frame_before(n);
                  else
                    core_.new_frame_after(0);
                })
    ->setObjectName("addFrameBefore");
  add_menu->addAction(tr("New Frame After"), add_menu, [this] { core_.new_frame_after(core_.selected_frame()); })
    ->setObjectName("addFrameAfter");
  add_frame_->setMenu(add_menu);
  QObject::connect(add_frame_, &QToolButton::clicked, add_frame_,
                   [this] { core_.new_frame_after(core_.selected_frame()); });
  QObject::connect(add_frame_, &QWidget::customContextMenuRequested, add_menu,
                   [this, add_menu](const QPoint& at) { add_menu->popup(add_frame_->mapToGlobal(at)); });
}

void FramesList::lay_out_sidebar(QTabWidget* left_tabs)
{
  {
    auto* column = new QVBoxLayout{sidebar_};
    column->setContentsMargins(0, 8, 0, 0);
    // Room between the switcher and the list's first row, which is
    // filled when chosen, so that the two do not touch.
    column->setSpacing(12);
    auto* switcher = page_switcher(left_tabs, sidebar_, [left_tabs](int k) {
      return QString{"sidebarTab:%1"}.arg(left_tabs->widget(k)->objectName());
    });
    auto* switcher_row = new QHBoxLayout;
    switcher_row->setContentsMargins(8, 0, 8, 0);
    switcher_row->addWidget(switcher);
    column->addLayout(switcher_row);
    column->addWidget(left_tabs, 1);
  }
  // The lists edge to edge, on the window's ground as the Format sidebar
  // is, so the sidebar is one piece from the switcher to the + below.
  for (QTreeWidget* tree : {static_cast<QTreeWidget*>(frames_), static_cast<QTreeWidget*>(files_)})
  {
    tree->setFrameShape(QFrame::NoFrame);
    // A role, not a color, so a change to dark or light follows.
    tree->viewport()->setBackgroundRole(QPalette::Window);
  }
}

void FramesList::frame_dropped(QTreeWidgetItem* moved, int before_row)
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  const auto from = moved->data(0, frame_role).toULongLong();
  if (from == 0)
    return; // a frame a hook makes
  // Before the first written frame at or after the row; else the end.
  std::size_t before = core_.deck_frames().size() + 1;
  for (int row = before_row; row < frames_->topLevelItemCount(); ++row)
    if (const auto n = frames_->topLevelItem(row)->data(0, frame_role).toULongLong(); n > 0)
    {
      before = n;
      break;
    }
  if (before == from || before == from + 1)
    return;
  core_.make(session::move_frame_to(*snap->source, from, before));
}

void FramesList::connect_lists()
{
  QObject::connect(frames_, &QTreeWidget::currentItemChanged, frames_,
                   [this](QTreeWidgetItem* item, QTreeWidgetItem*) { chosen(item, true); });
  QObject::connect(files_, &QTreeWidget::currentItemChanged, files_,
                   [this](QTreeWidgetItem* item, QTreeWidgetItem*) { chosen(item, false); });
  // Which .bib files are unfolded, kept as the list is made again.
  QObject::connect(files_, &QTreeWidget::itemExpanded, files_, [this](QTreeWidgetItem* item) {
    const auto& snap = core_.snapshot();
    if (const fs::path file = to_path(item->data(0, file_role).toString());
        !syncing_ && item->parent() == nullptr && snap && snap->source &&
        std::ranges::contains(snap->source->deck.bibliographies, file))
      expanded_bibs_.insert(file);
  });
  QObject::connect(files_, &QTreeWidget::itemCollapsed, files_, [this](QTreeWidgetItem* item) {
    if (!syncing_)
      expanded_bibs_.erase(to_path(item->data(0, file_role).toString()));
  });
  QObject::connect(frames_, &QTreeWidget::itemExpanded, frames_, [this](QTreeWidgetItem* item) {
    if (!syncing_)
      expanded_.insert(item->data(0, frame_role).toULongLong());
  });
  QObject::connect(frames_, &QTreeWidget::itemCollapsed, frames_, [this](QTreeWidgetItem* item) {
    if (!syncing_)
      expanded_.erase(item->data(0, frame_role).toULongLong());
  });
}

void FramesList::build_section_editing()
{
  // Only a section's row is editable; a double-click or Return opens it.
  auto* titles = new SectionTitleDelegate{frames_};
  titles->renamed = [this](std::size_t k, const QString& title) { section_renamed(k, title); };
  frames_->setItemDelegate(titles);
  frames_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
  // The lists held back while the person typed: made now, once the view
  // has let the editor go.
  QObject::connect(titles, &QAbstractItemDelegate::closeEditor, frames_, [this] {
    if (!rebuild_waiting_)
      return;
    QTimer::singleShot(0, frames_, [this] {
      if (rebuild_waiting_ && !frames_->editing())
        rebuild();
    });
  });
}

void FramesList::section_renamed(std::size_t k, const QString& title)
{
  const auto& snap = core_.snapshot();
  const std::string written = title.trimmed().toStdString();
  if (!snap || !snap->source || k == 0 || written.empty())
    return;
  // Its number names it in the reading the rows were made from.
  if (snap->source->revision != rows_revision_)
  {
    core_.say(tr("The deck changed while the section was renamed; its title is as it was."), 6000);
    return;
  }
  core_.send_edit(session::rename_section(*snap->source, k, written));
}

void FramesList::delete_section(std::size_t k)
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source || k == 0)
    return;
  auto change = session::delete_section(*snap->source, k);
  const bool made = change.has_value();
  core_.send_edit(std::move(change));
  if (made)
    core_.say(tr("The section is removed. Edit ▸ Undo brings it back."), 6000);
}

bool FramesList::rename_section(std::size_t k)
{
  QTreeWidgetItem* row = nullptr;
  for (int i = 0; i < frames_->topLevelItemCount() && row == nullptr; ++i)
    if (frames_->topLevelItem(i)->data(0, section_role).toULongLong() == k)
      row = frames_->topLevelItem(i);
  if (row == nullptr || !row->flags().testFlag(Qt::ItemIsEditable))
    return false;
  left_tabs_->setCurrentIndex(0); // the Frames list
  if (!frames_->isVisible())
    return false;
  syncing_ = true;
  frames_->setCurrentItem(row);
  syncing_ = false;
  frames_->scrollToItem(row);
  frames_->setFocus(Qt::OtherFocusReason);
  frames_->editItem(row);
  return true;
}

QWidget* FramesList::sidebar() const { return sidebar_; }

QWidget* FramesList::frames_tree() const { return frames_; }

bool FramesList::syncing() const { return syncing_; }

void FramesList::forget_expanded() { expanded_.clear(); }

void FramesList::chosen(QTreeWidgetItem* item, bool in_frames)
{
  if (syncing_ || item == nullptr)
    return;
  const auto& snap = core_.snapshot();
  const int p = item->data(0, page_role).toInt();
  if (p > 0)
  {
    // Moved to in the Frames list: it stays the current row, not the
    // slide's own row under it; otherwise ← on a slide's row goes to its
    // frame and straight back, and the frame never folds.
    moved_in_frames_ = in_frames;
    core_.go_to_page(p, true);
    moved_in_frames_ = false;
  }
  else if (const auto f = item->data(0, frame_role).toULongLong(); f > 0)
  {
    core_.open_frame_in_pane(f);
    core_.select(session::Selection{f, session::Level::frame, {}}, false);
  }
  else if (const QString key = item->data(0, bib_key_role).toString(); !key.isEmpty())
  {
    core_.select(std::nullopt, false); // the pane shows no frame's source now
    core_.open_citation_in_pane(key.toStdString());
  }
  else if (const fs::path file = to_path(item->data(0, file_role).toString());
           !in_frames && item->parent() == nullptr && snap && snap->source &&
           std::ranges::contains(snap->source->deck.bibliographies, file))
  {
    // A .bib file's own row: the whole file.
    core_.open_file_in_pane(file);
  }
}

void FramesList::update_hints(bool open)
{
  add_frame_->setEnabled(open);
  if (!open)
  {
    // Any empty pane, clicked, opens a deck.
    frames_->set_hint(tr("No deck open\n\nClick to open one"), true);
    files_->set_hint(tr("No deck open\n\nClick to open one"), true);
  }
  else
  {
    frames_->set_hint(tr("The deck has no frames"));
    files_->set_hint(tr("The deck has no files with frames"));
  }
}

void FramesList::begin_opening(const QString& name)
{
  frames_->clear();
  files_->clear();
  frames_->set_hint(tr("Opening %1…").arg(name));
  files_->set_hint(tr("Opening %1…").arg(name));
}

void FramesList::rebuild()
{
  if (frames_->editing())
  {
    rebuild_waiting_ = true; // when the editor closes
    return;
  }
  rebuild_waiting_ = false;
  const auto& snap = core_.snapshot();
  syncing_ = true;
  rebuild_frames();
  files_->clear();
  if (snap && snap->source)
  {
    list_frame_files(*snap->source);
    list_bibliographies(*snap->source);
  }
  files_->setProperty("bibliographies",
                      snap && snap->source ? static_cast<int>(snap->source->deck.bibliographies.size()) : 0);
  syncing_ = false;
  select_in_trees();
}

void FramesList::rebuild_frames()
{
  const auto& snap = core_.snapshot();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  frames_->clear();
  const std::vector<session::ListRow> rows = snap && snap->source
                                               ? session::list_rows(*snap->source, frames, core_.generated_frames())
                                               : std::vector<session::ListRow>{};
  rows_revision_ = snap && snap->source ? snap->source->revision : 0;
  std::size_t next_theme = 0;
  for (const session::ListRow& row : rows)
  {
    if (row.frame == nullptr)
    {
      add_section_row(row);
      continue;
    }
    if (const std::optional<beamer::FramePages>& pages = row.frame->pages)
      next_theme = add_theme_rows(next_theme, pages->first);
    add_frame_row(*row.frame);
  }
  add_theme_rows(next_theme, std::numeric_limits<int>::max());
  frames_->setProperty("themePages", static_cast<int>(core_.theme_made_pages().size()));
  frames_->setProperty("frameCount", static_cast<int>(frames.size()));
}

std::size_t FramesList::add_theme_rows(std::size_t next_theme, int page_limit)
{
  // A frame the theme made, where its pages fall: grayed, unnumbered, a
  // click shows it; nothing of the deck's to edit or drag.
  const std::vector<beamer::FramePages>& theme_pages = core_.theme_made_pages();
  for (; next_theme < theme_pages.size() && theme_pages[next_theme].first < page_limit; ++next_theme)
    add_theme_row(theme_pages[next_theme]);
  return next_theme;
}

void FramesList::add_theme_row(const beamer::FramePages& t)
{
  auto* item = new QTreeWidgetItem{frames_};
  // Named for the deepest section that begins on its page, since a theme's
  // \AtBeginSection makes such pages. Its number is the PDF's page.
  const beamer::NavSection* begins = nullptr;
  for (const beamer::NavSection& s : core_.section_beginnings())
    if (s.page == t.first && (begins == nullptr || s.depth > begins->depth))
      begins = &s;
  // Two lines, so a narrow list keeps the name: what it is, then its
  // slides and, when it is one, the kind of break.
  QString name = tr("Made by the theme");
  QString detail = t.last > t.first ? tr("Slides %1–%2").arg(t.first).arg(t.last) : tr("Slide %1").arg(t.first);
  QString tip = tr("Made outside the deck's frames, by the theme or a command such as "
                   "\\maketitle; its look comes from the theme.");
  if (begins != nullptr)
  {
    name = qstr(begins->title);
    const QString kind = begins->depth == 1   ? tr("section break")
                         : begins->depth == 2 ? tr("subsection break")
                                              : tr("subsubsection break");
    detail = QString{"%1 · %2"}.arg(detail, kind);
    tip = tr("Made by the theme where %1 begins, as it does at each section; its look and "
             "what it shows come from the theme.")
            .arg(name);
  }
  item->setText(0, QString{"–  %1\n     %2"}.arg(name, detail));
  item->setForeground(0, secondary(frames_->palette().color(QPalette::Text), frames_->palette().color(QPalette::Base)));
  item->setToolTip(0, tip);
  item->setData(0, frame_role, qulonglong{0});
  item->setData(0, page_role, t.last);
  item->setFlags(item->flags() & ~(Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled));
  if (const auto th = thumbs_.find(t.last); th != thumbs_.end())
    item->setIcon(0, QIcon{th->second});
}

void FramesList::add_frame_row(const session::FrameItem& f)
{
  auto* item = new QTreeWidgetItem{frames_};
  // Its slides' numbers on a line of their own, as on a theme's rows; none
  // before it is built.
  QString slides;
  if (f.pages)
    slides =
      QString{"\n     "} + (f.pages->last > f.pages->first ? tr("Slides %1–%2").arg(f.pages->first).arg(f.pages->last)
                                                           : tr("Slide %1").arg(f.pages->first));
  if (f.number == 0)
  {
    // Made by a hook in the preamble, not written here: grayed, unnumbered.
    const QString title = f.title.empty() ? tr("(made by a hook)") : qstr(f.title);
    item->setText(0, QString{"–  %1  · \\%2%3"}.arg(title, qstr(f.entry->command), slides));
    item->setForeground(0,
                        secondary(frames_->palette().color(QPalette::Text), frames_->palette().color(QPalette::Base)));
    item->setToolTip(
      0, tr("Made by \\%1 at %2:%3, for each section")
           .arg(qstr(f.entry->command), from_path(f.entry->file->filename()), QString::number(f.entry->line)));
  }
  else
  {
    const QString title = f.title.empty() ? tr("(untitled)") : qstr(f.title);
    // One pass: a title holding "%3" stays as written.
    item->setText(0, QString{"%1  %2%3"}.arg(QString::number(f.number), title, slides));
  }
  item->setData(0, frame_role, static_cast<qulonglong>(f.number));
  // Frames are dropped between others, never onto one; a frame a hook
  // makes is not dragged (its hook is what places it).
  Qt::ItemFlags flags = item->flags() & ~Qt::ItemIsDropEnabled;
  if (f.number == 0)
    flags &= ~Qt::ItemIsDragEnabled;
  item->setFlags(flags);
  const std::string_view own_source = text(f.entry->span, f.entry->bytes);
  if (!f.pages)
  {
    // Not built yet as it now reads: its picture from before, if its
    // source is as it was then.
    if (const auto t = thumbs_by_frame_.find(own_source); t != thumbs_by_frame_.end() && !own_source.empty())
      item->setIcon(0, QIcon{t->second});
    return;
  }
  // Collapsed, a frame shows its last slide: everything revealed.
  item->setData(0, page_role, f.pages->last);
  if (const auto t = thumbs_.find(f.pages->last); t != thumbs_.end())
    item->setIcon(0, QIcon{t->second});
  else if (const auto old = thumbs_by_frame_.find(own_source); old != thumbs_by_frame_.end() && !own_source.empty())
    item->setIcon(0, QIcon{old->second}); // until its page is drawn again
  if (f.slides() > 1)
    add_slide_rows(item, f, *f.pages);
}

void FramesList::add_section_row(const session::ListRow& row)
{
  const beamer::OutlineEntry& e = *row.entry;
  auto* item = new QTreeWidgetItem{frames_};
  const std::string title = session::entry_title(e);
  // A subsection indented under its section, which is bold.
  const qsizetype depth = std::max(e.level, 1) - 1;
  item->setText(0,
                QString{"%1§ %2"}.arg(QString(depth * 4, QChar{' '}), title.empty() ? tr("(untitled)") : qstr(title)));
  if (depth == 0)
  {
    QFont bold = item->font(0);
    bold.setBold(true);
    item->setFont(0, bold);
  }
  item->setToolTip(0, tr("\\%1 at %2:%3. Double-click to rename it.")
                        .arg(qstr(e.command), from_path(e.file->filename()), QString::number(e.line)));
  item->setData(0, frame_role, qulonglong{0});
  item->setData(0, section_role, static_cast<qulonglong>(row.section));
  item->setData(0, section_level_role, e.level);
  item->setData(0, section_title_role, e.title ? qstr(text(*e.title, e.bytes)) : QString{});
  // Not dragged or dropped on; renamed in place when it has a title.
  Qt::ItemFlags flags = item->flags() & ~(Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
  if (e.title)
    flags |= Qt::ItemIsEditable;
  item->setFlags(flags);
}

void FramesList::add_slide_rows(QTreeWidgetItem* item, const session::FrameItem& f, const beamer::FramePages& pages)
{
  for (int p = pages.first; p <= pages.last; ++p)
  {
    auto* child = new QTreeWidgetItem{item};
    const QString number = f.number > 0 ? QString::number(f.number) : QString{"–"};
    //: A frame's one slide in the frames list: "11.2 · Slide 14", the
    //: frame's second slide, the PDF's fourteenth page.
    child->setText(0, tr("%1.%2 · Slide %3").arg(number).arg(p - pages.first + 1).arg(p));
    child->setData(0, page_role, p);
    child->setData(0, frame_role, static_cast<qulonglong>(f.number));
    child->setFlags(child->flags() & ~(Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled));
    if (const auto t = thumbs_.find(p); t != thumbs_.end())
      child->setIcon(0, QIcon{t->second});
  }
  item->setExpanded(expanded_.contains(f.number));
}

void FramesList::list_frame_files(const session::Source& source)
{
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  const fs::path top = source.deck.root.parent_path().parent_path();
  std::map<const fs::path*, QTreeWidgetItem*> by_file;
  std::size_t frame = 0;
  // A file's row and a section's show the frame that follows them: a
  // click on either goes there, as on the frame's own row.
  std::vector<QTreeWidgetItem*> leading;
  for (const beamer::OutlineEntry& e : source.outline.entries)
  {
    if (e.file == nullptr || e.kind == beamer::OutlineKind::opaque || e.kind == beamer::OutlineKind::generated)
      continue;
    auto [it, fresh] = by_file.try_emplace(e.file, nullptr);
    if (fresh)
    {
      it->second = new QTreeWidgetItem{files_};
      it->second->setText(0, from_path(e.file->lexically_relative(top)));
      it->second->setData(0, file_role, from_path(*e.file));
      it->second->setExpanded(true);
      leading.push_back(it->second);
    }
    auto* item = new QTreeWidgetItem{it->second};
    if (e.kind == beamer::OutlineKind::section)
    {
      item->setText(0, QString{"§ %1"}.arg(qstr(session::entry_title(e))));
      leading.push_back(item);
      continue;
    }
    ++frame;
    const session::FrameItem* f = frame_item(frames, frame);
    item->setText(
      0, QString{"%1  %2"}.arg(frame).arg(f != nullptr && !f->title.empty() ? qstr(f->title) : tr("(untitled)")));
    leading.push_back(item);
    for (QTreeWidgetItem* row : leading)
    {
      row->setData(0, frame_role, static_cast<qulonglong>(frame));
      if (f != nullptr && f->pages)
        row->setData(0, page_role, f->pages->last);
    }
    leading.clear();
  }
}

void FramesList::list_bibliographies(const session::Source& source)
{
  // The bibliography's files, after the frames' files: each entry a row,
  // a click shows it in the source pane. The Frames list has none of it.
  const fs::path top = source.deck.root.parent_path().parent_path();
  for (const fs::path& bib : source.deck.bibliographies)
  {
    const auto it = source.deck.files.find(bib);
    if (it == source.deck.files.end())
      continue;
    auto* file_row = new QTreeWidgetItem{files_};
    file_row->setText(0, from_path(bib.lexically_relative(top)));
    file_row->setData(0, file_role, from_path(bib));
    file_row->setToolTip(0, tr("The deck's bibliography: click an entry to edit it in the source pane."));
    file_row->setExpanded(expanded_bibs_.contains(bib));
    const std::string& bytes = it->second.bytes;
    for (const beamer::BibEntry& e : beamer::bib_entries(bytes))
    {
      auto* entry = new QTreeWidgetItem{file_row};
      const std::string summary = beamer::bib_summary(e, bytes);
      const QString key = qstr(text(e.key, bytes));
      entry->setText(0, summary.empty() ? key : QString{"%1  %2"}.arg(key, qstr(summary)));
      entry->setToolTip(0, qstr(summary));
      entry->setData(0, file_role, from_path(bib));
      entry->setData(0, bib_key_role, key);
    }
  }
}

void FramesList::request_thumbnails(const std::shared_ptr<const std::string>& pdf)
{
  require(pdf != nullptr, "show_new_pdf asks for thumbnails only of a PDF");
  const int width = static_cast<int>(thumb_width * core_.slide_pixel_ratio());
  for (int p = 1; p <= core_.pages(); ++p)
    core_.request_render(thumb_slot + static_cast<std::uint64_t>(p), pdf, p - 1, width);
}

void FramesList::thumbnail_drawn(int page, const pdf::Image& image)
{
  thumbs_[page] = QPixmap::fromImage(to_qimage(image, core_.slide_pixel_ratio()));
  for (QTreeWidgetItemIterator it{frames_}; *it != nullptr; ++it)
    if ((*it)->data(0, page_role).toInt() == page)
      (*it)->setIcon(0, QIcon{thumbs_[page]});
  // Kept by its frame's source as well, for the next change's rebuild.
  for (const session::FrameItem& f : core_.deck_frames())
    if (f.pages && f.pages->last == page)
      thumbs_by_frame_.insert_or_assign(std::string{text(f.entry->span, f.entry->bytes)}, thumbs_[page]);
}

void FramesList::drop_thumbnails() { thumbs_.clear(); }

void FramesList::select_in_trees()
{
  const int page = core_.current_page();
  // Not while a row is renamed: a new current row would close its editor.
  if (page < 1 || moved_in_frames_ || frames_->editing())
    return;
  const std::size_t page_frame = frame_of(core_.deck_frames(), page);
  syncing_ = true;
  // The slide's own item if its frame is expanded, else the frame's.
  QTreeWidgetItem* best = nullptr;
  for (QTreeWidgetItemIterator it{frames_}; *it != nullptr; ++it)
  {
    QTreeWidgetItem* item = *it;
    const bool here = item->data(0, page_role).toInt() == page;
    const bool frame =
      item->parent() == nullptr && page_frame != 0 && item->data(0, frame_role).toULongLong() == page_frame;
    if (here && (item->parent() == nullptr || item->parent()->isExpanded()))
      best = item;
    if (frame && best == nullptr)
      best = item;
  }
  if (best != nullptr)
    frames_->setCurrentItem(best);
  syncing_ = false;
}

void FramesList::files_menu(QPoint at)
{
  QTreeWidgetItem* item = files_->itemAt(at);
  if (item == nullptr)
    return;
  const QString file = item->data(0, file_role).toString();
  if (file.isEmpty())
    return;
  auto* menu = new QMenu{files_};
  menu->setObjectName("filesMenu");
  menu->setAttribute(Qt::WA_DeleteOnClose);
  menu->addAction(reveal_label(), files_, [this, file] { core_.reveal(to_path(file)); })
    ->setObjectName("filesMenuReveal");
  if (const QString key = item->data(0, bib_key_role).toString(); !key.isEmpty())
    menu->addAction(tr("Copy Key"), files_, [key] { QGuiApplication::clipboard()->setText(key); })
      ->setObjectName("filesMenuCopyKey");
  menu->popup(files_->viewport()->mapToGlobal(at));
}

void FramesList::frames_menu(const QPoint& pos)
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  QTreeWidgetItem* item = frames_->itemAt(pos);
  const std::size_t n = item != nullptr ? item->data(0, frame_role).toULongLong() : 0;
  const std::size_t k = item != nullptr ? item->data(0, section_role).toULongLong() : 0;
  // A frame the theme or a hook makes has nothing written to change.
  if (item != nullptr && n == 0 && k == 0)
    return;
  if (item != nullptr)
    frames_->setCurrentItem(item->parent() != nullptr ? item->parent() : item);
  auto* menu = new QMenu{frames_};
  menu->setObjectName("framesMenu");
  menu->setAttribute(Qt::WA_DeleteOnClose);
  if (k > 0)
    section_menu(menu, item, k);
  else if (n == 0)
    menu->addAction(tr("New Frame"), frames_, [this] { core_.new_frame_after(0); })->setObjectName("menuNewFrame");
  else
    frame_menu(menu, n);
  menu->popup(frames_->viewport()->mapToGlobal(pos));
}

void FramesList::section_menu(QMenu* menu, QTreeWidgetItem* item, std::size_t k)
{
  const bool sub = item->data(0, section_level_role).toInt() > 1;
  QAction* rename =
    menu->addAction(sub ? tr("Rename Subsection") : tr("Rename Section"), frames_, [this, k] { rename_section(k); });
  rename->setObjectName("menuRenameSection");
  rename->setEnabled(item->flags().testFlag(Qt::ItemIsEditable));
  menu->addSeparator();
  menu->addAction(sub ? tr("Delete Subsection") : tr("Delete Section"), frames_, [this, k] { delete_section(k); })
    ->setObjectName("menuDeleteSection");
}

void FramesList::frame_menu(QMenu* menu, std::size_t n)
{
  // New things, the frame's copies, its place, then Delete.
  const std::size_t count = core_.deck_frames().size();
  menu->addAction(tr("New Frame Before"), frames_, [this, n] { core_.new_frame_before(n); })
    ->setObjectName("menuNewFrameBefore");
  menu->addAction(tr("New Frame After"), frames_, [this, n] { core_.new_frame_after(n); })
    ->setObjectName("menuNewFrame");
  menu->addAction(tr("New Section Before…"), frames_, [this, n] { core_.new_section_before(n, 1); })
    ->setObjectName("menuNewSectionBefore");
  menu->addAction(tr("New Subsection Before…"), frames_, [this, n] { core_.new_section_before(n, 2); })
    ->setObjectName("menuNewSubsectionBefore");
  menu->addSeparator();
  menu->addAction(tr("Duplicate"), frames_, [this, n] { core_.duplicate_frame(n); })
    ->setObjectName("menuDuplicateFrame");
  // Its source, so that it can go to another place or deck.
  menu->addAction(tr("Copy Frame"), frames_, [this, n] { core_.copy_frame(n); })->setObjectName("menuCopyFrame");
  QAction* paste = menu->addAction(tr("Paste Frame After"), frames_, [this, n] { core_.paste_frames_after(n); });
  paste->setObjectName("menuPasteFrame");
  paste->setEnabled(core_.clipboard_has_frames());
  menu->addSeparator();
  QAction* up = menu->addAction(tr("Move Up"), frames_, [this, n] {
    if (const auto& now = core_.snapshot(); now && now->source)
      core_.make(session::move_frame_to(*now->source, n, n - 1));
  });
  up->setObjectName("menuMoveUp");
  up->setEnabled(n > 1);
  QAction* down = menu->addAction(tr("Move Down"), frames_, [this, n] {
    if (const auto& now = core_.snapshot(); now && now->source)
      core_.make(session::move_frame_to(*now->source, n, n + 2));
  });
  down->setObjectName("menuMoveDown");
  down->setEnabled(n < count);
  menu->addSeparator();
  QAction* del = menu->addAction(tr("Delete…"), frames_, [this, n] { core_.ask_delete_frame(n); });
  del->setObjectName("menuDeleteFrame");
  del->setEnabled(count > 1);
}

} // namespace deck::app
