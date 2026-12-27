// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The frames list, a part of the window: the left sidebar with the Frames
// list and its thumbnails, and the Files list with bibliography entries.
// Choosing a row opens it; frames can be dragged and sections renamed.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

namespace kit
{
template<std::derived_from<QAbstractItemView> Base>
class Hinted;
class FramesTree;
} // namespace kit
class WindowCore;

class FramesList
{
  // Its words are the window's: one context, `Window`, for translators.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// Makes the sidebar in `parent`, the window, which places it.
  FramesList(WindowCore& core, QWidget* parent);
  FramesList(const FramesList&) = delete;
  FramesList& operator=(const FramesList&) = delete;

  /// The sidebar: View ▸ Frames and Files shows and hides it.
  [[nodiscard]] QWidget* sidebar() const;
  /// The Frames list, which Edit ▸ Copy and Paste act on when it has the
  /// keyboard.
  [[nodiscard]] QWidget* frames_tree() const;
  /// Set while the lists are made again or follow the slide: what they
  /// select then is not the user's choice.
  [[nodiscard]] bool syncing() const;
  /// Both lists made again from the deck as last read.
  void rebuild();
  /// The slide shown selected in the Frames list.
  void select_in_trees();
  /// What the lists say while they are empty, with a deck `open` or not.
  void update_hints(bool open);
  /// A deck named `name` is opening: the lists are emptied and say so.
  void begin_opening(const QString& name);
  /// Another deck: no frame is unfolded.
  void forget_expanded();
  /// A thumbnail for each slide of `pdf`.
  void request_thumbnails(const std::shared_ptr<const std::string>& pdf);
  /// Slide `page`'s thumbnail drawn.
  void thumbnail_drawn(int page, const pdf::Image& image);
  /// No build on show: no thumbnails.
  void drop_thumbnails();
  /// Section `k`'s row (1-based) selected and its title opened for
  /// renaming in place; false when it is not listed or not on show.
  bool rename_section(std::size_t k);

private:
  [[nodiscard]] QWidget* build_frames_page();
  void build_add_frame(QWidget* frames_bar);
  void lay_out_sidebar(QTabWidget* left_tabs);
  void connect_lists();
  /// Frame `moved` dropped before row `before_row`: moved there.
  void frame_dropped(QTreeWidgetItem* moved, int before_row);
  void rebuild_frames();
  /// Rows for the theme's pages from the `next_theme`th up to `page_limit`;
  /// returns the index after them.
  std::size_t add_theme_rows(std::size_t next_theme, int page_limit);
  void add_theme_row(const beamer::FramePages& t);
  void add_frame_row(const session::FrameItem& f);
  /// A section's row: "§ title", renamed in place by a double-click.
  void add_section_row(const session::ListRow& row);
  /// Renaming section rows in place, starting from the title as written.
  void build_section_editing();
  void section_renamed(std::size_t k, const QString& title);
  /// Section `k` taken out of the deck, and what became of it said.
  void delete_section(std::size_t k);
  /// The Frames list's menu on section `k`'s row.
  void section_menu(QMenu* menu, QTreeWidgetItem* item, std::size_t k);
  /// The Frames list's menu on frame `n`'s row.
  void frame_menu(QMenu* menu, std::size_t n);
  /// Under frame `f`'s row `item`, a row for each of its slides, `pages`.
  void add_slide_rows(QTreeWidgetItem* item, const session::FrameItem& f, const beamer::FramePages& pages);
  void list_frame_files(const session::Source& source);
  void list_bibliographies(const session::Source& source);
  /// A row chosen in the Frames list (`in_frames`) or the Files list.
  void chosen(QTreeWidgetItem* item, bool in_frames);
  /// The Frames list's menu at `pos` (in the list's viewport).
  void frames_menu(const QPoint& pos);
  /// The Files list's menu at `at` (in the list's viewport).
  void files_menu(QPoint at);

  WindowCore& core_;
  QWidget* sidebar_{nullptr};
  QTabWidget* left_tabs_{nullptr};
  kit::FramesTree* frames_{nullptr};
  kit::Hinted<QTreeWidget>* files_{nullptr};
  QToolButton* add_frame_{nullptr};
  /// The frames unfolded, and the .bib files whose entries are, kept as
  /// the lists are made again.
  std::set<std::size_t> expanded_;
  std::set<std::filesystem::path> expanded_bibs_;
  bool syncing_{false};
  /// The reading the Frames list's rows were made from: a section renamed
  /// in place is named by its number in it.
  std::uint64_t rows_revision_{0};
  /// The lists were to be made again while a row was being renamed: made
  /// once the editor closes.
  bool rebuild_waiting_{false};
  // A row chosen in the Frames list is showing its slide: the list keeps
  // that row current (select_in_trees).
  bool moved_in_frames_{false};
  /// The thumbnails drawn from the PDF on show, by page.
  std::map<int, QPixmap> thumbs_;
  /// The same thumbnails by their frame's source text, so unchanged frames
  /// keep their pictures while a change builds and page numbers shift.
  std::map<std::string, QPixmap, std::less<>> thumbs_by_frame_;
};

} // namespace deck::app
