// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The main window. See window.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "command-tool.hpp"
#include "export-part.hpp"
#include "find-bar.hpp"
#include "fonts.hpp"
#include "format-part.hpp"
#include "frames-list.hpp"
#include "look-import.hpp"
#include "new-deck.hpp"
#include "notice-bars.hpp"
#include "present-part.hpp"
#include "present.hpp"
#include "problems-part.hpp"
#include "recent-part.hpp"
#include "slide-editing.hpp"
#include "source-pane.hpp"
#include "theme-previews.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

#include "settings-dialog.hpp"
#include "tex-jobs.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

/// The documentation site that Help ▸ Beamer Builder Help opens; it matches
/// site_url in mkdocs.yml. Kept in one place in case the site moves.
inline constexpr const char* docs_site_url = "https://mathphysics-academy.github.io/beamer-builder/";

struct WindowImpl final : WindowCore
{
  // Its words are the window's: one context, `Window`, for translators.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  Window* w{nullptr};
  WindowOptions options;

  /// The left sidebar, the Frames and Files lists (frames-list.hpp).
  std::unique_ptr<FramesList> frames_list;
  SlideView* slide{nullptr};
  /// Editing on the slide: clicks, the selection's outline, its menu and
  /// text edited in place, with the page as last drawn (slide-editing.hpp).
  std::unique_ptr<SlideEditing> slide_editing;
  /// New Deck and Open, on the slide while no deck is open.
  QWidget* welcome{nullptr};
  void place_welcome()
  {
    welcome->adjustSize();
    const QSize size = welcome->sizeHint();
    // Below the words, which are centered: a few lines down from the middle.
    const int below = 3 * slide->fontMetrics().lineSpacing() + 12;
    welcome->setGeometry((slide->width() - size.width()) / 2,
                         std::min(slide->height() / 2 + below, slide->height() - size.height() - 8), size.width(),
                         size.height());
  }
  /// The source pane, with its bars and find bar (source-pane.hpp).
  std::unique_ptr<SourcePane> source_pane;
  // The panes shown or hidden (View menu), each with its button in the
  // status bar.
  QAction* show_sidebar{nullptr};
  QAction* show_problems{nullptr};
  QAction* show_format{nullptr};
  QAction* undo_action{nullptr};
  QAction* redo_action{nullptr};
  /// The file whose write last failed, and why: said in the status line
  /// until it is saved.
  std::pair<fs::path, QString> save_failed;
  /// The Problems pane (problems-part.hpp).
  std::unique_ptr<ProblemsPart> problems_part;
  QLabel* state_label{nullptr};
  /// Beside the state while a build runs: its pages against the last
  /// build's, or busy when there is none to go by.
  QProgressBar* build_bar{nullptr};
  /// How far the truth build of a reading has gone.
  struct Progress
  {
    std::uint64_t revision{0};
    engine::BuildProgress at;
  };
  /// The newest, for the build running now; dropped once it is done.
  std::optional<Progress> build_progress;
  void on_progress(const Progress& p);
  /// The state while building, and the bar set to match.
  [[nodiscard]] QString building_text();
  QFileSystemWatcher* watcher{nullptr};

  std::shared_ptr<const session::Snapshot> snap;
  std::vector<session::FrameItem> frames;
  /// Frames section hooks made (a contents frame before each section, say).
  std::vector<session::FrameItem> generated;
  /// Pages no frame of the deck made, such as a `\maketitle` title page or a
  /// theme's section pages (`compile::Built::other_nav`).
  std::vector<beamer::FramePages> theme_pages;
  /// Where the sections begin, to name the pages the theme makes at them.
  std::vector<beamer::NavSection> section_starts;
  /// The PDF on screen.
  std::shared_ptr<const std::string> pdf;
  int page{0};
  /// What is selected, shared by the slide, the lists and the pane.
  std::optional<session::Selection> selection;

  // What the threads hand to the window's thread, in order, until `deliver`
  // takes it. Our own lock carries it rather than Qt's event queue, because
  // Qt is not built with the thread sanitizer, which then reports a race.
  std::mutex inbox_mutex;
  std::deque<std::shared_ptr<const session::Snapshot>> snapshots_in;
  std::deque<std::pair<pdf::RenderJob, pdf::Image>> renders_in;
  /// Only the newest progress is kept, not one per page.
  std::optional<Progress> progress_in;
  /// What a part handed over to run on the window's thread (post).
  std::deque<std::function<void()>> posted_in;
  bool deliver_posted{false};
  void post_deliver(std::unique_lock<std::mutex> lock);
  void deliver();

  // WindowCore: what the window's parts read of it and ask of it.
  Window& window() override { return *w; }
  [[nodiscard]] const WindowOptions& window_options() const override { return options; }
  [[nodiscard]] const engine::Settings& current_settings() const override { return settings; }
  [[nodiscard]] const std::shared_ptr<const session::Snapshot>& snapshot() const override { return snap; }
  session::Session* deck_session() override { return session.get(); }
  [[nodiscard]] int current_page() const override { return page; }
  void go_to_page(int p, bool move_pane) override { show_page(p, move_pane); }
  void say(const QString& text, int ms) override;
  void post(std::function<void()> f) override;
  // For the theme previews, New Deck and bringing in a look.
  [[nodiscard]] qreal slide_pixel_ratio() const override { return slide->devicePixelRatioF(); }
  void request_render(std::uint64_t slot, std::shared_ptr<const std::string> from, int at, int width) override;

  // Settings part
  TexJobs& tex_jobs() override { return *tex_service; }
  SettingsDialog& settings_dialog() override { return *settings_part; }
  [[nodiscard]] const engine::Folders& folders_in_use() const override { return data_folders; }
  [[nodiscard]] const std::optional<engine::Folders>& usual_folders() const override { return default_folders; }
  void use_folders(const engine::Folders& folders) override;
  void apply_settings(engine::Settings s) override;
  [[nodiscard]] engine::ToolSearch tex_search(const engine::Settings& s) override;
  void package_installed(const TexJobResult& result) override;
  // WindowCore, File ▸ Export.
  /// The notice bars' grounds, for the palette now (light or dark).
  void tint_bars() override;
  void cancel_render(std::uint64_t slot) override;
  // WindowCore, Presenting.
  [[nodiscard]] std::optional<double> page_aspect() const override;
  [[nodiscard]] int pages() const override { return snap && snap->shown ? snap->shown->truth->log.pages : 0; }
  void lock_for_talk() override;
  // WindowCore, Problems.
  void show_in_source(const fs::path& file, std::size_t line, std::size_t frame) override
  { source_pane->show_in_source(file, line, frame); }
  // WindowCore, the Format sidebar.
  void rebuild_format() override { format_part->rebuild(); }
  [[nodiscard]] const std::vector<session::FrameItem>& deck_frames() const override { return frames; }
  [[nodiscard]] const std::optional<session::Selection>& current_selection() const override { return selection; }
  // WindowCore, the frames list and the frame commands.
  [[nodiscard]] const std::vector<session::FrameItem>& generated_frames() const override { return generated; }
  [[nodiscard]] const std::vector<beamer::FramePages>& theme_made_pages() const override { return theme_pages; }
  [[nodiscard]] const std::vector<beamer::NavSection>& section_beginnings() const override { return section_starts; }
  void open_frame_in_pane(std::size_t frame) override { source_pane->load_pane_frame(frame); }
  void open_file_in_pane(const fs::path& file) override { source_pane->load_pane_file(file); }
  bool open_citation_in_pane(std::string_view key) override;
  // WindowCore, the source pane.
  [[nodiscard]] bool lists_syncing() const override { return frames_list->syncing(); }
  void show_status() override { update_status(); }
  void show_pane_place(int place) override;
  // WindowCore, editing on the slide.
  [[nodiscard]] SourcePane& source_part() override { return *source_pane; }
  [[nodiscard]] FormatPart& format_sidebar() override { return *format_part; }
  void show_hook_in_pane(const session::FrameItem& made) override;
  [[nodiscard]] bool appearance_is_dark() const override
  { return shown_dark(settings.appearance.mode, settings.appearance.theme); }

  // Their threads stop first when the window goes; they are destroyed
  // with the rest, after its widgets (see ~Window).
  std::unique_ptr<pdf::Renderer> renderer;
  // Giving a talk (present-part.hpp).
  std::unique_ptr<PresentPart> present_part;
  QMenu* edit_menu{nullptr};
  QMenu* insert_menu{nullptr};

  // File ▸ Export (export-part.hpp).
  std::unique_ptr<ExportPart> export_part;
  std::unique_ptr<session::Session> session;

  // ---- the user's settings ----

  /// What the app runs on; written to `settings_dir` when changed.
  engine::Settings settings;
  /// Where `settings.toml` is; empty when there is no home folder.
  fs::path settings_dir;
  /// The settings file did not read, so it is not written over until it does.
  bool settings_unreadable{false};
  /// The window's dividers, kept in the settings with its place.
  QSplitter* columns_split{nullptr};
  QSplitter* rows_split{nullptr};
  QSplitter* source_split{nullptr};
  void restore_layout();
  void remember_layout();
  /// The user's folders in use, and the platform's or a test's, where a moved
  /// folder's pointer is kept. The latter is empty when the data cannot move.
  engine::Folders data_folders;
  std::optional<engine::Folders> default_folders;
  /// File ▸ Open Recent (recent-part.hpp).
  std::unique_ptr<RecentPart> recent_part;
  /// Install the beambu Command, macOS only (command-tool.hpp).
  std::unique_ptr<CommandTool> command_tool;
  // Steps of Window::Window, in order.
  void use_system_fonts();
  std::optional<std::string> read_settings();
  void start_threads();
  /// The session's options from the window's options and the settings.
  [[nodiscard]] session::Options session_options() const override { return options_for(settings); }
  /// The session's options under the settings `s`.
  [[nodiscard]] session::Options options_for(const engine::Settings& s) const;
  /// Light, dark or the system's appearance, and the theme's colors on what
  /// the window draws itself.
  bool applying_appearance{false};
  void apply_appearance();
  void apply_pane_colors();
  /// The settings window, opened over this one (settings-dialog.hpp).
  std::unique_ptr<SettingsDialog> settings_part{std::make_unique<SettingsDialog>(*this)};

  // ---- TeX installed for the user ----

  /// The jobs that change the user's TeX or data (tex-jobs.hpp).
  std::unique_ptr<TexJobs> tex_service{std::make_unique<TexJobs>(*this)};
  /// The notice bars under the source (notice-bars.hpp).
  std::unique_ptr<NoticeBars> notice_bars;

  // ---- building the window ----

  void build_ui();
  // Steps of build_ui, in order.
  void build_slide();
  void build_source();
  void lay_out_panes();
  void build_status_bar();
  void watch_outside_changes();
  void build_menus();
  // The menus build_menus makes, in the menu bar's order, and their parts.
  void build_file_menu();
  void add_settings_and_quit(QMenu* file);
  void build_edit_menu();
  void add_clipboard_actions(QMenu* edit);
  void build_find_menu(QMenu* edit);
  /// Frame, made before it is put in the bar (build_menus).
  [[nodiscard]] QMenu* build_frame_menu();
  void build_insert_menu();
  void build_shape_menu();
  [[nodiscard]] QMenu* build_view_menu();
  /// A checkable View item named `object` that shows or hides `widget`,
  /// sliding it in `split` when that is not null.
  QAction* pane_toggle(QMenu* view, const QString& name, const QString& show, const QString& hide,
                       const QString& object, QWidget* widget, QSplitter* split, const QKeySequence& key, bool shown);
  /// The toolbar above the slide, with the sidebars' buttons.
  void build_panes_bar();
  QToolButton* pane_button(QToolBar* bar, QAction* a, const QString& symbol, const QString& object);
  void add_source_text_sizes(QMenu* view);
  void build_appearance_menu(QMenu* view);
  /// An item of View ▸ Appearance in `group`: `set` changes the settings.
  QAction* appearance_choice(QMenu* appearance_menu, QActionGroup* group, const QString& text, const QString& name,
                             std::function<void(engine::Settings&)> set);
  void build_go_menu(QMenu* frame_menu);
  void add_problem_steps(QMenu* go);
  void build_present_menu();
  /// Present ▸ Show Slides On, for the screens there are now.
  void fill_screens_menu(QMenu* screens);
  /// Window, on macOS alone.
  void build_window_menu();
  void build_help_menu();
  void choose_deck() override;
  /// File ▸ Open Folder: a folder, and the deck in it (session::deck_to_open).
  void choose_deck_folder();
  /// The theme previews New Deck and the theme picker show.
  std::unique_ptr<ThemePreviews> theme_previews;
  /// File ▸ New Deck.
  std::unique_ptr<NewDeck> new_deck;
  /// Saving a deck's look and bringing one in.
  std::unique_ptr<LookImport> look_import;
  /// The Format sidebar and its theme picker (format-part.hpp), made in
  /// build_ui.
  std::unique_ptr<FormatPart> format_part;
  void edit_root(session::RootEdit make) override;
  void send_edit(std::expected<Change, std::string> change) override;
  /// Help ▸ About, and the third-party licenses (licenses/ in the source).
  void show_about();
  void show_licenses();
  /// Lists the license texts, overview first, or says in `text` there are none.
  void list_licenses(QListWidget* list, QTextBrowser* text);
  /// The license text `item` names, in `text`.
  static void show_license_text(QTextBrowser* text, QListWidgetItem* item);

  // ---- what arrives ----

  void on_snapshot(std::shared_ptr<const session::Snapshot> s);
  // The steps of on_snapshot, in its order.
  /// While a deck opens, whether `s` is its reading, which ends the opening.
  /// False drops `s`.
  bool ends_opening(const session::Snapshot& s);
  /// Reads the frames, other pages and sections from the reading and the
  /// build `paged`, which may be null, and redraws the lists.
  void read_frames(const session::Result* paged);
  /// Shows the build's PDF on the slide and the thumbnails, if it is new.
  void show_new_pdf();
  /// Selects what an insertion made, or the part of a deck opened, once it
  /// is read, and shows the followed frame once it has slides.
  void select_inserted();
  void select_opened_part();
  void show_followed_frame();
  /// Reports refused saves, and files changed on disk while edited, once.
  void note_refused_saves();
  void say_save_trouble(const session::Snapshot* before);
  /// The window closed, as asked, once its edits are written.
  void close_if_saved();
  /// The deck asked for opened, once the edits of the one open are
  /// written (`may_replace_deck`).
  void open_if_saved();
  void on_rendered(const pdf::RenderJob& job, const pdf::Image& image);

  // ---- showing ----

  [[nodiscard]] const session::FrameItem* frame_item(std::size_t n) const { return kit::frame_item(frames, n); }
  [[nodiscard]] std::size_t frame_of(int p) const { return kit::frame_of(frames, p); }
  void update_status();
  /// The status line's first phrase: the deck's state.
  [[nodiscard]] QString state_text();
  void update_hints();
  /// A toolbar glyph, macOS's own symbol where there is one, else drawn in
  /// the window's text color.
  QIcon pane_icon(const QString& symbol) const;
  // Slides a pane in or out, its neighbor toward the slide giving or taking
  // the room. It jumps while the window is hidden, when Settings says so, or
  // with DECK_APP_NO_SLIDING set for tests. Qt's UI effects switch is off on
  // macOS, so it is not used.
  void slide_pane(QWidget* sliding_pane, QSplitter* pane_split, bool show);
  void watch_files();
  void request_slide();
  void show_page(int p, bool move_pane);

  // ---- the source pane ----

  [[nodiscard]] bool pane_modified() const { return source_pane && source_pane->pane_modified(); }
  /// On a page the theme made, the source pane shows the section command
  /// there, or nothing, so that it does not keep the previous frame.
  void show_theme_page();
  /// Frame ▸ Go To: the next (+1) or previous (-1) frame's first slide,
  /// a page made outside the frames counted as one.
  void go_frame(int direction);
  /// Frame ▸ Go To ▸ Slide…: a field on the slide for its number.
  void ask_slide_number();
  /// Edit ▸ Cut, Copy, Paste, Select All, done by what has the keyboard:
  /// a text field's own, the selected problem's message, the slide's item
  /// as LaTeX.
  void edit_command(std::string_view command);
  [[nodiscard]] bool edit_command_works(std::string_view command) const;
  /// What becomes of unsaved edits as the deck closes or another opens.
  /// With autosave on they are saved without asking, unless `again` says the
  /// user asked a second time while a save was running.
  enum class Unsaved
  {
    none,
    saving,
    discard,
    cancel
  };
  Unsaved settle_unsaved(const QString& doing, bool again);
  /// Asks whether to save unsaved edits. False keeps the window open.
  bool may_close();
  /// Like may_close, before `chosen` replaces the deck: the session forgets
  /// unsaved edits when it opens another. False keeps the deck open.
  bool may_replace_deck(const QString& chosen);
  /// A deck to open once the edits are written.
  std::optional<QString> open_when_saved;
  QFrame* goto_box{nullptr};
  QLineEdit* goto_field{nullptr};
  // Its one validator; the range follows the deck's slides.
  QIntValidator* goto_range{nullptr};
  QLabel* goto_of{nullptr};
  bool close_when_saved{false};
  /// The toolbar above the slide. fill_toolbar adds its buttons before the
  /// Format button's spread.
  QToolBar* panes_bar{nullptr};
  QAction* panes_bar_spread{nullptr};
  QMenu* shape_menu{nullptr};
  QToolButton* page_previous_button{nullptr};
  QToolButton* page_count_button{nullptr};
  QToolButton* page_next_button{nullptr};
  /// Fills the toolbar between the sidebars' buttons, as Keynote does.
  void fill_toolbar();
  /// The previous and next slide's buttons, the slide's place between.
  void add_slide_place_buttons();
  /// A toolbar glyph named `symbol` that does `a`, saying `what` it does.
  QToolButton* toolbar_button(const QString& symbol, const char* object, const QString& what, QAction* a);
  /// `widget` put in the toolbar, before the Format button's spread.
  void add_to_toolbar(QWidget* widget);
  void add_toolbar_gap(int width);
  /// The window's action named `name`, from the menus.
  [[nodiscard]] QAction* action_named(const char* name) const;
  /// The toolbar's "3 of 12" and its arrows, for the slide shown.
  void update_page_counter();
  /// Help ▸ Beamer User Guide: TeX's own copy (texdoc), else CTAN's.
  void open_beamer_guide();
  /// Opens an address in the system's browser or viewer, or hands it to
  /// the tests' options.open_url.
  void open_link(const QUrl& url);
  /// Help ▸ Keyboard Shortcuts: the menus' keys, listed.
  void show_shortcuts();
  void copy_frame(std::size_t n) override;
  void paste_frames_after(std::size_t n) override;
  [[nodiscard]] bool clipboard_has_frames() const override;

  // ---- the selection ----

  void select(std::optional<session::Selection> s, bool move_pane) override;
  /// Draw the selection on the slide (and select it in the pane).
  void show_selection(bool move_pane);
  void reveal(const fs::path& file) override;

  // ---- inserting ----

