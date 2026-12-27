// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Editing on the slide. A click selects what it lands on; this part
// outlines the selection, opens the slide's menu, edits text in place,
// drags list items and sets image widths. It keeps the last drawn page's
// size, words and citation anchors.
//
// The selection belongs to the window (WindowCore::select); this part draws
// it. The code is split across slide-editing.cpp, slide-geometry.cpp and
// slide-in-place.cpp.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

namespace kit
{
class SlideView;
class InPlaceEdit;
class TexHighlighter;
} // namespace kit
class WindowCore;

class SlideEditing
{
  // Its words are the window's: one context, `Window`, for translators.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// Sets its hooks on the window's `slide` and makes its editor there.
  SlideEditing(WindowCore& core, kit::SlideView* slide);
  SlideEditing(const SlideEditing&) = delete;
  SlideEditing& operator=(const SlideEditing&) = delete;

  /// Keeps the drawn page's size, words and anchors, and sets what the
  /// tests read of them on the slide.
  void page_drawn(const pdf::Image& image);
  /// Another PDF is on show, so its words are unknown until it is drawn.
  void forget_words();
  /// The size of the page as last drawn, in points; none before one is,
  /// or once another deck is opening (forget_size).
  [[nodiscard]] const pdf::Size& page_size() const;
  void forget_size();
  /// Whether a click can be located in the source now: the slide shows the
  /// current frame and its SyncTeX data is in. Tests read it as `locatable`.
  [[nodiscard]] bool clicks_located() const;
  /// Draw the selection on the slide.
  void draw_selection();
  /// Turns what was typed into an edit and closes the editor, on moving to
  /// another slide or as the window closes.
  void end_in_place();
  /// Closes the editor without an edit as the window goes, since closing
  /// would otherwise end the edit after the parts are gone.
  void drop_in_place();
  /// The selection's source on the clipboard (Copy as LaTeX); the item
  /// selected deleted, or the frame once the user says yes (Delete).
  void copy_selected_source();
  void delete_on_slide();

private:
  struct SelectionShape;
  struct DrawnLines;
  struct EditorFit;

  /// The page shown's words that are its frame's own text (the title's and
  /// subtitle's left out), and where each piece of the frame's blocks' text
  /// is among them.
  struct PagePieces
  {
    std::vector<session::WordBox> words;
    std::vector<session::PieceOnPage> pieces;
  };

  // What it reads of the window (slide-editing.cpp).

  /// Frame `n` (1-based) of the deck as last read; null if none.
  [[nodiscard]] const session::FrameItem* frame_item(std::size_t n) const;
  /// The frame of the slide shown; 0 when none.
  [[nodiscard]] std::size_t frame_shown() const;
  /// The selection drawn again, and the pane's title fields deselected, as
  /// the window does when it selects.
  void redraw_selection();

  // Clicks (slide-editing.cpp).

  /// Selects what a click at `x`, `y` is on and shows it in the source pane.
  void on_slide_click(double x, double y);
  /// Edits the selection in place once its click is located.
  void on_double_click();
  /// Whether the slide shown matches the source read, or an earlier build
  /// whose frame on this page reads the same, so a click lands where the
  /// slide shows it.
  [[nodiscard]] bool shows_current_frame() const;
  /// A click on an entry of the bibliography, at `x`, `y` of the page:
  /// shown in its .bib. False when it was on none.
  bool click_citation(double x, double y);
  /// Selects the frame's title or subtitle, or a title page's datum, which
  /// SyncTeX cannot place. False when the click hit none.
  bool click_title(QPointF at);
  /// Selects what a located click is in, else outlines its line and
  /// selects its frame.
  void click_located(double x, double y);
  /// Selects the block of frame `frame` that a click at `at`, located at
  /// `place`, is in. False when there is none.
  bool select_clicked(QPointF at, const compile::Place& place, std::size_t frame, const session::FrameItem& f);
  /// How the selection is drawn on the slide.
  [[nodiscard]] SelectionShape selection_shape() const;
  /// Where sibling `b` of frame `frame` is drawn in `r`'s build, top to
  /// bottom or, with `across`, left to right. None when it is not drawn.
  [[nodiscard]] std::optional<std::pair<double, double>> drawn_between(const session::Result& r, std::size_t frame,
                                                                       const Block& b, bool across) const;
  /// Drops the selected block at `at`, before the sibling drawn past that
  /// point, down the page or across it for columns.
  void drop_block(QPointF at);
  /// The selected image's width handle let go at `x` of the page.
  void resize_selected(double x);

  // The slide's menu (slide-editing.cpp).

