// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The source pane, a part of the window. It shows the chosen frame's source,
// or a whole file, with the frame's locked lines around it and its title
// editable in place; typing goes to the session once it stops. Its box also
// holds the notice bars and the find bar.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

namespace kit
{
class SourceEdit;
class HeadField;
class TexHighlighter;
struct PaneColors;
} // namespace kit
class WindowCore;
class FindBar;

class SourcePane
{
  // Its words are the window's: one context, `Window`, for translators.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// Makes the box in `parent`, the window, which places it. What goes under
  /// the heading is made in the order it sits: bars first, then the sheet.
  SourcePane(WindowCore& core, QWidget* parent);
  ~SourcePane();
  SourcePane(const SourcePane&) = delete;
  SourcePane& operator=(const SourcePane&) = delete;

  /// The box, `sourceBox`: View ▸ Source shows and hides it.
  [[nodiscard]] QWidget* box() const;
  /// The Problems pane's button, at the end of the heading's row: the
  /// window hands it to that part.
  [[nodiscard]] QPushButton* problems_button() const;
  /// `bar` under the heading, after those added before it.
  void add_bar(QWidget* bar);
  /// The bar that says a file the pane shows changed on disk while it was
  /// edited, with Reload and Keep mine.
  [[nodiscard]] QWidget* make_conflict_bar();
  /// The frame's locked lines and its text on one sheet, the find bar over
  /// them; `dark`: the window's appearance, for its TeX's first colors.
  void build_sheet(bool dark);
  /// View ▸ Lock Frame Lines, which shows the frame again locked or not.
  void set_lock_action(QAction* lock);
  /// Save sized as the row's other buttons are, once its text is set.
  void fit_save_button();

  /// The font the settings give, on the text and its locked lines.
  void apply_font();
  /// The text a step bigger (+1) or smaller (-1), or back to the system's
  /// size (0); kept in the settings.
  void step_font(int step);
  /// The theme's colors on the sheet, text, locked lines and TeX.
  void set_colours(const kit::PaneColors& c);
  /// The conflict bar's ground: what needs an answer.
  void tint(const QColor& attention);
  /// How long typing stops before it is sent, as the settings say now.
  void time_sending();
  /// What the pane and its heading say while it shows nothing, and whether
  /// it can be edited; `open`: a deck is open.
  void show_hints(bool open);

  // What it shows.

  [[nodiscard]] kit::SourceEdit* editor() const;
  /// The part of a file shown; none when the pane shows nothing.
  [[nodiscard]] const std::optional<session::Narrowed>& narrowed() const;
  /// That file's bytes when it was read, and the reading they came from.
  [[nodiscard]] const std::string& base() const;
  [[nodiscard]] const std::shared_ptr<const session::Source>& read_from() const;
  /// Typed in and not yet an edit of the session's.
  [[nodiscard]] bool pane_modified() const;
  /// What was typed was sent as an edit, not yet read back.
  [[nodiscard]] bool sending() const;
  /// Whole file, ticked: the pane shows the file the frame is in.
  [[nodiscard]] QCheckBox* whole_file_box() const;

  /// Shows `what` of reading `from` for frame `frame`, or no frame if 0,
  /// with the frame's locked lines `head` and `foot` around it. Does nothing
  /// if `what` or `from` is empty.
  void load_pane(const std::shared_ptr<const session::Source>& from, std::optional<session::Narrowed> what,
                 std::size_t frame, Span head = {}, Span foot = {});
  /// Frame `frame` (1-based) of the deck as last read, or its whole file
  /// with Whole file; nothing while what is typed is not yet sent.
  void load_pane_frame(std::size_t frame);
  void load_pane_file(const std::filesystem::path& file);
  /// What makes a slide that a section hook made: the whole file, ticked
  /// as such, with `span`, the hook, selected.
  void show_hook(const std::filesystem::path& file, Span span);
  /// The bibliography entry at `span` of `file` (whose bytes are `bytes`),
  /// on line `line`: narrowed to it, or the whole .bib with Whole file.
  void show_citation(const std::filesystem::path& file, const std::string& bytes, Span span, std::size_t line);
  /// Nothing, and `note` instead of the usual hint: a slide the theme made,
  /// with nothing of the deck's written for it.
  void show_note(const QString& note);
  /// The pane on the newest reading: its own edit read back, the file
  /// changed some other way, or gone.
  void pane_follow_reading();
  /// Line `line` of `file` selected and in view, if the pane shows it.
  bool pane_show_line(const std::filesystem::path& file, std::size_t line);
  /// `span` of `file` selected and in view, if the pane shows it.
  void pane_select(const std::filesystem::path& file, Span span);
  /// Line `line` of `file`, in frame `frame` if not 0 (WindowCore).
  void show_in_source(const std::filesystem::path& file, std::size_t line, std::size_t frame);
  /// What is typed in the pane, as one unsaved edit.
  void send_pane();
  /// File ▸ Save: what is typed, then every file with unsaved edits.
  void save();
  void show_conflict(const QString& why);
  /// The title fields' selection taken away: the selection changed.
  void deselect_head();
  /// Whether the newest reading refused the pane's edit, which is then sent
  /// or saved again onto that reading.
  bool resend_refused();
  /// Set while the window moves the pane's cursor itself, so that only the
  /// user's moves select; what it was before.
  bool set_moving(bool moving);