  /// Insert ▸ … as one edit. What it made is selected once read back, and a
  /// new frame is shown once it has slides. `before` inserts just before the
  /// selected block.
  void insert(session::Insert what, bool before = false);
  void insert_before(session::Insert what) override { insert(what, true); }
  void align_block(const session::Selection& s, std::optional<std::string> name) override;
  std::optional<std::pair<std::uint64_t, session::Selection>> pending_select;
  /// A new section's reading and number; its row is renamed in place once
  /// the deck is read again.
  std::optional<std::pair<std::uint64_t, std::size_t>> pending_rename;
  std::size_t follow_frame{0};
  /// A file of the deck the user opened, not its root. Its first frame is
  /// shown once the deck is read.
  std::optional<fs::path> pending_part;
  /// Counts open requests, so a deck waiting on font downloads is not opened
  /// if another was asked for meanwhile.
  std::uint64_t open_round{0};
  // The deck asked for and not yet read. Until its reading arrives, the
  // window says it is opening, and readings of the old deck are not shown.
  fs::path opening_root;
  /// The reading on screen when the deck was asked for. When the same deck is
  /// opened again, only a newer reading is its own.
  std::uint64_t opening_after{0};
  void begin_opening(const fs::path& root);
  /// What Window::open reads to find the deck, read off the window's thread
  /// because a cloud drive may download a file as it is read. The thread may
  /// outlive the window, so `wake` is cleared under `m` as the window goes.
  struct OpenReading
  {
    std::mutex m;
    std::condition_variable cv;
    bool done{false};
    QString chosen;
    fs::path picked;
    session::ToOpen to;
    std::function<void()> wake;
  };
  /// The reading waited for, when it took longer than a local file would.
  std::shared_ptr<OpenReading> pending_open;
  /// Reads what `chosen` names off the window's thread. A local file carries
  /// on at once; otherwise the window says what it is waiting for.
  void read_to_open(const QString& chosen);
  void resume_open(const std::shared_ptr<OpenReading>& reading);
  /// Stops waiting for `pending_open`; its result is dropped.
  void forget_pending_open();
  /// Opens the deck the reading found, asks which one, or says why none.
  void open_what_was_found(const QString& chosen, const fs::path& picked, const session::ToOpen& to);
  /// Asks which of the decks found to open; empty when none is chosen.
  QString ask_which_deck(const session::ToOpen& to, const fs::path& picked);
  /// Opens the deck at `found`, showing `part` if given, and adds it to Open
  /// Recent.
  void open_found(const fs::path& found, const std::optional<fs::path>& part);
  /// Asks whether to download the fonts the deck names that macOS has not
  /// installed, then runs `then`. Otherwise macOS offers them one at a time,
  /// each stopping the build.
  void offer_fonts(const fs::path& root, std::function<void()> then);
  /// Fonts the user chose not to download, handed to the session as it opens.
  std::vector<std::string> fonts_declined;
  /// An insertion or a move: made as one edit, its result selected.
  void make(std::expected<session::Inserted, std::string> made) override;

  // ---- moving ----

  void move_selected(int step) override;

  // ---- frames, from the Frames list ----

  [[nodiscard]] std::size_t selected_frame() const override
  { return selection && selection->frame <= frames.size() ? selection->frame : 0; }
  /// A new frame after frame `n` (1-based); 0: at the end.
  void new_frame_after(std::size_t n) override;
  /// A new frame just before frame `n` (1-based).
  void new_frame_before(std::size_t n) override;
  void duplicate_frame(std::size_t n) override;
  /// Asks first; deleted only on a yes.
  void ask_delete_frame(std::size_t n) override;
  void new_section_before(std::size_t n, int level) override;
  /// Renames a new section's row in place once it is read back.
  void rename_inserted();
};

// ======================================================================
// The user's settings

session::Options WindowImpl::options_for(const engine::Settings& s) const
{
  session::Options so;
  // The window's own folders first (tests bring their TeX), then the
  // user's.
  for (const QString& dir : options.tex_dirs)
    so.compile.tools.chosen.push_back(to_path(dir));
  const engine::ToolSearch from_settings = engine::tool_search(s);
  so.compile.tools.chosen.insert(so.compile.tools.chosen.end(), from_settings.chosen.begin(),
                                 from_settings.chosen.end());
  if (!options.search_for_tex || !s.tools.search)
  {
    so.compile.tools.search_path = "";
    so.compile.tools.install_folders = false;
  }
  so.compile.default_engine = s.compile.engine;
  so.compile.limit = std::chrono::seconds{s.compile.timeout_seconds};
  so.compile.folder = to_path(options.build_folder);
  // TeX waiting on the system's offer to download a font is waiting on
  // the person: it is not stopped for idling.
  so.compile.waiting_on_person = options.font_offer_showing;
  so.cache = data_folders.cache;
  so.autosave = std::chrono::seconds{s.editing.autosave_seconds};
  so.programs = s.programs;
  // A font named while editing that macOS could download makes the build
  // wait, with the fonts bar offering it, rather than TeX waiting on the
  // system's offer out of sight.
  so.fonts_to_download = [downloadable = options.font_downloadable](std::string_view bytes, const fs::path& folder) {
    return session::fonts_wanting_download(bytes, folder, downloadable);
  };
  return so;
}

void WindowImpl::apply_settings(engine::Settings s)
{
  const session::Options before = session_options();
  settings = engine::checked(std::move(s));
  if (!settings_dir.empty() && !settings_unreadable)
    if (const auto saved = engine::save_settings(settings_dir, settings); !saved)
      say(tr("The settings were not saved: %1").arg(library_message(saved.error())), 8000);
  // The session is told only when what it runs on changed: telling it
  // builds the deck again.
  const session::Options after = session_options();
  const bool same = before.compile.tools.chosen == after.compile.tools.chosen &&
                    before.compile.tools.search_path == after.compile.tools.search_path &&
                    before.compile.tools.install_folders == after.compile.tools.install_folders &&
                    before.compile.default_engine == after.compile.default_engine &&
                    before.compile.limit == after.compile.limit && before.autosave == after.autosave &&
                    before.cache == after.cache && before.programs.safe_list == after.programs.safe_list &&
                    before.programs.any == after.programs.any;
  if (!same && session)
    session->configure(after);
  if (source_pane)
    source_pane->apply_font();
  apply_appearance();
  if (source_pane)
    source_pane->time_sending();
  if (recent_part)
    recent_part->rebuild();
}

namespace
{

/// The app's palette for theme colors `c`, every shade derived from the
/// theme's grounds. Otherwise Fusion draws Solarized's pale text on a light
/// tab page.
QPalette theme_palette(const PaneColors& c, bool dark)
{
  QPalette p{c.window, c.window};
  for (const QPalette::ColorGroup g : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
  {
    const bool off = g == QPalette::Disabled;
    p.setColor(g, QPalette::Window, c.window);
    p.setColor(g, QPalette::Base, c.background);
    p.setColor(g, QPalette::AlternateBase, c.window);
    p.setColor(g, QPalette::ToolTipBase, c.window);
    p.setColor(g, QPalette::WindowText, off ? c.comment : c.text);
    p.setColor(g, QPalette::Text, off ? c.comment : c.text);
    p.setColor(g, QPalette::ToolTipText, c.text);
    p.setColor(g, QPalette::PlaceholderText, c.comment);
    p.setColor(g, QPalette::Highlight, c.highlight);
    p.setColor(g, QPalette::HighlightedText, c.highlighted_text);
    // A step stronger than text: a button's face is tinted.
    p.setColor(g, QPalette::ButtonText, off ? c.comment : dark ? c.text.lighter(125) : c.text.darker(125));
    p.setColor(g, QPalette::BrightText, c.highlighted_text);
    p.setColor(g, QPalette::Link, c.command);
    p.setColor(g, QPalette::LinkVisited, c.environment);
  }
  return p;
}

/// A style sheet reads palette(…) only when it is set, so sheets are set
/// again to take the theme's colors.
void reset_palette_sheets()
{
  for (const auto those = QApplication::topLevelWidgets(); QWidget* top : those)
    for (const auto widgets = top->findChildren<QWidget*>(Qt::FindChildrenRecursively) << top; QWidget* x : widgets)
      if (const QString sheet = x->styleSheet(); sheet.contains(QLatin1String{"palette("}))
      {
        x->setStyleSheet(QString{});
        x->setStyleSheet(sheet);
      }
}

} // namespace

/// Applies light, dark or the system's appearance and the theme's colors.
/// Native controls follow the theme's form through Qt's color scheme, so a
/// dark theme has dark controls on a light system. Everything else takes the
/// theme's colors from the app's palette.
void WindowImpl::apply_appearance()
{
  if (applying_appearance)
    return;
  applying_appearance = true;
  const std::string& mode = settings.appearance.mode;
  QGuiApplication::styleHints()->setColorScheme(mode == "dark"    ? Qt::ColorScheme::Dark
                                                : mode == "light" ? Qt::ColorScheme::Light
                                                                  : Qt::ColorScheme::Unknown);
  const PaneTheme& theme = pane_theme(settings.appearance.theme);
  const bool dark = appearance_is_dark();
  if (dark != asked_dark(mode))
    QGuiApplication::styleHints()->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
  if (theme.id.empty())
  {
    // Back to the system's palette: an empty one overrides nothing.
    QApplication::setPalette(QPalette{});
  }
  else
  {
    QApplication::setPalette(theme_palette(theme.colors(dark), dark));
  }
  reset_palette_sheets();
  applying_appearance = false;
  tint_bars();
  apply_pane_colors();
}

/// Puts the theme's colors on what the window draws itself, again whenever
/// the appearance changes.
void WindowImpl::apply_pane_colors()
{
  if (!source_pane || source_pane->editor() == nullptr)
    return;
  const PaneColors c = pane_colors(settings.appearance.theme, settings.appearance.syntax, appearance_is_dark(),
                                   QGuiApplication::palette());
  source_pane->set_colours(c);
  slide->set_canvas(c.canvas);
  if (problems_part)
    problems_part->set_error_colour(c.error);
}

void WindowImpl::restore_layout()
{
  const engine::WindowSettings& l = settings.window;
  if (l.geometry.size() == 4)
  {
    const QRect r{l.geometry[0], l.geometry[1], l.geometry[2], l.geometry[3]};
    // Put back only onto a screen there now: one unplugged since would
    // leave the window out of sight. Elsewhere it keeps its size.
    const bool on_screen = std::ranges::any_of(QGuiApplication::screens(), [&](const QScreen* s) {
      const QRect both = s->availableGeometry().intersected(r);
      return both.width() >= 100 && both.height() >= 50;
    });
    if (on_screen)
      w->setGeometry(r);
    else
      w->resize(r.size());
  }
  if (l.maximized)
    w->setWindowState(w->windowState() | Qt::WindowMaximized);
  auto put = [](QSplitter* split, const std::vector<int>& sizes) {
    if (split == nullptr || sizes.empty() || std::cmp_not_equal(sizes.size(), split->count()))
      return;
    split->setSizes(QList<int>{sizes.begin(), sizes.end()});
  };
  put(columns_split, l.columns);
  put(rows_split, l.rows);
  put(source_split, l.source);
}

void WindowImpl::remember_layout()
{
  engine::Settings s = settings;
  const QRect g = w->isMaximized() || w->isFullScreen() ? w->normalGeometry() : w->geometry();
  if (g.isValid())
    s.window.geometry = {g.x(), g.y(), g.width(), g.height()};
  s.window.maximized = w->isMaximized();
  auto sizes = [](const QSplitter* split) {
    std::vector<int> out;
    if (split != nullptr)
      for (const auto those = split->sizes(); const int x : those)
        out.push_back(x);
    return out;
  };
  s.window.columns = sizes(columns_split);
  s.window.rows = sizes(rows_split);
  s.window.source = sizes(source_split);
  s.window.hide_sidebar = show_sidebar != nullptr && !show_sidebar->isChecked();
  s.window.hide_problems = show_problems != nullptr && !show_problems->isChecked();
  s.window.hide_format = show_format != nullptr && !show_format->isChecked();
  apply_settings(std::move(s));
}

void WindowImpl::package_installed(const TexJobResult& result) { notice_bars->package_installed(result); }

void WindowImpl::use_folders(const engine::Folders& folders)
{
  data_folders = folders;
  settings_dir = data_folders.settings;
  engine::Loaded loaded = engine::load_settings(settings_dir);
  settings_unreadable = loaded.problem.has_value();
  settings = std::move(loaded.settings);
  if (loaded.problem)
    say(library_message(*loaded.problem), 10000);
  if (session)
    session->configure(session_options());
  if (source_pane)
  {
    source_pane->apply_font();
    source_pane->time_sending();
  }
  if (recent_part)
    recent_part->rebuild();
}

engine::ToolSearch WindowImpl::tex_search(const engine::Settings& s) { return options_for(s).compile.tools; }

void WindowImpl::tint_bars()
{
  // Yellow for what needs an answer, blue for what is only offered.
  const QColor attention{0xff, 0xf3, 0xc4};
  const QColor offer{0xe4, 0xef, 0xff};
  if (source_pane)
    source_pane->tint(attention);
  if (notice_bars)
    notice_bars->tint(attention, offer);
  if (export_part)
    export_part->tint(attention, offer);
}

// ======================================================================
// Presenting (present.hpp)

std::optional<double> WindowImpl::page_aspect() const
{
  const pdf::Size& page_size = slide_editing->page_size();
  if (page_size.width > 0 && page_size.height > 0)
    return page_size.width / page_size.height;
  return std::nullopt;
}

/// While a talk is given, the deck cannot be edited unless the user
/// allowed it: an edit could not change what is shown, and a stray key
/// should not change the deck.
void WindowImpl::lock_for_talk()
{
  const bool locked = present_part && present_part->giving() && !settings.present.allow_editing;
  if (QWidget* c = w->centralWidget())
    c->setEnabled(!locked);
  edit_menu->menuAction()->setEnabled(!locked);
  insert_menu->menuAction()->setEnabled(!locked);
  w->setProperty("editingLocked", locked);
}

// ======================================================================
// Building the window

void WindowImpl::build_ui()
{
  // Left: frames and files (frames-list.hpp).
  frames_list = std::make_unique<FramesList>(*this, w);

  // Center: the slide over the source pane.
  build_slide();
  build_source();

  problems_part = std::make_unique<ProblemsPart>(*this, source_pane->problems_button(), w);
  lay_out_panes();
  build_status_bar();
  watch_outside_changes();
}

void WindowImpl::build_slide()
{
  slide = new SlideView{w};
  // Clicks, the outline, the menu and editing in place (slide-editing.hpp).
  slide_editing = std::make_unique<SlideEditing>(*this, slide);
  slide->on_resize = [this] {
    place_welcome();
    request_slide();
  };
  // With no deck open: New Deck and Open, under the words on the slide.
  welcome = new QWidget{slide};
  welcome->setObjectName("welcome");
  auto* welcome_row = new QHBoxLayout{welcome};
  welcome_row->setContentsMargins(0, 0, 0, 0);
  welcome_row->setSpacing(12);
  auto* welcome_new = new QPushButton{tr("New Deck…"), welcome};
  welcome_new->setObjectName("welcomeNewDeck");
  welcome_new->setDefault(true);
  auto* welcome_open = new QPushButton{tr("Open…"), welcome};
  welcome_open->setObjectName("welcomeOpen");
  welcome_row->addWidget(welcome_new);
  welcome_row->addWidget(welcome_open);
  QObject::connect(welcome_new, &QPushButton::clicked, w, [this] { new_deck->show(); });
  QObject::connect(welcome_open, &QPushButton::clicked, w, [this] { choose_deck(); });
  slide->on_empty_click = [this] { choose_deck(); };
}

void WindowImpl::build_source()
{
  // The source pane (source-pane.hpp); the bars under its heading follow.
  source_pane = std::make_unique<SourcePane>(*this, w);

  // The notice bars (notice-bars.hpp), in the order they stand.
  notice_bars = std::make_unique<NoticeBars>(*this, source_pane->box());
  source_pane->add_bar(notice_bars->make_rescued_bar());

  source_pane->add_bar(source_pane->make_conflict_bar());

  source_pane->add_bar(notice_bars->make_package_bar());
  source_pane->add_bar(notice_bars->make_engine_bar());
  source_pane->add_bar(notice_bars->make_fonts_bar());

  // An export running (Cancel), or why one failed (Close).
  export_part = std::make_unique<ExportPart>(*this, source_pane->box());
  source_pane->add_bar(export_part->bar());

  // Programs the deck's TeX was refused: decks run none unless allowed.
  QWidget* programs_bar = notice_bars->make_programs_bar();
  tint_bars();
  source_pane->add_bar(programs_bar);

  source_pane->build_sheet(appearance_is_dark());
}

void WindowImpl::lay_out_panes()
{
  QListWidget* problems = problems_part->list();

  auto* bottom = new QSplitter{Qt::Horizontal, w};
  bottom->setObjectName("sourceSplit");
  source_split = bottom;
  bottom->addWidget(source_pane->box());
  bottom->addWidget(problems);
  bottom->setStretchFactor(0, 3);
  bottom->setStretchFactor(1, 1);

  auto* centre = new QSplitter{Qt::Vertical, w};
  centre->setObjectName("rows");
  rows_split = centre;
  centre->addWidget(slide);
  centre->addWidget(bottom);
  centre->setStretchFactor(0, 3);
  centre->setStretchFactor(1, 2);

  format_part = std::make_unique<FormatPart>(*this, *theme_previews, *look_import, w);
  QScrollArea* format_area = format_part->area();

  auto* main = new QSplitter{Qt::Horizontal, w};
  main->setObjectName("columns");
  columns_split = main;
  main->addWidget(frames_list->sidebar());
  main->addWidget(centre);
  main->addWidget(format_area);
  main->setStretchFactor(0, 1);
  main->setStretchFactor(1, 4);
  main->setStretchFactor(2, 1);
  main->setSizes({250, 870, 320});
  bottom->setSizes({760, 220});
  // Each pane's width when slid back in, until it is first slid out.
  frames_list->sidebar()->setProperty("openWidth", 250);
  format_area->setProperty("openWidth", 320);
  problems->setProperty("openWidth", 220);
  w->setCentralWidget(main);
}

void WindowImpl::build_status_bar()
{
  state_label = new QLabel{w};
  state_label->setObjectName("state");
  state_label->setContentsMargins(8, 0, 8, 0);
  w->statusBar()->addWidget(state_label, 1);
  build_bar = new QProgressBar{w};
  build_bar->setObjectName("buildProgress");
  build_bar->setTextVisible(false);
  build_bar->setFixedWidth(140);
  build_bar->setMaximumHeight(12);
  build_bar->hide();
  w->statusBar()->addPermanentWidget(build_bar);
}

void WindowImpl::watch_outside_changes()
{
  // Changes from outside come by the platform's notification and are then
  // checked against the bytes. Saves replace files by renaming, which ends a
  // file's watch, so folders are watched too.
  watcher = new QFileSystemWatcher{w};
  auto* timer = new QTimer{w};
  timer->setSingleShot(true);
  timer->setInterval(200);
  QObject::connect(timer, &QTimer::timeout, w, [this] {
    if (session)
      session->check_disk();
    watch_files();
  });
  QObject::connect(watcher, &QFileSystemWatcher::fileChanged, w, [timer](const QString&) { timer->start(); });
  QObject::connect(watcher, &QFileSystemWatcher::directoryChanged, w, [timer](const QString&) { timer->start(); });
}

void WindowImpl::choose_deck()
{
  // From the open deck's folder, else home: an app started from the
  // Finder runs in `/`, where the dialog would otherwise begin.
  const QString start = snap && snap->source ? from_path(snap->source->deck.root.parent_path()) : QDir::homePath();
  const QString root = options.choose_deck
                         ? options.choose_deck()
                         : QFileDialog::getOpenFileName(w, tr("Open a deck"), start, tr("TeX (*.tex)"));
  if (!root.isEmpty())
    w->open(root);
}

void WindowImpl::choose_deck_folder()
{
  // From the folder the open deck's folder is in, where its neighbors are.
  const QString start =
    snap && snap->source ? from_path(snap->source->deck.root.parent_path().parent_path()) : QDir::homePath();
  const QString folder = options.choose_deck_folder
                           ? options.choose_deck_folder()
                           : QFileDialog::getExistingDirectory(w, tr("Open a deck's folder"), start);
  if (!folder.isEmpty())
    w->open(folder);
}

void WindowImpl::edit_root(session::RootEdit make)
{
  if (!snap || !snap->source || !session)
    return;
  session->edit_root(std::move(make));
}

void WindowImpl::send_edit(std::expected<Change, std::string> change)
{
  if (!change)
  {
    say(library_message(change.error()), 6000);
    return;
  }
  if (!change->empty() && snap && snap->source && session)
    session->edit(snap->source->revision, std::move(*change));
}

namespace
{

/// A pane's key is Ctrl+Alt and a letter, but Ctrl+Shift on Windows. Windows
/// reports AltGr as Ctrl+Alt, and AltGr with a letter types a letter on many
/// keyboards, such as Polish ś.
QKeySequence pane_key(Qt::Key letter)
{
#ifdef Q_OS_WIN
  return QKeySequence{Qt::CTRL | Qt::SHIFT | letter};
#else
  return QKeySequence{Qt::CTRL | Qt::ALT | letter};
#endif
}

} // namespace

void WindowImpl::build_menus()
{
  build_file_menu();
  build_edit_menu();
  // Frame holds whole-frame commands and slide moves, like Keynote's Slide
  // menu. It goes after Insert and before View once Go To is in it.
  QMenu* frame_menu = build_frame_menu();
  build_insert_menu();
  QMenu* view = build_view_menu();
  w->menuBar()->insertMenu(view->menuAction(), frame_menu);
  build_go_menu(frame_menu);
  build_present_menu();
  build_window_menu();
  build_help_menu();
  fill_toolbar();
}

void WindowImpl::build_file_menu()
{
  QMenu* file = w->menuBar()->addMenu(tr("&File"));
  QAction* new_deck_action = file->addAction(tr("&New Deck…"));
  new_deck_action->setObjectName("newDeck");
  new_deck_action->setShortcut(QKeySequence::New);
  QObject::connect(new_deck_action, &QAction::triggered, w, [this] { new_deck->show(); });
  QAction* open = file->addAction(tr("&Open…"));
  open->setShortcut(QKeySequence::Open);
  QObject::connect(open, &QAction::triggered, w, [this] { choose_deck(); });
  QAction* open_folder = file->addAction(tr("Open &Folder…"));
  open_folder->setObjectName("openFolder");
  QObject::connect(open_folder, &QAction::triggered, w, [this] { choose_deck_folder(); });
  QMenu* recent_menu = file->addMenu(tr("Open &Recent"));
  recent_menu->setObjectName("recent");
  recent_part = std::make_unique<RecentPart>(*this, recent_menu);
  file->addSeparator();
  // Closes the window, as its close button does; a window has one deck.
  QAction* close_action = file->addAction(tr("&Close"));
  close_action->setObjectName("closeWindow");
  close_action->setShortcut(QKeySequence::Close);
  QObject::connect(close_action, &QAction::triggered, w, [this] { w->close(); });
  QAction* save_action = file->addAction(tr("&Save"));
  save_action->setObjectName("save");
  save_action->setShortcut(QKeySequence::Save);
  QObject::connect(save_action, &QAction::triggered, w, [this] { source_pane->save(); });
  QAction* reload = file->addAction(tr("Re&load from Disk"));
  QObject::connect(reload, &QAction::triggered, w, [this] {
    if (session)
      session->reload();
  });
  // The deck's main file in Finder, Explorer, or its folder opened.
  QAction* reveal_deck = file->addAction(reveal_label());
  reveal_deck->setObjectName("revealDeck");
  QObject::connect(reveal_deck, &QAction::triggered, w, [this] {
    if (snap && snap->source)
      reveal(snap->source->deck.root);
  });
  QObject::connect(file, &QMenu::aboutToShow, w,
                   [this, reveal_deck] { reveal_deck->setEnabled(snap && snap->source != nullptr); });
  file->addSeparator();
  // What the build on screen gives others.
  export_part->add_menu(file);
  // The programs the open deck's TeX may run.
  notice_bars->add_programs_menu(file);
  file->addSeparator();
  add_settings_and_quit(file);
}

void WindowImpl::add_settings_and_quit(QMenu* file)
{
  // On macOS Qt moves it to the application menu, as "Settings…" (⌘,).
  QAction* settings_action = file->addAction(tr("Se&ttings…"));
  settings_action->setObjectName("showSettings");
  settings_action->setMenuRole(QAction::PreferencesRole);
  settings_action->setShortcut(QKeySequence::Preferences);
  QObject::connect(settings_action, &QAction::triggered, w, [this] { settings_part->show(); });
  // On macOS Qt moves it to the application menu, as Quit (⌘Q); Windows
  // calls it Exit, with no key of its own (Alt+F4 closes the window).
  file->addSeparator();
#ifdef Q_OS_WIN
  QAction* quit = file->addAction(tr("E&xit"));
#else
  QAction* quit = file->addAction(tr("&Quit"));
#endif
  quit->setObjectName("quit");
  quit->setMenuRole(QAction::QuitRole);
  quit->setShortcut(QKeySequence::Quit);
  // Closing the window asks about unsaved edits first.
  QObject::connect(quit, &QAction::triggered, w, [this] { w->close(); });
}

void WindowImpl::build_edit_menu()
{
  // The session keeps the deck's undo history, for slide edits and pane saves
  // alike. While the pane has the keyboard, its own undo of unsaved typing
  // comes first.
  QMenu* edit = w->menuBar()->addMenu(tr("&Edit"));
  edit_menu = edit;
  undo_action = edit->addAction(tr("&Undo"));
  undo_action->setObjectName("undo");
  undo_action->setShortcut(QKeySequence::Undo);
  undo_action->setEnabled(false);
  QObject::connect(undo_action, &QAction::triggered, w, [this] {
    if (session)
      session->undo();
  });
  redo_action = edit->addAction(tr("&Redo"));
  redo_action->setObjectName("redo");
  redo_action->setShortcut(QKeySequence::Redo);
  redo_action->setEnabled(false);
  QObject::connect(redo_action, &QAction::triggered, w, [this] {
    if (session)
      session->redo();
  });
  edit->addSeparator();
  add_clipboard_actions(edit);
  edit->addSeparator();
  build_find_menu(edit);
  edit->addSeparator();
  QAction* move_up = edit->addAction(tr("Mo&ve Up"));
  move_up->setObjectName("moveUp");
  move_up->setShortcut(QKeySequence{Qt::CTRL | Qt::ALT | Qt::Key_Up});
  QObject::connect(move_up, &QAction::triggered, w, [this] { move_selected(-1); });
  QAction* move_down = edit->addAction(tr("Move &Down"));
  move_down->setObjectName("moveDown");
  move_down->setShortcut(QKeySequence{Qt::CTRL | Qt::ALT | Qt::Key_Down});
  QObject::connect(move_down, &QAction::triggered, w, [this] { move_selected(1); });
}

void WindowImpl::add_clipboard_actions(QMenu* edit)
{
  // Run by whatever has the keyboard (edit_command). Items are dimmed when
  // there is nothing to act on and lit again as the menu closes, so a stale
  // dim never blocks a key.
  std::vector<std::pair<QAction*, std::string_view>> clipboard_actions;
  auto clipboard_action = [&](const QString& text, const char* name, QKeySequence::StandardKey key,
                              std::string_view command) {
    QAction* a = edit->addAction(text);
    a->setObjectName(name);
    a->setShortcut(key);
    QObject::connect(a, &QAction::triggered, w, [this, command] { edit_command(command); });
    clipboard_actions.emplace_back(a, command);
  };
  clipboard_action(tr("Cu&t"), "cut", QKeySequence::Cut, "cut");
  clipboard_action(tr("&Copy"), "copy", QKeySequence::Copy, "copy");
  clipboard_action(tr("&Paste"), "paste", QKeySequence::Paste, "paste");
  clipboard_action(tr("Select &All"), "selectAll", QKeySequence::SelectAll, "selectAll");
  QObject::connect(edit, &QMenu::aboutToShow, w, [this, clipboard_actions] {
    for (const auto& [a, command] : clipboard_actions)
      a->setEnabled(edit_command_works(command));
  });
  QObject::connect(edit, &QMenu::aboutToHide, w, [clipboard_actions] {
    for (const auto& [a, command] : clipboard_actions)
      a->setEnabled(true);
  });
}

void WindowImpl::build_find_menu(QMenu* edit)
{
  // In the source: the frame shown, then on through its file.
  QMenu* find_menu = edit->addMenu(tr("&Find"));
  find_menu->setObjectName("findMenu");
  QAction* find_action = find_menu->addAction(tr("&Find…"));
  find_action->setObjectName("find");
  find_action->setShortcut(QKeySequence::Find);
  QObject::connect(find_action, &QAction::triggered, w, [this] { source_pane->find_bar().open(false); });
  QAction* replace_action = find_menu->addAction(tr("Find and &Replace…"));
  replace_action->setObjectName("findReplace");
#ifdef Q_OS_MACOS
  replace_action->setShortcut(QKeySequence{Qt::CTRL | Qt::ALT | Qt::Key_F});
#else
  replace_action->setShortcut(QKeySequence{Qt::CTRL | Qt::Key_H});
#endif
  QObject::connect(replace_action, &QAction::triggered, w, [this] { source_pane->find_bar().open(true); });
  QAction* find_next = find_menu->addAction(tr("Find &Next"));
  find_next->setObjectName("findNext");
  find_next->setShortcuts(QKeySequence::FindNext);
  QObject::connect(find_next, &QAction::triggered, w, [this] { source_pane->find_bar().again(true); });
  QAction* find_previous = find_menu->addAction(tr("Find Pre&vious"));
  find_previous->setObjectName("findPrevious");
  find_previous->setShortcuts(QKeySequence::FindPrevious);
  QObject::connect(find_previous, &QAction::triggered, w, [this] { source_pane->find_bar().again(false); });
}

QMenu* WindowImpl::build_frame_menu()
{
  auto* frame_menu = new QMenu{tr("F&rame"), w};
  frame_menu->setObjectName("frameMenu");
  auto* duplicate = new QAction{tr("Dupli&cate Frame"), w};
  duplicate->setObjectName("duplicateFrame");
  duplicate->setShortcut(QKeySequence{Qt::CTRL | Qt::Key_D});
  QObject::connect(duplicate, &QAction::triggered, w, [this] {
    if (const std::size_t n = selected_frame(); n > 0)
      duplicate_frame(n);
  });
  auto* remove_frame = new QAction{tr("De&lete Frame…"), w};
  remove_frame->setObjectName("deleteFrameAction");
  QObject::connect(remove_frame, &QAction::triggered, w, [this] {
    if (const std::size_t n = selected_frame(); n > 0)
      ask_delete_frame(n);
  });
  QAction* new_frame = frame_menu->addAction(tr("New &Frame"));
  new_frame->setObjectName("insertFrame");
  new_frame->setShortcut(QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_N});
  QObject::connect(new_frame, &QAction::triggered, w, [this] { insert(session::Insert::frame); });
  QAction* before = frame_menu->addAction(tr("New Frame Bef&ore"));
  before->setObjectName("insertFrameBefore");
#ifdef Q_OS_WIN
  // Not Ctrl+Alt+Shift+N there: Windows reports AltGr as Ctrl+Alt, and
  // AltGr+Shift+N types a letter on some keyboards (Polish Ń).
  before->setShortcut(QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_B});