  /// The slide's menu at `at` (global), for what the right-click selected
  /// and for the slide's frame.
  void slide_menu(QPoint at);
  /// An action of the slide's menu, `in` it, named `name` (for tests).
  QAction* menu_action(QMenu* in, const QString& text, const char* name, std::function<void()> act);
  /// The window's action named `name`, in `in` too, its key shown.
  void reuse_action(QMenu* in, const char* name);
  /// The slide menu's actions for the selection `s`: edit, show and copy
  /// it; its kind, as an image, as a block.
  void menu_for_selection(QMenu* menu, const session::Selection& s);
  /// Copy Slide as Image, in `menu`.
  void copy_slide_action(QMenu* menu);
  void menu_change_to(QMenu* menu, const session::Selection& s);
  /// Align ▸ Default, Left, Center, Right, for `s` or the nearest block
  /// holding it that can be aligned (an item's list).
  void menu_align(QMenu* menu, const session::Selection& s);
  /// Insert Before ▸, the Insert menu's entries putting what they make just
  /// before the selected block.
  void menu_insert_before(QMenu* menu);
  void menu_for_image(QMenu* menu, const session::Selection& s);
  void menu_for_block(QMenu* menu, const session::Selection& s);
  /// The slide menu's actions for frame `n`, which is 0 on a page with no
  /// frame, such as one a section hook made.
  void menu_for_frame(QMenu* menu, std::size_t n);
  /// The image `s` selects replaced by one the user chooses; or its size
  /// set back to the picture's own.
  void replace_picture(const session::Selection& s);
  void reset_picture_size(const session::Selection& s);
  /// The Format sidebar's field for the slides the selection appears on,
  /// shown with the keyboard.
  void show_appearing_field();
  /// The setting `id` (a catalog entry's) of what `s` selects, as the
  /// Format sidebar would show it; nothing when it has none.
  [[nodiscard]] std::optional<std::pair<session::FormatTarget, beamer::Setting>>
  setting_for(const session::Selection& s, std::string_view id) const;
  /// Sets or unsets setting `id` of what `s` selects, as the Format sidebar
  /// would, in one Undo step.
  void set_from_menu(const session::Selection& s, std::string_view id, std::optional<std::string> value);

  // Where things are drawn on the page (slide-geometry.cpp).

  /// Where the frame's title or subtitle is drawn on the page on show.
  [[nodiscard]] std::vector<session::Found> titles_on_page(bool subtitle = false) const;
  /// The deck's title datum drawn at a point of the page: its setting's
  /// index and where its words are.
  [[nodiscard]] std::optional<std::pair<std::size_t, QRectF>> title_datum_at(QPointF at) const;
  /// The cell of the selected table drawn where the last click was.
  [[nodiscard]] std::optional<session::CellOnPage> table_cell_at() const;
  /// The title page (\titlepage) among a frame's blocks.
  [[nodiscard]] std::optional<beamer::BlockPath> title_page_block(std::size_t frame) const;
  /// Where a block is drawn on the slide shown, from its own first words.
  [[nodiscard]] std::vector<QRectF> block_rects(const session::Selection& s) const;
  /// Where SyncTeX says a block is, from its own first and last words.
  [[nodiscard]] std::vector<QRectF> synctex_rects(const session::Selection& s) const;
  [[nodiscard]] PagePieces page_pieces() const;
  /// The deepest piece of the frame's text drawn at a point of the page.
  [[nodiscard]] std::optional<session::PieceOnPage> piece_at(QPointF at) const;
  /// The selected block's label, when the last click was on it.
  [[nodiscard]] std::optional<QRectF> label_at_click() const;
  /// A click below the outline of the block SyncTeX named, on the next
  /// block's title bar: the block it belongs to.
  [[nodiscard]] std::optional<beamer::BlockPath> block_below(QPointF at, std::size_t frame,
                                                             const beamer::BlockPath& named) const;
  /// Today, as `\today` writes it in English, Beamer's default; and whether
  /// the deck's date setting `s` is the day it is built.
  [[nodiscard]] static QString today_as_tex();
  [[nodiscard]] static bool is_today(const beamer::Setting& s);

  // Editing in place (slide-in-place.cpp).

