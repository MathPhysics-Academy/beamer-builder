// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The window as its parts see it, and no more. WindowImpl in window.cpp
// implements it. A part holds a WindowCore& and the window holds the part,
// so the window outlives it.
//
// Include after window-qt.hpp, `import std;`, `import deck.core;`,
// `import deck.beamer;`, `import deck.engine;` and `import deck.session;`:
// this header includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class Window;
struct WindowOptions;
struct TexJobResult;
class TexJobs;
class SettingsDialog;
class SourcePane;
class FormatPart;

class WindowCore
{
public:
  WindowCore() = default;
  virtual ~WindowCore() = default;
  WindowCore(const WindowCore&) = delete;
  WindowCore& operator=(const WindowCore&) = delete;

  /// The main window: the parent of a part's widgets, which stay its
  /// descendants (the tests find them from it by name).
  [[nodiscard]] virtual Window& window() = 0;
  [[nodiscard]] virtual const WindowOptions& window_options() const = 0;
  [[nodiscard]] virtual const engine::Settings& current_settings() const = 0;
  /// The deck as last read; null before one is open.
  [[nodiscard]] virtual const std::shared_ptr<const session::Snapshot>& snapshot() const = 0;
  /// The open deck's session; null before one is open and once the window
  /// is closing.
  [[nodiscard]] virtual session::Session* deck_session() = 0;
  /// The slide shown, 1-based; 0 before one is.
  [[nodiscard]] virtual int current_page() const = 0;
  /// Show slide `page` and select its frame; `move_pane`: the source pane
  /// goes to it too.
  virtual void go_to_page(int page, bool move_pane) = 0;
  /// Said in the status bar, for `ms` milliseconds (0: until replaced).
  virtual void say(const QString& text, int ms) = 0;
  /// Runs `f` on the window's thread, after anything posted before it; safe
  /// from any thread. `f` must not outlive what it captures, so a part stops
  /// its threads before it goes.
  virtual void post(std::function<void()> f) = 0;

  // Settings part

  /// The window's TeX jobs (tex-jobs.hpp) and its Settings window
  /// (settings-dialog.hpp), which shows what they report.
  [[nodiscard]] virtual TexJobs& tex_jobs() = 0;
  [[nodiscard]] virtual SettingsDialog& settings_dialog() = 0;
  /// The user's folders in use, and the platform's, where a moved folder's
  /// pointer is kept. The platform's are none when the data cannot move.
  [[nodiscard]] virtual const engine::Folders& folders_in_use() const = 0;
  [[nodiscard]] virtual const std::optional<engine::Folders>& usual_folders() const = 0;
  /// Settings are read, and the app runs, from `folders` from now on.
  virtual void use_folders(const engine::Folders& folders) = 0;
  /// Run on `s` from now on, and keep it.
  virtual void apply_settings(engine::Settings s) = 0;
  /// Where TeX is looked for under the settings `s`: the window's own
  /// folders first, as a build looks.
  [[nodiscard]] virtual engine::ToolSearch tex_search(const engine::Settings& s) = 0;
  /// A package installed into TeX for a build that lacked it, or why not.
  virtual void package_installed(const TexJobResult& result) = 0;

  // ---- Theme previews, New Deck and bringing in a look ----

  /// The compile options and the TeX found, which a deck is built with.
  [[nodiscard]] virtual session::Options session_options() const = 0;
  /// The slide's device pixels to a point: pictures are drawn at it.
  [[nodiscard]] virtual qreal slide_pixel_ratio() const = 0;
  /// Draw page `page` (0-based) of `pdf`, `width` pixels wide, for renderer
  /// slot `slot` (window-kit.hpp); on_rendered hands the picture on.
  virtual void request_render(std::uint64_t slot, std::shared_ptr<const std::string> pdf, int page, int width) = 0;
  /// Edits the root file as the session holds it then, as theme lines and
  /// colors are. Does nothing before a deck is open.
  virtual void edit_root(session::RootEdit make) = 0;
  /// Make `change` at the revision last read (nothing if it is empty), or
  /// say the library's error in its place.
  virtual void send_edit(std::expected<Change, std::string> change) = 0;
  /// Draws the Format sidebar again, so its Import menu lists a new preset.
  virtual void rebuild_format() = 0;

  // ---- File ▸ Export (export-part.hpp) ----
  /// Colors the notice bars again after one's state changed.
  virtual void tint_bars() = 0;
  /// Drop what slot `slot` asked for and has not been drawn.
  virtual void cancel_render(std::uint64_t slot) = 0;

  // ---- Presenting (present-part.hpp) ----
  /// The slide on show's width over its height; none before one is drawn.
  [[nodiscard]] virtual std::optional<double> page_aspect() const = 0;
  /// The pages of the build on show; 0 when there is none.
  [[nodiscard]] virtual int pages() const = 0;
  /// While a talk is given, the deck cannot be edited unless the user
  /// allowed it; after, it can.
  virtual void lock_for_talk() = 0;