#else
  before->setShortcut(QKeySequence{Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_N});
#endif
  QObject::connect(before, &QAction::triggered, w, [this] {
    if (const std::size_t n = selected_frame(); n > 0)
      new_frame_before(n);
    else
      new_frame_after(0);
  });
  frame_menu->addSeparator();
  frame_menu->addAction(duplicate);
  frame_menu->addAction(remove_frame);
  return frame_menu;
}

void WindowImpl::build_insert_menu()
{
  insert_menu = w->menuBar()->addMenu(tr("&Insert"));
  auto insert_action = [&](const QString& text, const char* name, session::Insert what, const QKeySequence& key = {}) {
    QAction* a = insert_menu->addAction(text);
    a->setObjectName(name);
    a->setShortcut(key);
    QObject::connect(a, &QAction::triggered, w, [this, what] { insert(what); });
  };
  insert_action(tr("List &Item"), "insertItem", session::Insert::item, QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_I});
  // A new list, named as word processors name them.
  insert_action(tr("B&ulleted List"), "insertBullets", session::Insert::bullets);
  insert_action(tr("&Numbered List"), "insertNumbers", session::Insert::numbers);
  insert_menu->addSeparator();
  //: Insert menu: a text box.
  insert_action(tr("&Text"), "insertText", session::Insert::text);
  insert_action(tr("&Block"), "insertBlock", session::Insert::block);
  insert_action(tr("&Equation"), "insertEquation", session::Insert::equation);
  insert_action(tr("&Columns"), "insertColumns", session::Insert::columns);
  insert_action(tr("T&able"), "insertTable", session::Insert::table);
  //: Insert menu: a code listing, its lines shown as written.
  insert_action(tr("C&ode"), "insertCode", session::Insert::code);
  build_shape_menu();
  insert_action(tr("I&mage…"), "insertImage", session::Insert::image);
  // Before the selected frame, named straight away in the Frames list.
  insert_menu->addSeparator();
  QAction* section = insert_menu->addAction(tr("New &Section…"));
  section->setObjectName("insertSection");
  QObject::connect(section, &QAction::triggered, w, [this] { new_section_before(selected_frame(), 1); });
  QAction* subsection = insert_menu->addAction(tr("Ne&w Subsection…"));
  subsection->setObjectName("insertSubsection");
  QObject::connect(subsection, &QAction::triggered, w, [this] { new_section_before(selected_frame(), 2); });
}

void WindowImpl::build_shape_menu()
{
  // Shapes, drawn by TikZ: the deck is given \usepackage{tikz}; changed
  // in the source for now.
  shape_menu = insert_menu->addMenu(tr("S&hape"));
  shape_menu->setObjectName("insertShape");
  auto shape_action = [&](const QString& text, const char* name, session::Insert what) {
    QAction* a = shape_menu->addAction(text);
    a->setObjectName(name);
    QObject::connect(a, &QAction::triggered, w, [this, what] { insert(what); });
  };
  shape_action(tr("&Rectangle"), "insertRectangle", session::Insert::rectangle);
  shape_action(tr("R&ounded Rectangle"), "insertRoundedRectangle", session::Insert::rounded_rectangle);
  shape_action(tr("&Circle"), "insertCircle", session::Insert::circle);
  shape_action(tr("&Arrow"), "insertArrow", session::Insert::arrow);
  shape_action(tr("&Line"), "insertLine", session::Insert::line);
  shape_menu->addSeparator();
  //: Insert ▸ Shape: three boxes joined by arrows, to start a diagram.
  shape_action(tr("&Diagram"), "insertDiagram", session::Insert::diagram);
}

QMenu* WindowImpl::build_view_menu()
{
  QMenu* view = w->menuBar()->addMenu(tr("&View"));
  const engine::WindowSettings& was = settings.window;
  show_sidebar =
    pane_toggle(view, tr("F&rames and Files"), tr("Show Frames and Files"), tr("Hide Frames and Files"), "showSidebar",
                frames_list->sidebar(), columns_split, pane_key(Qt::Key_S), !was.hide_sidebar);
  pane_toggle(view, tr("Sour&ce"), tr("Show Source"), tr("Hide Source"), "showSource", source_pane->box(), nullptr,
              pane_key(Qt::Key_C), true);
  show_problems = pane_toggle(view, tr("&Problems"), tr("Show Problems Pane"), tr("Hide Problems Pane"), "showProblems",
                              problems_part->list(), source_split, pane_key(Qt::Key_P), !was.hide_problems);
  // Format's letter is I, for inspector, because Ctrl+Alt+F is Find and
  // Replace on macOS. On Windows it is F, since Ctrl+Shift+I is List Item.
#ifdef Q_OS_WIN
  const QKeySequence format_key = pane_key(Qt::Key_F);
#else
  const QKeySequence format_key = pane_key(Qt::Key_I);
#endif
  show_format = pane_toggle(view, tr("&Format"), tr("Show Format"), tr("Hide Format"), "showFormat",
                            format_part->area(), columns_split, format_key, !was.hide_format);
  build_panes_bar();
  problems_part->set_show_action(show_problems);
  source_pane->fit_save_button();
  view->addSeparator();
  // A frame's \begin{frame} lines and \end{frame} shown locked around what
  // is edited; off, the whole frame is edited.
  QAction* lock_frame_lines = view->addAction(tr("&Lock Frame Lines"));
  lock_frame_lines->setObjectName("lockFrameLines");
  lock_frame_lines->setCheckable(true);
  lock_frame_lines->setChecked(true);
  source_pane->set_lock_action(lock_frame_lines);

  view->addSeparator();
  add_source_text_sizes(view);

  // The appearance and theme from Settings ▸ Appearance, changed at once.
  // The items are ticked from the settings each time the menu opens, since
  // Settings may have changed them.
  view->addSeparator();
  build_appearance_menu(view);
  return view;
}

QAction* WindowImpl::pane_toggle(QMenu* view, const QString& name, const QString& show, const QString& hide,
                                 const QString& object, QWidget* widget, QSplitter* split, const QKeySequence& key,
                                 bool shown)
{
  // On macOS the item says what it will do, "Hide Sidebar", as Finder and
  // Mail do; elsewhere it is the pane's name with a tick.
#ifdef Q_OS_MACOS
  constexpr bool verbs_in_menu = true;
#else
  constexpr bool verbs_in_menu = false;
#endif
  auto* a = new QAction{name, w};
  a->setObjectName(object);
  a->setCheckable(true);
  a->setChecked(shown);
  a->setProperty("showText", show);
  a->setProperty("hideText", hide);
  a->setProperty("keyText", key.toString(QKeySequence::NativeText));
  widget->setVisible(shown);
  if (split != nullptr)
    QObject::connect(a, &QAction::toggled, widget, [this, widget, split](bool on) { slide_pane(widget, split, on); });
  else
    QObject::connect(a, &QAction::toggled, widget, &QWidget::setVisible);
  if constexpr (verbs_in_menu)
  {
    QAction* item = view->addAction(shown ? hide : show);
    item->setObjectName(object + "Item");
    item->setShortcut(key);
    QObject::connect(item, &QAction::triggered, a, &QAction::toggle);
    QObject::connect(a, &QAction::toggled, item, [item, show, hide](bool on) { item->setText(on ? hide : show); });
  }
  else
  {
    a->setShortcut(key);
    view->addAction(a);
  }
  return a;
}