  /// Double-click: edit the selection's text over the slide, or in the
  /// pane when it has none of its own.
  void start_in_place();
  /// Sets `editing` and its text from what a double-click on `selection`
  /// edits, and returns where it is drawn, null when nowhere. None when the
  /// source pane edits it instead.
  std::optional<QRectF> pick_edited(const session::Selection& selection);
  /// Picks a title page's datum or a table's cell to edit; returns where it
  /// is drawn.
  QRectF pick_datum(const session::Selection& selection, const std::pair<std::size_t, QRectF>& datum);
  QRectF pick_cell(const session::Selection& selection, const session::CellOnPage& cell);
  /// The selection has no text of its own: the source pane edits it.
  void edit_in_pane(const session::Selection& selection);
  /// Where the text of `target` (`selection`, or the part of an item
  /// double-clicked) is drawn on the page.
  [[nodiscard]] QRectF edited_area(const session::Selection& selection, const session::Selection& target) const;
  [[nodiscard]] DrawnLines lines_within(const QRectF& area) const;
  /// The line of words beside an empty cell, across its row (`within`),
  /// their sizes and fonts added to `out`; none when there are none.
  std::optional<QRectF> row_beside(const QRectF& within, DrawnLines& out) const;
  /// The editor fitted to the text of `selection` drawn in `area`, its
  /// lines `drawn`.
  EditorFit fit_editor(const QRectF& area, const DrawnLines& drawn, const session::Selection& selection);
  void fit_to_lines(EditorFit& fit, const QRectF& area, const std::vector<QRectF>& line_boxes,
                    const session::Selection& selection);
  /// Centers the editor when the page centers `line_boxes`, as \centering
  /// does, with room both ways to the frame's margin.
  void centre_if_centred(EditorFit& fit, const std::vector<QRectF>& line_boxes);
  /// Whether the text of `edited` is edited as its source, and whether it
  /// is a listing's code.
  [[nodiscard]] std::pair<bool, bool> edited_as(const session::Selection& edited) const;
  /// The editor set to edit source, code or prose, and its font for it.
  void set_editor_kind(EditorFit& fit, bool as_source, bool code);
  /// The editor's font, spacing and place over the slide.
  void place_editor(const EditorFit& fit, const DrawnLines& drawn);
  /// The editor given the text of `edited`, as source or as runs.
  void fill_editor(const session::Selection& edited, bool as_source, bool code);
  void fill_as_source(const session::Selection& edited, bool code);
  /// The editor shown over the text, with the keyboard.
  void show_editor(const DrawnLines& drawn, bool as_source);
  /// Turns what was typed on the slide into an edit.
  void commit_in_place();
  /// Ends editing in place on Escape, with no edit.
  void cancel_in_place();
  /// Removes the code editor's hint from the status bar as an edit ends or
  /// begins; otherwise it stays eight seconds into the next edit.
  void take_down_code_hint();
  /// The hint the code editor put in the status bar; empty when none.
  QString code_hint;
  /// Writes `typed` as the label, table cell or text of `what`, if that
  /// still reads as it did when editing began.
  void commit_label(const session::Selection& what, const std::string& typed);
  void commit_cell(const session::Selection& what, std::pair<std::size_t, std::size_t> cell, const std::string& typed);
  void commit_text(const session::Selection& what, const std::string& typed);

  WindowCore& core_;
  kit::SlideView* slide_{nullptr};

  // The page as last drawn.
  pdf::Size page_size_;
  /// The words of the page on show, from its last drawing. They tell where
  /// the theme drew the frame's title.
  std::vector<session::WordBox> page_words;
  /// The bibliography entries' anchors on the page drawn (biblatex's
  /// `cite.0@key`), with its words.
  std::vector<pdf::Anchor> page_anchors;
  /// The page the words are of; 0 until a page of the PDF on show is drawn.
  int words_page{0};

  /// The last click was on an entry of the bibliography, which the source
  /// pane now shows: a double-click there edits it in the pane.
  bool clicked_citation{false};
  /// That entry's key.
  std::string citation_key;
  /// Where the selection is drawn on the page on show, in points.
  std::vector<QRectF> selection_rects;
  /// Where on the page the last click was, and the block it landed in,
  /// before an item's text widens to the item.
  std::optional<QPointF> last_click;
  std::optional<session::Selection> last_click_block;
  /// The last click on the slide was not located: a build of an edit of
  /// its frame was running. The double-click it ends edits nothing.
  bool click_waits{false};

  /// Text edited on the slide: the editor, what it edits, and that text as
  /// it was when editing began.
  kit::InPlaceEdit* in_place{nullptr};
  std::optional<session::Selection> editing;
  std::string editing_text;
  /// On a title page, the sidebar setting edited in place, by generation
  /// and index, rather than the selection's own text.
  std::optional<std::pair<std::uint64_t, std::size_t>> editing_datum;
  /// In a table, the edited cell's row and column.
  std::optional<std::pair<std::size_t, std::size_t>> editing_cell;
  /// In a block, whether its label is edited rather than its text.
  bool editing_label{false};
  /// The editor holds the source as written (math, a listing), and the
  /// text ended with a newline it does not show.
  bool in_place_as_source{false};
  bool in_place_newline{false};
  /// The file's indent of the first line of source edited in place. It is
  /// taken off the other lines while editing and put back, so they line up.
  std::string in_place_indent;
  /// Source edited in place, colored as TeX; on no document otherwise.
  kit::TexHighlighter* in_place_colours{nullptr};
  // Whether the edited text is centered on its page, and so the editor's.
  bool in_place_centred{false};
  // The slide's ground and text colors behind the edited words, used by
  // the editor for prose but not for source.
  std::pair<QColor, QColor> in_place_ground{Qt::white, Qt::black};
};

} // namespace deck::app