  /// Edit ▸ Find's bar over the source (find-bar.hpp), whose menu is built
  /// with the others.
  [[nodiscard]] FindBar& find_bar() const;

private:
  [[nodiscard]] const session::FrameItem* frame_item(std::size_t n) const;
  /// The frame of the slide shown; 0 when none.
  [[nodiscard]] std::size_t frame_shown() const;
  [[nodiscard]] int pane_send_ms() const;
  /// The pane's heading: its file and lines.
  void label_pane();
  void place_frame_foot();
  /// Shows frame `frame`'s locked opening lines `head`, with title and
  /// subtitle fields when they are written there.
  void show_head(const session::Narrowed& part, Span head, std::size_t frame);
  /// Sets the frame's title or subtitle to `value` from its field, as one
  /// edit.
  void edit_head(session::Level level, std::string value);
  /// The user moved the pane's cursor: what it is in is selected, and its
  /// slide shown.
  void pane_cursor_moved();
  void keep_mine();
  void revert();
  /// The frame's opening line over the sheet (build_sheet): its locked
  /// text with the title and subtitle fields.
  [[nodiscard]] QWidget* build_head_row(QWidget* sheet);
  /// The title or subtitle field (`level`) has the keyboard: selected on
  /// the slide too.
  void head_field_focused(session::Level level);
  /// Whole File, Save and what is typed, sent once typing stops.
  void connect_editing();
  void whole_file_toggled();
  /// After the pane's own edit is read back, grows or shrinks `part` to
  /// match the file's bytes `now`; otherwise reads the pane again in place.
  void own_edit_read_back(session::Narrowed& part, const std::string& now);
  /// The pane's text, showing `part`, spliced back into its file.
  [[nodiscard]] std::string typed_file(const session::Narrowed& part) const;
  void read_pane_again(const session::Narrowed& part, const std::string& now);


  WindowCore& core_;
  QWidget* source_box{nullptr};
  QVBoxLayout* source_layout{nullptr};
  QLabel* source_label{nullptr};
  QCheckBox* whole_file{nullptr};
  QPushButton* save_button{nullptr};
  QPushButton* problems_button_{nullptr};
  QWidget* conflict_bar{nullptr};
  QLabel* conflict_label{nullptr};

  kit::SourceEdit* source{nullptr};
  QLabel* head_view{nullptr};
  QLabel* foot_view{nullptr};
  /// The opening line's title and subtitle, when written there as
  /// arguments, edited in place: the head's text up to the title is
  /// `head_view`, then the fields with the locked text between and after.
  kit::HeadField* title_field{nullptr};
  QLabel* title_gap{nullptr};
  kit::HeadField* subtitle_field{nullptr};
  /// Where the title and subtitle the fields edit are in the pane's file;
  /// empty when they are not edited there.
  std::optional<Span> head_title;
  std::optional<Span> head_subtitle;
  QLabel* head_tail{nullptr};
  /// A title edit made while the pane's typing was still on its way to the
  /// session: made once that is read back.
  std::optional<std::pair<session::Level, std::string>> pending_head_edit;
  /// The sheet the source and its locked lines sit on, and its TeX's
  /// colors: given the theme's by set_colours.
  QWidget* source_sheet{nullptr};
  kit::TexHighlighter* highlighter{nullptr};
  /// The frame has a last locked line to show (under its text, when that
  /// is in view).
  bool foot_wanted{false};
  QAction* lock_frame_lines{nullptr};

  // Which reading its text came from, which part of which file it shows,
  // and that file's bytes then.
  std::shared_ptr<const session::Source> pane_source;
  std::optional<session::Narrowed> pane;
  std::string pane_base;
  std::size_t pane_frame{0};
  /// The frame shown before Whole file was ticked, to show again after.
  std::size_t whole_file_frame{0};
  /// Whole file ticked for a section hook's slide, not by the user: taken
  /// off again on going to a frame.
  bool whole_for_hook{false};
  /// What the last save from the pane wrote, until it is read back.
  std::optional<std::string> pending_save;
  bool loading{false};
  /// The file's bytes the pane last sent as an edit, until it is read
  /// back; and the timer that sends what is typed once typing stops.
  std::optional<std::string> pane_sent;
  QTimer* pane_send_timer{nullptr};
  /// ⌘S while an edit was on its way: write once it lands.
  bool save_after_send{false};
  /// Set while the window moves the pane's cursor itself: only the
  /// user's moves select.
  bool moving_pane{false};
  /// The empty pane's text in place of its usual hint, for a slide made
  /// outside the deck's frames. Cleared by load_pane.
  QString pane_note;

  /// The find bar over the source.
  std::unique_ptr<FindBar> finder;
};

} // namespace deck::app