void WindowImpl::build_panes_bar()
{
  // The panes' buttons sit in a toolbar under the title bar, as in macOS
  // apps. They toggle like Finder's, so they are not drawn held down.
  auto* bar = new QToolBar{w};
  bar->setObjectName("panesBar");
  // On the window's ground, like the sidebars; macOS's style would draw the
  // toolbar in its own shade.
  bar->setStyleSheet("QToolBar#panesBar { border: none; background: palette(window); }");
  bar->setMovable(false);
  bar->setFloatable(false);
  bar->toggleViewAction()->setVisible(false);
  bar->setContextMenuPolicy(Qt::PreventContextMenu);
  bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
  bar->setIconSize(QSize{20, 20});
  w->addToolBar(Qt::TopToolBarArea, bar);
  // Not joined to the title bar, because then Qt's capture of the window drew
  // the toolbar, the source's top row and the tabs white in the window tests.
  bar->addWidget(pane_button(bar, show_sidebar, "sidebar.left", "sidebarButton"));
  auto* spread = new QWidget{bar};
  spread->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  spread->setObjectName("panesBarSpread");
  panes_bar = bar;
  panes_bar_spread = bar->addWidget(spread);
  bar->addWidget(pane_button(bar, show_format, "sidebar.right", "formatButton"));
}

QToolButton* WindowImpl::pane_button(QToolBar* bar, QAction* a, const QString& symbol, const QString& object)
{
  auto* b = new QToolButton{bar};
  b->setObjectName(object);
  b->setIcon(pane_icon(symbol));
  b->setProperty("symbol", symbol);
  b->setAutoRaise(true);
  b->setFocusPolicy(Qt::NoFocus);
  retip(b, a);
  QObject::connect(b, &QToolButton::clicked, a, &QAction::toggle);
  QObject::connect(a, &QAction::toggled, b, [b, a] { retip(b, a); });
  return b;
}

void WindowImpl::add_source_text_sizes(QMenu* view)
{
  // The source pane's text size, kept in the settings.
  QAction* bigger = view->addAction(tr("&Bigger Source Text"));
  bigger->setObjectName("biggerSourceText");
  bigger->setShortcuts({QKeySequence::ZoomIn, QKeySequence{Qt::CTRL | Qt::Key_Equal}});
  QObject::connect(bigger, &QAction::triggered, w, [this] { source_pane->step_font(+1); });
  QAction* smaller = view->addAction(tr("S&maller Source Text"));
  smaller->setObjectName("smallerSourceText");
  smaller->setShortcut(QKeySequence::ZoomOut);
  QObject::connect(smaller, &QAction::triggered, w, [this] { source_pane->step_font(-1); });
  QAction* usual = view->addAction(tr("Source Text at &Usual Size"));
  usual->setObjectName("usualSourceText");
  usual->setShortcut(QKeySequence{Qt::CTRL | Qt::Key_0});
  QObject::connect(usual, &QAction::triggered, w, [this] { source_pane->step_font(0); });
}

void WindowImpl::build_appearance_menu(QMenu* view)
{
  QMenu* appearance_menu = view->addMenu(tr("&Appearance"));
  appearance_menu->setObjectName("viewAppearance");
  auto* mode_group = new QActionGroup{appearance_menu};
  auto* theme_group = new QActionGroup{appearance_menu};
  //: View ▸ Appearance: light or dark as the system is.
  const QString system_mode = tr("Same as the System");
  for (const auto& [mode, text] : {std::pair{std::string{}, system_mode}, std::pair{std::string{"light"}, tr("Light")},
                                   std::pair{std::string{"dark"}, tr("Dark")}})
  {
    QAction* a = appearance_choice(appearance_menu, mode_group, text, "appearance:" + qstr(mode),
                                   [mode](engine::Settings& s) { s.appearance.mode = mode; });
    a->setData(qstr(mode));
  }
  appearance_menu->addSeparator();
  for (const PaneTheme& t : pane_themes())
  {
    // Named as Settings names it: its own name, not translated.
    QString name = QString::fromUtf8(t.name);
    if (!t.light)
      name = tr("%1 (dark only)").arg(name);
    const std::string id{t.id};
    QAction* a = appearance_choice(appearance_menu, theme_group, name, "theme:" + qstr(id),
                                   [id](engine::Settings& s) { s.appearance.theme = id; });
    a->setData(qstr(id));
  }
  QObject::connect(appearance_menu, &QMenu::aboutToShow, w, [this, mode_group, theme_group] {
    for (const auto those = mode_group->actions(); QAction* a : those)
      a->setChecked(a->data().toString() == qstr(settings.appearance.mode));
    // A theme the window does not know is its own, as pane_theme has it.
    const QString theme = qstr(pane_theme(settings.appearance.theme).id);
    for (const auto those = theme_group->actions(); QAction* a : those)
      a->setChecked(a->data().toString() == theme);
  });
}

QAction* WindowImpl::appearance_choice(QMenu* appearance_menu, QActionGroup* group, const QString& text,
                                       const QString& name, std::function<void(engine::Settings&)> set)
{
  QAction* a = appearance_menu->addAction(text);
  a->setObjectName(name);
  a->setCheckable(true);
  group->addAction(a);
  QObject::connect(a, &QAction::triggered, w, [this, set = std::move(set)] {
    engine::Settings s = settings;
    set(s);
    apply_settings(std::move(s));
  });
  return a;
}

void WindowImpl::build_go_menu(QMenu* frame_menu)
{
  frame_menu->addSeparator();
  QMenu* go = frame_menu->addMenu(tr("&Go To"));
  go->setObjectName("goTo");
  QAction* previous = go->addAction(tr("&Previous Slide"));
  previous->setShortcut(QKeySequence{Qt::ALT | Qt::Key_Up});
  previous->setObjectName("previousPage");
  QObject::connect(previous, &QAction::triggered, w, [this] {
    if (page > 1)
      show_page(page - 1, true);
  });
  QAction* next = go->addAction(tr("&Next Slide"));
  next->setShortcut(QKeySequence{Qt::ALT | Qt::Key_Down});
  next->setObjectName("nextPage");
  QObject::connect(next, &QAction::triggered, w, [this] {
    if (page < pages())
      show_page(page + 1, true);
  });
  go->addSeparator();
  QAction* previous_frame = go->addAction(tr("Previous F&rame"));
  previous_frame->setObjectName("previousFrame");
  QObject::connect(previous_frame, &QAction::triggered, w, [this] { go_frame(-1); });
  QAction* next_frame = go->addAction(tr("Next &Frame"));
  next_frame->setObjectName("nextFrame");
  QObject::connect(next_frame, &QAction::triggered, w, [this] { go_frame(1); });
  QAction* first_slide = go->addAction(tr("F&irst Slide"));
  first_slide->setObjectName("firstPage");
  QObject::connect(first_slide, &QAction::triggered, w, [this] {
    if (pages() > 0)
      show_page(1, true);
  });
  QAction* last_slide = go->addAction(tr("&Last Slide"));
  last_slide->setObjectName("lastPage");
  QObject::connect(last_slide, &QAction::triggered, w, [this] {
    if (pages() > 0)
      show_page(pages(), true);
  });
  QAction* to_slide = go->addAction(tr("&Slide…"));
  to_slide->setObjectName("goToSlide");
  to_slide->setShortcut(QKeySequence{Qt::CTRL | Qt::Key_L});
  QObject::connect(to_slide, &QAction::triggered, w, [this] { ask_slide_number(); });
  add_problem_steps(go);
  QObject::connect(go, &QMenu::aboutToShow, w,
                   [this, previous, next, previous_frame, next_frame, first_slide, last_slide, to_slide] {
                     for (QAction* a : {previous, previous_frame, first_slide})
                       a->setEnabled(page > 1);
                     for (QAction* a : {next, next_frame, last_slide})
                       a->setEnabled(page < pages());
                     to_slide->setEnabled(pages() > 1);
                   });
  QObject::connect(go, &QMenu::aboutToHide, w, [go] {
    for (const auto those = go->actions(); QAction* a : those)
      a->setEnabled(true);
  });
}

void WindowImpl::add_problem_steps(QMenu* go)
{
  go->addSeparator();
  QAction* next_problem = go->addAction(tr("Next Pro&blem"));
  next_problem->setObjectName("nextProblem");
  next_problem->setShortcut(QKeySequence{Qt::CTRL | Qt::Key_Apostrophe});
  QAction* previous_problem = go->addAction(tr("Previous Probl&em"));
  previous_problem->setObjectName("previousProblem");
  previous_problem->setShortcut(QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_Apostrophe});
  problems_part->set_go_actions(next_problem, previous_problem);
}

void WindowImpl::build_present_menu()
{
  // Presenting shows the build full screen, with a presenter view.
  QMenu* present = w->menuBar()->addMenu(tr("&Present"));
  QAction* from_start = present->addAction(tr("Start from &Beginning"));
  from_start->setObjectName("presentFromStart");
  from_start->setShortcut(QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_Return});
  QAction* from_here = present->addAction(tr("Start from &This Slide"));
  from_here->setObjectName("presentFromHere");
  from_here->setShortcut(QKeySequence{Qt::CTRL | Qt::Key_Return});
  QMenu* screens = present->addMenu(tr("Show Slides &On"));
  screens->setObjectName("presentScreens");
  // Rebuilt each time it opens: screens come and go.
  QObject::connect(screens, &QMenu::aboutToShow, w, [this, screens] { fill_screens_menu(screens); });
  present->addSeparator();
  QAction* present_refresh = present->addAction(tr("&Refresh Presentation"));
  present_refresh->setObjectName("presentRefresh");
  present_refresh->setShortcut(QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_R});
  present_part = std::make_unique<PresentPart>(*this, from_start, from_here, present_refresh);
  QAction* present_allow_editing = present->addAction(tr("Allow &Editing While Presenting"));
  present_allow_editing->setObjectName("presentAllowEditing");
  present_allow_editing->setCheckable(true);
  present_allow_editing->setChecked(settings.present.allow_editing);
  QObject::connect(present_allow_editing, &QAction::toggled, w, [this](bool on) {
    engine::Settings s = settings;
    s.present.allow_editing = on;
    apply_settings(std::move(s));
    lock_for_talk();
  });
}

void WindowImpl::fill_screens_menu(QMenu* screens)
{
  screens->clear();
  auto* group = new QActionGroup{screens};
  auto choice = [&](const QString& text, const std::string& name) {
    QAction* a = screens->addAction(text);
    a->setCheckable(true);
    a->setChecked(settings.present.screen == name);
    group->addAction(a);
    QObject::connect(a, &QAction::triggered, w, [this, name] {
      engine::Settings s = settings;
      s.present.screen = name;
      apply_settings(std::move(s));
    });
  };
  //: Present ▸ Show Slides On: whichever screen this window is not on.
  choice(tr("Another Screen than This Window's"), {});
  screens->addSeparator();
  for (const auto those = QGuiApplication::screens(); QScreen* s : those)
    choice(s->name(), s->name().toStdString());
}

void WindowImpl::build_window_menu()
{
#ifdef Q_OS_MACOS
  // Window, as every Mac app has it; one deck a window, so no list.
  QMenu* window_menu = w->menuBar()->addMenu(tr("&Window"));
  window_menu->setObjectName("windowMenu");
  QAction* minimize = window_menu->addAction(tr("&Minimize"));
  minimize->setObjectName("minimize");
  minimize->setShortcut(QKeySequence{Qt::CTRL | Qt::Key_M});
  QObject::connect(minimize, &QAction::triggered, w, [this] { w->showMinimized(); });
  QAction* zoom = window_menu->addAction(tr("&Zoom"));
  zoom->setObjectName("zoom");
  QObject::connect(zoom, &QAction::triggered, w, [this] {
    if (w->isMaximized())
      w->showNormal();
    else
      w->showMaximized();
  });
  window_menu->addSeparator();
  QAction* to_front = window_menu->addAction(tr("&Bring All to Front"));
  to_front->setObjectName("bringAllToFront");
  QObject::connect(to_front, &QAction::triggered, w, [] {
    for (const auto those = QApplication::topLevelWidgets(); QWidget* top : those)
      if (top->isVisible() && top->isWindow() && !top->isMinimized())
        top->raise();
  });
#endif
}

void WindowImpl::build_help_menu()
{
  // On macOS Qt moves About to the application menu.
  QMenu* help = w->menuBar()->addMenu(tr("&Help"));
  // The app's own documentation first, as in a Mac app's Help menu, then
  // Beamer's manual.
  QAction* help_site = help->addAction(tr("Beamer Builder &Help"));
  help_site->setObjectName("beamerBuilderHelp");
  help_site->setShortcut(QKeySequence::HelpContents);
  QObject::connect(help_site, &QAction::triggered, w, [this] { open_link(QUrl{QString::fromLatin1(docs_site_url)}); });
  help->addSeparator();
  QAction* guide = help->addAction(tr("Beamer &User Guide"));
  guide->setObjectName("beamerGuide");
  QObject::connect(guide, &QAction::triggered, w, [this] { open_beamer_guide(); });
  QAction* keys = help->addAction(tr("&Keyboard Shortcuts"));
  keys->setObjectName("keyboardShortcuts");
  QObject::connect(keys, &QAction::triggered, w, [this] { show_shortcuts(); });
  help->addSeparator();
  QAction* about = help->addAction(tr("&About Beamer Builder"));
  about->setObjectName("about");
  about->setMenuRole(QAction::AboutRole);
  QObject::connect(about, &QAction::triggered, w, [this] { show_about(); });
  QAction* licenses = help->addAction(tr("Third-Party &Licenses…"));
  licenses->setObjectName("showLicenses");
  QObject::connect(licenses, &QAction::triggered, w, [this] { show_licenses(); });
#if defined(__APPLE__)
  command_tool = std::make_unique<CommandTool>(*this, help);
#endif
}

namespace
{

/// A toolbar button's tooltip: what it does, and the key that does it.
QString tip_for(const QString& what, const QAction* a)
{
  if (a == nullptr || a->shortcut().isEmpty())
    return what;
  return QString{"%1 (%2)"}.arg(what, a->shortcut().toString(QKeySequence::NativeText));
}

/// The toolbar's glyphs are all one size, so that they stand in a line.
constexpr QSize glyph_button{30, 28};

/// Gives a button a right-click menu of other choices, with no arrow.
void with_menu(QToolButton* b, std::initializer_list<QAction*> actions)
{
  auto* menu = new QMenu{b};
  for (QAction* a : actions)
    menu->addAction(a);
  b->setContextMenuPolicy(Qt::CustomContextMenu);
  QObject::connect(b, &QWidget::customContextMenuRequested, b,
                   [b, menu](const QPoint& at) { menu->popup(b->mapToGlobal(at)); });
}

} // namespace

QAction* WindowImpl::action_named(const char* name) const { return w->findChild<QAction*>(name); }

void WindowImpl::add_to_toolbar(QWidget* widget) { panes_bar->insertWidget(panes_bar_spread, widget); }

void WindowImpl::add_toolbar_gap(int width)
{
  auto* g = new QWidget{panes_bar};
  g->setFixedWidth(width);
  add_to_toolbar(g);
}

QToolButton* WindowImpl::toolbar_button(const QString& symbol, const char* object, const QString& what, QAction* a)
{
  // A glyph, saying on hover what it does.
  auto* b = new QToolButton{panes_bar};
  b->setObjectName(object);
  b->setIcon(pane_icon(symbol));
  b->setIconSize(QSize{20, 20});
  b->setFixedSize(glyph_button);
  b->setProperty("symbol", symbol);
  b->setAutoRaise(true);
  b->setFocusPolicy(Qt::NoFocus);
  b->setToolTip(tip_for(what, a));
  if (a != nullptr)
    QObject::connect(b, &QToolButton::clicked, a, &QAction::trigger);
  return b;
}

void WindowImpl::fill_toolbar()
{
  // New Frame; its menu, New Frame Before.
  QToolButton* new_frame =
    toolbar_button("plus.rectangle", "toolNewFrame", tr("New Frame"), action_named("insertFrame"));
  with_menu(new_frame, {action_named("insertFrame"), action_named("insertFrameBefore")});
  add_to_toolbar(new_frame);
  auto* centre_spread = new QWidget{panes_bar};
  centre_spread->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  add_to_toolbar(centre_spread);
  add_slide_place_buttons();
  add_toolbar_gap(16);
  // Present from here; its menu, from the start.
  QToolButton* play =
    toolbar_button("play.fill", "toolPresent", tr("Present from This Slide"), action_named("presentFromHere"));
  with_menu(play, {action_named("presentFromStart"), action_named("presentFromHere")});
  add_to_toolbar(play);
  add_toolbar_gap(16);
  // Insert's commonest, after what is selected, as the menu does.
  add_to_toolbar(toolbar_button("textformat", "toolInsertText", tr("Insert Text"), action_named("insertText")));
  add_to_toolbar(
    toolbar_button("function", "toolInsertEquation", tr("Insert Equation"), action_named("insertEquation")));
  add_to_toolbar(toolbar_button("tablecells", "toolInsertTable", tr("Insert Table"), action_named("insertTable")));
  add_to_toolbar(toolbar_button("chevron.left.forwardslash.chevron.right", "toolInsertCode", tr("Insert Code"),
                                action_named("insertCode")));
  // Shape: its menu on a click, under it.
  QToolButton* shape = toolbar_button("square.on.circle", "toolInsertShape", tr("Insert Shape"), nullptr);
  QObject::connect(shape, &QToolButton::clicked, shape,
                   [this, shape] { shape_menu->popup(shape->mapToGlobal(QPoint{0, shape->height()})); });
  add_to_toolbar(shape);
  add_to_toolbar(toolbar_button("photo", "toolInsertImage", tr("Insert Image"), action_named("insertImage")));
  update_page_counter();
}

void WindowImpl::add_slide_place_buttons()
{
  // Where the slide shown is, and the slides either side.
  page_previous_button =
    toolbar_button("chevron.left", "toolPreviousSlide", tr("Previous Slide"), action_named("previousPage"));
  add_to_toolbar(page_previous_button);
  page_count_button = new QToolButton{panes_bar};
  page_count_button->setObjectName("toolSlideNumber");
  page_count_button->setAutoRaise(true);
  page_count_button->setFocusPolicy(Qt::NoFocus);
  page_count_button->setFixedHeight(glyph_button.height());
  page_count_button->setToolTip(tip_for(tr("Go to a slide by its number"), action_named("goToSlide")));
  QObject::connect(page_count_button, &QToolButton::clicked, w, [this] { ask_slide_number(); });
  add_to_toolbar(page_count_button);
  page_next_button = toolbar_button("chevron.right", "toolNextSlide", tr("Next Slide"), action_named("nextPage"));
  add_to_toolbar(page_next_button);
}

void WindowImpl::update_page_counter()
{
  const int n = pages();
  //: The toolbar: the slide shown, of how many.
  page_count_button->setText(n > 0 ? tr("%1 of %2").arg(page).arg(n) : QString{"–"});
  // As wide as its widest, so the buttons beside it stay put.
  page_count_button->setMinimumWidth(
    page_count_button->fontMetrics().horizontalAdvance(tr("%1 of %2").arg(std::max(n, 10)).arg(std::max(n, 10))) + 16);
  page_count_button->setEnabled(n > 1);
  page_previous_button->setEnabled(n > 0 && page > 1);
  page_next_button->setEnabled(n > 0 && page < n);
}