  // ---- Problems (problems-part.hpp) ----
  /// Shows line `line` of `file` in the source pane, in frame `frame`
  /// unless it is 0.
  virtual void show_in_source(const std::filesystem::path& file, std::size_t line, std::size_t frame) = 0;

  // ---- The Format sidebar (format-part.hpp) ----
  /// The deck's frames as last read, frame n at n - 1, each with its
  /// outline entry.
  [[nodiscard]] virtual const std::vector<session::FrameItem>& deck_frames() const = 0;
  /// What is selected, shared by the slide, the lists and the pane; none
  /// when nothing is.
  [[nodiscard]] virtual const std::optional<session::Selection>& current_selection() const = 0;

  // ---- The frames list (frames-list.hpp) ----
  /// As last built: frames that section hooks made, pages that no frame of
  /// the deck made, such as a theme's section pages, and where sections
  /// begin, which names those pages.
  [[nodiscard]] virtual const std::vector<session::FrameItem>& generated_frames() const = 0;
  [[nodiscard]] virtual const std::vector<beamer::FramePages>& theme_made_pages() const = 0;
  [[nodiscard]] virtual const std::vector<beamer::NavSection>& section_beginnings() const = 0;
  /// The selection's frame; 0 when none.
  [[nodiscard]] virtual std::size_t selected_frame() const = 0;
  /// Select `s`; `move_pane`: the pane selects its source too.
  virtual void select(std::optional<session::Selection> s, bool move_pane) = 0;
  /// The source pane on frame `frame`, on all of `file`, or on the
  /// bibliography entry `key` (false when no .bib of the deck has it).
  virtual void open_frame_in_pane(std::size_t frame) = 0;
  virtual void open_file_in_pane(const std::filesystem::path& file) = 0;
  virtual bool open_citation_in_pane(std::string_view key) = 0;
  /// Ask which deck to open, and open it.
  virtual void choose_deck() = 0;
  /// `file` shown in the system's file manager.
  virtual void reveal(const std::filesystem::path& file) = 0;
  /// An insertion or a move: made as one edit, its result selected.
  virtual void make(std::expected<session::Inserted, std::string> made) = 0;
  /// Insert ▸ `what` just before the selected block, or before its list
  /// unless `what` is an item. Selected once read back.
  virtual void insert_before(session::Insert what) = 0;
  /// Block `s` aligned with environment `name` (`flushleft`, `center`,
  /// `flushright`), or its alignment taken away (`nullopt`): one edit, the
  /// block selected after it; said when other blocks change with it.
  virtual void align_block(const session::Selection& s, std::optional<std::string> name) = 0;
  /// The selected frame or item one place up (-1) or down (+1).
  virtual void move_selected(int step) = 0;
  /// A new frame after frame `n` (1-based; 0: at the end), or just before
  /// it; frame `n` duplicated, or deleted once the user says yes.
  virtual void new_frame_after(std::size_t n) = 0;
  virtual void new_frame_before(std::size_t n) = 0;
  virtual void duplicate_frame(std::size_t n) = 0;
  virtual void ask_delete_frame(std::size_t n) = 0;
  /// A new section (`level` 1) or subsection (2) just before frame `n`,
  /// with the deck's words for New Section; once read back, its row in the
  /// Frames list renamed in place.
  virtual void new_section_before(std::size_t n, int level) = 0;
  /// Frame `n`'s source on the clipboard, and frames from it after `n`.
  virtual void copy_frame(std::size_t n) = 0;
  virtual void paste_frames_after(std::size_t n) = 0;
  [[nodiscard]] virtual bool clipboard_has_frames() const = 0;

  // ---- The source pane (source-pane.hpp) ----
  /// The Frames and Files lists are being filled or set to the slide shown:
  /// what changes in them is not the user's doing.
  [[nodiscard]] virtual bool lists_syncing() const = 0;
  /// Updates the status line, title and hints after the pane changed.
  virtual void show_status() = 0;
  /// Shows on the slide where character `place` of the pane is first drawn.
  virtual void show_pane_place(int place) = 0;

  // ---- Editing on the slide (slide-editing.hpp) ----
  /// The source pane shows what is clicked on the slide; the Format sidebar
  /// edits a title page's data.
  [[nodiscard]] virtual SourcePane& source_part() = 0;
  [[nodiscard]] virtual FormatPart& format_sidebar() = 0;
  /// Shows the section hook that made slide `made`, selected in its file.
  virtual void show_hook_in_pane(const session::FrameItem& made) = 0;
  /// Whether the window is dark as shown: source edited on the slide takes
  /// the pane's colors.
  [[nodiscard]] virtual bool appearance_is_dark() const = 0;
};

} // namespace deck::app