void WindowImpl::open_link(const QUrl& url)
{
  if (options.open_url)
    options.open_url(url);
  else
    QDesktopServices::openUrl(url);
}

void WindowImpl::open_beamer_guide()
{
  const auto open = [this](const QUrl& url) { open_link(url); };
  const auto from_ctan = [this, open] {
    open(QUrl{"https://mirrors.ctan.org/macros/latex/contrib/beamer/doc/beameruserguide.pdf"});
    say(tr("Your TeX has no copy of the Beamer User Guide: opened CTAN's."), 6000);
  };
  const auto texdoc = engine::find_program("texdoc", engine::tool_search(settings));
  if (!texdoc)
  {
    from_ctan();
    return;
  }
  // Its list, read by machine: the argument, a score, then the file.
  auto* run = new QProcess{w};
  run->setProgram(from_path(texdoc->program));
  run->setArguments({"--list", "--machine", "beamer"});
  QObject::connect(run, &QProcess::finished, w, [run, open, from_ctan](int, QProcess::ExitStatus) {
    QString best;
    for (const auto those = QString::fromUtf8(run->readAllStandardOutput()).split('\n'); const QString& line : those)
    {
      const QStringList fields = line.split('\t');
      if (fields.size() < 3 || !fields[2].endsWith(".pdf"))
        continue;
      if (fields[2].endsWith("beameruserguide.pdf"))
      {
        best = fields[2];
        break;
      }
      if (best.isEmpty())
        best = fields[2];
    }
    run->deleteLater();
    if (best.isEmpty() || !QFileInfo::exists(best))
      from_ctan();
    else
      open(QUrl::fromLocalFile(best));
  });
  QObject::connect(run, &QProcess::errorOccurred, w, [run, from_ctan](QProcess::ProcessError e) {
    if (e != QProcess::FailedToStart)
      return;
    run->deleteLater();
    from_ctan();
  });
  run->start();
}

void WindowImpl::show_shortcuts()
{
  if (raise_open(w->findChild<QDialog*>("shortcutsWindow")))
    return;
  auto* dialog = new QDialog{w};
  dialog->setObjectName("shortcutsWindow");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(tr("Keyboard Shortcuts"));
  auto* layout = new QVBoxLayout{dialog};
  layout->setContentsMargins(0, 0, 0, 0);
  auto* list = new QTreeWidget{dialog};
  list->setObjectName("shortcutsList");
  list->setColumnCount(2);
  list->setHeaderLabels({tr("Command"), tr("Keys")});
  list->setRootIsDecorated(false);
  list->setAlternatingRowColors(true);
  list->setSelectionMode(QAbstractItemView::NoSelection);
  list->setFrameShape(QFrame::NoFrame);
  layout->addWidget(list);
  // Every menu item with a key, by its place in the menus.
  const auto plain = [](QString text) {
    static const QRegularExpression mnemonic{"\\(&.\\)"};
    text.remove(mnemonic);
    text.remove('&');
    return text;
  };
  std::function<void(const QMenu*, const QString&)> walk = [&](const QMenu* menu, const QString& path) {
    for (const auto those = menu->actions(); QAction* a : those)
    {
      if (a->isSeparator() || !a->isVisible())
        continue;
      const QString here = path.isEmpty() ? plain(a->text()) : QString{"%1 ▸ %2"}.arg(path, plain(a->text()));
      if (a->menu() != nullptr)
      {
        walk(a->menu(), here);
        continue;
      }
      QStringList keys;
      for (const auto shortcuts = a->shortcuts(); const QKeySequence& k : shortcuts)
        keys << k.toString(QKeySequence::NativeText);
      if (!keys.isEmpty())
        new QTreeWidgetItem{list, {here, keys.join(", ")}};
    }
  };
  for (const auto those = w->menuBar()->actions(); QAction* top : those)
    if (top->menu() != nullptr)
      walk(top->menu(), plain(top->text()));
  list->resizeColumnToContents(0);
  dialog->resize(std::min(list->columnWidth(0) + 180, 720), 600);
  dialog->show();
}

void WindowImpl::copy_frame(std::size_t n)
{
  if (const std::string text = session::frame_text(frames, n); !text.empty())
    QGuiApplication::clipboard()->setText(qstr(text));
}

void WindowImpl::paste_frames_after(std::size_t n)
{
  if (!snap || !snap->source || n == 0)
    return;
  const QByteArray copied = QGuiApplication::clipboard()->text().toUtf8();
  make(session::paste_frames(frames, n, std::string_view{copied.constData(), static_cast<std::size_t>(copied.size())}));
}

bool WindowImpl::clipboard_has_frames() const
{
  const QString text = QGuiApplication::clipboard()->text();
  return text.contains("\\begin{frame}") || text.contains("\\frame");
}

namespace
{

/// The folder of third-party license texts: in the bundle, beside the
/// installed program, or in the source tree when run from the build folder.
QString licenses_folder()
{
  const QDir app{QCoreApplication::applicationDirPath()};
  for (const QString& candidate :
       {app.filePath("../Resources/licenses"), app.filePath("../share/beamer-builder/licenses")})
    if (QFileInfo::exists(candidate + "/README.md"))
      return QDir::cleanPath(candidate);
#ifdef DECK_SOURCE_LICENSES
  if (QFileInfo::exists(QStringLiteral(DECK_SOURCE_LICENSES "/README.md")))
    return QStringLiteral(DECK_SOURCE_LICENSES);
#endif
  return {};
}

} // namespace

void WindowImpl::show_about()
{
  auto* box = new QMessageBox{w};
  box->setObjectName("aboutBox");
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setWindowTitle(tr("About Beamer Builder"));
  box->setIconPixmap(QApplication::windowIcon().pixmap(64, 64));
  // The commit too, so two builds of one version can be told apart.
  box->setText(
    tr("<b>Beamer Builder</b> %1 (%2)")
      .arg(QApplication::applicationVersion(),
           QString::fromUtf8(deck::config::git_hash.data(), static_cast<qsizetype>(deck::config::git_hash.size()))));
  box->setInformativeText(tr("An editor for Beamer decks, whose .tex files are the deck.\n\n"
                             "Built with Qt %1 (LGPL-3.0), PDFium, OpenSSL, Glaze, Boost.Capy and "
                             "Boost.Corosio. TeX and Beamer are run as separate programs.")
                            .arg(qVersion()));
  QPushButton* licenses = box->addButton(tr("Third-Party Licenses…"), QMessageBox::ActionRole);
  licenses->setObjectName("aboutLicenses");
  box->addButton(QMessageBox::Close);
  QObject::connect(licenses, &QPushButton::clicked, w, [this] { show_licenses(); });
  box->open();
}

void WindowImpl::show_licenses()
{
  if (raise_open(w->findChild<QDialog*>("licensesDialog")))
    return;
  auto* dialog = new QDialog{w};
  dialog->setObjectName("licensesDialog");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(tr("Third-Party Licenses"));
  dialog->resize(900, 640);
  auto* column = new QVBoxLayout{dialog};
  auto* split = new QSplitter{dialog};
  auto* list = new QListWidget{split};
  list->setObjectName("licenseFiles");
  auto* text = new QTextBrowser{split};
  text->setObjectName("licenseText");
  text->setOpenExternalLinks(true);
  split->addWidget(list);
  split->addWidget(text);
  split->setStretchFactor(1, 1);
  split->setSizes({260, 640});
  column->addWidget(split, 1);
  auto* buttons = new QDialogButtonBox{QDialogButtonBox::Close, dialog};
  QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
  column->addWidget(buttons);

  list_licenses(list, text);
  QObject::connect(list, &QListWidget::currentItemChanged, dialog,
                   [text](QListWidgetItem* item, QListWidgetItem*) { show_license_text(text, item); });
  if (list->count() > 0)
    list->setCurrentRow(0);
  dialog->open();
}

void WindowImpl::list_licenses(QListWidget* list, QTextBrowser* text)
{
  const QString folder = licenses_folder();
  if (folder.isEmpty())
  {
    text->setPlainText(tr("The license texts were not found beside the program."));
    return;
  }
  // The overview first, then every text under the folder.
  auto* overview = new QListWidgetItem{tr("Overview"), list};
  overview->setData(Qt::UserRole, folder + "/README.md");
  QStringList files;
  QDirIterator it{folder, QDir::Files, QDirIterator::Subdirectories};
  while (it.hasNext())
  {
    const QString f = it.next();
    if (!f.endsWith("/README.md"))
      files << f;
  }
  files.sort();
  const QDir base{folder};
  for (const QString& f : std::as_const(files))
  {
    auto* item = new QListWidgetItem{base.relativeFilePath(f), list};
    item->setData(Qt::UserRole, f);
  }
}

void WindowImpl::show_license_text(QTextBrowser* text, QListWidgetItem* item)
{
  if (item == nullptr)
    return;
  QFile f{item->data(Qt::UserRole).toString()};
  if (!f.open(QIODevice::ReadOnly))
  {
    text->setPlainText(tr("Could not read %1").arg(f.fileName()));
    return;
  }
  const QString contents = QString::fromUtf8(f.readAll());
  if (f.fileName().endsWith(".md"))
    text->setMarkdown(contents);
  else
    text->setPlainText(contents);
}

// ======================================================================
// What arrives

void WindowImpl::begin_opening(const fs::path& root)
{
  std::error_code ec;
  opening_root = fs::absolute(root, ec).lexically_normal();
  opening_after = snap && snap->source ? snap->source->revision : 0;
  // The deck before goes at once, not left on screen while this one opens.
  const QString name = from_path(root.filename());
  slide->clear();
  slide->set_hint(tr("Opening %1…").arg(name));
  slide->set_progress(tr("Opening…"), 0, 0);
  frames_list->begin_opening(name);
  problems_part->list()->clear();
  state_label->setText(tr("Opening %1…").arg(name));
  build_bar->setRange(0, 0);
  build_bar->show();
}

void WindowImpl::on_snapshot(std::shared_ptr<const session::Snapshot> s)
{
  require(s != nullptr && QThread::currentThread() == w->thread(), "a snapshot reaches the window, on its thread");
  trace("window", "snapshot {}: {}", s->number, session::state_name(s->state));
  if (!opening_root.empty() && !ends_opening(*s))
    return;
  const std::shared_ptr<const session::Snapshot> before = std::move(snap);
  snap = std::move(s);

  // Frames come from the newest reading, and their pages from its newest
  // build or else the build on show. frame_items checks that they match.
  const session::Result* paged = snap->latest ? snap->latest.get() : snap->shown.get();
  require(paged == nullptr || paged->truth != nullptr, "a build result has its truth build");
  const bool new_reading = !before || before->source != snap->source;
  const bool new_build = !before || before->latest != snap->latest || before->shown != snap->shown;
  if (new_reading || new_build)
    read_frames(paged);
  if (new_reading)
    watch_files();
  show_new_pdf();
  source_pane->pane_follow_reading();
  if (new_reading || new_build)
  {
    // The selection stays while what it names is still there; else the
    // frame, if that is.
    if (selection && !session::selected_source(frames, *selection))
      selection = selection->frame <= frames.size()
                    ? std::optional{session::Selection{selection->frame, session::Level::frame, {}}}
                    : std::nullopt;
    show_selection(false);
  }
  if (new_reading)
  {
    select_inserted();
    select_opened_part();
    rename_inserted(); // after the selection: renaming holds the list still
  }
  show_followed_frame();
  // The settings come from the newest reading. The colors TeX resolved
  // arrive after the build, for the Theme tab's swatches.
  const bool new_colours = format_part->take_look(*snap);
  if (new_reading || new_colours)
    rebuild_format();
  note_refused_saves();
  say_save_trouble(before.get());
  notice_bars->update();
  // The pane's refused edit is sent again; any other refusal is reported.
  if (!source_pane->resend_refused() && !snap->edit_error.empty())
  {
    say(library_message(snap->edit_error), 6000);
    pending_rename.reset(); // a section refused is not there to name
  }
  close_if_saved();
  open_if_saved();
  update_status();
}

bool WindowImpl::ends_opening(const session::Snapshot& s)
{
  // Readings of the old deck are not shown. A reading of the deck asked for,
  // or none because it could not be read, ends the opening.
  if (s.source && s.source->deck.root.lexically_normal() != opening_root)
  {
    trace("window", "snapshot {} is of {}, not {}, which is opening", s.number, s.source->deck.root.string(),
          opening_root.string());
    return false;
  }
  // When the deck is opened again, its old reading is not the new one, and an
  // edit to it would be refused as made to a changed deck.
  if (s.source && s.source->revision <= opening_after)
  {
    trace("window", "snapshot {} is of the reading before (source {})", s.number, s.source->revision);
    return false;
  }
  opening_root.clear();
  // Drawn again from nothing: the window was emptied for the opening.
  snap.reset();
  pdf = nullptr;
  return true;
}

void WindowImpl::read_frames(const session::Result* paged)
{
  const std::span<const beamer::FramePages> nav =
    paged != nullptr ? std::span<const beamer::FramePages>{paged->truth->nav} : std::span<const beamer::FramePages>{};
  frames = snap->source ? session::frame_items(*snap->source, nav) : std::vector<session::FrameItem>{};
  const std::span<const beamer::FramePages> made = paged != nullptr
                                                     ? std::span<const beamer::FramePages>{paged->truth->generated_nav}
                                                     : std::span<const beamer::FramePages>{};
  generated = snap->source ? session::generated_items(*snap->source, made) : std::vector<session::FrameItem>{};
  const bool frames_paged = !frames.empty() && frames.front().pages.has_value();
  theme_pages = frames_paged && paged != nullptr ? paged->truth->other_nav : std::vector<beamer::FramePages>{};
  section_starts = paged != nullptr ? paged->truth->sections : std::vector<beamer::NavSection>{};
  frames_list->rebuild();
  problems_part->rebuild();
}

void WindowImpl::show_new_pdf()
{
  const auto shown_pdf = snap->shown ? snap->shown->pdf : nullptr;
  if (shown_pdf == pdf)
    return;
  pdf = shown_pdf;
  slide_editing->forget_words(); // until the new PDF's page is drawn
  if (!pdf)
  {
    frames_list->drop_thumbnails();
    slide->clear();
    page = 0;
    return;
  }
  // The slide stays where it was if it still exists.
  page = std::clamp(page, 1, std::max(1, pages()));
  // With nothing selected yet, as when a deck has just opened, the shown
  // frame is selected so that the sidebar shows its settings.
  if (!selection)
    if (const std::size_t f = frame_of(page); f > 0)
      select(session::Selection{f, session::Level::frame, {}}, false);
  request_slide();
  frames_list->request_thumbnails(pdf);
  frames_list->select_in_trees();
  if (!source_pane->narrowed())
    source_pane->load_pane_frame(frame_of(page));
}

void WindowImpl::select_inserted()
{
  // Once read back, what an insertion made is selected, and a new frame is
  // shown as soon as it has slides.
  if (!pending_select || !snap->source || snap->source->revision <= pending_select->first)
    return;
  const session::Selection made = pending_select->second;
  pending_select.reset();
  if (!pane_modified())
    source_pane->load_pane_frame(made.frame);
  select(made, true);
  if (made.frame != frame_of(page))
    follow_frame = made.frame;
}

void WindowImpl::select_opened_part()
{
  // When the user opened a file of the deck, its first frame is selected and
  // shown once the deck is read.
  if (!pending_part || !snap->source)
    return;
  std::error_code ec;
  const fs::path wanted = fs::weakly_canonical(*pending_part, ec);
  pending_part.reset();
  for (std::size_t n = 1; n <= frames.size(); ++n)
  {
    const beamer::OutlineEntry* e = frames[n - 1].entry;
    if (e == nullptr || e->file == nullptr || fs::weakly_canonical(*e->file, ec) != wanted)
      continue;
    if (!pane_modified())
      source_pane->load_pane_frame(n);
    select(session::Selection{n, session::Level::frame, {}}, true);
    follow_frame = n;
    break;
  }
}

void WindowImpl::show_followed_frame()
{
  if (follow_frame != 0)
    if (const session::FrameItem* f = frame_item(follow_frame); f != nullptr && f->pages)
    {
      follow_frame = 0;
      show_page(f->pages->first, false);
    }
}

void WindowImpl::note_refused_saves()
{
  // A failed write, such as to a full disk, is reported until the file is
  // saved. The session tries again.
  if (!save_failed.first.empty() && !std::ranges::contains(snap->unsaved, save_failed.first))
    save_failed = {};
  for (const session::Refusal& r : snap->refused)
  {
    if (r.why.reason == engine::SaveRefused::Reason::failed)
    {
      // Named in the status line by its name alone: the path is long.
      QString why = library_message(r.why.message);
      if (const QString path = from_path(r.file) + ": "; why.startsWith(path))
        why = why.mid(path.size());
      save_failed = {r.file, why};
    }
    else if (const auto& pane = source_pane->narrowed(); pane && r.file == pane->file)
    {
      source_pane->show_conflict(library_message(r.why.message));
    }
  }
}

void WindowImpl::say_save_trouble(const session::Snapshot* before)
{
  // Unsaved edits to a file someone else changed: the session holds them
  // back until the user chooses.
  for (const fs::path& c : snap->conflicts)
  {
    const bool known = before != nullptr && std::ranges::contains(before->conflicts, c);
    if (known)
      continue;
    if (const auto& pane = source_pane->narrowed(); pane && c == pane->file)
      source_pane->show_conflict(tr("%1 changed on disk while it had unsaved edits.").arg(from_path(c.filename())));
    else
      say(tr("%1 changed on disk; your unsaved edits to it are kept, not saved.").arg(from_path(c.filename())), 0);
  }
  // A save that could not be written keeps the edits unsaved and tells the
  // user.
  for (const session::Refusal& r : snap->refused)
    if (r.why.reason == engine::SaveRefused::Reason::failed)
      //: %1 is the file; %2 why the system would not write it.
      say(tr("%1 could not be saved: %2").arg(from_path(r.file.filename()), library_message(r.why.message)), 0);
}

void WindowImpl::close_if_saved()
{
  // Close once the save is written. If it fails, a later save does not close
  // the window either.
  if (!close_when_saved)
    return;
  if (!snap->conflicts.empty() || !snap->edit_error.empty() || !snap->refused.empty())
    close_when_saved = false;
  else if (!pane_modified() && snap->unsaved.empty() && !source_pane->sending())
    QTimer::singleShot(0, w, [this] {
      if (close_when_saved)
        w->close();
    });
}

void WindowImpl::open_if_saved()
{
  // Open once the save is written. If it fails, that is reported and the deck
  // with the edits stays open.
  if (!open_when_saved)
    return;
  if (!snap->conflicts.empty() || !snap->edit_error.empty() || !snap->refused.empty())
  {
    //: %1 is the deck asked for; the one open has edits that could not be
    //: saved.
    say(tr("%1 was not opened: the edits here are not saved.").arg(QFileInfo{*open_when_saved}.fileName()), 0);
    open_when_saved.reset();
  }
  else if (!pane_modified() && snap->unsaved.empty() && !source_pane->sending())
    QTimer::singleShot(0, w, [this] {
      if (auto chosen = std::exchange(open_when_saved, std::nullopt))
        w->open(*chosen);
    });
}

void WindowImpl::on_rendered(const pdf::RenderJob& job, const pdf::Image& image)
{
  if (job.slot >= export_slot)
  {
    export_part->on_rendered(job, image);
    return;
  }
  if (job.slot >= import_slot && job.slot < import_slot + import_pages_wanted)
  {
    look_import->page_drawn(job.slot - import_slot, job.pdf, image);
    return;
  }
  if (job.slot >= tile_slot && job.slot < tile_slot + theme_previews->grid_themes.size())
  {
    theme_previews->tile_drawn(job.slot - tile_slot, job.pdf, image);
    return;
  }
  if (job.slot == preview_slot || job.slot == preview_slot + 1)
  {
    theme_previews->preview_drawn(job.page, job.pdf, image);
    return;
  }
  if (job.slot >= present_slot && job.slot < present_slot + present_slots)
  {
    present_part->on_rendered(job, image);
    return;
  }
  if (job.pdf != pdf || image.pixels.empty())
    return;
  const qreal ratio = slide->devicePixelRatioF();
  if (job.slot == slide_slot)
  {
    if (job.page + 1 != page)
      return;
    slide->set_image(to_qimage(image, ratio), image.page);
    slide->setProperty("page", page);
    // Its size, words and anchors, for what is clicked and edited on it.
    slide_editing->page_drawn(image);
    // The first image tells the page's shape; draw it again to fit.
    const int wanted = slide->wanted_width(image.page);
    if (wanted > 0 && std::abs(wanted - image.width) > 1)
      request_slide();
    return;
  }
  // The rest are the frames list's thumbnails (thumb_slot and on).
  frames_list->thumbnail_drawn(job.page + 1, image);
}

// ======================================================================
// Showing

void WindowImpl::on_progress(const Progress& p)
{
  if (!opening_root.empty() || !snap || snap->state != session::State::building || !snap->source ||
      snap->source->revision != p.revision)
    return;
  build_progress = p;
  update_status();
}

QString WindowImpl::building_text()
{
  // The status bar's text, a shorter one for the pill on the slide, and the
  // bar's maximum, where 0 means busy.
  QString text = tr("Building…");
  QString brief = tr("Building…");
  int value = 0;
  int maximum = 0;
  const bool ours = build_progress && snap && snap->source && build_progress->revision == snap->source->revision;
  // Nothing yet from this build: busy, for as long as it takes.
  if (ours)
  {
    const engine::BuildProgress& at = build_progress->at;
    const bool again = at.run > 1;
    // Against the last build's pages; past them, or with none, the page
    // alone.
    const int total = pages();
    const bool counted = total > 0 && at.pages <= total;
    if (!at.bibliography.empty())
    {
      text = again ? tr("Building… pass %1, running %2").arg(at.run).arg(qstr(at.bibliography))
                   : tr("Building… running %1").arg(qstr(at.bibliography));
      brief = tr("Running %1…").arg(qstr(at.bibliography));
    }
    else if (at.pages == 0)
    {
      text = again ? tr("Building… pass %1").arg(at.run) : tr("Building…");
      brief = again ? tr("Building… (pass %1)").arg(at.run) : tr("Building…");
      if (counted)
        maximum = total;
    }
    else if (counted)
    {
      text = again ? tr("Building… pass %1, page %2 of %3").arg(at.run).arg(at.pages).arg(total)
                   : tr("Building… page %1 of %2").arg(at.pages).arg(total);
      brief = again ? tr("Building… %1 / %2 (pass %3)").arg(at.pages).arg(total).arg(at.run)
                    : tr("Building… %1 / %2").arg(at.pages).arg(total);
      value = at.pages;
      maximum = total;
    }
    else
    {
      text = again ? tr("Building… pass %1, page %2").arg(at.run).arg(at.pages) : tr("Building… page %1").arg(at.pages);
      brief =
        again ? tr("Building… page %1 (pass %2)").arg(at.pages).arg(at.run) : tr("Building… page %1").arg(at.pages);
    }
  }
  build_bar->setRange(0, maximum);
  build_bar->setValue(value);
  build_bar->show();
  slide->set_progress(brief, value, maximum);
  return text;
}

void WindowImpl::update_status()
{
  if (!snap || !opening_root.empty())
    return;
  slide->setProperty("locatable", slide_editing->clicks_located());
  if (snap->state != session::State::building)
  {
    build_progress.reset();
    build_bar->hide();
    slide->clear_progress();
  }
  using session::State;
  QString text = state_text();
  const std::size_t errors = snap->latest ? snap->latest->truth->errors() : 0;
  // More said after a dot between, each a phrase of its own.
  if (snap->shown && snap->shown->earlier && snap->state == State::building)
    text += QString{" · "} + tr("showing the slides from last time");
  if (snap->shown && snap->shown->truth->reused && !snap->shown->earlier && snap->state == State::ready)
    text += QString{" · "} + tr("unchanged since the last build");
  if (errors > 0)
    text += QString{" · "} + tr("%n error(s)", nullptr, static_cast<int>(errors));
  const bool unsaved = pane_modified() || !snap->unsaved.empty();
  if (unsaved)
    text += QString{" · "} + tr("unsaved changes");
  if (!save_failed.first.empty())
    text +=
      QString{" · "} + tr("could not save %1: %2").arg(from_path(save_failed.first.filename()), save_failed.second);
  state_label->setText(text);
  w->setWindowModified(unsaved);
  undo_action->setEnabled(snap->can_undo);
  redo_action->setEnabled(snap->can_redo);
  update_hints();
}

QString WindowImpl::state_text()
{
  using session::State;
  switch (snap->state)
  {
    case State::closed:
      return snap->error.empty() ? tr("No deck open") : library_message(snap->error);
    case State::building:
      return building_text();
    case State::locating:
      return tr("Built, %n slide(s); locating…", nullptr, pages());
    case State::ready:
      if (snap->shown && (!snap->shown->locator || !snap->shown->locator->unusable.empty()))
        return tr("Ready, %n slide(s); clicks cannot be located: %1", nullptr, pages())
          .arg(!snap->shown->locator ? library_message(snap->shown->locator_error)
                                     : qstr(snap->shown->locator->unusable));
      return tr("Ready, %n slide(s)", nullptr, pages());
    case State::waiting:
      return tr("Waiting for fonts to download");
    case State::failed:
      if (snap->error.empty())
        return snap->shown ? tr("Build failed; showing the last good build") : tr("Build failed");
      return snap->shown ? tr("Build failed: %1; showing the last good build").arg(library_message(snap->error))
                         : tr("Build failed: %1").arg(library_message(snap->error));
  }
  return {};
}

void WindowImpl::update_hints()
{
  using session::State;
  const bool open = snap && snap->source;
  const State state = snap ? snap->state : State::closed;
  const QString how_to_open =
    tr("Drag a deck's folder here, or click to choose any of its .tex files, or File ▸ Open… (%1)")
      .arg(QKeySequence{QKeySequence::Open}.toString(QKeySequence::NativeText));

  frames_list->update_hints(open);
  welcome->setVisible(!open);
  if (!open)
    place_welcome();
  if (!open)
  {
    // Any empty pane, clicked, opens a deck.
    const QString why = snap && !snap->error.empty() ? library_message(snap->error) : tr("No deck open");
    slide->set_hint(QString{"%1\n\n%2"}.arg(why, how_to_open), true);
    problems_part->set_hint(tr("TeX errors and warnings appear here"));
  }
  else
  {
    if (state == State::building)
      slide->set_hint(tr("Building…"));
    else if (state == State::failed)
      slide->set_hint(tr("The build failed, and there is no earlier build to show.\n\nSee the problems "
                         "list, bottom right."));
    else
      slide->set_hint(tr("Drawing…"));
    problems_part->set_hint(snap->latest ? tr("No problems") : tr("TeX errors and warnings appear here"));
  }

  update_page_counter();
  source_pane->show_hints(open);
}

namespace
{

/// Shows or hides `sliding_pane` at once. `donor` is its neighbor toward the
/// middle.
void put_pane_at_once(QWidget* sliding_pane, QSplitter* pane_split, bool show, int least, int index, int donor)
{
  sliding_pane->setMinimumWidth(least);
  sliding_pane->setVisible(show);
  // The splitter gives a pane shown with no width nothing when its neighbor
  // is under its least width, so the pane takes what the neighbor can spare,
  // up to its open width.
  if (show)
  {
    QList<int> sizes = pane_split->sizes();
    if (QWidget* beside = pane_split->widget(donor); sizes[index] <= 0 && beside != nullptr)
    {
      const int spare = sizes[donor] - beside->minimumSizeHint().width();
      const int width = std::min(std::max(sliding_pane->property("openWidth").toInt(), least), spare);
      if (width > 0)
      {
        sizes[index] = width;
        sizes[donor] -= width;
        pane_split->setSizes(sizes);
      }
    }
  }
}

/// Slides `sliding_pane` in or out with `sliding`, made now if null.
void animate_pane(QVariantAnimation* sliding, QWidget* sliding_pane, QSplitter* pane_split, bool show, int least,
                  int index, int donor)
{
  auto put = [pane_split, index, donor](int width) {
    QList<int> sizes = pane_split->sizes();
    const int change = width - sizes[index];
    sizes[index] += change;
    sizes[donor] -= change;
    pane_split->setSizes(sizes);
  };
  sliding_pane->setMinimumWidth(1);
  int from = sliding_pane->isVisible() ? pane_split->sizes().at(index) : 0;
  int to = 1;
  if (show)
  {
    to = std::max(sliding_pane->property("openWidth").toInt(), std::max(least, 1));
    if (!sliding_pane->isVisible())
    {
      sliding_pane->setVisible(true);
      put(1);
      from = 1;
    }
  }
  else if (from > least)
  {
    sliding_pane->setProperty("openWidth", from);
  }
  if (sliding == nullptr)
  {
    sliding = new QVariantAnimation{sliding_pane};
    sliding->setObjectName("paneSlide");
  }
  sliding->setDuration(220);
  sliding->setEasingCurve(QEasingCurve::OutCubic);
  sliding->setStartValue(std::max(from, 1));
  sliding->setEndValue(to);
  QObject::connect(sliding, &QVariantAnimation::valueChanged, pane_split, [put](const QVariant& v) { put(v.toInt()); });
  QObject::connect(sliding, &QVariantAnimation::finished, sliding_pane, [sliding_pane, show, least] {
    if (!show)
      sliding_pane->setVisible(false);
    sliding_pane->setMinimumWidth(least);
  });
  sliding->start();
}

/// Where to draw symbol `img` so that its ink, not its square, is centered.
/// macOS draws some symbols off center, which put the Shape button out of line.
QPointF ink_centred(const QImage& img, qreal ratio)
{
  int ink_top = img.height();
  int ink_bottom = -1;
  int ink_left = img.width();
  int ink_right = -1;
  for (int y = 0; y < img.height(); ++y)
    for (int x = 0; x < img.width(); ++x)
      if (qAlpha(img.pixel(x, y)) > 60)
      {
        ink_top = std::min(ink_top, y);
        ink_bottom = std::max(ink_bottom, y);
        ink_left = std::min(ink_left, x);
        ink_right = std::max(ink_right, x);
      }
  QPointF at{0, 0};
  if (ink_bottom >= 0)
    at =
      QPointF{(img.width() - 1 - ink_left - ink_right) / 2.0, (img.height() - 1 - ink_top - ink_bottom) / 2.0} / ratio;
  return at;
}

/// Draws macOS's symbol `own` in `ink`.
void draw_own_symbol(QPainter& p, const QIcon& own, QSize size, qreal ratio, const QColor& ink)
{
  QImage img = own.pixmap(size, ratio).toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
  // Drawn in the text's color, light or dark.
  QPainter tint{&img};
  tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
  tint.fillRect(img.rect(), ink);
  tint.end();
  img.setDevicePixelRatio(ratio);
  p.drawImage(ink_centred(img, ratio), img);
}

/// Letters for a symbol with no drawn shape, such as T for text, fx for an
/// equation and </> for code.
void draw_letters(QPainter& p, const QString& symbol, QFont font)
{
  const bool code = symbol == "chevron.left.forwardslash.chevron.right";
  font.setPixelSize(symbol == "textformat" ? 14 : code ? 11 : 12);
  font.setBold(symbol == "textformat" || code);
  font.setItalic(symbol == "function");
  p.setFont(font);
  p.drawText(QRectF{0, 0, 20, 20}, Qt::AlignCenter, symbol == "function" ? "fx" : code ? "</>" : "T");
}

/// Draws `symbol` 20 points square where macOS has no symbol for it.
void draw_symbol(QPainter& p, const QString& symbol, const QColor& ink, const QFont& font)
{
  p.setPen(QPen{ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
  p.setBrush(Qt::NoBrush);
  const QRectF box{2.5, 4.5, 15, 11};
  if (symbol == "sidebar.left" || symbol == "sidebar.right")
  {
    // A window with its side.
    p.drawRoundedRect(box, 2, 2);
    const qreal x = symbol == "sidebar.left" ? 7.5 : 12.5;
    p.drawLine(QPointF{x, box.top()}, QPointF{x, box.bottom()});
  }
  else if (symbol == "plus.rectangle")
  {
    p.drawRoundedRect(box, 2, 2);
    p.drawLine(QPointF{10, 7.5}, QPointF{10, 12.5});
    p.drawLine(QPointF{7.5, 10}, QPointF{12.5, 10});
  }
  else if (symbol == "chevron.left" || symbol == "chevron.right")
  {
    const qreal tip = symbol == "chevron.left" ? 7 : 13;
    const qreal back = symbol == "chevron.left" ? 12.5 : 7.5;
    p.drawPolyline(QPolygonF{QPointF{back, 4.5}, QPointF{tip, 10}, QPointF{back, 15.5}});
  }
  else if (symbol == "play.fill")
  {
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    p.drawPolygon(QPolygonF{QPointF{6, 4}, QPointF{16, 10}, QPointF{6, 16}});
  }
  else if (symbol == "tablecells")
  {
    p.drawRect(box);
    for (const qreal x : {7.5, 12.5})
      p.drawLine(QPointF{x, box.top()}, QPointF{x, box.bottom()});
    for (const qreal y : {8.2, 11.8})
      p.drawLine(QPointF{box.left(), y}, QPointF{box.right(), y});
  }
  else if (symbol == "square.on.circle")
  {
    p.drawEllipse(QRectF{2.5, 7.5, 9, 9});
    p.drawRect(QRectF{8.5, 3.5, 9, 9});
  }
  else if (symbol == "photo")
  {
    p.drawRoundedRect(box, 2, 2);
    p.drawPolyline(QPolygonF{QPointF{4, 14}, QPointF{8, 9.5}, QPointF{11, 12.5}, QPointF{13, 10.5}, QPointF{16, 14}});
    p.drawEllipse(QPointF{13, 7.5}, 1.2, 1.2);
  }
  else
  {
    draw_letters(p, symbol, font);
  }
}

} // namespace

void WindowImpl::slide_pane(QWidget* sliding_pane, QSplitter* pane_split, bool show)
{
  // The pane's one animation, made the first time. A slide under way stops
  // where it is, and its steps go nowhere.
  auto* sliding = sliding_pane->findChild<QVariantAnimation*>("paneSlide", Qt::FindDirectChildrenOnly);
  if (sliding != nullptr)
  {
    QObject::disconnect(sliding, nullptr, nullptr, nullptr);
    sliding->stop();
  }
  // The sliding_pane's own least width, held while it slides below it.
  if (!sliding_pane->property("leastWidth").isValid())
    sliding_pane->setProperty("leastWidth", sliding_pane->minimumWidth());
  const int least = sliding_pane->property("leastWidth").toInt();
  const int index = pane_split->indexOf(sliding_pane);
  // The neighbor toward the window's middle: the center column, or the
  // source beside the problems.
  const int donor = pane_split->count() == 2 ? 1 - index : 1;
  if (!w->isVisible() || !settings.window.slide_panes || qEnvironmentVariableIsSet("DECK_APP_NO_SLIDING"))
    put_pane_at_once(sliding_pane, pane_split, show, least, index, donor);
  else
    animate_pane(sliding, sliding_pane, pane_split, show, least, index, donor);
}

QIcon WindowImpl::pane_icon(const QString& symbol) const
{
  const qreal ratio = w->devicePixelRatioF();
  const QSize size{20, 20};
  QPixmap pix{size * ratio};
  pix.setDevicePixelRatio(ratio);
  pix.fill(Qt::transparent);
  QPainter p{&pix};
  p.setRenderHint(QPainter::Antialiasing);
  const QColor ink = w->palette().color(QPalette::WindowText);
  // macOS's symbols by name; an unknown name is null. Other platforms' icon
  // themes use other names.
  const QIcon own = QGuiApplication::platformName() == "cocoa" ? QIcon::fromTheme(symbol) : QIcon{};
  if (!own.isNull())
    draw_own_symbol(p, own, size, ratio, ink);
  else
    draw_symbol(p, symbol, ink, w->font()); // elsewhere, drawn
  p.end();
  return QIcon{pix};
}

void WindowImpl::watch_files()
{
  if (const QStringList old = watcher->files() + watcher->directories(); !old.isEmpty())
    watcher->removePaths(old);
  if (!snap || !snap->source)
    return;
  QStringList paths;
  std::set<fs::path> folders;
  for (const auto& [path, file] : snap->source->deck.files)
  {
    paths << from_path(path);
    folders.insert(path.parent_path());
  }
  for (const fs::path& f : folders)
    paths << from_path(f);
  watcher->addPaths(paths);
}

void WindowImpl::request_slide()
{
  if (!pdf || page < 1 || !renderer)
    return;
  const pdf::Size& page_size = slide_editing->page_size();
  int width = page_size.width > 0 ? slide->wanted_width(page_size)
                                  : static_cast<int>(slide->width() * slide->devicePixelRatioF());
  width = std::max(width, 16);
  renderer->request({slide_slot, pdf, page - 1, width, true});
}

void WindowImpl::show_page(int p, bool move_pane)
{
  if (pages() == 0)
    return;
  // Moving on commits what was typed on the slide.
  slide_editing->end_in_place();
  page = std::clamp(p, 1, pages());
  update_page_counter();
  // Another slide of the selected frame keeps the selection; another
  // frame's is selected whole.
  const std::size_t frame = frame_of(page);
  if (!selection || selection->frame != frame)
    select(frame > 0 ? std::optional{session::Selection{frame, session::Level::frame, {}}} : std::nullopt, false);
  else
    show_selection(false);
  request_slide();
  frames_list->select_in_trees();
  if (move_pane)
  {
    // On a slide a section hook made, the pane shows the hook, not the
    // previous frame.
    const session::FrameItem* g = frame == 0 ? session::generated_at(generated, page) : nullptr;
    // A page of the theme's own, as the build lists it. While the build has
    // not caught up with changed frames, the pane stays as it is.
    const bool themes = std::ranges::any_of(
      theme_pages, [this](const beamer::FramePages& t) { return t.first <= page && page <= t.last; });
    if (g != nullptr && g->entry->file != nullptr)
      show_hook_in_pane(*g);
    else if (frame == 0 && themes)
      show_theme_page();
    else
      source_pane->load_pane_frame(frame);
  }
}

void WindowImpl::show_theme_page()
{
  if (pane_modified() || !snap || !snap->source)
    return;
  const beamer::OutlineEntry* section = session::section_at(*snap->source, frames, page);
  if (section == nullptr || section->file == nullptr)
  {
    // A title page or the like has no source of its own, and the pane says
    // so and whose it is.
    slide->setProperty("located", QString{});
    const session::FormatTarget t = session::format_target(*snap->source, frames, std::nullopt);
    const std::string theme =
      t.at.root_tree != nullptr ? beamer::theme_of(t.at.root_bytes, *t.at.root_tree, "usetheme").value_or("") : "";
    source_pane->show_note(
      theme.empty()
        ? tr("Made by the theme, not written in the deck: there is nothing here to edit.")
        : tr("Made by the %1 theme, not written in the deck: there is nothing here to edit.").arg(theme_label(theme)));
    w->statusBar()->clearMessage();
    update_status();
    return;
  }
  slide->setProperty("located",
                     QString{"%1:%2"}.arg(from_path(section->file->filename()), QString::number(section->line)));
  source_pane->load_pane_file(*section->file);
  source_pane->pane_select(*section->file, section->span);
  say(tr("Made by the theme where \\%1 begins; its title is written here.").arg(qstr(section->command)), 5000);
}

void WindowImpl::show_hook_in_pane(const session::FrameItem& g)
{
  slide->setProperty("located",
                     QString{"%1:%2"}.arg(from_path(g.entry->file->filename()), QString::number(g.entry->line)));
  source_pane->show_hook(*g.entry->file, g.entry->span);
  say(tr("Made by \\%1 for each section; edit it there.").arg(qstr(g.entry->command)), 5000);
}

void WindowImpl::go_frame(int direction)
{
  if (pages() == 0)
    return;
  // Every frame's pages, and those made outside the frames.
  std::vector<beamer::FramePages> units{theme_pages.begin(), theme_pages.end()};
  for (const std::vector<session::FrameItem>* list : {&frames, &generated})
    for (const session::FrameItem& f : *list)
      if (f.pages)
        units.push_back(*f.pages);
  if (units.empty())
  {
    // Pages not yet matched to frames go a slide at a time.
    show_page(std::clamp(page + direction, 1, pages()), true);
    return;
  }
  beamer::FramePages here{page, page};
  for (const beamer::FramePages& u : units)
    if (u.first <= page && page <= u.last)
      here = u;
  int to = 0;
  for (const beamer::FramePages& u : units)
  {
    if (direction > 0 && u.first > here.last && (to == 0 || u.first < to))
      to = u.first;
    if (direction < 0 && u.last < here.first && u.first > to)
      to = u.first;
  }
  if (to > 0)
    show_page(to, true);
}

void WindowImpl::ask_slide_number()
{
  if (pages() < 2)
    return;
  if (goto_box == nullptr)
  {
    // "Go to slide [  ] of 12", on the slide near its foot.
    goto_box = new QFrame{slide};
    goto_box->setObjectName("goToSlideBox");
    goto_box->setFrameShape(QFrame::StyledPanel);
    goto_box->setAutoFillBackground(true);
    auto* row = new QHBoxLayout{goto_box};
    row->setContentsMargins(8, 4, 8, 4);
    //: Frame ▸ Go To ▸ Slide…: before the field for the slide's number.
    auto* label = new QLabel{tr("Go to slide"), goto_box};
    goto_field = new QLineEdit{goto_box};
    goto_field->setObjectName("goToSlideField");
    goto_field->setAlignment(Qt::AlignCenter);
    goto_range = new QIntValidator{goto_field};
    goto_field->setValidator(goto_range);
    goto_of = new QLabel{goto_box};
    goto_of->setObjectName("goToSlideOf");
    row->addWidget(label);
    row->addWidget(goto_field);
    row->addWidget(goto_of);
    auto leave = [this] {
      goto_box->hide();
      slide->setFocus(Qt::OtherFocusReason);
    };
    QObject::connect(goto_field, &QLineEdit::returnPressed, w, [this, leave] {
      bool ok = false;
      const int n = goto_field->text().toInt(&ok);
      leave();
      if (ok)
        show_page(n, true);
    });
    QObject::connect(goto_field, &QLineEdit::editingFinished, w, [this] { goto_box->hide(); });
    auto* esc = new QAction{goto_field};
    esc->setShortcut(QKeySequence{Qt::Key_Escape});
    esc->setShortcutContext(Qt::WidgetShortcut);
    goto_field->addAction(esc);
    QObject::connect(esc, &QAction::triggered, w, leave);
  }
  goto_range->setRange(1, pages());
  //: Frame ▸ Go To ▸ Slide…: after the field, how many slides there are.
  goto_of->setText(tr("of %1").arg(pages()));
  goto_field->setText(QString::number(page));
  goto_field->setFixedWidth(goto_field->fontMetrics().horizontalAdvance(QString::number(pages())) + 28);
  goto_box->adjustSize();
  const QSize size = goto_box->sizeHint();
  goto_box->setGeometry((slide->width() - size.width()) / 2, slide->height() - size.height() - 16, size.width(),
                        size.height());
  goto_box->show();
  goto_box->raise();
  goto_field->setFocus(Qt::ShortcutFocusReason);
  goto_field->selectAll();
}

bool WindowImpl::edit_command_works(std::string_view command) const
{
  QWidget* f = QApplication::focusWidget();
  if (f == nullptr)
    return false;
  if (QListWidget* problems = problems_part->list(); f == problems)
    return command == "copy" && problems->currentItem() != nullptr;
  if (f == frames_list->frames_tree())
    return selected_frame() > 0 && (command == "copy" || (command == "paste" && clipboard_has_frames()));
  // Cut removes only a block written in the frame; a title, say, is copied
  // but stays.
  if (f == slide)
    return selection && (command == "copy" || (command == "cut" && session::written_block(frames, *selection)));
  const auto text_works = [&](bool read_only, bool selected, bool can_paste) {
    if (command == "cut")
      return !read_only && selected;
    if (command == "copy")
      return selected;
    if (command == "paste")
      return !read_only && can_paste;
    return true;
  };
  if (const auto* line = qobject_cast<const QLineEdit*>(f))
    return text_works(line->isReadOnly(), line->hasSelectedText(), true);
  if (const auto* plain = qobject_cast<const QPlainTextEdit*>(f))
    return text_works(plain->isReadOnly(), plain->textCursor().hasSelection(), plain->canPaste());
  if (const auto* rich = qobject_cast<const QTextEdit*>(f))
    return text_works(rich->isReadOnly(), rich->textCursor().hasSelection(), rich->canPaste());
  return false;
}

void WindowImpl::edit_command(std::string_view command)
{
  QWidget* f = QApplication::focusWidget();
  if (f == nullptr)
    return;
  if (QListWidget* problems = problems_part->list(); f == problems)
  {
    if (command == "copy" && problems->currentItem() != nullptr)
      QGuiApplication::clipboard()->setText(problems->currentItem()->text());
    return;
  }
  if (f == frames_list->frames_tree())
  {
    // The frame selected, as its source; frames pasted after it.
    if (command == "copy")
      copy_frame(selected_frame());
    else if (command == "paste")
      paste_frames_after(selected_frame());
    return;
  }
  if (f == slide)
  {
    // The item selected, as LaTeX; cut, then deleted from the frame.
    if (!selection || (command != "copy" && command != "cut"))
      return;
    if (command == "cut" && !session::written_block(frames, *selection))
      return;
    slide_editing->copy_selected_source();
    if (command == "cut")
      slide_editing->delete_on_slide();
    return;
  }
  const QByteArray method{command.data(), static_cast<qsizetype>(command.size())};
  if (f->metaObject()->indexOfMethod(method + "()") >= 0)
    QMetaObject::invokeMethod(f, method.constData());
}

WindowImpl::Unsaved WindowImpl::settle_unsaved(const QString& doing, bool again)
{
  if (!pane_modified() && !(snap && !snap->unsaved.empty()))
    return Unsaved::none;
  // With autosave on, save now and go on once written; ask only when a second
  // try finds the edits still unsaved.
  if (settings.editing.autosave_seconds > 0 && !again)
  {
    source_pane->save();
    say(doing, 0);
    return Unsaved::saving;
  }
  const QString name = snap && snap->source ? from_path(snap->source->deck.root.filename()) : QString{};
  int answer = QMessageBox::Cancel;
  if (options.confirm_close)
  {
    answer = options.confirm_close(name);
  }
  else
  {
    QMessageBox box{w};
    box.setIcon(QMessageBox::Warning);
    box.setText(tr("Do you want to save the changes made to “%1”?").arg(name));
    box.setInformativeText(tr("Your changes will be lost if you don't save them."));
    box.setStandardButtons(QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Save);
    answer = box.exec();
  }
  if (answer == QMessageBox::Save)
  {
    source_pane->save();
    say(doing, 0);
    return Unsaved::saving;
  }
  return answer == QMessageBox::Discard ? Unsaved::discard : Unsaved::cancel;
}

bool WindowImpl::may_close()
{
  const Unsaved u = settle_unsaved(tr("Saving, then closing…"), close_when_saved);
  close_when_saved = u == Unsaved::saving;
  return u == Unsaved::none || u == Unsaved::discard;
}

bool WindowImpl::may_replace_deck(const QString& chosen)
{
  const Unsaved u = settle_unsaved(tr("Saving, then opening…"), open_when_saved.has_value());
  open_when_saved = u == Unsaved::saving ? std::optional{chosen} : std::nullopt;
  return u == Unsaved::none || u == Unsaved::discard;
}

// ======================================================================
// The source pane (source-pane.hpp)

bool WindowImpl::open_citation_in_pane(std::string_view key)
{
  if (!snap || !snap->source)
    return false;
  const auto found = session::find_citation(*snap->source, key);
  if (!found)
    return false;
  const std::string& bytes = snap->source->deck.files.at(found->file).bytes;
  const std::size_t line = line_of(bytes, found->span.begin);
  slide->setProperty("located", QString{"%1:%2"}.arg(from_path(found->file.filename()), QString::number(line)));
  source_pane->show_citation(found->file, bytes, found->span, line);
  return true;
}

// ======================================================================
// The selection (drawn on the slide by slide-editing.hpp)

void WindowImpl::select(std::optional<session::Selection> s, bool move_pane)
{
  const bool changed = s != selection;
  selection = std::move(s);
  show_selection(move_pane);
  if (changed)
    rebuild_format();
}

void WindowImpl::show_selection(bool move_pane)
{
  using session::Level;
  slide_editing->draw_selection();
  // A title selected in the pane's heading field is deselected; pane_select
  // selects it again if it still is.
  if (source_pane)
    source_pane->deselect_head();

  if (!move_pane || !selection || pane_modified())
    return;
  const auto src = session::selected_source(frames, *selection);
  if (!src)
    return;
  if (selection->level == Level::frame)
  {
    const session::FrameItem* f = frame_item(selection->frame);
    if (f != nullptr && f->entry->file != nullptr)
      source_pane->pane_show_line(*f->entry->file, f->entry->line);
  }
  else
  {
    source_pane->pane_select(src->file, src->span);
  }
}

void WindowImpl::show_pane_place(int place)
{
  const std::optional<session::Narrowed>& pane = source_pane->narrowed();
  const std::string& pane_base = source_pane->base();
  if (!pane || !snap || !snap->source)
    return;
  // Typed text not yet read has moved the places after it: read first.
  if (pane_modified() || source_pane->read_from() != snap->source)
  {
    source_pane->send_pane();
    say(tr("What you typed is being read; try again once the slide shows it."), 5000);
    return;
  }
  const QString before = source_pane->editor()->toPlainText().left(place);
  const std::size_t offset = session::file_offset(pane_base, *pane, static_cast<std::size_t>(before.toUtf8().size()));
  const auto s = session::selection_at(frames, pane->file, offset);
  if (!s)
  {
    say(tr("This is outside every frame, so no slide shows it."), 5000);
    return;
  }
  const session::FrameItem* f = frame_item(s->frame);
  if (f == nullptr || !f->pages)
  {
    say(tr("This frame is not on the slides yet."), 5000);
    return;
  }
  // The page where the line is first drawn, since an item shown from its
  // third step is not on the frame's first page. SyncTeX places it on the
  // page when the slides shown are this reading's.
  const std::size_t line = line_of(pane_base, offset);
  std::vector<compile::Area> areas;
  if (snap->shown && snap->shown->source == snap->source && snap->shown->locator)
    areas = compile::drawn(*snap->shown->locator, snap->source->outline, s->frame, pane->file, line, line);
  int to = f->pages->first;
  if (!areas.empty())
  {
    to = areas.front().page;
    for (const compile::Area& a : areas)
      if (a.page == page)
        to = page;
  }
  const bool was = source_pane->set_moving(true);
  show_page(to, false);
  source_pane->set_moving(was);
  select(s, false);
  std::vector<QRectF> rects;
  for (const compile::Area& a : areas)
    if (a.page == to)
      rects.emplace_back(QPointF{a.left, a.top}, QPointF{a.right, a.bottom});
  if (!rects.empty())
    slide->set_highlights(std::move(rects));
  slide->setProperty("shownLine", static_cast<int>(line));
}

void WindowImpl::reveal(const fs::path& file)
{
  const QString path = from_path(file);
  if (options.reveal)
  {
    options.reveal(path);
    return;
  }
#if defined(Q_OS_MACOS)
  QProcess::startDetached("/usr/bin/open", {"-R", path});
#elif defined(Q_OS_WIN)
  // explorer reads its own command line: /select, then the path quoted.
  QProcess explorer;
  explorer.setProgram("explorer.exe");
  explorer.setNativeArguments(QString{"/select,\"%1\""}.arg(QDir::toNativeSeparators(path)));
  explorer.startDetached();
#else
  // There is no standard way to select the file, so its folder is opened.
  QDesktopServices::openUrl(QUrl::fromLocalFile(from_path(file.parent_path())));
#endif
}

// ======================================================================
// Inserting

void WindowImpl::insert(session::Insert what, bool before)
{
  if (!snap || !snap->source || !session)
    return;
  std::string image;
  if (what == session::Insert::image)
  {
    const fs::path deck_dir = snap->source->deck.root.parent_path();
    const QString chosen = options.choose_image
                             ? options.choose_image()
                             : QFileDialog::getOpenFileName(w, tr("Insert an image"), from_path(deck_dir),
                                                            tr("Images (*.png *.jpg *.jpeg *.pdf *.eps)"));
    if (chosen.isEmpty())
      return;
    // As TeX finds it: from the root file's folder.
    const fs::path file = to_path(chosen);
    const fs::path relative = file.lexically_relative(deck_dir);
    image = (relative.empty() ? file : relative).generic_string();
  }
  if (before)
    make(session::insert_before(*snap->source, frames, selection, what, image, deck_words));
  else
    make(session::insert(*snap->source, frames, selection, what, image, deck_words));
}

void WindowImpl::align_block(const session::Selection& s, std::optional<std::string> name)
{
  if (!snap || !snap->source || !session)
    return;
  // An environment holding other blocks changes them all, so the user is told.
  const std::size_t together = session::aligned_together(*snap->source, frames, s);
  auto made = session::align(*snap->source, frames, s, name ? std::optional<std::string_view>{*name} : std::nullopt);
  if (made && together > 1)
    say(tr("The other blocks in this alignment changed with it."), 6000);
  make(std::move(made));
}

void WindowImpl::make(std::expected<session::Inserted, std::string> made)
{
  if (!snap || !snap->source || !session)
    return;
  if (!made)
  {
    say(library_message(made.error()), 6000);
    return;
  }
  pending_select = std::pair{snap->source->revision, made->select};
  session->edit(snap->source->revision, std::move(made->change));
}

// ======================================================================
// Moving

void WindowImpl::move_selected(int step)
{
  if (!snap || !snap->source || !selection)
    return;
  make(session::move_selected(*snap->source, frames, *selection, step));
}

// ======================================================================
// Frames, from the Frames list

void WindowImpl::new_frame_after(std::size_t n)
{
  if (!snap || !snap->source)
    return;
  std::optional<session::Selection> after;
  if (frame_item(n) != nullptr)
    after = session::Selection{n, session::Level::frame, {}};
  make(session::insert(*snap->source, frames, after, session::Insert::frame, {}, deck_words));
}

void WindowImpl::new_frame_before(std::size_t n)
{
  if (!snap || !snap->source)
    return;
  make(session::insert_frame_before(*snap->source, frames, n, deck_words));
}

void WindowImpl::duplicate_frame(std::size_t n) { make(session::duplicate_frame(frames, n)); }

void WindowImpl::new_section_before(std::size_t n, int level)
{
  if (!snap || !snap->source || !session)
    return;
  if (n == 0)
  {
    say(tr("Select the frame the section goes before."), 5000);
    return;
  }
  // Made with the deck's words for New Section and named straight away in the
  // Frames list, with no dialog first.
  auto made = session::insert_section_before(*snap->source, n, level, deck_words);
  if (!made)
  {
    say(library_message(made.error()), 6000);
    return;
  }
  pending_rename = std::pair{snap->source->revision, made->section};
  make(std::move(made->made));
}

void WindowImpl::rename_inserted()
{
  if (!pending_rename || !snap->source || snap->source->revision <= pending_rename->first)
    return;
  const std::size_t k = pending_rename->second;
  pending_rename.reset();
  if (!frames_list->rename_section(k))
    say(tr("Double-click the section in the Frames list to rename it."), 6000);
}

void WindowImpl::ask_delete_frame(std::size_t n)
{
  const session::FrameItem* f = frame_item(n);
  if (!snap || !snap->source || f == nullptr)
    return;
  const std::size_t count = frames.size();
  QString title = f->title.empty() ? tr("untitled") : qstr(f->title);
  if (title.size() > 60)
    title = title.left(57) + "…";
  auto* box = new QMessageBox{w};
  box->setObjectName("deleteFrameQuestion");
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setIcon(QMessageBox::Warning);
  box->setWindowTitle(tr("Delete Frame"));
  box->setText(tr("Delete frame %1, “%2”?").arg(n).arg(title));
  box->setInformativeText(tr("It is taken out of the source. Edit ▸ Undo brings it back."));
  QPushButton* yes = box->addButton(tr("Delete"), QMessageBox::DestructiveRole);
  yes->setObjectName("deleteFrame");
  QPushButton* no = box->addButton(QMessageBox::Cancel);
  no->setObjectName("keepFrame");
  box->setDefaultButton(no);
  box->setEscapeButton(no);
  // The deck's revision when asked. A save from elsewhere since then would
  // make the number mean another frame.
  const std::uint64_t asked_at = snap->source->revision;
  QObject::connect(yes, &QPushButton::clicked, w, [this, n, count, asked_at] {
    if (!snap || !snap->source || snap->source->revision != asked_at)
    {
      say(tr("The deck changed; nothing was deleted."), 6000);
      return;
    }
    make(session::delete_frame(*snap->source, n, count));
  });
  box->open();
}

// ======================================================================
// Window

WindowParts::WindowParts() : d_{std::make_unique<WindowImpl>()} {}

WindowParts::~WindowParts() = default;

void WindowImpl::use_system_fonts()
{
  // The system's fonts, unless a test stands in for them. The app tests turn
  // them off with DECK_APP_NO_SYSTEM_FONTS so no download window appears.
  const bool system_fonts = qEnvironmentVariableIsEmpty("DECK_APP_NO_SYSTEM_FONTS");
  if (!options.font_downloadable)
    options.font_downloadable = system_fonts ? std::function<bool(const std::string&)>{fonts::downloadable}
                                             : [](const std::string&) { return false; };
  if (!options.download_fonts)
    options.download_fonts = fonts::download;
  if (!options.font_offer_showing)
    options.font_offer_showing = system_fonts ? std::function<bool()>{fonts::offer_showing} : [] { return false; };
}

std::optional<std::string> WindowImpl::read_settings()
{
  if (!options.settings_folder.isEmpty())
  {
    settings_dir = to_path(options.settings_folder);
    data_folders = {settings_dir, settings_dir, {}};
    settings_part->set_why_fixed(QT_TRANSLATE_NOOP("Window", "The settings folder was given when the app started."));
  }
  else if (!options.data_home.isEmpty())
  {
    const engine::Folders defaults = engine::folders_under(to_path(options.data_home));
    default_folders = defaults;
    data_folders = engine::resolve_folders(defaults);
    settings_dir = data_folders.settings;
  }
  else if (const auto located = engine::locate_folders())
  {
    data_folders = located->folders;
    settings_dir = located->folders.settings;
    if (located->from == engine::FoldersFrom::variable)
      settings_part->set_why_fixed(
        QT_TRANSLATE_NOOP("Window", "BEAMER_BUILDER_HOME says where the data is, so it is moved by changing that."));
    else if (!located->defaults)
      settings_part->set_why_fixed(
        QT_TRANSLATE_NOOP("Window", "There is no home folder to keep the pointer to a moved folder in."));
    else
      default_folders = located->defaults;
  }
  if (settings_dir.empty())
    return std::nullopt;
  engine::Loaded loaded = engine::load_settings(settings_dir);
  settings = std::move(loaded.settings);
  settings_unreadable = loaded.problem.has_value();
  return std::move(loaded.problem);
}

void WindowImpl::start_threads()
{
  // Both threads hand their results to this window's thread through the
  // inbox. The window's state outlives them: ~Window ends them first.
  renderer = std::make_unique<pdf::Renderer>([this](const pdf::RenderJob& job, pdf::Image image) {
    std::unique_lock lock{inbox_mutex};
    renders_in.emplace_back(job, std::move(image));
    post_deliver(std::move(lock));
  });
  session = std::make_unique<session::Session>(
    session_options(),
    [this](std::shared_ptr<const session::Snapshot> s) {
      std::unique_lock lock{inbox_mutex};
      snapshots_in.push_back(std::move(s));
      post_deliver(std::move(lock));
    },
    [this](std::uint64_t revision, const engine::BuildProgress& at) {
      std::unique_lock lock{inbox_mutex};
      progress_in = Progress{revision, at};
      post_deliver(std::move(lock));
    });
}

Window::Window(WindowOptions options, QWidget* parent) : QMainWindow{parent}
{
  // Once for the app: every widget made after this is polished by it.
  if (dynamic_cast<DeckStyle*>(QApplication::style()) == nullptr)
    QApplication::setStyle(new DeckStyle);
  d_->w = this;
  d_->options = std::move(options);
  d_->theme_previews = std::make_unique<ThemePreviews>(*d_);
  d_->new_deck = std::make_unique<NewDeck>(*d_, *d_->theme_previews);
  d_->look_import = std::make_unique<LookImport>(*d_);
  d_->use_system_fonts();
  setAcceptDrops(true);
  // The settings first, since the window is built on them. A file that does
  // not read is left alone and reported once the window shows.
  const std::optional<std::string> settings_problem = d_->read_settings();
  // The language before any words are shown.
  use_language(!d_->options.language.isEmpty() ? d_->options.language : qstr(d_->settings.language.app));
  setWindowTitle("Beamer Builder[*]");
  resize(1280, 860);
  d_->build_ui();
  d_->build_menus();
  d_->source_pane->apply_font();
  d_->apply_appearance();
  // Follow the system turning light or dark, theme and all.
  QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
                   [impl = d_.get()] { impl->apply_appearance(); });
  d_->restore_layout();
  d_->update_hints();
  // The inbox's event type is registered here, before the threads start,
  // so they only ever read it.
  (void)inbox_event();
  d_->start_threads();
  d_->on_snapshot(d_->session->latest());
  d_->recent_part->rebuild();
  if (settings_problem)
  {
    d_->say(library_message(*settings_problem), 15000);
  }
  else if (!engine::find_program(d_->settings.compile.engine, d_->session_options().compile.tools))
  {
    // With nothing to build with, Settings opens at TeX rather than the first
    // build failing.
    QTimer::singleShot(0, this, [impl = d_.get()] { impl->settings_part->show(); });
  }
}

void Window::closeEvent(QCloseEvent* event)
{
  // What is typed on the slide is an edit, as on moving to another slide.
  d_->slide_editing->end_in_place();
  // Save or ask about unsaved edits first.
  if (!d_->may_close())
  {
    event->ignore();
    return;
  }
  // Where the window was, and its dividers, for next time.
  d_->remember_layout();
  QMainWindow::closeEvent(event);
}

void Window::customEvent(QEvent* event)
{
  if (event->type() == inbox_event())
  {
    d_->deliver();
    return;
  }
  QMainWindow::customEvent(event);
}

/// Called with the inbox locked after adding to it. One event wakes the
/// window's thread for everything added until it delivers.
void WindowImpl::post_deliver(std::unique_lock<std::mutex> lock)
{
  if (deliver_posted)
  {
    trace("window", "delivery already asked for");
    return;
  }
  trace("window", "delivery asked for");
  deliver_posted = true;
  lock.unlock();
  QCoreApplication::postEvent(w, new QEvent{inbox_event()});
}

void WindowImpl::deliver()
{
  trace("window", "delivering");
  require(QThread::currentThread() == w->thread(), "results are delivered on the window's thread");
  std::deque<std::shared_ptr<const session::Snapshot>> snapshots;
  std::deque<std::pair<pdf::RenderJob, pdf::Image>> renders;
  std::deque<std::function<void()>> posted;
  std::optional<Progress> progressed;
  {
    const std::scoped_lock lock{inbox_mutex};
    progressed.swap(progress_in);
    snapshots.swap(snapshots_in);
    renders.swap(renders_in);
    posted.swap(posted_in);
    deliver_posted = false;
  }
  // Snapshots first: a render is only asked for once its PDF's snapshot
  // has been taken.
  for (auto& s : snapshots)
    on_snapshot(std::move(s));
  // After the snapshots: progress is only for the build they say runs.
  if (progressed)
    on_progress(*progressed);
  for (const auto& [job, image] : renders)
    on_rendered(job, image);
  // The parts' own tasks last, since they may read the snapshots.
  for (std::function<void()>& f : posted)
    f();
}

void WindowImpl::post(std::function<void()> f)
{
  std::unique_lock lock{inbox_mutex};
  posted_in.push_back(std::move(f));
  post_deliver(std::move(lock));
}

void WindowImpl::say(const QString& text, int ms) { w->statusBar()->showMessage(text, ms); }

void WindowImpl::request_render(std::uint64_t slot, std::shared_ptr<const std::string> from, int at, int width)
{
  if (renderer)
    renderer->request({slot, std::move(from), at, width});
}

void WindowImpl::cancel_render(std::uint64_t slot)
{
  if (renderer)
    renderer->cancel(slot);
}

QString translated_message(std::string_view english) { return library_message(english); }

QString language_entry(const QString& locale, std::optional<LanguageProgress> progress)
{
  const QString name = language_name(locale);
  // English is the language the app is written in.
  if (locale == u"en" || locale.startsWith(u"en_"))
    return name;
  if (!progress || progress->words <= 0 || progress->translated <= 0)
    //: A language in Settings' list that the app has no words in yet: only
    //: Qt's standard buttons and dialogs change. %1 is its name, in itself.
    return QCoreApplication::translate("Window", "%1 — not yet translated").arg(name);
  if (progress->reviewed >= progress->words)
    return name;
  // Rounded down, so that a language not done never reads 100%; and at
  // least 1, so that one begun never reads 0%.
  const int percent = std::max(1, progress->translated * 100 / progress->words);
  const bool drafts = progress->reviewed < progress->translated;
  if (progress->translated >= progress->words)
    //: Every word has a translation, and some are drafts no one has checked
    //: yet (by machine, as a rule). %1 is the language's name.
    return QCoreApplication::translate("Window", "%1 — machine-translated, not yet reviewed").arg(name);
  if (drafts)
    //: %1 is the language's name, %2 how much of the app has a translation;
    //: some of it is drafts no one has checked yet (by machine, as a rule).
    return QCoreApplication::translate("Window", "%1 — %2% translated, partly by machine")
      .arg(name, QString::number(percent));
  //: %1 is the language's name, %2 how much of the app has a translation.
  return QCoreApplication::translate("Window", "%1 — %2% translated").arg(name, QString::number(percent));
}

void stop_on_uncaught() { deck::stop_on_uncaught(); }

void stop_unexpectedly(const std::string& why) { deck::stop_unexpectedly(why); }

std::string language_at_start()
{
  // As the window finds its settings, without the cases only tests give.
  const auto located = engine::locate_folders();
  if (!located)
    return {};
  std::string language = engine::load_settings(located->folders.settings).settings.language.app;
  return language == "pseudo" ? std::string{} : language;
}

Window::~Window()
{
  // An open slide editor would end its edit when closing takes its focus,
  // after the parts are gone, and crash. It ends here quietly; closeEvent
  // kept what it held.
  d_->slide_editing->drop_in_place();
  // A deck still being read, perhaps downloaded, is not handed to a window
  // that is going.
  d_->forget_pending_open();
  // A talk's windows go before what they ask of.
  d_->present_part->stop();
  d_->export_part->stop();
  // The threads end before what they report to. A TeX job is stopped and
  // waited for.
  d_->theme_previews->stop();
  d_->recent_part->stop();
  d_->look_import->stop();
  d_->tex_service->stop();
  // Stopped, not destroyed. Like the parts, they outlive the widgets, so a
  // widget's hook run during teardown finds them whole and starts no thread.
  if (d_->session)
    d_->session->stop();
  if (d_->renderer)
    d_->renderer->stop();
  // Qt takes the widgets down after this. Their signals are blocked because a
  // handler could reach a widget already gone. `destroyed` is still sent; its
  // handlers clear state held in WindowParts, which outlives the widgets.
  for (const auto those = findChildren<QObject*>(); QObject* part : those)
    part->blockSignals(true);
}

QString WindowImpl::ask_which_deck(const session::ToOpen& to, const fs::path& picked)
{
  QStringList names;
  for (const fs::path& c : to.choices)
    names << from_path(c);
  if (options.choose_root)
    return options.choose_root(names);
  QString answer;
  QMessageBox box{w};
  box.setIcon(QMessageBox::Question);
  box.setText(tr("Which deck?"));
  box.setInformativeText(to.part ? tr("More than one deck uses %1.").arg(from_path(picked.filename()))
                                 : tr("This folder holds more than one deck."));
  std::vector<std::pair<QAbstractButton*, QString>> buttons;
  for (const fs::path& c : to.choices | std::views::take(6))
    buttons.emplace_back(box.addButton(deck_menu_name(c), QMessageBox::AcceptRole), from_path(c));
  box.addButton(QMessageBox::Cancel);
  box.exec();
  for (const auto& [button, path] : buttons)
    if (box.clickedButton() == button)
      answer = path;
  return answer;
}

void WindowImpl::open_found(const fs::path& found, const std::optional<fs::path>& part)
{
  const QString root = from_path(found);
  pending_part = part;
  source_pane->load_pane(nullptr, std::nullopt, 0);
  page = 1;
  slide_editing->forget_size();
  frames_list->forget_expanded();
  session->open(to_path(root), std::exchange(fonts_declined, {}));
  begin_opening(to_path(root));
  w->setWindowFilePath(root);
  // Remembered for File ▸ Open Recent.
  std::error_code ec;
  if (fs::is_regular_file(to_path(root), ec))
    apply_settings(engine::with_recent(settings, engine::to_utf8(fs::absolute(to_path(root), ec))));
  if (part)
    say(tr("%1 is part of a deck: opened the deck, %2.").arg(from_path(part->filename()), from_path(found.filename())),
        8000);
}

void Window::open(const QString& chosen)
{
  // Typing on the slide counts as an edit, as on closing; unsaved edits are
  // saved or asked about first.
  d_->slide_editing->end_in_place();
  if (!d_->may_replace_deck(chosen))
    return;
  // A dismissed engine guess is shown again for the new deck.
  d_->notice_bars->undismiss_engine();
  d_->read_to_open(chosen);
}

void WindowImpl::read_to_open(const QString& chosen)
{
  forget_pending_open();
  auto reading = std::make_shared<OpenReading>();
  reading->chosen = chosen;
  reading->picked = to_path(chosen);
  // Handed back through the inbox. `this` is reached only while `wake` is
  // set, which the window clears under `m` before it goes.
  reading->wake = [this, weak = std::weak_ptr<OpenReading>{reading}] {
    post([this, weak] {
      if (const auto r = weak.lock())
        resume_open(r);
    });
  };
  // Detached: a read waiting on a download cannot be stopped, and the
  // window does not wait for it to go.
  std::thread{[reading, stall = options.before_finding] {
    if (stall)
      stall();
    session::ToOpen to = session::deck_to_open(reading->picked);
    const std::scoped_lock lock{reading->m};
    reading->to = std::move(to);
    reading->done = true;
    reading->cv.notify_all();
    if (reading->wake)
      reading->wake();
  }}.detach();
  {
    std::unique_lock lock{reading->m};
    if (reading->cv.wait_for(lock, std::chrono::milliseconds{200}, [&] { return reading->done; }))
    {
      reading->wake = nullptr;
      lock.unlock();
      open_what_was_found(reading->chosen, reading->picked, reading->to);
      return;
    }
  }
  pending_open = reading;
  //: Opening a deck whose files are not yet on this computer: %1 is what
  //: was opened.
  say(tr("Waiting for %1: its files may still be downloading from a cloud drive.").arg(QFileInfo{chosen}.fileName()),
      0);
}

void WindowImpl::resume_open(const std::shared_ptr<OpenReading>& reading)
{
  if (reading != pending_open)
    return; // another deck asked for since
  pending_open.reset();
  w->statusBar()->clearMessage();
  open_what_was_found(reading->chosen, reading->picked, reading->to);
}

void WindowImpl::forget_pending_open()
{
  if (!pending_open)
    return;
  {
    const std::scoped_lock lock{pending_open->m};
    pending_open->wake = nullptr;
  }
  pending_open.reset();
}

void WindowImpl::open_what_was_found(const QString& chosen, const fs::path& picked, const session::ToOpen& to)
{
  // The pick may be a deck's folder or one of its files, which TeX alone
  // stops at "Missing \begin{document}"; the deck's root is opened.
  fs::path found = to.root;
  if (found.empty() && !to.choices.empty())
  {
    const QString answer = ask_which_deck(to, picked);
    if (answer.isEmpty())
      return;
    found = to_path(answer);
  }
  std::error_code dir_ec;
  if (found.empty() && fs::is_directory(picked, dir_ec))
  {
    say(tr("No deck in %1: a deck's main file has \\documentclass in it.").arg(chosen), 8000);
    return;
  }
  // Nothing better found, so the file itself.
  if (found.empty())
    found = picked;
  const std::uint64_t round = ++open_round;
  auto opening = [this, found, part = to.part, round] {
    if (round != open_round)
      return; // another deck asked for since
    open_found(found, part);
  };
  offer_fonts(found, std::move(opening));
}

void WindowImpl::offer_fonts(const fs::path& root, std::function<void()> then)
{
  notice_bars->fonts_of(root, open_round);
  fonts_declined.clear();
  const std::expected<std::string, std::string> bytes = engine::read_file(root);
  if (!bytes)
  {
    then();
    return;
  }
  std::vector<std::string> missing =
    session::fonts_wanting_download(*bytes, root.parent_path(), options.font_downloadable);
  if (missing.empty())
  {
    then();
    return;
  }
  QStringList names;
  for (const std::string& m : missing)
    names << qstr(m);
  bool yes = false;
  if (options.confirm_fonts)
  {
    yes = options.confirm_fonts(names);
  }
  else
  {
    QMessageBox box{w};
    box.setIcon(QMessageBox::Question);
    box.setText(tr("Download the fonts this deck uses?"));
    box.setInformativeText(
      tr("%1 can be downloaded by macOS, and are not yet. Without them, macOS offers each one in turn while "
         "the deck builds.")
        .arg(QLocale{}.createSeparatedList(names)));
    QPushButton* download = box.addButton(tr("Download"), QMessageBox::AcceptRole);
    box.addButton(tr("Not Now"), QMessageBox::RejectRole);
    box.setDefaultButton(download);
    box.exec();
    yes = box.clickedButton() == download;
  }
  if (!yes)
  {
    // Declined: the deck builds without them, macOS offering each as TeX
    // asks, and its builds do not wait on them.
    fonts_declined = std::move(missing);
    then();
    return;
  }
  // Downloaded together before the deck opens, so its first build finds them.
  slide->set_hint(tr("Downloading the fonts this deck uses: %1…").arg(names.join(", ")), false);
  notice_bars->download_fonts(std::move(missing), std::move(then));
}

void Window::show_page(int page) { d_->show_page(page, true); }

namespace
{

/// The one local file or folder a drag carries, if that is what it is.
QString dragged_deck(const QMimeData* data)
{
  if (data == nullptr || !data->hasUrls() || data->urls().size() != 1)
    return {};
  const QUrl url = data->urls().constFirst();
  if (!url.isLocalFile())
    return {};
  const QString path = url.toLocalFile();
  const QFileInfo info{path};
  return info.isDir() || info.suffix().compare("tex", Qt::CaseInsensitive) == 0 ? path : QString{};
}

} // namespace

void Window::dragEnterEvent(QDragEnterEvent* event)
{
  if (!dragged_deck(event->mimeData()).isEmpty())
    event->acceptProposedAction();
  else
    QMainWindow::dragEnterEvent(event);
}

void Window::dropEvent(QDropEvent* event)
{
  const QString path = dragged_deck(event->mimeData());
  if (path.isEmpty())
  {
    QMainWindow::dropEvent(event);
    return;
  }
  event->acceptProposedAction();
  open(path);
}

void Window::changeEvent(QEvent* event)
{
  QMainWindow::changeEvent(event);
  // Light or dark changed: the bars' grounds follow, and the frames
  // list's secondary rows.
  if (event->type() == QEvent::PaletteChange)
  {
    d_->tint_bars();
    d_->apply_pane_colors();
    // The toolbar's glyphs, drawn in the text's color.
    if (d_->panes_bar != nullptr)
      for (const auto those = d_->panes_bar->findChildren<QToolButton*>(); QToolButton* b : those)
        if (const QString symbol = b->property("symbol").toString(); !symbol.isEmpty())
          b->setIcon(d_->pane_icon(symbol));
    if (d_->frames_list)
      d_->frames_list->rebuild();
  }
  // Coming back to the window: the files may have changed meanwhile.
  if (event->type() == QEvent::ActivationChange && isActiveWindow() && d_->session)
    d_->session->check_disk();
}

} // namespace deck::app
