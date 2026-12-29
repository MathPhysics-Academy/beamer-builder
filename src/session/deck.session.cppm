// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.session: the engine thread.
//
// One thread owns an open deck. It reads and saves the files, builds the
// deck and its locator, and hands out immutable snapshots. The window never
// waits: requests are queued and each new snapshot goes to a listener. A
// request that changes the files stops the running build, so the next build
// is of the newest bytes.
//
// The thread runs one event loop (`engine::Loop`). The session is a task on
// it that waits for requests through a waker and awaits its builds, so other
// tasks can share the loop while TeX runs.
//
// No Qt here, and no PDFium: the window turns snapshots into pixels.
module;
// New Deck's names for the decks the app carries are marked for
// translation with this, which lupdate finds; the window translates them
// where it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.session;

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;

export namespace deck::session
{

/// One reading of the deck's files. Made in place and never moved: the
/// outline points into the deck.
struct Source
{
  /// Grows by one with every reading.
  std::uint64_t revision{0};
  beamer::Deck deck;
  beamer::Outline outline;

  Source(std::uint64_t rev, beamer::Deck d) : revision{rev}, deck{std::move(d)}, outline{beamer::outline(deck)} {}
  Source(const Source&) = delete;
  Source& operator=(const Source&) = delete;

  /// Each file's bytes as read: what a save expects to find on disk.
  [[nodiscard]] std::map<std::filesystem::path, std::string> as_read() const
  {
    std::map<std::filesystem::path, std::string> out;
    for (const auto& [path, file] : deck.files)
      out.emplace(path, file.bytes);
    return out;
  }
};

/// A finished truth build of one reading and, once it is done, its locator.
struct Result
{
  std::shared_ptr<const Source> source;
  std::shared_ptr<const compile::Built> truth;
  /// The PDF's bytes, read when the build finished; null unless it
  /// succeeded. Held here, the PDF outlives the build folder's copy, which
  /// the next build removes.
  std::shared_ptr<const std::string> pdf;
  /// Null until the locator build is done, or if it could not be done.
  std::shared_ptr<const compile::Locator> locator;
  /// Why there is no locator, when it could not be built.
  std::string locator_error;
  /// A build left from before the deck was opened, of files changed since
  /// (`compile::last_build`). Shown while `source` builds, with no locator
  /// and no problems.
  bool earlier{false};

  [[nodiscard]] bool succeeded() const { return pdf != nullptr; }
};

enum class State : std::uint8_t
{
  closed,   // nothing opened yet, or the root file could not be read
  building, // the truth build of `source` is running
  locating, // the truth build is done; the locator build is running
  ready,    // both builds are done
  failed,   // the truth build failed, or could not be run
  waiting,  // the build waits: the deck names fonts this computer can
            // download and has not (`Snapshot::fonts_held`)
};

/// The state's name, for `DECK_TRACE`.
[[nodiscard]] constexpr std::string_view state_name(State s)
{
  switch (s)
  {
    case State::closed:
      return "closed";
    case State::building:
      return "building";
    case State::locating:
      return "locating";
    case State::ready:
      return "ready";
    case State::failed:
      return "failed";
    case State::waiting:
      return "waiting";
  }
  return "?";
}

/// A save that did not happen.
struct Refusal
{
  std::filesystem::path file;
  engine::SaveRefused why;
};

/// The Theme tab's longer lists: each theme line's options, and every
/// template choice and font the deck's themes and Beamer define.
struct ThemeCatalogue
{
  /// The options of the theme each theme line chooses, by command
  /// ("usetheme"…).
  std::map<std::string, std::vector<beamer::ThemeOption>, std::less<>> options;
  std::vector<beamer::TemplateDefinition> templates;
  std::vector<std::string> fonts;
};

struct Snapshot
{
  /// Grows by one with every snapshot.
  std::uint64_t number{0};
  State state{State::closed};
  /// The newest reading of the deck.
  std::shared_ptr<const Source> source;
  /// The newest finished build of `source`; null while it builds.
  std::shared_ptr<const Result> latest;
  /// The newest build that made a PDF, perhaps of an older reading: what
  /// the window shows while a build runs or after one fails.
  std::shared_ptr<const Result> shown;
  /// Why the deck could not be read or built.
  std::string error;
  /// Files found changed on disk by the check that made this reading.
  std::vector<std::filesystem::path> changed_outside;
  /// Saves refused since the last snapshot.
  std::vector<Refusal> refused;
  /// Files with edits not yet written: `source` holds the edited bytes.
  std::vector<std::filesystem::path> unsaved;
  /// Unsaved files that were also changed on disk by something else: not
  /// written until the user chooses (`overwrite`, or `discard`).
  std::vector<std::filesystem::path> conflicts;
  /// Files of the deck whose unsaved edits were rescued when the app last
  /// stopped unexpectedly (`rescue_path`), for the user to restore or
  /// drop (`Session::restore`).
  std::vector<std::filesystem::path> rescued;
  bool can_undo{false};
  bool can_redo{false};
  /// Why an edit, an undo or a redo since the last snapshot was not done.
  std::string edit_error;
  /// With `State::waiting`, the downloadable fonts the build waits on
  /// (`Options::fonts_to_download`). The build runs once they are installed
  /// (`reload`) or without them (`build_without`).
  std::vector<std::string> fonts_held;
  /// The colors, template choices and fonts the Theme tab shows, as TeX
  /// resolves them for the deck's preamble; null until first worked out.
  std::shared_ptr<const beamer::ResolvedLook> resolved;
  /// What the theme files of the root file's theme lines and Beamer
  /// offer (`theme_catalogue_for`); null until first read.
  std::shared_ptr<const ThemeCatalogue> theme_catalogue;
};

struct Options
{
  /// `folder` empty: one per deck in the user's cache folder.
  compile::Options compile;
  /// Whether to build the locator after a truth build succeeds.
  bool locate{true};
  /// Unsaved edits are written once this long has passed since the last
  /// one; zero: only when asked (`save_all`).
  std::chrono::milliseconds autosave{std::chrono::seconds{30}};
  /// Where each deck's builds go when `compile.folder` is empty; empty:
  /// the user's cache folder. A moved data folder changes it.
  std::filesystem::path cache;
  /// The decks allowed to run programs; the open deck's builds get its
  /// level (`compile.programs` is not used).
  engine::ProgramSettings programs;
  /// The fonts a deck names that this computer can download and has not.
  /// When TeX asks for one, macOS offers the download out of sight behind
  /// the window and the build hangs on it, so the session waits first
  /// (`State::waiting`). Called on the session's thread before each build;
  /// when unset, nothing waits.
  std::function<std::vector<std::string>(std::string_view root_bytes, const std::filesystem::path& folder)>
    fonts_to_download;
};

/// How the deck with root file `root` is built under `options`: its
/// programs level, and its own folder in the cache unless `compile.folder`
/// names one. Variant builds (`compile::build_variant`) use it too, so they
/// go beside the truth build's folders.
[[nodiscard]] compile::Options compile_options_for(const Options& options, const std::filesystem::path& root)
{
  compile::Options o = options.compile;
  o.programs = engine::programs_for(options.programs, root);
  if (o.folder.empty())
  {
    std::filesystem::path cache = options.cache;
    if (cache.empty())
    {
      const auto folders = engine::user_folders();
      cache = folders ? folders->cache : engine::fallback_cache();
    }
    o.folder = engine::deck_build_folder(cache, root);
  }
  return o;
}

/// The fonts a root file names that `downloadable` accepts. On macOS that
/// includes the Mac fonts ctex would choose, besides those fontspec and
/// xeCJK name (`beamer::fonts_asked`).
[[nodiscard]] std::vector<std::string>
fonts_wanting_download(std::string_view bytes, const std::filesystem::path& folder,
                       const std::function<bool(const std::string&)>& downloadable)
{
  if (!downloadable)
    return {};
#if defined(__APPLE__)
  constexpr bool mac = true;
#else
  constexpr bool mac = false;
#endif
  // ctex's own test of which of its Mac font sets to use.
  std::error_code ec;
  const bool pingfang = mac && std::filesystem::exists("/System/Library/Fonts/PingFang.ttc", ec);
  const std::vector<std::string> named = beamer::fonts_asked(bytes, folder, engine::read_or_none, mac, pingfang);
  std::vector<std::string> missing;
  for (const std::string& name : named)
    if (downloadable(name))
      missing.push_back(name);
  return missing;
}

/// The one splice that turns `before` into `after`: what lies between their
/// common start and common end.
[[nodiscard]] Splice difference(std::string_view before, std::string_view after)
{
  std::size_t head = 0;
  const std::size_t shorter = std::min(before.size(), after.size());
  while (head < shorter && before[head] == after[head])
    ++head;
  std::size_t tail = 0;
  while (tail < shorter - head && before[before.size() - 1 - tail] == after[after.size() - 1 - tail])
    ++tail;
  return {{head, before.size() - tail}, std::string{after.substr(head, after.size() - tail - head)}};
}

/// The probe document for a reading's look (`beamer::theme_probe`): the
/// root file's preamble, asking its colors, templates and fonts; nothing
/// when it cannot be made.
[[nodiscard]] std::optional<std::string> colour_probe_for(const Source& source)
{
  const auto it = source.deck.files.find(source.deck.root);
  if (it == source.deck.files.end())
    return std::nullopt;
  return beamer::theme_probe(it->second.bytes, beamer::shown_colour_names(it->second.bytes, it->second.tree));
}

/// The deck's colors as TeX resolves them. `probe` is built once in place
/// of the root file, in its own folder beside the deck's builds; only the
/// log is read. A stop request ends it with `compile::stopped`.
[[nodiscard]] engine::Task<std::expected<beamer::ResolvedLook, std::string>>
resolve_colours(std::shared_ptr<const Source> source, Files unsaved, std::string probe, compile::Options opt)
{
  Files edited = std::move(unsaved);
  edited[source->deck.root] = std::move(probe);
  opt.folder = opt.folder / "colours";
  opt.max_runs = 1;
  auto built = co_await compile::build_task(source->deck, source->outline, std::move(edited), std::move(opt));
  if (!built)
    co_return std::unexpected(built.error());
  beamer::ResolvedLook out = beamer::read_theme_probe(built->run.log);
  if (out.colours.empty())
    co_return std::unexpected(QT_TRANSLATE_NOOP("Messages", "TeX reported no colors"));
  co_return out;
}

/// The theme files a root file's theme lines name, as "command=name" lines:
/// what `theme_catalogue_for` depends on.
[[nodiscard]] std::string theme_options_key(std::string_view bytes, const Node& tree)
{
  std::string out;
  for (const std::string_view command : beamer::theme_commands)
    if (const auto name = beamer::theme_of(bytes, tree, command))
      out += std::format("{}={}\n", command, *name);
  return out;
}

/// Beamer's own files that define templates and fonts every deck has:
/// `beamerbase*.sty` and the default color, font, inner and outer themes,
/// from the folder TeX finds Beamer in. Empty without TeX.
[[nodiscard]] std::vector<std::string> beamer_base_files(const engine::ToolSearch& tools)
{
  std::vector<std::string> out;
  const auto templates = engine::find_tex_file(tools, "beamerbasetemplates.sty");
  if (!templates)
    return out;
  std::error_code ec;
  std::vector<std::filesystem::path> files;
  for (const auto& e : std::filesystem::directory_iterator(templates->parent_path(), ec))
  {
    const std::string n = e.path().filename().string();
    if (!n.ends_with(".sty"))
      continue;
    if (n.starts_with("beamerbase") || n.ends_with("themedefault.sty"))
      files.push_back(e.path());
  }
  std::ranges::sort(files);
  for (const auto& f : files)
    if (auto bytes = engine::read_file(f))
      out.push_back(std::move(*bytes));
  return out;
}

} // namespace deck::session

namespace deck::session::detail
{

/// A theme's file (`beamertheme<Name>.sty` and its kin), read: beside the
/// root file first, in `folder`, else where TeX finds it.
[[nodiscard]] std::optional<std::string> theme_file(std::string_view command, std::string_view name,
                                                    const std::filesystem::path& folder,
                                                    const engine::ToolSearch& tools)
{
  const std::string file = std::format("{}{}.sty", beamer::theme_file_prefix(command), name);
  std::error_code ec;
  std::optional<std::filesystem::path> path;
  if (!folder.empty() && std::filesystem::is_regular_file(folder / file, ec))
    path = folder / file;
  else
    path = engine::find_tex_file(tools, file);
  if (!path)
    return std::nullopt;
  return engine::read_or_none(*path);
}

/// A theme's options from its file `sty`: its `\DeclareOptionBeamer` lines,
/// and for a pgfkeys theme, the keys of its family there and in the theme
/// files it loads.
[[nodiscard]] std::vector<beamer::ThemeOption>
theme_options_in(const std::string& sty, const std::filesystem::path& folder, const engine::ToolSearch& tools)
{
  std::vector<beamer::ThemeOption> options = beamer::declared_options(sty);
  auto add = [&](std::vector<beamer::ThemeOption> more) {
    for (beamer::ThemeOption& o : more)
      if (std::ranges::none_of(options, [&](const auto& k) { return k.name == o.name; }))
        options.push_back(std::move(o));
  };
  if (const auto family = beamer::pgf_options_family(sty))
  {
    add(beamer::pgf_options(sty, *family));
    for (const auto& [cmd, sub] : beamer::loaded_themes(sty))
      if (const auto more = theme_file(cmd, sub, folder, tools))
        add(beamer::pgf_options(*more, *family));
  }
  return options;
}

} // namespace deck::session::detail

export namespace deck::session
{

/// The catalog for the themes a root file chooses. A theme file is read
/// beside the root file first, for a carried or imported theme, else where
/// TeX finds it. Templates and fonts come from `base` (`beamer_base_files`),
/// the theme files and those they load, and the root file's own preamble.
[[nodiscard]] ThemeCatalogue theme_catalogue_for(std::string_view bytes, const Node& tree,
                                                 const std::filesystem::path& folder, const engine::ToolSearch& tools,
                                                 std::span<const std::string> base = {})
{
  ThemeCatalogue out;
  std::vector<std::string> files{base.begin(), base.end()};
  std::set<std::string> seen; // "command=name" read already
  // A theme file and, two levels down, those it loads.
  auto follow = [&](this auto& self, const std::string& command, const std::string& name, int depth) -> void {
    if (depth > 2 || !seen.insert(std::format("{}={}", command, name)).second)
      return;
    const auto sty = detail::theme_file(command, name, folder, tools);
    if (!sty)
      return;
    files.push_back(*sty);
    for (const auto& [cmd, sub] : beamer::loaded_themes(*sty))
      self(cmd, sub, depth + 1);
  };
  for (const std::string_view command : beamer::theme_commands)
  {
    const auto name = beamer::theme_of(bytes, tree, command);
    if (!name)
      continue;
    const auto sty = detail::theme_file(command, *name, folder, tools);
    follow(std::string{command}, *name, 0);
    if (!sty)
      continue;
    out.options.emplace(std::string{command}, detail::theme_options_in(*sty, folder, tools));
  }
  if (const std::size_t doc = bytes.find("\\begin{document}"); doc != std::string_view::npos)
    files.emplace_back(bytes.substr(0, doc));
  out.templates = beamer::defined_templates(files);
  out.fonts = beamer::defined_fonts(files);
  return out;
}

/// The files in another deck's `folder` that a look's theme lines use, to
/// copy with it: each theme file there, and the theme files, packages and
/// pictures those load that are there too. Theme files TeX finds elsewhere
/// are installed, so they are left out.
[[nodiscard]] std::vector<std::filesystem::path> local_theme_files(const std::filesystem::path& folder,
                                                                   std::span<const beamer::LookLine> lines)
{
  std::vector<std::filesystem::path> out;
  std::vector<std::string> queue; // file names to look at, in order
  auto here = [&](const std::string& name) {
    std::error_code ec;
    return !name.empty() && name.find("..") == std::string::npos && std::filesystem::is_regular_file(folder / name, ec);
  };
  auto themes_in = [&](std::string_view text) {
    for (const auto& [command, name] : beamer::loaded_themes(text))
      queue.push_back(std::format("{}{}.sty", beamer::theme_file_prefix(command), name));
  };
  for (const beamer::LookLine& l : lines)
    if (l.kind == beamer::LookKind::theme)
      themes_in(l.text);
  std::set<std::string> seen;
  while (!queue.empty())
  {
    const std::string name = queue.front();
    queue.erase(queue.begin());
    if (!seen.insert(name).second || !here(name))
      continue;
    out.emplace_back(name);
    if (!name.ends_with(".sty"))
      continue;
    auto bytes = engine::read_file(folder / name);
    if (!bytes)
      continue;
    themes_in(*bytes);
    const beamer::NamedFiles named = beamer::named_files(*bytes);
    for (const std::string& p : named.packages)
      queue.push_back(p + ".sty");
    for (const std::string& pic : named.pictures)
    {
      if (here(pic))
      {
        queue.push_back(pic);
        continue;
      }
      for (const std::string_view ext : {".pdf", ".png", ".jpg", ".jpeg"})
        if (here(pic + std::string{ext}))
        {
          queue.push_back(pic + std::string{ext});
          break;
        }
    }
  }
  return out;
}

// Deck files that compile alone repeat the look in a preamble of their own.
// Theme edits go to the root file; the others are reported, and brought in
// line only when asked.

/// A file of the deck other than the root with a preamble of its own
/// (`\documentclass` before its `\begin{document}`), and whether its look
/// differs from what the root's would make it (`look_for`).
struct OtherPreamble
{
  std::filesystem::path file;
  bool differs{false};
};

/// The root's look as another preamble takes it. Theme lines go only to a
/// file that has some, since a standalone frame file may not be a Beamer
/// document; the other lines always go.
[[nodiscard]] std::vector<beamer::LookLine> look_for(std::span<const beamer::LookLine> root_look,
                                                     std::span<const beamer::LookLine> file_look)
{
  auto has = [&](beamer::LookKind k) {
    return std::ranges::any_of(file_look, [&](const beamer::LookLine& l) { return l.kind == k; });
  };
  const bool themes = has(beamer::LookKind::theme);
  std::vector<beamer::LookLine> out;
  for (const beamer::LookLine& l : root_look)
    if (l.kind != beamer::LookKind::theme || themes)
      out.push_back(l);
  return out;
}

namespace other_detail
{

[[nodiscard]] bool own_preamble(std::string_view bytes, const Node& tree)
{
  for (const Node& region : tree.children)
  {
    if (region.kind != std::to_underlying(beamer::RegionKind::prologue))
      continue;
    for (const beamer::Command& c : beamer::commands(region, bytes))
      if (text(c.name, bytes) == "documentclass")
        return true;
  }
  return false;
}

[[nodiscard]] bool same_lines(std::span<const beamer::LookLine> a, std::span<const beamer::LookLine> b)
{ return std::ranges::equal(a, b, {}, &beamer::LookLine::text, &beamer::LookLine::text); }

} // namespace other_detail

/// The deck's files with a preamble of their own, in path order.
[[nodiscard]] std::vector<OtherPreamble> other_preambles(const Source& source)
{
  std::vector<OtherPreamble> out;
  const auto root = source.deck.files.find(source.deck.root);
  if (root == source.deck.files.end())
    return out;
  const auto root_look = beamer::look_of(root->second.bytes, root->second.tree);
  for (const auto& [path, f] : source.deck.files)
  {
    if (path == source.deck.root || !other_detail::own_preamble(f.bytes, f.tree))
      continue;
    const auto look = beamer::look_of(f.bytes, f.tree);
    out.push_back({path, !other_detail::same_lines(look_for(root_look, look), look)});
  }
  return out;
}

/// Gives each other preamble that differs the root's look (`look_for`), as
/// one change so it is one step to undo.
[[nodiscard]] std::expected<Change, std::string> root_look_to_others(const Source& source)
{
  const auto root = source.deck.files.find(source.deck.root);
  if (root == source.deck.files.end())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the root file is not read"));
  const auto root_look = beamer::look_of(root->second.bytes, root->second.tree);
  Change out;
  for (const OtherPreamble& o : other_preambles(source))
  {
    if (!o.differs)
      continue;
    const auto& f = source.deck.files.at(o.file);
    auto splices = beamer::apply_look(f.bytes, f.tree, look_for(root_look, beamer::look_of(f.bytes, f.tree)));
    if (!splices)
      return std::unexpected(std::format("{}: {}", o.file.filename().string(), splices.error()));
    if (!splices->empty())
      out.push_back({o.file, std::move(*splices)});
  }
  return out;
}

/// Makes an edit of the root file from its bytes and their reading
/// (`Session::edit_root`). Run on the engine thread.
using RootEdit = std::function<beamer::EditResult(std::string_view bytes, const Node& tree)>;

/// Where the unsaved edits of `file` are written when the app stops
/// unexpectedly: beside it, `talk.tex.unsaved`.
[[nodiscard]] std::filesystem::path rescue_path(std::filesystem::path file)
{
  file += ".unsaved";
  return file;
}

class Session
{
public:
  /// Called on the engine thread with each new snapshot, in order.
  using Listener = std::function<void(std::shared_ptr<const Snapshot>)>;
  /// Called on the engine thread as the truth build of reading `revision`
  /// runs (`engine::BuildJob::progress`).
  using Progress = std::function<void(std::uint64_t revision, const engine::BuildProgress&)>;

  Session(Options options, Listener listener, Progress progress = {})
    : options_{std::move(options)}, listener_{std::move(listener)}, progress_{std::move(progress)},
      latest_{std::make_shared<const Snapshot>()}, thread_{[this](const std::stop_token& stop) {
        engine::Loop loop;
        loop.start(run(), stop);
        loop.run();
      }}
  {
    last_words_ = add_last_words([this] { rescue(); });
  }
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;
  /// Stops a build in progress and waits for the thread.
  ~Session()
  {
    forget_last_words(last_words_);
    stop();
  }

  /// Stops a build in progress and waits for the thread. The session stays
  /// whole, but later requests reach no one. The window stops it before Qt
  /// takes its widgets down and destroys it after.
  void stop()
  {
    // Stop the thread first, so the build stopped here sees why
    // (`stopped_for_a_reason`).
    thread_.request_stop();
    {
      const std::scoped_lock lock{mutex_};
      build_stop_.request_stop();
    }
    if (thread_.joinable())
      thread_.join();
  }

  /// Open the deck whose root file is `root`, in place of any other. Its
  /// builds do not wait on the fonts in `build_without`, as with the
  /// `build_without` request.
  void open(std::filesystem::path root, std::vector<std::string> build_without = {})
  {
    Request r = ask(Kind::open, std::move(root));
    r.fonts = std::move(build_without);
    post(std::move(r), true);
  }
  /// Write `bytes` to `file`, then read again and build. When `base`, the
  /// bytes the change was made to, is the file as the session holds it, the
  /// change joins the undo history and is written if the disk still holds
  /// what was last read or written. Otherwise it is written only if the
  /// disk holds `base`.
  void save(std::filesystem::path file, std::string base, std::string bytes)
  { post(ask(Kind::save, std::move(file), std::move(base), std::move(bytes)), true); }
  /// Write `bytes` to `file` whatever the disk holds now: the user chose
  /// their version over an outside change. Then read again and build.
  void overwrite(std::filesystem::path file, std::string bytes)
  { post(ask(Kind::overwrite, std::move(file), {}, std::move(bytes)), true); }
  /// Apply `change`, made to the reading `revision`, as unsaved edits;
  /// then read again and build. Refused (`edit_error`) when the deck has
  /// changed since that reading, or the change does not apply.
  void edit(std::uint64_t revision, Change change)
  {
    Request r = ask(Kind::edit);
    r.revision = revision;
    r.change = std::move(change);
    post(std::move(r), true);
  }
  /// An edit of the root file made from its bytes when the request is
  /// handled, not as the window last saw them. It suits self-contained edits
  /// such as theme lines, which `edit` would refuse if the reading moved on.
  void edit_root(RootEdit make)
  {
    Request r = ask(Kind::edit_root);
    r.root_edit = std::move(make);
    post(std::move(r), true);
  }
  void undo() { post(ask(Kind::undo), true); }
  void redo() { post(ask(Kind::redo), true); }
  /// Write every unsaved file now (⌘S), but those in conflict.
  void save_all() { post(ask(Kind::save_all), false); }
  /// Drop the unsaved edits of `file` and read it from disk again.
  void discard(std::filesystem::path file) { post(ask(Kind::discard, std::move(file)), true); }
  /// For a file in `Snapshot::rescued`: with `keep`, its rescued edits
  /// become unsaved edits in one undoable step. Either way the rescued copy
  /// is removed.
  void restore(std::filesystem::path file, bool keep)
  {
    Request r = ask(Kind::restore, std::move(file));
    r.keep = keep;
    post(std::move(r), true);
  }
  /// Read every file again and build.
  void reload() { post(ask(Kind::reload), true); }
  /// Stop waiting on `fonts` (`Snapshot::fonts_held`) and build; TeX asks
  /// for them and the system offers them as usual. Holds for every later
  /// build until another deck is opened.
  void build_without(std::vector<std::string> fonts)
  {
    Request r = ask(Kind::build_without);
    r.fonts = std::move(fonts);
    post(std::move(r), true);
  }
  /// Use `options` from now on: a build in progress is stopped and the deck
  /// built again. An empty build folder keeps the current one.
  void configure(Options options)
  {
    Request r = ask(Kind::configure);
    r.options = std::make_shared<const Options>(std::move(options));
    post(std::move(r), true);
  }
  /// Compare the files with the disk; if any changed, read again and
  /// build. A build in progress is not stopped for the check.
  void check_disk() { post(ask(Kind::check), false); }

  [[nodiscard]] std::shared_ptr<const Snapshot> latest() const
  {
    const std::scoped_lock lock{latest_mutex_};
    return latest_;
  }

private:
  enum class Kind : std::uint8_t
  {
    open,
    save,
    overwrite,
    reload,
    check,
    edit,
    edit_root,
    undo,
    redo,
    save_all,
    discard,
    restore,
    configure,
    build_without,
  };
  struct Request
  {
    Kind kind{Kind::reload};
    bool keep{false};
    std::filesystem::path file;
    std::string base;
    std::string bytes;
    std::uint64_t revision{0};
    Change change;
    RootEdit root_edit;
    std::shared_ptr<const Options> options;
    std::vector<std::string> fonts;
  };
  [[nodiscard]] static constexpr std::string_view kind_name(Kind k)
  {
    switch (k)
    {
      case Kind::open:
        return "open";
      case Kind::save:
        return "save";
      case Kind::overwrite:
        return "overwrite";
      case Kind::reload:
        return "reload";
      case Kind::check:
        return "check";
      case Kind::edit:
        return "edit";
      case Kind::edit_root:
        return "edit_root";
      case Kind::undo:
        return "undo";
      case Kind::redo:
        return "redo";
      case Kind::save_all:
        return "save_all";
      case Kind::discard:
        return "discard";
      case Kind::restore:
        return "restore";
      case Kind::configure:
        return "configure";
      case Kind::build_without:
        return "build_without";
    }
    return "?";
  }
  [[nodiscard]] static Request ask(Kind kind, std::filesystem::path file = {}, std::string base = {},
                                   std::string bytes = {})
  {
    Request r;
    r.kind = kind;
    r.file = std::move(file);
    r.base = std::move(base);
    r.bytes = std::move(bytes);
    return r;
  }

  /// What one round of requests did to the files.
  struct Round;
  void handle(Request& r, Round& round);
  // One request of each kind, as `handle` hands it on.
  void open_root(const Request& r, Round& round);
  void save_file(const Request& r, Round& round);
  /// A save of bytes made to a version of the file the session no longer
  /// holds.
  void save_over_base(const Request& r, Round& round);
  void overwrite_file(const Request& r, Round& round);
  void apply_edit(Request& r, Round& round);
  void restore_rescued(const Request& r, Round& round);
  void apply_root_edit(const Request& r, Round& round);
  /// Make `change` to `now` through the history as the round's edit. False,
  /// with the edit's error set, when it fails.
  bool perform(Files& now, Change change, Round& round);
  void step_history(bool undo, Round& round);
  void discard_file(const Request& r, Round& round);
  void reconfigure(const Request& r, Round& round);
  /// Handle a round's requests, then set the autosave and compare the
  /// files with the disk as they ask.
  void handle_round(std::vector<Request>& requests, const Snapshot& before, Round& round);
  /// Files changed on disk since they were read: read again, or held back
  /// in conflict when they have unsaved edits.
  void compare_with_disk(Round& round);
  /// Unsaved bytes stand in for the disk's; the disk's are kept as read.
  [[nodiscard]] std::optional<std::string> read_through(const std::filesystem::path& p);
  /// Read the deck again as the newest reading. Null when the root cannot be
  /// read; the deck is then closed and that published.
  [[nodiscard]] std::shared_ptr<const Source> read_deck(Snapshot& next);
  /// Holds the build while the deck names fonts this computer can download
  /// and has not, until they are installed (`reload`) or skipped
  /// (`build_without`). True, and published, when it waits.
  [[nodiscard]] bool wait_for_fonts(const std::shared_ptr<const Source>& source, Snapshot& next);
  /// Publish that `source` is building, and return the options it builds
  /// with.
  [[nodiscard]] compile::Options start_build(const std::shared_ptr<const Source>& source, Round& round);
  /// Takes the truth build of `source` as the newest and publishes it.
  /// Returns the result to locate, or nothing when there is none to locate.
  [[nodiscard]] std::optional<Result> take_truth(const std::shared_ptr<const Source>& source,
                                                 std::expected<compile::Built, std::string> truth, Snapshot& next);
  /// The located build made the newest, on show, and published.
  void publish_located(Result result, std::expected<compile::Locator, std::string> locator, Snapshot& next);
  /// Read the deck again, build it and locate it, publishing each step;
  /// a request stops it (`build_stop`).
  engine::Task<void> read_and_build(std::stop_token stop, std::stop_token build_stop, Round round);
  /// Write the unsaved files, but those in conflict.
  void write_unsaved(Round& round);
  /// Reports a refused save. The file is held in conflict only when it
  /// changed on disk; a failed write keeps it unsaved.
  void refuse(const std::filesystem::path& file, engine::SaveRefused why, Round& round);
  /// The deck's files as the session holds them: unsaved edits included.
  [[nodiscard]] Files current() const;
  /// Keep the bytes of `files` that differ from the disk as unsaved.
  void take(const Files& files);
  void forget_deck();
  /// The last words (`add_last_words`): every unsaved file written beside
  /// itself (`rescue_path`), from the copy `publish` keeps.
  void rescue()
  {
    std::unique_lock lock{rescue_mutex_, std::defer_lock};
    if (!lock.try_lock_for(std::chrono::seconds{1}))
      return;
    for (const auto& [path, bytes] : rescue_)
    {
      const std::filesystem::path to = rescue_path(path);
      std::ofstream out(to, std::ios::binary | std::ios::trunc);
      out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
      out.close();
      std::cerr << std::format("deck: {}: {}\n", to.string(),
                               out ? "the unsaved edits are kept here" : "could not keep the unsaved edits here")
                << std::flush;
    }
  }
  /// Which files of `source_` have rescued edits beside them.
  void find_rescued()
  {
    rescued_.clear();
    require(source_ != nullptr, "rescued edits are looked for once the deck is read");
    for (const auto& [path, file] : source_->deck.files)
    {
      std::error_code ec;
      if (std::filesystem::is_regular_file(rescue_path(path), ec))
        rescued_.push_back(path);
    }
  }

  void post(Request r, bool stops_build)
  {
    trace("session", "asked: {}{}", kind_name(r.kind), stops_build ? ", stopping the build" : "");
    {
      const std::scoped_lock lock{mutex_};
      queue_.push_back(std::move(r));
      if (stops_build)
        build_stop_.request_stop();
    }
    waker_.wake();
  }

  /// A build of this round was stopped: by a request, which is then
  /// waiting and starts the next build, or by the session closing. A stop
  /// with neither would leave the window showing "Building…" for good.
  void stopped_for_a_reason(const std::stop_token& stop, std::string_view what)
  {
    bool asked = false;
    {
      const std::scoped_lock lock{mutex_};
      asked = !queue_.empty();
    }
    trace("session", "{} stopped{}", what, asked ? ", a request waiting" : stop.stop_requested() ? ", closing" : "");
    require(asked || stop.stop_requested(), "a build is stopped only by a request or by closing");
  }

  /// What a snapshot about to be published and the files behind it must
  /// agree on, since the window trusts both.
  void require_consistent(const Snapshot& s) const
  {
    require(std::ranges::all_of(unsaved_, [&](const auto& u) { return disk_.contains(u.first); }),
            "every file with unsaved edits has bytes read from disk");
    require(std::ranges::all_of(conflicts_, [&](const auto& p) { return unsaved_.contains(p); }),
            "a conflict is a file with unsaved edits");
    require(s.state != State::closed || (!s.source && !s.latest), "closed has no reading and no build");
    require(s.state != State::building || (s.source && !s.latest), "building has a reading and no build of it yet");
    require(s.state != State::locating || (s.latest && s.latest == s.shown), "locating shows the build it is locating");
    require(s.state != State::ready || (s.source && s.latest && s.latest == s.shown), "ready shows the newest build");
    require(!s.latest || s.latest->source == s.source, "the newest build is of the newest reading");
    require(!s.shown || s.shown->succeeded(), "the build on show made a PDF");
    {
      const std::scoped_lock lock{latest_mutex_};
      require(!s.source || !latest_->source || s.source->revision >= latest_->source->revision,
              "a snapshot never goes back to an older reading");
    }
  }

  /// Called on the engine thread only.
  void publish(Snapshot s)
  {
    require(std::this_thread::get_id() == thread_.get_id(), "a snapshot is published on the engine thread only");
    require_consistent(s);
    s.resolved = colours_;
    s.theme_catalogue = theme_options_;
    s.unsaved.clear();
    for (const auto& [path, bytes] : unsaved_)
      s.unsaved.push_back(path);
    s.conflicts.assign(conflicts_.begin(), conflicts_.end());
    s.rescued = rescued_;
    {
      const std::scoped_lock lock{rescue_mutex_};
      rescue_ = unsaved_;
    }
    s.can_undo = history_.can_undo();
    s.can_redo = history_.can_redo();
    std::shared_ptr<const Snapshot> made;
    {
      const std::scoped_lock lock{latest_mutex_};
      s.number = latest_->number + 1;
      made = std::make_shared<const Snapshot>(std::move(s));
      latest_ = made;
    }
    trace("session", "snapshot {}: {}, source {}, shown {}", made->number, state_name(made->state),
          made->source ? made->source->revision : 0,
          made->shown && made->shown->source ? made->shown->source->revision : 0);
    if (listener_)
      listener_(made);
  }

  [[nodiscard]] compile::Options compile_options() const
  {
    // A build of the same inputs as the last is read back, not run again
    // (`compile::Options::reuse`); Reload from disk runs them all.
    compile::Options o = compile_options_for(options_, root_);
    o.reuse = true;
    return o;
  }

  /// The session's work, on the engine thread's loop, until the thread is
  /// asked to stop.
  engine::Task<void> run();
  /// Resolve the colors (`resolve_colours`) when the preamble changed since
  /// last time, and publish them. A request stops it like a build, and it
  /// runs again when the session is next idle.
  engine::Task<void> probe_colours(std::stop_token stop);

  Options options_;
  Listener listener_;
  // Set once, before the thread starts: read by it only.
  Progress progress_;

  std::mutex mutex_;
  std::deque<Request> queue_;
  /// Wakes `run` for a request.
  engine::Waker waker_;
  /// Stops the build in progress; a new one for each round of requests.
  std::stop_source build_stop_;

  mutable std::mutex latest_mutex_;
  std::shared_ptr<const Snapshot> latest_;

  // Owned by the engine thread.
  std::filesystem::path root_;
  std::uint64_t revision_{0};
  /// The deck's colors as TeX last resolved them, and the probe that did
  /// (`resolve_colours`): run again only when that would differ.
  std::shared_ptr<const beamer::ResolvedLook> colours_;
  std::string probed_;
  /// The theme catalog last read (`theme_catalogue_for`), and the theme
  /// lines it was read for.
  std::shared_ptr<const ThemeCatalogue> theme_options_;
  std::string theme_options_key_;
  /// Beamer's own files (`beamer_base_files`), read once.
  std::optional<std::vector<std::string>> beamer_base_;
  /// The newest reading, as the engine thread made it.
  std::shared_ptr<const Source> source_;
  /// Each file's bytes as last read from or written to disk; for a file
  /// with unsaved edits, as they were before the first of them.
  Files disk_;
  /// The edited bytes of files with unsaved edits.
  Files unsaved_;
  /// Unsaved files changed on disk by something else.
  std::set<std::filesystem::path> conflicts_;
  /// Fonts to build the open deck without, though they can be downloaded
  /// (`build_without`, `open`).
  std::set<std::string> fonts_allowed_;
  History history_;
  /// When the unsaved edits are next autosaved; none when not due.
  std::optional<std::chrono::steady_clock::time_point> autosave_due_;
  /// Files of the deck with rescued edits beside them (`find_rescued`).
  std::vector<std::filesystem::path> rescued_;

  // Any thread: the unsaved edits as last published, for `rescue`.
  std::timed_mutex rescue_mutex_;
  Files rescue_;
  std::uint64_t last_words_{0};

  // Last, so it starts after the rest exists and stops before it goes.
  std::jthread thread_;
};

// What the window shows, worked out here so that it is tested without a
// window (widgets hold no logic).

/// A frame as the window lists it.
struct FrameItem
{
  /// 1-based, in presentation order.
  std::size_t number{0};
  /// Its title with runs of white space made one space; empty if none.
  std::string title;
  /// The section it is in, if any.
  std::string section;
  /// The outline entry, which points into the reading it came from.
  const beamer::OutlineEntry* entry{nullptr};
  /// Its pages, 1-based; nullopt when the build's frames do not match the
  /// reader's, so pages cannot be given to frames.
  std::optional<beamer::FramePages> pages;

  [[nodiscard]] int slides() const { return pages ? pages->last - pages->first + 1 : 0; }
};

namespace detail
{

[[nodiscard]] std::string one_line(std::string_view s)
{
  std::string out;
  bool space = false;
  for (const char c : s)
  {
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
    {
      space = !out.empty();
      continue;
    }
    if (space)
      out.push_back(' ');
    space = false;
    out.push_back(c);
  }
  return out;
}

} // namespace detail

/// An outline entry's own title on one line; empty if it has none.
[[nodiscard]] std::string entry_title(const beamer::OutlineEntry& e)
{ return e.title ? detail::one_line(text(*e.title, e.bytes)) : std::string{}; }

namespace detail
{

/// The written frames of `source` (`kind` frame) or the generated ones
/// (`kind` generated), with their pages from `nav` when it has as many.
/// Written frames are numbered from 1, generated ones 0.
[[nodiscard]] std::vector<FrameItem> items_of(const Source& source, std::span<const beamer::FramePages> nav,
                                              beamer::OutlineKind kind)
{
  const bool written = kind == beamer::OutlineKind::frame;
  std::vector<FrameItem> out;
  std::string section;
  const bool paged = nav.size() == (written ? source.outline.frames : source.outline.generated);
  for (const beamer::OutlineEntry& e : source.outline.entries)
  {
    if (e.kind == beamer::OutlineKind::section)
    {
      section = entry_title(e);
      continue;
    }
    if (e.kind != kind)
      continue;
    const std::optional<Span>& title = written ? e.view.title : e.title;
    FrameItem item;
    item.number = written ? out.size() + 1 : 0;
    item.title = title ? one_line(text(*title, e.bytes)) : std::string{};
    item.section = section;
    item.entry = &e;
    if (paged)
      item.pages = nav[out.size()];
    out.push_back(std::move(item));
  }
  return out;
}

} // namespace detail

/// The frames of `source`, with their pages from `nav` (a build of the same
/// reading, or none).
[[nodiscard]] std::vector<FrameItem> frame_items(const Source& source, std::span<const beamer::FramePages> nav)
{ return detail::items_of(source, nav, beamer::OutlineKind::frame); }

/// The frames section hooks made (`\AtBeginSection{…}`), numbered 0, with
/// their pages from `generated_nav` (a build's `generated_nav`, or none).
/// `entry` is the generated entry: the hook's file, span and line.
[[nodiscard]] std::vector<FrameItem> generated_items(const Source& source,
                                                     std::span<const beamer::FramePages> generated_nav)
{ return detail::items_of(source, generated_nav, beamer::OutlineKind::generated); }

/// The Frames list in presentation order: the written frames and the
/// generated ones between them, as the outline orders them.
[[nodiscard]] std::vector<const FrameItem*> listed(const Source& source, std::span<const FrameItem> frames,
                                                   std::span<const FrameItem> generated)
{
  std::vector<const FrameItem*> out;
  std::size_t f = 0;
  std::size_t g = 0;
  for (const beamer::OutlineEntry& e : source.outline.entries)
  {
    if (e.kind == beamer::OutlineKind::frame && f < frames.size())
      out.push_back(&frames[f++]);
    if (e.kind == beamer::OutlineKind::generated && g < generated.size())
      out.push_back(&generated[g++]);
  }
  return out;
}

/// The generated frame whose pages hold `page`.
[[nodiscard]] const FrameItem* generated_at(std::span<const FrameItem> generated, int page)
{
  for (const FrameItem& f : generated)
    if (f.pages && f.pages->first <= page && page <= f.pages->last)
      return &f;
  return nullptr;
}

/// The section command behind a page made outside the frames, such as a
/// theme's section break. It is the last `\section` or kin right before the
/// next frame, with no frame between. Null for a page at no section, such
/// as a theme's title page, or when the frames' pages are not known.
[[nodiscard]] const beamer::OutlineEntry* section_at(const Source& source, std::span<const FrameItem> frames, int page)
{
  const FrameItem* next = nullptr;
  for (const FrameItem& f : frames)
  {
    if (!f.pages)
      return nullptr;
    if (f.pages->first > page)
    {
      next = &f;
      break;
    }
  }
  const beamer::OutlineEntry* section = nullptr;
  for (const beamer::OutlineEntry& e : source.outline.entries)
  {
    if (next != nullptr && &e == next->entry)
      return section;
    if (e.kind == beamer::OutlineKind::section)
      section = &e;
    else if (e.kind == beamer::OutlineKind::frame)
      section = nullptr;
  }
  // After the last frame: a section written after it, if any.
  return next == nullptr ? section : nullptr;
}

/// The frame (1-based) a page belongs to.
[[nodiscard]] std::optional<std::size_t> frame_of_page(std::span<const FrameItem> frames, int page)
{
  for (const FrameItem& f : frames)
    if (f.pages && f.pages->first <= page && page <= f.pages->last)
      return f.number;
  return std::nullopt;
}

/// One frame of a talk: what the presenter view says about its pages.
struct TalkFrame
{
  /// 1-based among the written frames; 0 for one a section hook made.
  std::size_t number{0};
  std::string title;
  beamer::FramePages pages;
  /// Its `\note`s' text as written, white space within a paragraph made
  /// one space, paragraphs and notes a blank line apart; empty if none.
  std::string notes;
};

/// A talk: one build's pages, frozen when presenting starts, so that a
/// rebuild never changes what is on screen. Owns what it holds; the
/// reading it came from may go.
struct Talk
{
  /// The PDF's bytes.
  std::shared_ptr<const std::string> pdf;
  int pages{0};
  /// The frames with pages, in page order.
  std::vector<TalkFrame> frames;

  /// The frame 1-based `page` is part of. Null for a page no frame claims,
  /// such as a theme's title page, or when frames could not be paged.
  [[nodiscard]] const TalkFrame* frame_at(int page) const
  {
    for (const TalkFrame& f : frames)
      if (f.pages.first <= page && page <= f.pages.last)
        return &f;
    return nullptr;
  }
  /// Which step of its frame `page` is, from 1, and how many steps there
  /// are; 1 of 1 for a page no frame claims.
  [[nodiscard]] std::pair<int, int> step_of(int page) const
  {
    const TalkFrame* f = frame_at(page);
    if (f == nullptr)
      return {1, 1};
    return {page - f->pages.first + 1, f->pages.last - f->pages.first + 1};
  }
  [[nodiscard]] std::string_view notes_of(int page) const
  {
    const TalkFrame* f = frame_at(page);
    return f != nullptr ? std::string_view{f->notes} : std::string_view{};
  }
  /// `page` kept to the talk's pages.
  [[nodiscard]] int clamp(int page) const { return std::clamp(page, 1, std::max(pages, 1)); }
  [[nodiscard]] int next(int page) const { return clamp(page + 1); }
  [[nodiscard]] int previous(int page) const { return clamp(page - 1); }
};

namespace detail
{

/// A note's text for reading aloud from: paragraphs kept, white space in
/// each made one space.
[[nodiscard]] std::string tidy_note(std::string_view note)
{
  std::string out;
  std::string paragraph;
  auto flush = [&] {
    const std::string line = one_line(paragraph);
    if (!line.empty())
    {
      if (!out.empty())
        out += "\n\n";
      out += line;
    }
    paragraph.clear();
  };
  for (const auto part : std::views::split(note, '\n'))
  {
    const std::string_view l{part.begin(), part.end()};
    if (l.find_first_not_of(" \t\r") == std::string_view::npos)
    {
      flush();
    }
    else
    {
      paragraph += l;
      paragraph += ' ';
    }
  }
  flush();
  return out;
}

} // namespace detail

/// The talk of a reading and its build (`compile::Built`). A frame whose
/// pages are unknown is left out, so its pages belong to no frame.
[[nodiscard]] Talk make_talk(const Source& source, std::span<const beamer::FramePages> nav,
                             std::span<const beamer::FramePages> generated_nav, std::shared_ptr<const std::string> pdf,
                             int pages)
{
  Talk t;
  t.pdf = std::move(pdf);
  t.pages = pages;
  const std::vector<FrameItem> written = frame_items(source, nav);
  const std::vector<FrameItem> generated = generated_items(source, generated_nav);
  for (const FrameItem* item : listed(source, written, generated))
  {
    if (!item->pages)
      continue;
    TalkFrame f;
    f.number = item->number;
    f.title = item->title;
    f.pages = *item->pages;
    if (item->entry != nullptr && item->number != 0)
      for (const Span& s : item->entry->view.notes)
      {
        const std::string note = detail::tidy_note(text(s, item->entry->bytes));
        if (note.empty())
          continue;
        if (!f.notes.empty())
          f.notes += "\n\n";
        f.notes += note;
      }
    t.frames.push_back(std::move(f));
  }
  std::ranges::sort(t.frames, {}, [](const TalkFrame& f) { return f.pages.first; });
  return t;
}

/// The talk of a finished build; empty (no pages) if it made no PDF.
[[nodiscard]] Talk make_talk(const Result& r)
{
  if (!r.succeeded() || !r.source || !r.truth)
    return {};
  return make_talk(*r.source, r.truth->nav, r.truth->generated_nav, r.pdf, r.truth->log.pages);
}

/// Where to be in `now` after being on `page` of `old`: the same step of
/// the same frame, found by number and title, else by title nearest its old
/// place, else by number. A frame with fewer steps now gives its last. When
/// no frame matches, the same page number, kept to the new pages.
[[nodiscard]] int refreshed(const Talk& old, int page, const Talk& now)
{
  const TalkFrame* was = old.frame_at(page);
  if (was == nullptr)
    return now.clamp(page);
  const int step = page - was->pages.first;
  auto same_kind = [&](const TalkFrame& f) { return (f.number == 0) == (was->number == 0); };
  const TalkFrame* found = nullptr;
  for (const TalkFrame& f : now.frames)
    if (same_kind(f) && f.number == was->number && f.title == was->title && was->number != 0)
      found = &f;
  if (found == nullptr && !was->title.empty())
  {
    int best = std::numeric_limits<int>::max();
    for (const TalkFrame& f : now.frames)
      if (same_kind(f) && f.title == was->title)
      {
        const int distance = std::abs(f.pages.first - was->pages.first);
        if (distance < best)
        {
          best = distance;
          found = &f;
        }
      }
  }
  if (found == nullptr && was->number != 0)
    for (const TalkFrame& f : now.frames)
      if (f.number == was->number)
        found = &f;
  if (found == nullptr)
    return now.clamp(page);
  return std::min(found->pages.first + step, found->pages.last);
}

/// The part of a file the source pane shows: whole lines, from the first
/// line of a frame to its last, or the whole file.
struct Narrowed
{
  std::filesystem::path file;
  /// Bytes of the file shown.
  Span span;
  /// The file's line number of the first line shown.
  std::size_t first_line{1};
  /// The frame's indent, taken off each line shown so the frame starts at
  /// the pane's left edge, and put back on each nonempty line written.
  /// Empty when some line would not come back as it was.
  std::string indent{};
  /// The part's final newline is hidden and written back after it, so the
  /// editor has no empty last line before the locked line that follows.
  bool closed{false};
};

namespace detail
{

/// Each line of `text` given to `f(line, last)`, without its newline.
template<std::invocable<std::string_view, bool> F>
void each_line(std::string_view text, F&& f)
{
  std::size_t at = 0;
  while (at <= text.size())
  {
    const std::size_t eol = text.find('\n', at);
    if (eol == std::string_view::npos)
    {
      f(text.substr(at), true);
      return;
    }
    f(text.substr(at, eol - at), false);
    at = eol + 1;
  }
}

/// The spaces and tabs a line starts with.
[[nodiscard]] std::string_view leading_blank(std::string_view line)
{
  const std::size_t n = line.find_first_not_of(" \t");
  return line.substr(0, n == std::string_view::npos ? line.size() : n);
}

} // namespace detail

/// `indent` off the front of each line of `text` that has it.
[[nodiscard]] std::string dedent(std::string_view text, std::string_view indent)
{
  if (indent.empty())
    return std::string{text};
  std::string out;
  out.reserve(text.size());
  detail::each_line(text, [&](std::string_view line, bool last) {
    out.append(line.starts_with(indent) ? line.substr(indent.size()) : line);
    if (!last)
      out.push_back('\n');
  });
  return out;
}

/// `indent` on the front of each line of `text` that is not empty.
[[nodiscard]] std::string reindent(std::string_view text, std::string_view indent)
{
  if (indent.empty())
    return std::string{text};
  std::string out;
  out.reserve(text.size() + indent.size() * 8);
  detail::each_line(text, [&](std::string_view line, bool last) {
    if (!line.empty())
    {
      out.append(indent);
      out.append(line);
    }
    if (!last)
      out.push_back('\n');
  });
  return out;
}

/// `indent` when every line of `body` is empty or goes on past it, so that
/// `reindent` gives the bytes back exactly; else none.
[[nodiscard]] std::string common_indent(std::string_view body, std::string_view indent)
{
  // An empty line, the one after the last newline included, does not count.
  const bool all = !indent.empty() && std::ranges::all_of(std::views::split(body, '\n'), [&](const auto& part) {
    const std::string_view line{part.begin(), part.end()};
    return line.empty() || (line.starts_with(indent) && line.size() > indent.size());
  });
  return all ? std::string{indent} : std::string{};
}

/// What the pane shows of `bytes`: the part `n` names, less its indent.
[[nodiscard]] std::string shown_text(std::string_view bytes, const Narrowed& n)
{
  std::string_view part = bytes.substr(n.span.begin, n.span.size());
  if (n.closed && part.ends_with('\n'))
    part.remove_suffix(1);
  return dedent(part, n.indent);
}

/// Where a byte of the file at `offset` (within `n`) is in `shown_text`.
[[nodiscard]] std::size_t shown_offset(std::string_view bytes, const Narrowed& n, std::size_t offset)
{
  const std::string_view part = bytes.substr(n.span.begin, n.span.size());
  const std::size_t want = std::min(offset, n.span.end) - std::min(offset, n.span.begin);
  // The closing newline is not shown: past the last character.
  const std::size_t shown_size = part.size() - (n.closed && part.ends_with('\n') ? 1 : 0);
  if (n.indent.empty())
    return std::min(want, shown_size);
  std::size_t taken = 0;
  std::size_t line_start = 0;
  while (line_start < want)
  {
    const std::size_t eol = part.find('\n', line_start);
    const std::size_t line_end = eol == std::string_view::npos ? part.size() : eol;
    if (part.substr(line_start, line_end - line_start).starts_with(n.indent))
      taken += std::min(n.indent.size(), want - line_start);
    if (eol == std::string_view::npos)
      break;
    line_start = eol + 1;
  }
  return std::min(want, shown_size) - std::min(taken, std::min(want, shown_size));
}

/// Where byte `shown` of `shown_text` is in the file: `shown_offset`
/// turned round. A place in a line's indent, which is not shown, is the
/// line's first shown byte.
[[nodiscard]] std::size_t file_offset(std::string_view bytes, const Narrowed& n, std::size_t shown)
{
  const std::string_view part = bytes.substr(n.span.begin, n.span.size());
  std::size_t line_start = 0;
  std::size_t shown_start = 0;
  while (true)
  {
    const std::size_t eol = part.find('\n', line_start);
    const std::size_t line_end = eol == std::string_view::npos ? part.size() : eol;
    const std::string_view line = part.substr(line_start, line_end - line_start);
    const std::size_t cut = !n.indent.empty() && line.starts_with(n.indent) ? n.indent.size() : 0;
    const std::size_t shown_end = shown_start + line.size() - cut;
    if (shown <= shown_end || eol == std::string_view::npos)
      return n.span.begin + std::min(line_start + cut + (shown - std::min(shown, shown_start)), line_end);
    shown_start = shown_end + 1; // the newline
    line_start = eol + 1;
  }
}

/// The whole lines holding the frame of `e`.
[[nodiscard]] Narrowed narrow(const beamer::OutlineEntry& e)
{
  const std::string_view bytes = e.bytes;
  return {
    *e.file,
    {line_begin(bytes, std::min(e.span.begin, bytes.size())), line_after(bytes, std::min(e.span.end, bytes.size()))},
    e.line};
}

/// The whole lines of `file` (its bytes `bytes`) that hold `span`, for
/// the source pane: an entry of a .bib file, say.
[[nodiscard]] Narrowed narrow_lines(const std::filesystem::path& file, std::string_view bytes, Span span)
{
  const std::size_t begin = line_begin(bytes, std::min(span.begin, bytes.size()));
  return {file, {begin, line_after(bytes, std::min(span.end, bytes.size()))}, line_of(bytes, begin)};
}

/// The source a selection stands for.
struct Selected
{
  std::filesystem::path file;
  Span span;
};

/// Where an entry of the deck's bibliography is written.
using Citation = Selected;

/// The entry `key` in the deck's .bib files, in the order they are named
/// (the first holding it is the one BibTeX and biber use).
[[nodiscard]] std::optional<Citation> find_citation(const Source& source, std::string_view key)
{
  for (const std::filesystem::path& bib : source.deck.bibliographies)
  {
    const auto it = source.deck.files.find(bib);
    if (it == source.deck.files.end())
      continue;
    const std::vector<beamer::BibEntry> entries = beamer::bib_entries(it->second.bytes);
    if (const beamer::BibEntry* e = beamer::find_bib_entry(entries, it->second.bytes, key))
      return Citation{bib, e->span};
  }
  return std::nullopt;
}

/// The citation key in a named destination: biblatex's `cite.0@knuth`,
/// with the refsection's number first, or hyperref's `cite.knuth`.
[[nodiscard]] std::string_view anchor_key(std::string_view name)
{
  if (!name.starts_with("cite."))
    return {};
  name.remove_prefix(5);
  if (const std::size_t at = name.find('@');
      at != std::string_view::npos &&
      std::ranges::all_of(name.substr(0, at), [](char c) { return c >= '0' && c <= '9'; }))
    name.remove_prefix(at + 1);
  return name;
}

/// A frame split for the source pane. The `\begin{frame}` lines and the
/// closing line are shown but locked; only the lines between are edited.
struct Fenced
{
  Narrowed body;
  Span head;
  Span foot;
};

/// The frame of `e` fenced, when its body starts on a line of its own and
/// `\end{frame}` begins its line; else nothing, and the pane shows it whole.
[[nodiscard]] std::optional<Fenced> fence(const beamer::OutlineEntry& e)
{
  const Narrowed whole_frame = narrow(e);
  const std::string_view bytes = e.bytes;
  auto blank = [&](std::size_t from, std::size_t to) {
    return std::ranges::all_of(bytes.substr(from, to - from),
                               [](char c) { return c == ' ' || c == '\t' || c == '\r'; });
  };
  const Span body = e.view.body;
  if (body.begin < whole_frame.span.begin || body.end > whole_frame.span.end || body.begin > body.end)
    return std::nullopt;
  // The body's first line: after the rest of the line its arguments end on.
  const std::size_t eol = bytes.find('\n', body.begin);
  if (eol == std::string_view::npos || !blank(body.begin, eol))
    return std::nullopt;
  const std::size_t from = eol + 1;
  // `\end{frame}` alone at the start of its line, but for spaces.
  std::size_t to = body.end;
  while (to > 0 && bytes[to - 1] != '\n')
    --to;
  if (!blank(to, body.end) || to < from)
    return std::nullopt;
  const auto skipped = static_cast<std::size_t>(
    std::ranges::count(bytes.substr(whole_frame.span.begin, from - whole_frame.span.begin), '\n'));
  // The frame's own indent: that of its `\begin{frame}` line, if the
  // body and its `\end{frame}` line stand at least as far in.
  const std::string_view head_line = bytes.substr(whole_frame.span.begin);
  const std::string_view indent = detail::leading_blank(head_line.substr(0, head_line.find('\n')));
  std::string shown_indent = common_indent(bytes.substr(from, to - from), indent);
  if (!bytes.substr(to).starts_with(indent))
    shown_indent.clear();
  // The body's final newline belongs to the fence and is not shown.
  const bool closed = to > from && bytes[to - 1] == '\n';
  return Fenced{{whole_frame.file, {from, to}, whole_frame.first_line + skipped, std::move(shown_indent), closed},
                {whole_frame.span.begin, from},
                {to, whole_frame.span.end}};
}

/// The whole of `file`.
[[nodiscard]] Narrowed whole(const std::filesystem::path& file, std::string_view bytes)
{ return {file, {0, bytes.size()}, 1}; }

/// `bytes` with the part `n` shows replaced by `shown`, its indent put
/// back: what saving the source pane writes.
[[nodiscard]] std::string splice_back(std::string_view bytes, const Narrowed& n, std::string_view shown)
{
  std::string back = reindent(shown, n.indent);
  if (n.closed)
    back.push_back('\n');
  std::string out;
  out.reserve(bytes.size() - n.span.size() + back.size());
  out.append(bytes.substr(0, n.span.begin));
  out.append(back);
  out.append(bytes.substr(n.span.end));
  return out;
}

/// The line of the pane (0-based) that shows line `line` of `file`, if it
/// is shown.
[[nodiscard]] std::optional<std::size_t> pane_line(const Narrowed& n, std::string_view bytes,
                                                   const std::filesystem::path& file, std::size_t line)
{
  if (file != n.file || line < n.first_line)
    return std::nullopt;
  const auto shown = static_cast<std::size_t>(std::ranges::count(bytes.substr(n.span.begin, n.span.size()), '\n'));
  const std::size_t k = line - n.first_line;
  // A last line without a newline is shown too.
  const bool open_end = n.span.size() > 0 && bytes[n.span.end - 1] != '\n';
  if (k > shown || (k == shown && !open_end))
    return std::nullopt;
  return k;
}

/// The block a path names, in the blocks of a frame.
[[nodiscard]] const Block* block_at(std::span<const Block> blocks, const beamer::BlockPath& path)
{
  const Block* b = nullptr;
  for (const std::size_t i : path)
  {
    if (i >= blocks.size())
      return nullptr;
    b = &blocks[i];
    blocks = b->children;
  }
  return b;
}

// The selection: one for every pane.

enum class Level : std::uint8_t
{
  frame,    // the whole frame
  title,    // its \frametitle, wherever the theme draws it
  block,    // a block of its body
  subtitle, // its \framesubtitle, likewise
};

struct Selection
{
  /// 1-based, in presentation order.
  std::size_t frame{0};
  Level level{Level::frame};
  /// For `Level::block`: which block.
  beamer::BlockPath block;

  // Written out: GCC 16.2 crashes on a defaulted `operator==` here when
  // another unit imports it.
  [[nodiscard]] bool operator==(const Selection& o) const
  { return frame == o.frame && level == o.level && block == o.block; }
};

/// The block a click on `path` selects. Text of an item selects the item,
/// whose slides, kind and text are what the user means. That covers its
/// first paragraph and later parts drawn as the same bullet
/// (`\uncover<3->{\item A:} \uncover<4->{b}`). A list or block inside an
/// item is selected on its own.
[[nodiscard]] beamer::BlockPath selectable(std::span<const Block> blocks, beamer::BlockPath path)
{
  while (path.size() > 1)
  {
    const Block* child = block_at(blocks, path);
    const Block* parent = block_at(blocks, std::span<const std::size_t>{path}.first(path.size() - 1) |
                                             std::ranges::to<beamer::BlockPath>());
    if (child == nullptr || parent == nullptr || parent->kind != BlockKind::item)
      break;
    const bool own_text = beamer::content_block(*parent) == child;
    const bool more_text = child->kind == BlockKind::text || child->kind == BlockKind::group;
    if (!own_text && !more_text)
      break;
    path.pop_back();
  }
  return path;
}

/// The selection one step out: a block's parent block, then the frame. A
/// frame stays a frame.
[[nodiscard]] Selection widen(Selection s)
{
  if (s.level == Level::block && s.block.size() > 1)
  {
    s.block.pop_back();
    return s;
  }
  s.level = Level::frame;
  s.block.clear();
  return s;
}

/// Where the selection is in the source; nothing when it no longer names
/// anything (the frame, its title or the block is gone).
[[nodiscard]] std::optional<Selected> selected_source(std::span<const FrameItem> frames, const Selection& s)
{
  if (s.frame == 0 || s.frame > frames.size())
    return std::nullopt;
  const beamer::OutlineEntry* e = frames[s.frame - 1].entry;
  if (e == nullptr || e->file == nullptr)
    return std::nullopt;
  switch (s.level)
  {
    case Level::frame:
      return Selected{*e->file, e->view.span};
    case Level::title:
      if (!e->view.title)
        return std::nullopt;
      return Selected{*e->file, *e->view.title};
    case Level::subtitle:
      if (!e->view.subtitle)
        return std::nullopt;
      return Selected{*e->file, *e->view.subtitle};
    case Level::block:
      if (const Block* b = block_at(e->view.blocks, s.block))
        return Selected{*e->file, b->span};
      return std::nullopt;
  }
  return std::nullopt;
}

/// What a click at byte `offset` of `file` selects: the frame's title or
/// subtitle, else the innermost block holding it (`selectable`), else the
/// frame. Nothing outside every frame.
[[nodiscard]] std::optional<Selection> selection_at(std::span<const FrameItem> frames,
                                                    const std::filesystem::path& file, std::size_t offset)
{
  auto holds = [offset](Span s) { return s.begin <= offset && offset < s.end; };
  for (const FrameItem& f : frames)
  {
    const beamer::OutlineEntry* e = f.entry;
    if (e == nullptr || e->file == nullptr || *e->file != file)
      continue;
    // `\end{frame}`'s last byte, and the place just after it, are its own.
    if (!(holds(e->view.span) || offset == e->view.span.end))
      continue;
    Selection s{f.number, Level::frame, {}};
    if (e->view.title_source && (holds(*e->view.title_source) || offset == e->view.title_source->end))
    {
      s.level = Level::title;
      return s;
    }
    if (e->view.subtitle_source && (holds(*e->view.subtitle_source) || offset == e->view.subtitle_source->end))
    {
      s.level = Level::subtitle;
      return s;
    }
    beamer::BlockPath path;
    std::span<const Block> level = e->view.blocks;
    while (true)
    {
      std::optional<std::size_t> in;
      for (std::size_t i = 0; i < level.size(); ++i)
        if (holds(level[i].span) || offset == level[i].span.end)
          in = i;
      if (!in)
        break;
      path.push_back(*in);
      level = level[*in].children;
    }
    if (!path.empty())
    {
      s.level = Level::block;
      s.block = selectable(e->view.blocks, std::move(path));
    }
    return s;
  }
  return std::nullopt;
}

// Editing text in place.

/// What a double-click on the selection edits on the slide: the title's
/// text, or the block's own text (an item's first paragraph). The editor
/// starts with `text`, the source as written.
struct InPlace
{
  std::filesystem::path file;
  Span span;
  std::string text;
};

/// What the selection edits in place; nothing when it has no text of its
/// own (a frame, a list, an environment not read), which the source pane
/// edits instead.
[[nodiscard]] std::optional<InPlace> in_place(std::span<const FrameItem> frames, const Selection& s)
{
  if (s.frame == 0 || s.frame > frames.size())
    return std::nullopt;
  const beamer::OutlineEntry* e = frames[s.frame - 1].entry;
  if (e == nullptr || e->file == nullptr)
    return std::nullopt;
  std::optional<Span> span;
  if (s.level == Level::title)
  {
    span = e->view.title;
  }
  else if (s.level == Level::subtitle)
  {
    span = e->view.subtitle;
  }
  else if (s.level == Level::block)
  {
    if (const Block* b = block_at(e->view.blocks, s.block))
    {
      if (const Block* t = beamer::content_block(*b))
        span = t->content;
      // A listing's lines, as written; not one whose options let TeX in.
      if (b->kind == BlockKind::listing && !(b->options && beamer::listing_lets_tex_in(text(*b->options, e->bytes))))
        span = b->content;
    }
  }
  if (!span)
    return std::nullopt;
  return InPlace{*e->file, *span, std::string{text(*span, e->bytes)}};
}

/// The edit that writes `value` in place of the selection's text, for
/// `Session::edit`, or why it cannot be made. Unchanged text gives an empty
/// change.
[[nodiscard]] std::expected<Change, std::string> edit_in_place(std::span<const FrameItem> frames, const Selection& s,
                                                               std::string_view value)
{
  const auto at = in_place(frames, s);
  if (!at)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "this has no text to edit here; edit it in the source"));
  if (at->text == value)
    return Change{};
  const beamer::OutlineEntry& e = *frames[s.frame - 1].entry;
  beamer::EditResult splices =
    s.level == Level::title      ? beamer::set_title(e.bytes, e.view, beamer::TitlePart::title, value)
    : s.level == Level::subtitle ? beamer::set_title(e.bytes, e.view, beamer::TitlePart::subtitle, value)
    : block_at(e.view.blocks, s.block)->kind == BlockKind::listing
      ? beamer::set_listing(e.bytes, e.view, *block_at(e.view.blocks, s.block), value)
      : beamer::set_content(e.bytes, e.view, *block_at(e.view.blocks, s.block), value);
  if (!splices)
    return std::unexpected(splices.error());
  return Change{{at->file, std::move(*splices)}};
}

/// The selected table, when the selection is one.
[[nodiscard]] const Block* selected_table(std::span<const FrameItem> frames, const Selection& s)
{
  if (s.level != Level::block || s.frame == 0 || s.frame > frames.size())
    return nullptr;
  const beamer::OutlineEntry* e = frames[s.frame - 1].entry;
  if (e == nullptr || e->file == nullptr)
    return nullptr;
  const Block* b = block_at(e->view.blocks, s.block);
  return b != nullptr && b->kind == BlockKind::table ? b : nullptr;
}

/// The edit that writes `value` into one cell of the selected table
/// (`beamer::set_cell`), for `Session::edit`. Unchanged text gives an empty
/// change.
[[nodiscard]] std::expected<Change, std::string> edit_cell(std::span<const FrameItem> frames, const Selection& s,
                                                           std::size_t row, std::size_t cell, std::string_view value)
{
  const Block* table = selected_table(frames, s);
  if (table == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no table is selected"));
  const beamer::OutlineEntry& e = *frames[s.frame - 1].entry;
  beamer::EditResult splices = beamer::set_cell(e.bytes, e.view, *table, row, cell, value);
  if (!splices)
    return std::unexpected(splices.error());
  if (splices->empty())
    return Change{};
  return Change{{*e.file, std::move(*splices)}};
}

/// The selected block's label (a block's title, an item's `[…]`), to edit
/// in place; nothing when it has none.
[[nodiscard]] std::optional<InPlace> label_in_place(std::span<const FrameItem> frames, const Selection& s)
{
  if (s.level != Level::block || s.frame == 0 || s.frame > frames.size())
    return std::nullopt;
  const beamer::OutlineEntry* e = frames[s.frame - 1].entry;
  if (e == nullptr || e->file == nullptr)
    return std::nullopt;
  const Block* b = block_at(e->view.blocks, s.block);
  if (b == nullptr || !b->label)
    return std::nullopt;
  return InPlace{*e->file, *b->label, std::string{text(*b->label, e->bytes)}};
}

/// The edit that writes `value` as the selected block's label
/// (`beamer::set_label`), for `Session::edit`. Unchanged text gives an empty
/// change.
[[nodiscard]] std::expected<Change, std::string> edit_label(std::span<const FrameItem> frames, const Selection& s,
                                                            std::string_view value)
{
  const auto at = label_in_place(frames, s);
  if (!at)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "this has no title to change"));
  const beamer::OutlineEntry& e = *frames[s.frame - 1].entry;
  beamer::EditResult splices = beamer::set_label(e.bytes, e.view, *block_at(e.view.blocks, s.block), value);
  if (!splices)
    return std::unexpected(splices.error());
  if (splices->empty())
    return Change{};
  return Change{{at->file, std::move(*splices)}};
}

// Inline styles in the editor on the slide: `\emph{…}` and its kind shown
// as styled text, not as TeX, and written back as TeX.

/// A style written as a command with one braced argument. `id` tells two
/// commands of one name apart, so that `\emph{a}\emph{b}` stays two.
struct Style
{
  std::string command; // without the backslash: "emph"
  int id{0};
  [[nodiscard]] bool operator==(const Style& o) const { return command == o.command && id == o.id; }
};

/// Text in the same styles, outermost first.
struct Run
{
  std::string text;
  std::vector<Style> styles;
  [[nodiscard]] bool operator==(const Run& o) const { return text == o.text && styles == o.styles; }
};

/// The commands shown as styles. The rest of TeX is shown as written.
[[nodiscard]] bool styled_command(std::string_view name)
{
  static constexpr std::array names{
    std::string_view{"emph"},  std::string_view{"textit"},    std::string_view{"textbf"}, std::string_view{"texttt"},
    std::string_view{"alert"}, std::string_view{"underline"}, std::string_view{"textsl"}, std::string_view{"textsc"}};
  return std::ranges::contains(names, name);
}

namespace detail
{

/// The `}` closing the `{` at `open`, skipping escaped braces. Npos when
/// there is none, or at a `%` comment, which makes the text not ours to
/// restyle.
[[nodiscard]] std::size_t closing_brace(std::string_view s, std::size_t open)
{
  int depth = 0;
  for (std::size_t i = open; i < s.size(); ++i)
  {
    const char c = s[i];
    if (c == '\\')
    {
      ++i;
      continue;
    }
    if (c == '%')
      return std::string_view::npos;
    if (c == '{')
      ++depth;
    if (c == '}' && --depth == 0)
      return i;
  }
  return std::string_view::npos;
}

void read_runs(std::string_view s, std::vector<Style>& open, int& next_id, std::vector<Run>& out)
{
  std::string plain;
  auto flush = [&] {
    if (plain.empty())
      return;
    if (!out.empty() && out.back().styles == open)
      out.back().text += plain;
    else
      out.push_back({std::move(plain), open});
    plain.clear();
  };
  std::size_t i = 0;
  while (i < s.size())
  {
    if (s[i] == '\\')
    {
      std::size_t j = i + 1;
      while (j < s.size() && std::isalpha(static_cast<unsigned char>(s[j])) != 0)
        ++j;
      const std::string_view name = s.substr(i + 1, j - i - 1);
      if (!name.empty() && j < s.size() && s[j] == '{' && styled_command(name))
      {
        const std::size_t close = closing_brace(s, j);
        // An empty argument would leave no text to carry its style.
        if (close != std::string_view::npos && close > j + 1)
        {
          flush();
          open.push_back({std::string{name}, next_id++});
          read_runs(s.substr(j + 1, close - j - 1), open, next_id, out);
          open.pop_back();
          i = close + 1;
          continue;
        }
      }
      // Any other control sequence, or an escaped character, as written.
      const std::size_t end = j > i + 1 ? j : std::min(i + 2, s.size());
      plain.append(s.substr(i, end - i));
      i = end;
      continue;
    }
    plain.push_back(s[i]);
    ++i;
  }
  flush();
}

} // namespace detail

/// `text` as runs of styled text: each `styled_command`, such as `\emph{…}`,
/// becomes the style of its argument. `write_runs` gives `text` back
/// exactly.
[[nodiscard]] std::vector<Run> read_runs(std::string_view text)
{
  std::vector<Run> out;
  std::vector<Style> open;
  int next_id = 1;
  detail::read_runs(text, open, next_id, out);
  return out;
}

/// The TeX for `runs`: a style opened where a run first has it and closed
/// where a run stops having it, nested as the runs list them.
[[nodiscard]] std::string write_runs(std::span<const Run> runs)
{
  std::string out;
  std::vector<Style> open;
  for (const Run& r : runs)
  {
    if (r.text.empty())
      continue;
    std::size_t keep = 0;
    while (keep < open.size() && keep < r.styles.size() && open[keep] == r.styles[keep])
      ++keep;
    for (std::size_t k = open.size(); k > keep; --k)
      out.push_back('}');
    open.resize(keep);
    for (std::size_t k = keep; k < r.styles.size(); ++k)
    {
      out.push_back('\\');
      out.append(r.styles[k].command);
      out.push_back('{');
      open.push_back(r.styles[k]);
    }
    out.append(r.text);
  }
  for (std::size_t k = open.size(); k > 0; --k)
    out.push_back('}');
  return out;
}

// The Format sidebar: what it acts on, and its edits.

/// What the sidebar's settings act on: the selected block if any, its
/// frame, and the deck's root file, with the files they are in.
struct FormatTarget
{
  beamer::Selected at;
  std::filesystem::path frame_file;
  std::filesystem::path root_file;
};

[[nodiscard]] FormatTarget format_target(const Source& source, std::span<const FrameItem> frames,
                                         const std::optional<Selection>& s)
{
  FormatTarget t;
  t.root_file = source.deck.root;
  if (const auto it = source.deck.files.find(source.deck.root); it != source.deck.files.end())
  {
    t.at.root_bytes = it->second.bytes;
    t.at.root_tree = &it->second.tree;
  }
  if (!s || s->frame == 0 || s->frame > frames.size())
    return t;
  const beamer::OutlineEntry* e = frames[s->frame - 1].entry;
  if (e == nullptr || e->file == nullptr)
    return t;
  t.frame_file = *e->file;
  t.at.frame_bytes = e->bytes;
  t.at.frame = &e->view;
  if (s->level != Level::block)
    return t;
  std::span<const Block> level = e->view.blocks;
  for (const std::size_t i : s->block)
  {
    if (i >= level.size())
    {
      t.at.block = nullptr;
      return t;
    }
    t.at.siblings = level;
    t.at.parent = t.at.block;
    t.at.block = &level[i];
    level = t.at.block->children;
  }
  return t;
}

/// The edit that gives a setting `value`, or unsets it for `nullopt`, for
/// `Session::edit`; or why it cannot be made.
[[nodiscard]] std::expected<Change, std::string> format_edit(const FormatTarget& t, const beamer::Setting& s,
                                                             std::optional<std::string_view> value)
{
  auto splices = beamer::change(t.at, s, value);
  if (!splices)
    return std::unexpected(splices.error());
  const std::filesystem::path& file = s.target == beamer::Target::deck ? t.root_file : t.frame_file;
  return Change{{file, std::move(*splices)}};
}

// The Insert menu.

enum class Insert : std::uint8_t
{
  frame,
  item,
  text,
  block,
  equation,
  columns,
  image,
  table,
  code,
  bullets,
  numbers,
  rectangle,
  rounded_rectangle,
  circle,
  arrow,
  line,
  diagram
};

/// An insertion: the edit, and what to select once it is read back.
struct Inserted
{
  Change change;
  Selection select;
};

/// Translates words an edit writes into a deck, such as "New frame", into
/// the deck's language (`beamer::deck_language`), not the app's. Empty when
/// the window's translations have none for that language.
using DeckWords = std::function<std::string(std::string_view language, std::string_view english)>;

/// A new frame's title, as the Insert menu and the Frames list write it.
inline constexpr std::string_view new_frame_words = QT_TRANSLATE_NOOP("DeckText", "New frame");

/// `words` for this deck's language, escaped for TeX. Unset, meaning
/// English, when the deck names no language or `words` is unset.
[[nodiscard]] beamer::Say say_for(const Source& source, const DeckWords& words)
{
  if (!words)
    return {};
  const auto root = source.deck.files.find(source.deck.root);
  if (root == source.deck.files.end())
    return {};
  std::string language = beamer::deck_language(root->second.bytes);
  if (language.empty())
    return {};
  return [words, language = std::move(language)](std::string_view english) {
    const std::string w = words(language, english);
    return w.empty() ? std::string{english} : beamer::tex_escaped(w);
  };
}

} // namespace deck::session

namespace deck::session::detail
{

/// `r` as a change to `file`, or why it cannot be made.
[[nodiscard]] std::expected<Change, std::string> change_in(const std::filesystem::path& file, beamer::EditResult r)
{
  if (!r)
    return std::unexpected(r.error());
  return Change{{file, std::move(*r)}};
}

/// A new frame after `f`; with none selected, after the last frame, or in
/// the root file when there is none.
[[nodiscard]] std::expected<Inserted, std::string>
insert_frame_after(const Source& source, std::span<const FrameItem> frames, const FrameItem* f, const beamer::Say& say)
{
  const TitleForm form = beamer::preferred_title_form(source.outline);
  if (f == nullptr && !frames.empty())
    f = &frames.back();
  if (f != nullptr && f->entry != nullptr && f->entry->file != nullptr)
  {
    auto c = change_in(*f->entry->file, beamer::insert_frame(f->entry->bytes, &f->entry->view,
                                                             beamer::said(say, new_frame_words), form));
    if (!c)
      return std::unexpected(c.error());
    return Inserted{std::move(*c), {f->number + 1, Level::frame, {}}};
  }
  const auto& root = source.deck.files.at(source.deck.root);
  auto c =
    change_in(source.deck.root, beamer::insert_frame(root.bytes, nullptr, beamer::said(say, new_frame_words), form));
  if (!c)
    return std::unexpected(c.error());
  return Inserted{std::move(*c), {frames.size() + 1, Level::frame, {}}};
}

/// Where an insertion into a frame goes: the frame, the selection, the
/// selected block or null for the frame itself, and that block's parent.
struct InsertAt
{
  const beamer::OutlineEntry* entry{nullptr};
  const Selection* selection{nullptr};
  bool on_block{false};
  const Block* block{nullptr};
  beamer::BlockPath parent;
  const Block* parent_block{nullptr};
};

/// A new item after the selected item, or at the end of the selected list.
/// With `before`, before the item or at the start of the list.
[[nodiscard]] std::expected<Inserted, std::string> insert_item_in(const InsertAt& at, const beamer::Say& say,
                                                                  bool before = false)
{
  const beamer::OutlineEntry& e = *at.entry;
  const Selection& s = *at.selection;
  const Block* b = at.block;
  // The list: the selected one, or the one the selected item is in.
  const Block* list = nullptr;
  beamer::BlockPath list_path;
  std::size_t index = 0;
  if (b != nullptr && b->kind == BlockKind::list)
  {
    list = b;
    list_path = s.block;
    index = before ? 0 : b->children.size();
  }
  else if (b != nullptr && b->kind == BlockKind::item && at.parent_block != nullptr &&
           at.parent_block->kind == BlockKind::list)
  {
    list = at.parent_block;
    list_path = at.parent;
    index = before ? s.block.back() : s.block.back() + 1;
  }
  if (list == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "select a list or one of its items"));
  auto c = change_in(*e.file, beamer::insert_item(e.bytes, e.view, *list, index,
                                                  beamer::said(say, QT_TRANSLATE_NOOP("DeckText", "New item"))));
  if (!c)
    return std::unexpected(c.error());
  beamer::BlockPath path = list_path;
  path.push_back(index);
  return Inserted{std::move(*c), {s.frame, Level::block, path}};
}

/// The block an Insert menu entry other than a frame or an item makes.
[[nodiscard]] beamer::NewBlock new_block_kind(Insert what)
{
  beamer::NewBlock kind = beamer::NewBlock::text;
  if (what == Insert::block)
    kind = beamer::NewBlock::block;
  if (what == Insert::equation)
    kind = beamer::NewBlock::equation;
  if (what == Insert::columns)
    kind = beamer::NewBlock::columns;
  if (what == Insert::image)
    kind = beamer::NewBlock::image;
  // The rest are named alike in both, in the same order.
  static_assert(std::to_underlying(Insert::diagram) - std::to_underlying(Insert::table) ==
                std::to_underlying(beamer::NewBlock::diagram) - std::to_underlying(beamer::NewBlock::table));
  if (what >= Insert::table)
    kind = static_cast<beamer::NewBlock>(std::to_underlying(beamer::NewBlock::table) +
                                         (std::to_underlying(what) - std::to_underlying(Insert::table)));
  return kind;
}

/// More of the deck in the same step as `c`: splices into its main file,
/// or into the frame's file.
void add_splices(Change& c, const std::filesystem::path& file, std::vector<Splice> more)
{
  if (more.empty())
    return;
  const auto it = std::ranges::find(c, file, &FileChange::file);
  if (it == c.end())
  {
    c.push_back({file, std::move(more)});
    return;
  }
  it->splices.insert(it->splices.end(), more.begin(), more.end());
  std::ranges::sort(it->splices, {}, [](const Splice& sp) { return sp.range.begin; });
}

/// Frame `e` made fragile in `c`, for a listing, unless it is already; or
/// why it cannot be.
[[nodiscard]] std::expected<void, std::string> make_fragile(const beamer::OutlineEntry& e, Change& c)
{
  const beamer::OptionList options = beamer::frame_options(e.view);
  if (!options.inner || text(*options.inner, e.bytes).find("fragile") == std::string_view::npos)
  {
    // TeX rereads a fragile frame up to a line starting with \end{frame},
    // so only the environment written that way can be fragile. \frame{…}
    // made fragile stops TeX.
    const std::string_view whole = text(e.span, e.bytes);
    const std::size_t end_at = whole.rfind("\\end{frame}");
    const std::string_view before_end = whole.substr(0, end_at == std::string_view::npos ? 0 : end_at);
    const std::size_t line_start = before_end.find_last_of('\n');
    const std::string_view lead = line_start == std::string_view::npos ? before_end : before_end.substr(line_start + 1);
    if (!whole.starts_with("\\begin{frame}") || end_at == std::string_view::npos ||
        line_start == std::string_view::npos || lead.find_first_not_of(" \t") != std::string_view::npos)
      return std::unexpected(QT_TRANSLATE_NOOP(
        "Messages",
        "code needs its frame written \\begin{frame}…\\end{frame}, with \\end{frame} at the start of a line"));
    beamer::EditResult fragile = beamer::set_option(e.bytes, options, "fragile", std::nullopt);
    if (!fragile)
      return std::unexpected(fragile.error());
    add_splices(c, *e.file, std::move(*fragile));
  }
  return {};
}

/// Adds to `c` what a block of `kind` needs: TikZ for a shape, and for code
/// the listings package and a fragile frame, without which it stops TeX.
[[nodiscard]] std::expected<void, std::string> add_needs(const Source& source, const beamer::OutlineEntry& e,
                                                         beamer::NewBlock kind, Change& c)
{
  const auto& root = source.deck.files.at(source.deck.root);
  if (beamer::needs_tikz(kind) || kind == beamer::NewBlock::code)
  {
    beamer::EditResult package =
      beamer::add_package(root.bytes, root.tree, kind == beamer::NewBlock::code ? "listings" : "tikz");
    if (!package)
      return std::unexpected(package.error());
    add_splices(c, source.deck.root, std::move(*package));
  }
  if (kind == beamer::NewBlock::code)
    return make_fragile(e, c);
  return {};
}

/// A new block after the selected one (after the list, for an item), or
/// at the end of the frame.
[[nodiscard]] std::expected<Inserted, std::string> insert_block_after(const Source& source, const InsertAt& at,
                                                                      Insert what, std::string_view image_file,
                                                                      const beamer::Say& say)
{
  const beamer::OutlineEntry& e = *at.entry;
  const Selection& s = *at.selection;
  const beamer::NewBlock kind = new_block_kind(what);
  // After an item: after its list, since a list holds only items.
  beamer::BlockPath after_path = at.on_block ? s.block : beamer::BlockPath{};
  const Block* after = at.block;
  if (after != nullptr && after->kind == BlockKind::item && at.parent_block != nullptr)
  {
    after = at.parent_block;
    after_path = at.parent;
  }
  auto c =
    change_in(*e.file, beamer::insert_block(e.bytes, e.view, after, beamer::new_block_source(kind, image_file, say)));
  if (!c)
    return std::unexpected(c.error());
  if (auto needs = add_needs(source, e, kind, *c); !needs)
    return std::unexpected(needs.error());
  beamer::BlockPath path = after_path;
  if (path.empty())
    path.push_back(e.view.blocks.size());
  else
    ++path.back();
  return Inserted{std::move(*c), {s.frame, Level::block, path}};
}

/// A new block just before the selected one (before the list, for an
/// item), taking its place among its siblings.
[[nodiscard]] std::expected<Inserted, std::string> insert_block_before(const Source& source, const InsertAt& at,
                                                                       Insert what, std::string_view image_file,
                                                                       const beamer::Say& say)
{
  const beamer::OutlineEntry& e = *at.entry;
  const Selection& s = *at.selection;
  if (at.block == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "select a block to insert before"));
  const beamer::NewBlock kind = new_block_kind(what);
  // Before an item: before its list, since a list holds only items.
  beamer::BlockPath path = s.block;
  const Block* before = at.block;
  if (before->kind == BlockKind::item && at.parent_block != nullptr)
  {
    before = at.parent_block;
    path = at.parent;
  }
  auto c = change_in(
    *e.file, beamer::insert_block_before(e.bytes, e.view, *before, beamer::new_block_source(kind, image_file, say)));
  if (!c)
    return std::unexpected(c.error());
  if (auto needs = add_needs(source, e, kind, *c); !needs)
    return std::unexpected(needs.error());
  return Inserted{std::move(*c), {s.frame, Level::block, path}};
}

/// Where an insertion into the selected frame goes, or why there is none.
[[nodiscard]] std::expected<InsertAt, std::string> insert_place(const FrameItem* f, const std::optional<Selection>& s)
{
  if (!s || f == nullptr || f->entry == nullptr || f->entry->file == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "select a frame first"));
  const FrameView& v = f->entry->view;
  InsertAt at;
  at.entry = f->entry;
  at.selection = &*s;
  at.on_block = s->level == Level::block && !s->block.empty();
  at.block = at.on_block ? block_at(v.blocks, s->block) : nullptr;
  if (at.on_block && at.block == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the selection is gone"));
  at.parent = at.on_block ? s->block : beamer::BlockPath{};
  if (at.on_block)
    at.parent.pop_back();
  at.parent_block = at.parent.empty() ? nullptr : block_at(v.blocks, at.parent);
  return at;
}

/// The selected block among its siblings: their holder's path and block,
/// null for the frame's own blocks, the siblings, and its index.
struct Among
{
  beamer::BlockPath parent;
  const Block* holder{nullptr};
  std::span<const Block> siblings;
  std::size_t index{0};
};

/// The selected block among its siblings; nothing when no block is
/// selected, or when it is in an item, whose blocks belong to its text.
[[nodiscard]] std::optional<Among> among(std::span<const FrameItem> frames, const Selection& s)
{
  if (s.level != Level::block || s.frame == 0 || s.frame > frames.size() || s.block.empty() ||
      frames[s.frame - 1].entry == nullptr)
    return std::nullopt;
  const std::vector<Block>& blocks = frames[s.frame - 1].entry->view.blocks;
  Among a;
  a.parent = s.block;
  a.index = a.parent.back();
  a.parent.pop_back();
  a.siblings = blocks;
  if (!a.parent.empty())
  {
    a.holder = block_at(blocks, a.parent);
    if (a.holder == nullptr || a.holder->kind == BlockKind::item)
      return std::nullopt;
    a.siblings = a.holder->children;
  }
  if (a.index >= a.siblings.size() || beamer::keeps_its_place(a.siblings[a.index]))
    return std::nullopt;
  return a;
}

/// The nearest movable sibling before (`step` -1) or after (+1), passing
/// over those that keep their places.
[[nodiscard]] std::optional<std::size_t> next_movable(const Among& a, int step)
{
  std::size_t i = a.index;
  while (step < 0 ? i > 0 : i + 1 < a.siblings.size())
  {
    i = step < 0 ? i - 1 : i + 1;
    if (!beamer::keeps_its_place(a.siblings[i]))
      return i;
  }
  return std::nullopt;
}

} // namespace deck::session::detail

export namespace deck::session
{

/// Insert after the selection. A frame goes after its frame or at the end
/// of the deck, an item after its item or at the end of its list, anything
/// else after its block or at the end of its frame. `image_file` is the
/// file an image shows, as the deck names it.
[[nodiscard]] std::expected<Inserted, std::string> insert(const Source& source, std::span<const FrameItem> frames,
                                                          const std::optional<Selection>& s, Insert what,
                                                          std::string_view image_file = {}, const DeckWords& words = {})
{
  const beamer::Say say = say_for(source, words);
  const FrameItem* f = s && s->frame >= 1 && s->frame <= frames.size() ? &frames[s->frame - 1] : nullptr;
  if (what == Insert::frame)
    return detail::insert_frame_after(source, frames, f, say);
  const auto at = detail::insert_place(f, s);
  if (!at)
    return std::unexpected(at.error());
  if (what == Insert::item)
    return detail::insert_item_in(*at, say);
  return detail::insert_block_after(source, *at, what, image_file, say);
}

/// Insert before the selected block: an item before its item or at the
/// start of its list, anything else before its block. Frames go through
/// `insert_frame_before`.
[[nodiscard]] std::expected<Inserted, std::string>
insert_before(const Source& source, std::span<const FrameItem> frames, const std::optional<Selection>& s, Insert what,
              std::string_view image_file = {}, const DeckWords& words = {})
{
  if (what == Insert::frame)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "select a block to insert before"));
  const FrameItem* f = s && s->frame >= 1 && s->frame <= frames.size() ? &frames[s->frame - 1] : nullptr;
  const auto at = detail::insert_place(f, s);
  if (!at)
    return std::unexpected(at.error());
  if (!at->on_block)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "select a block to insert before"));
  const beamer::Say say = say_for(source, words);
  if (what == Insert::item)
    return detail::insert_item_in(*at, say, true);
  return detail::insert_block_before(source, *at, what, image_file, say);
}

/// How many blocks share the selected block's alignment and change with
/// it; 0 when it has none.
[[nodiscard]] std::size_t aligned_together(const Source& source, std::span<const FrameItem> frames, const Selection& s)
{
  const FormatTarget t = format_target(source, frames, s);
  if (t.at.block == nullptr)
    return 0;
  return beamer::alignment_of(t.at.frame_bytes, *t.at.block, t.at.parent).blocks;
}

/// Aligns the selected block with environment `name` (`flushleft`,
/// `center`, `flushright`), or removes its alignment for `nullopt`. The
/// same block stays selected, inside its new environment or where its old
/// one was.
[[nodiscard]] std::expected<Inserted, std::string> align(const Source& source, std::span<const FrameItem> frames,
                                                         const Selection& s, std::optional<std::string_view> name)
{
  const FormatTarget t = format_target(source, frames, s);
  if (t.at.block == nullptr || s.block.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no block selected"));
  const std::vector<beamer::Setting> all = beamer::settings(t.at);
  const auto it = std::ranges::find_if(
    all, [](const beamer::Setting& setting) { return setting.entry != nullptr && setting.entry->id == "block.align"; });
  if (it == all.end())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "this cannot be aligned"));
  const beamer::Alignment was = beamer::alignment_of(t.at.frame_bytes, *t.at.block, t.at.parent);
  auto change = format_edit(t, *it, name);
  if (!change)
    return std::unexpected(change.error());
  Selection after = s;
  if (was.wrapper == nullptr)
  {
    after.block.push_back(0); // the block, now in its environment
  }
  else if (!name && was.wrapper == t.at.parent)
  {
    // Its environment's children take the environment's place.
    const std::size_t index = after.block.back();
    after.block.pop_back();
    after.block.back() += index;
  }
  return Inserted{std::move(*change), after};
}

// Moving things.

/// Moves frame `from` to before frame `before`, both 1-based, or to the end
/// when `before` is one past the last; selected where it lands.
[[nodiscard]] std::expected<Inserted, std::string> move_frame_to(const Source& source, std::size_t from,
                                                                 std::size_t before)
{
  if (from == 0 || before == 0)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "frames count from 1"));
  auto c = beamer::move_frame(source.deck, source.outline, from - 1, before - 1);
  if (!c)
    return std::unexpected(c.error());
  const std::size_t lands = before > from ? before - 1 : before;
  return Inserted{std::move(*c), {lands, Level::frame, {}}};
}

/// Moves item `from` of the list at `list` to before 0-based item `before`,
/// or to the end when `before` is the item count; selected where it lands.
[[nodiscard]] std::expected<Inserted, std::string> move_item_to(std::span<const FrameItem> frames, std::size_t frame,
                                                                const beamer::BlockPath& list, std::size_t from,
                                                                std::size_t before)
{
  if (frame == 0 || frame > frames.size() || frames[frame - 1].entry == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such frame"));
  const beamer::OutlineEntry& e = *frames[frame - 1].entry;
  const Block* l = block_at(e.view.blocks, list);
  if (l == nullptr || l->kind != BlockKind::list)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not a list"));
  if (before == from || before == from + 1)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the item is already there"));
  auto r = beamer::move_item(e.bytes, e.view, *l, from, before);
  if (!r)
    return std::unexpected(r.error());
  beamer::BlockPath at = list;
  at.push_back(before > from ? before - 1 : before);
  return Inserted{Change{{*e.file, std::move(*r)}}, {frame, Level::block, at}};
}

/// Moves child `from` of the block at `parent`, or of the frame when
/// `parent` is empty, to before child `before` or to the end; selected
/// where it lands. A list's items move through `move_item_to`, and blocks
/// that keep their places (`beamer::keeps_its_place`) are passed round.
[[nodiscard]] std::expected<Inserted, std::string> move_block_to(std::span<const FrameItem> frames, std::size_t frame,
                                                                 const beamer::BlockPath& parent, std::size_t from,
                                                                 std::size_t before)
{
  if (frame == 0 || frame > frames.size() || frames[frame - 1].entry == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such frame"));
  const beamer::OutlineEntry& e = *frames[frame - 1].entry;
  const Block* holder = parent.empty() ? nullptr : block_at(e.view.blocks, parent);
  if (!parent.empty() && holder == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such block"));
  if (holder != nullptr && holder->kind == BlockKind::list)
    return move_item_to(frames, frame, parent, from, before);
  auto r = beamer::move_block(e.bytes, e.view, holder, from, before);
  if (!r)
    return std::unexpected(r.error());
  const std::vector<std::size_t> order =
    beamer::moved_order(holder != nullptr ? std::span{holder->children} : std::span{e.view.blocks}, from, before);
  beamer::BlockPath at = parent;
  at.push_back(static_cast<std::size_t>(std::ranges::find(order, from) - order.begin()));
  return Inserted{Change{{*e.file, std::move(*r)}}, {frame, Level::block, at}};
}

/// The selected frame, or block, one place up (`step` -1) or down (+1)
/// among its siblings, past those that keep their places.
[[nodiscard]] std::expected<Inserted, std::string>
move_selected(const Source& source, std::span<const FrameItem> frames, const Selection& s, int step)
{
  if (s.level != Level::block)
  {
    if (step < 0 && s.frame <= 1)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame is already first"));
    if (step > 0 && s.frame >= frames.size())
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame is already last"));
    return move_frame_to(source, s.frame, step < 0 ? s.frame - 1 : s.frame + 2);
  }
  const auto a = detail::among(frames, s);
  if (!a)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "this block stays where it is"));
  const auto next = detail::next_movable(*a, step);
  if (!next)
    return std::unexpected(step < 0 ? QT_TRANSLATE_NOOP("Messages", "the block is already first")
                                    : QT_TRANSLATE_NOOP("Messages", "the block is already last"));
  return move_block_to(frames, s.frame, a->parent, a->index, step < 0 ? *next : *next + 1);
}

/// Whether `move_selected` can move the selection by `step`: a frame, or a
/// block, with a place to go.
[[nodiscard]] bool movable(std::span<const FrameItem> frames, const Selection& s, int step)
{
  if (s.level != Level::block)
    return step < 0 ? s.frame > 1 : s.frame >= 1 && s.frame < frames.size();
  const auto a = detail::among(frames, s);
  return a && detail::next_movable(*a, step);
}

/// Whether the selection is a block written in its frame, which can be
/// copied and taken out: not one TeX makes (`\titlepage`).
[[nodiscard]] bool written_block(std::span<const FrameItem> frames, const Selection& s)
{
  const Block* b = s.level == Level::block && s.frame >= 1 && s.frame <= frames.size() && frames[s.frame - 1].entry
                     ? block_at(frames[s.frame - 1].entry->view.blocks, s.block)
                     : nullptr;
  return b != nullptr && b->kind != BlockKind::generated;
}

/// The selected block (a list's item included) copied right after it, the
/// copy selected.
[[nodiscard]] std::expected<Inserted, std::string> duplicate_selected(std::span<const FrameItem> frames,
                                                                      const Selection& s)
{
  const Block* b = s.level == Level::block && s.frame >= 1 && s.frame <= frames.size() && frames[s.frame - 1].entry
                     ? block_at(frames[s.frame - 1].entry->view.blocks, s.block)
                     : nullptr;
  if (b == nullptr || b->kind == BlockKind::generated)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "only what is written in a frame is copied"));
  const beamer::OutlineEntry& e = *frames[s.frame - 1].entry;
  auto r = beamer::duplicate_block(e.bytes, e.view, *b);
  if (!r)
    return std::unexpected(r.error());
  Selection copy = s;
  ++copy.block.back();
  return Inserted{Change{{*e.file, std::move(*r)}}, std::move(copy)};
}

/// Deletes the selected block, a list's item included, and selects what
/// held it.
[[nodiscard]] std::expected<Inserted, std::string> delete_selected(std::span<const FrameItem> frames,
                                                                   const Selection& s)
{
  const Block* b = s.level == Level::block && s.frame >= 1 && s.frame <= frames.size() && frames[s.frame - 1].entry
                     ? block_at(frames[s.frame - 1].entry->view.blocks, s.block)
                     : nullptr;
  if (b == nullptr || b->kind == BlockKind::generated)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "only what is written in a frame is deleted"));
  const beamer::OutlineEntry& e = *frames[s.frame - 1].entry;
  beamer::BlockPath parent = s.block;
  parent.pop_back();
  const Block* list = parent.empty() ? nullptr : block_at(e.view.blocks, parent);
  auto r = list != nullptr && list->kind == BlockKind::list
             ? beamer::delete_item(e.bytes, e.view, *list, s.block.back())
             : beamer::delete_block(e.bytes, e.view, *b);
  if (!r)
    return std::unexpected(r.error());
  return Inserted{Change{{*e.file, std::move(*r)}}, widen(s)};
}

// Themes the app carries in resources/templates. Their files and license
// are copied beside a deck that uses one, so it builds anywhere and keeps
// the theme's terms with it.

/// The files theme `theme` needs beside the deck, read from the carried
/// templates' folder, each with the name it takes there; empty when the app
/// does not carry the theme.
[[nodiscard]] std::expected<std::vector<std::pair<std::filesystem::path, std::string>>, std::string>
carried_theme_files(const std::filesystem::path& templates, std::string_view theme)
{
  struct Carried
  {
    std::string_view folder;
    std::vector<std::string_view> files;
    std::string_view license;    // in the folder
    std::string_view license_as; // beside the deck
  };
  static const std::vector<std::pair<std::vector<std::string_view>, Carried>> table{
    {{"Execushares"}, {"execushares", {"beamerthemeExecushares.sty"}, "LICENSE", "LICENSE-Execushares.txt"}},
    {{"Blackboard", "Notebook", "DarkConsole", "LightConsole"},
     {"kmbeamer",
      {"beamerthemeBlackboard.sty", "beamercolorthemeBlackboard.sty", "beamerthemeNotebook.sty",
       "beamercolorthemeNotebook.sty", "beamerthemeDarkConsole.sty", "beamercolorthemeDarkConsole.sty",
       "beamerthemeLightConsole.sty", "beamercolorthemeLightConsole.sty", "kmbeamer_color.sty", "kmbeamer_common.sty",
       "kmbeamer_bg_Blackboard.pdf", "kmbeamer_bg_Notebook.pdf"},
      "LICENSE",
      "LICENSE-kmbeamer.txt"}},
  };
  std::vector<std::pair<std::filesystem::path, std::string>> out;
  for (const auto& [themes, c] : table)
  {
    if (!std::ranges::contains(themes, theme))
      continue;
    auto take = [&](std::string_view from, std::string_view as) -> std::optional<std::string> {
      auto bytes = engine::read_file(templates / c.folder / from);
      if (!bytes)
        return std::format(QT_TRANSLATE_NOOP("Messages", "the app's copy of the theme is missing: {}"), bytes.error());
      out.emplace_back(std::filesystem::path{as}, std::move(*bytes));
      return std::nullopt;
    };
    for (const std::string_view f : c.files)
      if (auto bad = take(f, f))
        return std::unexpected(*bad);
    if (auto bad = take(c.license, c.license_as))
      return std::unexpected(*bad);
  }
  return out;
}

// Whole decks the app carries, to start from (New Deck ▸ From a template):
// their files copied into the new folder, the root named main.tex.

struct DeckTemplate
{
  std::string_view id;          // its folder in the carried templates
  std::string_view label;       // as New Deck names it
  std::string_view description; // one line on what it is
};
inline constexpr std::array<DeckTemplate, 2> deck_templates{{
  {"michaillat", QT_TRANSLATE_NOOP("NewDeck", "Minimalist (Pascal Michaillat)"),
   QT_TRANSLATE_NOOP("NewDeck", "A quiet research talk: text, figures, an appendix.")},
  {"klb2", QT_TRANSLATE_NOOP("NewDeck", "Clean (klb2)"),
   QT_TRANSLATE_NOOP("NewDeck", "Metropolis, its own colors; math and plots ready.")},
}};

} // namespace deck::session

namespace deck::session::detail
{

/// A carried template's files: its root, in 16:9 and in 4:3; the files
/// beside it; its license, and the name the license is copied as.
struct TemplateFiles
{
  std::string_view root_wide;
  std::string_view root_standard;
  std::vector<std::string_view> rest;
  std::string_view license;
  std::string_view license_as;
};

/// The files of carried template `id`; nothing when there is no such
/// template.
[[nodiscard]] std::optional<TemplateFiles> template_files(std::string_view id)
{
  if (id == "michaillat")
    return TemplateFiles{
      "wide.tex", "presentation.tex", {"presentation.sty", "figures.pdf"}, "LICENSE.md", "LICENSE-michaillat.md"};
  if (id == "klb2")
    return TemplateFiles{
      "presentation.tex",
      "presentation.tex",
      {"setup-beamer.tex", "setup-colors.tex", "setup-math.tex", "setup-plots.tex", "example-content.tex", "logo.png"},
      "LICENSE",
      "LICENSE-klb2.txt"};
  return std::nullopt;
}

/// `bytes` with the title and author asked for, in the template's own
/// commands; those left empty are not written.
[[nodiscard]] std::expected<std::string, std::string> with_title_data(std::string bytes, std::string_view title,
                                                                      std::string_view author)
{
  for (const auto& [command, value] :
       {std::pair{std::string_view{"title"}, title}, std::pair{std::string_view{"author"}, author}})
  {
    if (value.empty())
      continue;
    const Node tree = beamer::read(bytes);
    auto splices = beamer::set_title_data(bytes, tree, command, value);
    if (!splices)
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "the {}: {}"), command, splices.error()));
    auto edited = deck::apply(bytes, *splices);
    if (!edited)
      return std::unexpected(edited.error());
    bytes = std::move(*edited);
  }
  return bytes;
}

} // namespace deck::session::detail

export namespace deck::session
{

/// Creates a deck from carried template `id` in `folder`, with `title` and
/// `author` in its root and its license beside it; 16:9 when `wide`.
/// Returns the root file. Nothing is written if a file is already there.
[[nodiscard]] std::expected<std::filesystem::path, std::string>
create_deck_from_template(const std::filesystem::path& folder, const std::filesystem::path& templates,
                          std::string_view id, std::string_view title, std::string_view author, bool wide)
{
  namespace fs = std::filesystem;
  const std::optional<detail::TemplateFiles> f = detail::template_files(id);
  if (!f)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "no template \"{}\""), id));
  const fs::path from = templates / id;
  auto root = engine::read_file(from / (wide ? f->root_wide : f->root_standard));
  if (!root)
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "the app's copy of the template is missing: {}"), root.error()));
  std::string bytes = std::move(*root);
  // klb2 writes 16:9 in its class options; 4:3 is Beamer's own.
  if (id == "klb2" && !wide)
    if (const std::size_t at = bytes.find("aspectratio=169,"); at != std::string::npos)
      bytes.replace(at, 16, "aspectratio=43,");
  auto titled = detail::with_title_data(std::move(bytes), title, author);
  if (!titled)
    return std::unexpected(titled.error());
  std::vector<std::pair<fs::path, std::string>> files{{"main.tex", std::move(*titled)}};
  for (const std::string_view name : f->rest)
  {
    auto b = engine::read_file(from / name);
    if (!b)
      return std::unexpected(
        std::format(QT_TRANSLATE_NOOP("Messages", "the app's copy of the template is missing: {}"), b.error()));
    files.emplace_back(name, std::move(*b));
  }
  auto license = engine::read_file(from / f->license);
  if (!license)
    return std::unexpected(license.error());
  files.emplace_back(f->license_as, std::move(*license));
  if (auto written = engine::create_files(folder, files); !written)
    return std::unexpected(written.error());
  return folder / "main.tex";
}

/// The path TeX is given for picture `file` in the deck rooted in
/// `deck_dir`. A file already inside keeps its relative path. Otherwise it
/// is copied into the deck's `images` folder so the deck carries it; an
/// identical file there is reused, and a different one makes the copy take
/// a new name.
[[nodiscard]] std::expected<std::filesystem::path, std::string> picture_in_deck(const std::filesystem::path& deck_dir,
                                                                                const std::filesystem::path& file)
{
  namespace fs = std::filesystem;
  std::error_code ec;
  const fs::path inside = fs::weakly_canonical(file, ec).lexically_relative(fs::weakly_canonical(deck_dir, ec));
  if (!inside.empty() && *inside.begin() != "..")
    return inside;
  auto bytes = engine::read_file(file);
  if (!bytes)
    return std::unexpected(bytes.error());
  const fs::path folder = deck_dir / "images";
  fs::create_directories(folder, ec);
  if (ec)
    return std::unexpected(std::format("{}: {}", folder.string(), ec.message()));
  const std::string stem = file.stem().string();
  const std::string extension = file.extension().string();
  for (int n = 1; n < 1000; ++n)
  {
    const std::string name = n == 1 ? stem + extension : std::format("{}-{}{}", stem, n, extension);
    const fs::path target = folder / name;
    if (fs::exists(target, ec))
    {
      if (engine::read_file(target).value_or(std::string{}) == *bytes)
        return fs::path{"images"} / name;
      continue;
    }
    if (auto written = engine::write_file(target, *bytes); !written)
      return std::unexpected(written.error());
    return fs::path{"images"} / name;
  }
  return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no free name for the picture in images"));
}

// File ▸ New Deck.

/// The theme a look's lines choose with `\usetheme`; empty when none.
[[nodiscard]] std::string look_theme(std::span<const std::string> lines)
{
  // Read as a deck's preamble, by the same reader the window uses to name
  // a deck's theme.
  std::string bytes = "\\documentclass{beamer}\n";
  for (const std::string& l : lines)
    bytes += l + "\n";
  bytes += "\\begin{document}\n\\end{document}\n";
  return beamer::theme_of(bytes, beamer::read(bytes), "usetheme").value_or(std::string{});
}

/// The starter theme for a deck with the look `lines`: the theme they
/// choose when it is a starter, so a carried theme's files and engine line
/// come along; else the default.
[[nodiscard]] std::string starter_theme_for(std::span<const std::string> lines)
{
  const std::string theme = look_theme(lines);
  return std::ranges::contains(beamer::starter_themes, std::string_view{theme}) ? theme : std::string{};
}

/// Replaces the starter's look lines in the root file of `made` with a
/// preset's `lines` (`beamer::apply_look`).
[[nodiscard]] std::expected<void, std::string> give_look(beamer::StarterDeck& made, std::span<const std::string> lines)
{
  const auto root = std::ranges::find(made.files, made.root, &beamer::StarterFile::path);
  if (root == made.files.end())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the new deck has no root file"));
  const auto tree = beamer::read(root->bytes);
  auto splices = beamer::apply_look(root->bytes, tree, beamer::look_from_lines(lines));
  if (!splices)
    return std::unexpected(splices.error());
  auto after = deck::apply(root->bytes, *splices);
  if (!after)
    return std::unexpected(after.error());
  root->bytes = std::move(*after);
  return {};
}

/// Creates the starter `s` in `folder`, with a carried theme's files beside
/// its root. A preset's `look` replaces the starter's; begin `s` in
/// `starter_theme_for(look)`.
[[nodiscard]] std::expected<std::filesystem::path, std::string> create_deck(const std::filesystem::path& folder,
                                                                            const beamer::Starter& s,
                                                                            const std::filesystem::path& templates = {},
                                                                            std::span<const std::string> look = {})
{
  auto made = beamer::starter(s);
  if (!made)
    return std::unexpected(made.error());
  if (!look.empty())
    if (auto given = give_look(*made, look); !given)
      return std::unexpected(given.error());
  std::vector<std::pair<std::filesystem::path, std::string>> files;
  for (beamer::StarterFile& f : made->files)
    files.emplace_back(f.path, std::move(f.bytes));
  // A theme the app carries: its files and license beside the root file.
  auto carried = carried_theme_files(templates, s.theme);
  if (!carried)
    return std::unexpected(carried.error());
  const std::filesystem::path beside = made->root.parent_path();
  for (auto& [path, bytes] : *carried)
    files.emplace_back(beside / path, std::move(bytes));
  if (auto written = engine::create_files(folder, files, made->folders); !written)
    return std::unexpected(written.error());
  return folder / made->root;
}

/// A theme preview's title page words, in English or translated by the
/// window (context `DeckText`), and the language whose setup the preview is
/// built with, as the deck will be (`beamer::language_setup`).
struct PreviewWords
{
  std::string title{QT_TRANSLATE_NOOP("DeckText", "Your talk")};
  std::string author{QT_TRANSLATE_NOOP("DeckText", "Your name")};
  std::string language;
};

} // namespace deck::session

namespace deck::session::detail
{

/// The name a theme preview is kept under: its theme, or its look's lines;
/// its words when not the English ones; and its shape.
[[nodiscard]] std::string preview_key(const std::string& theme, bool wide, std::span<const std::string> look,
                                      const PreviewWords& words)
{
  // A preset is keyed by its lines, so changing them builds it again.
  std::string name = theme.empty() ? "default" : theme;
  if (!look.empty())
  {
    std::string all;
    for (const std::string& l : look)
      all += l + "\n";
    name = std::format("look-{:016x}", std::hash<std::string>{}(all));
  }
  // Words other than the English ones, kept apart: a change of language
  // builds the previews again.
  const PreviewWords english;
  if (words.title != english.title || words.author != english.author || !words.language.empty())
    name +=
      std::format("-{:016x}", std::hash<std::string>{}(words.title + '\n' + words.author + '\n' + words.language));
  return std::format("{}-{}", name, wide ? "169" : "43");
}

/// The preview deck's files, from the starter `s` given `look`, with a
/// carried theme's files, written afresh into `src`. Returns its root file,
/// relative to `src`.
[[nodiscard]] std::expected<std::filesystem::path, std::string>
write_preview_source(const std::filesystem::path& src, const beamer::Starter& s, const std::filesystem::path& templates,
                     std::span<const std::string> look)
{
  auto made = beamer::starter(s);
  if (!made)
    return std::unexpected(made.error());
  if (!look.empty())
    if (auto given = give_look(*made, look); !given)
      return std::unexpected(given.error());
  std::error_code ec;
  std::filesystem::remove_all(src, ec);
  std::vector<std::pair<std::filesystem::path, std::string>> files;
  for (beamer::StarterFile& f : made->files)
    files.emplace_back(f.path, std::move(f.bytes));
  auto carried = carried_theme_files(templates, s.theme);
  if (!carried)
    return std::unexpected(carried.error());
  for (auto& [path, bytes] : *carried)
    files.emplace_back(path, std::move(bytes));
  if (auto written = engine::create_files(src, files, made->folders); !written)
    return std::unexpected(written.error());
  return made->root;
}

/// Why a preview's build made no PDF: the first error TeX gave, often a
/// theme that is not installed.
[[nodiscard]] std::string why_preview_failed(const compile::Built& built)
{
  for (const beamer::Message& m : built.log.messages)
    if (m.severity == beamer::Severity::error)
      return std::format(QT_TRANSLATE_NOOP("Messages", "TeX could not build it: {}"), m.text);
  return built.run.error.empty() ? std::string{QT_TRANSLATE_NOOP("Messages", "TeX could not build it")}
                                 : built.run.error;
}

} // namespace deck::session::detail

export namespace deck::session
{

/// What a new deck in `theme` looks like (`beamer::starter_themes`, empty
/// for the default). A small deck in it is built once by the user's TeX
/// and kept under `cache`/theme-previews. Gives the PDF, whose first two
/// pages are a title page and a frame with a list, or why not, such as a
/// missing theme or no TeX. With a preset's `look`, and `theme` from
/// `starter_theme_for(look)`, the deck has that look. Each set of title
/// page `words` is kept apart.
[[nodiscard]] std::expected<std::filesystem::path, std::string>
theme_preview(const std::filesystem::path& cache, compile::Options opt, const std::string& theme, bool wide,
              const std::stop_token& stop = {}, int runs = 1, const std::filesystem::path& templates = {},
              std::span<const std::string> look = {}, const PreviewWords& words = {})
{
  namespace fs = std::filesystem;
  // Our own starter deck, with at most a preset's lines, runs no programs
  // whatever the open deck may.
  opt.programs = engine::Programs::none;
  const std::string key = detail::preview_key(theme, wide, look, words);
  const fs::path folder = cache / "theme-previews" / key;
  const fs::path kept = folder / "preview.pdf";
  std::error_code ec;
  if (fs::exists(kept, ec))
    return kept;
  beamer::Starter s;
  s.title = words.title;
  s.author = words.author;
  s.language = words.language;
  s.theme = theme;
  s.wide = wide;
  s.name = "preview";
  const fs::path src = folder / "source";
  auto root = detail::write_preview_source(src, s, templates, look);
  if (!root)
    return std::unexpected(root.error());
  const beamer::Deck d = beamer::load(src / *root, engine::read_or_none);
  const beamer::Outline o = beamer::outline(d);
  opt.folder = folder / "build";
  // One run by default halves the time, since a preview needs no settled
  // references. The theme-shots pictures the app carries take every run,
  // for footers' page counts.
  opt.max_runs = runs;
  auto built = compile::build(d, o, {}, opt, stop);
  if (!built)
    return std::unexpected(built.error());
  if (!built->run.succeeded() || !built->run.pdf)
    return std::unexpected(detail::why_preview_failed(*built));
  fs::copy_file(*built->run.pdf, kept, fs::copy_options::overwrite_existing, ec);
  if (ec)
    return std::unexpected(std::format("{}: {}", kept.string(), ec.message()));
  return kept;
}

/// Where `theme_colours` writes the probe deck for `theme` under `cache`,
/// with the files the theme carries beside it.
[[nodiscard]] std::filesystem::path theme_colours_source(const std::filesystem::path& cache, std::string_view theme)
{ return cache / "theme-colours" / (theme.empty() ? std::string_view{"default"} : theme) / "source"; }

/// A theme's own colors as TeX resolves them, from a `beamer::colour_probe`
/// of every color Beamer names, built once in a starter deck under
/// `cache`/theme-colours.
[[nodiscard]] std::expected<beamer::ResolvedColours, std::string>
theme_colours(const std::filesystem::path& cache, compile::Options opt, const std::string& theme,
              const std::stop_token& stop = {}, const std::filesystem::path& templates = {})
{
  namespace fs = std::filesystem;
  opt.programs = engine::Programs::none; // as theme_preview
  const fs::path src = theme_colours_source(cache, theme);
  beamer::Starter s;
  s.theme = theme;
  s.name = "colours";
  auto made = beamer::starter(s);
  if (!made)
    return std::unexpected(made.error());
  std::string root_bytes;
  for (const beamer::StarterFile& f : made->files)
    if (f.path == made->root)
      root_bytes = f.bytes;
  // The colors the outer and inner themes paint with, beyond those the
  // Theme tab shows.
  std::vector<std::string> names = beamer::shown_colour_names(root_bytes, beamer::read(root_bytes));
  for (const std::string_view more :
       {"headline", "footline", "sidebar", "section in head/foot", "subsection in head/foot", "author in head/foot",
        "title in head/foot", "date in head/foot", "frametitle right", "block title", "block body", "title page",
        "upper separation line head", "lower separation line head", "separation line", "progress bar", "mini frame"})
    if (!std::ranges::contains(names, more))
      names.emplace_back(more);
  const auto probe = beamer::colour_probe(root_bytes, names);
  if (!probe)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no probe for the theme"));
  std::error_code ec;
  fs::remove_all(src, ec);
  std::vector<std::pair<fs::path, std::string>> files{{made->root, *probe}};
  auto carried = carried_theme_files(templates, theme);
  if (!carried)
    return std::unexpected(carried.error());
  for (auto& [path, bytes] : *carried)
    files.emplace_back(path, std::move(bytes));
  if (auto written = engine::create_files(src, files, made->folders); !written)
    return std::unexpected(written.error());
  const beamer::Deck d = beamer::load(src / made->root, engine::read_or_none);
  const beamer::Outline o = beamer::outline(d);
  opt.folder = src.parent_path() / "build";
  opt.max_runs = 1;
  auto built = compile::build(d, o, {}, opt, stop);
  if (!built)
    return std::unexpected(built.error());
  beamer::ResolvedColours out = beamer::read_colour_probe(built->run.log);
  if (out.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "TeX reported no colors for the theme"));
  return out;
}

// Frames from the Frames list: new before, duplicate and delete.

/// A new frame just before 1-based frame `n`, selected as the new frame
/// `n`.
[[nodiscard]] std::expected<Inserted, std::string>
insert_frame_before(const Source& source, std::span<const FrameItem> frames, std::size_t n, const DeckWords& words = {})
{
  if (n == 0 || n > frames.size() || frames[n - 1].entry == nullptr || frames[n - 1].entry->file == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such frame"));
  const beamer::OutlineEntry& e = *frames[n - 1].entry;
  auto r = beamer::insert_frame_before(e.bytes, e.view, beamer::said(say_for(source, words), new_frame_words),
                                       beamer::preferred_title_form(source.outline));
  if (!r)
    return std::unexpected(r.error());
  return Inserted{Change{{*e.file, std::move(*r)}}, {n, Level::frame, {}}};
}

/// A copy of frame `n` (1-based) just after it, selected.
[[nodiscard]] std::expected<Inserted, std::string> duplicate_frame(std::span<const FrameItem> frames, std::size_t n)
{
  if (n == 0 || n > frames.size() || frames[n - 1].entry == nullptr || frames[n - 1].entry->file == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such frame"));
  const beamer::OutlineEntry& e = *frames[n - 1].entry;
  auto r = beamer::duplicate_frame(e.bytes, e.view);
  if (!r)
    return std::unexpected(r.error());
  return Inserted{Change{{*e.file, std::move(*r)}}, {n + 1, Level::frame, {}}};
}

/// The source of frame `n` (1-based), its whole lines, as Copy Frame puts
/// it on the clipboard; empty when there is no such frame.
[[nodiscard]] std::string frame_text(std::span<const FrameItem> frames, std::size_t n)
{
  if (n == 0 || n > frames.size() || frames[n - 1].entry == nullptr)
    return {};
  const beamer::OutlineEntry& e = *frames[n - 1].entry;
  return beamer::frame_source(e.bytes, e.view);
}

/// `copied` (whole frames) just after frame `n` (1-based), the first of
/// them selected.
[[nodiscard]] std::expected<Inserted, std::string> paste_frames(std::span<const FrameItem> frames, std::size_t n,
                                                                std::string_view copied)
{
  if (n == 0 || n > frames.size() || frames[n - 1].entry == nullptr || frames[n - 1].entry->file == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such frame"));
  const beamer::OutlineEntry& e = *frames[n - 1].entry;
  auto r = beamer::paste_frames(e.bytes, e.view, copied);
  if (!r)
    return std::unexpected(r.error());
  return Inserted{Change{{*e.file, std::move(*r)}}, {n + 1, Level::frame, {}}};
}

/// Deletes 1-based frame `n` (`beamer::remove_frame`) and selects the frame
/// that takes its place, or the one before when it was last.
[[nodiscard]] std::expected<Inserted, std::string> delete_frame(const Source& source, std::size_t n, std::size_t count)
{
  if (n == 0 || n > count)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such frame"));
  if (count == 1)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a deck keeps at least one frame"));
  auto c = beamer::remove_frame(source.deck, source.outline, n - 1);
  if (!c)
    return std::unexpected(c.error());
  return Inserted{std::move(*c), {n < count ? n : n - 1, Level::frame, {}}};
}

// Sections, from the Insert menu and the Frames list (beamer:sections).

/// A new section's and subsection's title as first written, in the deck's
/// language: the person names it straight away.
inline constexpr std::string_view new_section_words = QT_TRANSLATE_NOOP("DeckText", "New section");
inline constexpr std::string_view new_subsection_words = QT_TRANSLATE_NOOP("DeckText", "New subsection");

/// A new section: the edit, the frame to select, and the section's 1-based
/// number among the outline's sections once read back.
struct SectionInserted
{
  Inserted made;
  std::size_t section{0};
};

/// A new section (`level` 1) or subsection (2) before 1-based frame `n`,
/// placed by `beamer::insert_section`; frame `n` stays selected.
[[nodiscard]] std::expected<SectionInserted, std::string> insert_section_before(const Source& source, std::size_t n,
                                                                                int level, const DeckWords& words = {})
{
  if (n == 0 || n > source.outline.frames)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such frame"));
  const beamer::Say say = say_for(source, words);
  auto made = beamer::insert_section(source.deck, source.outline, n - 1, level,
                                     beamer::said(say, level == 1 ? new_section_words : new_subsection_words));
  if (!made)
    return std::unexpected(made.error());
  return SectionInserted{{std::move(made->change), {n, Level::frame, {}}}, made->section + 1};
}

/// Section `k` (1-based) given the title `title`.
[[nodiscard]] std::expected<Change, std::string> rename_section(const Source& source, std::size_t k,
                                                                std::string_view title)
{
  if (k == 0)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such section"));
  return beamer::rename_section(source.deck, source.outline, k - 1, title);
}

/// Section `k` (1-based) taken out of the deck (see
/// `beamer::remove_section`).
[[nodiscard]] std::expected<Change, std::string> delete_section(const Source& source, std::size_t k)
{
  if (k == 0)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such section"));
  return beamer::remove_section(source.deck, source.outline, k - 1);
}

/// A row of the Frames list: a frame, written or made by a hook, or when
/// `frame` is null, 1-based section `section` and its outline entry.
struct ListRow
{
  const FrameItem* frame{nullptr};
  const beamer::OutlineEntry* entry{nullptr};
  std::size_t section{0};
};

/// The Frames list's rows in presentation order: `listed`'s frames, and
/// the sections between them.
[[nodiscard]] std::vector<ListRow> list_rows(const Source& source, std::span<const FrameItem> frames,
                                             std::span<const FrameItem> generated)
{
  std::vector<ListRow> out;
  std::size_t f = 0;
  std::size_t g = 0;
  std::size_t s = 0;
  for (const beamer::OutlineEntry& e : source.outline.entries)
  {
    if (e.kind == beamer::OutlineKind::frame && f < frames.size())
      out.push_back({&frames[f++], nullptr, 0});
    if (e.kind == beamer::OutlineKind::generated && g < generated.size())
      out.push_back({&generated[g++], nullptr, 0});
    if (e.kind == beamer::OutlineKind::section)
      out.push_back({nullptr, &e, ++s});
  }
  return out;
}

namespace detail
{

/// A plain decimal (`3`, `0.45`, `.5`). Written out: floating-point
/// `std::from_chars` needs macOS 26 in the library we build with.
[[nodiscard]] std::optional<double> decimal(std::string_view s)
{
  if (s.empty() || std::ranges::count(s, '.') > 1 || s == ".")
    return std::nullopt;
  double whole = 0;
  double scale = 0;
  for (const char c : s)
  {
    if (c == '.')
    {
      scale = 1;
      continue;
    }
    if (std::isdigit(static_cast<unsigned char>(c)) == 0)
      return std::nullopt;
    if (scale > 0)
    {
      scale /= 10;
      whole += (c - '0') * scale;
    }
    else
    {
      whole = whole * 10 + (c - '0');
    }
  }
  return whole;
}

/// A number written without trailing zeros: 0.45, 3, 4.2.
[[nodiscard]] std::string short_number(double v)
{
  std::string s = std::format("{:.2f}", v);
  while (s.ends_with('0'))
    s.pop_back();
  if (s.ends_with('.'))
    s.pop_back();
  return s;
}

} // namespace detail

/// An image's width once drawn `ratio` times as wide, written the way `now`
/// is: a fraction of `\textwidth`, `\linewidth` or `\columnwidth` stays one,
/// and a length keeps its unit. With no width, or one this cannot read such
/// as a macro, centimeters from `new_width_bp`, the drawn width in big
/// points.
[[nodiscard]] std::string scaled_width(std::optional<std::string_view> now, double ratio, double new_width_bp)
{
  if (now)
  {
    std::string_view v = *now;
    std::size_t n = 0;
    while (n < v.size() && (std::isdigit(static_cast<unsigned char>(v[n])) != 0 || v[n] == '.'))
      ++n;
    const std::string_view digits = v.substr(0, n);
    const std::string_view unit = v.substr(n);
    const std::optional<double> read = digits.empty() ? std::optional{1.0} : detail::decimal(digits);
    const bool parsed = read.has_value();
    const double number = read.value_or(1.0);
    static constexpr std::array<std::string_view, 3> widths{"\\textwidth", "\\linewidth", "\\columnwidth"};
    static constexpr std::array<std::string_view, 6> units{"cm", "mm", "in", "pt", "bp", "em"};
    if (parsed && std::ranges::contains(widths, unit))
      return detail::short_number(number * ratio) + std::string{unit};
    if (parsed && !digits.empty() && std::ranges::contains(units, unit))
      return detail::short_number(number * ratio) + std::string{unit};
  }
  return detail::short_number(new_width_bp / 72.0 * 2.54) + "cm";
}

/// The edit that draws the selected image `ratio` times as wide, now
/// `new_width_bp` wide: its `scale` multiplied when it has one, else its
/// width written as `scaled_width` gives it.
[[nodiscard]] std::expected<Change, std::string> resize_image(const FormatTarget& t, double ratio, double new_width_bp)
{
  if (t.at.block == nullptr || t.at.block->kind != BlockKind::image)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "select an image"));
  if (!(ratio > 0.05 && ratio < 20))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "that is not a size"));
  const std::vector<beamer::Setting> all = beamer::settings(t.at);
  auto find = [&](std::string_view id) -> const beamer::Setting* {
    for (const beamer::Setting& s : all)
      if (s.entry->id == id)
        return &s;
    return nullptr;
  };
  const beamer::Setting* scale = find("image.scale");
  if (scale != nullptr && scale->set)
  {
    const std::optional<double> now = detail::decimal(scale->value);
    if (!now || *now <= 0)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "its scale is not a number; change it in the source"));
    return format_edit(t, *scale, detail::short_number(*now * ratio));
  }
  const beamer::Setting* width = find("image.width");
  if (width == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the image's options cannot be written"));
  const std::string w =
    scaled_width(width->set ? std::optional<std::string_view>{width->value} : std::nullopt, ratio, new_width_bp);
  return format_edit(t, *width, w);
}

/// The image showing `file` instead (as the deck names it, from
/// `picture_in_deck`), its options and size kept.
[[nodiscard]] std::expected<Change, std::string> replace_image(const FormatTarget& t, std::string_view file)
{
  if (t.at.block == nullptr || t.at.block->kind != BlockKind::image)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "select an image"));
  if (file.empty() || file.find_first_of("{}%\\#") != std::string_view::npos)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "that file's name cannot be written in TeX"));
  return Change{{t.frame_file, {Splice{t.at.block->content, std::string{file}}}}};
}

/// Returns the image to its own size by removing its width, height and
/// scale in one undoable edit.
[[nodiscard]] std::expected<Change, std::string> reset_image_size(const FormatTarget& t)
{
  if (t.at.block == nullptr || t.at.block->kind != BlockKind::image)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "select an image"));
  const auto list = beamer::block_options(t.at.frame_bytes, *t.at.block);
  if (!list)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the image's options cannot be written"));
  constexpr std::array<std::string_view, 3> size_keys{"width", "height", "scale"};
  auto splices = beamer::unset_options(t.at.frame_bytes, *list, size_keys);
  if (!splices)
    return std::unexpected(splices.error());
  return Change{{t.frame_file, std::move(*splices)}};
}

// Finding a title among the words drawn on a page: the theme draws it, so
// SyncTeX cannot say where; its words can.

/// A word as drawn, in points from the page's top-left.
struct WordBox
{
  std::string text;
  double left{0};
  double top{0};
  double right{0};
  double bottom{0};
  /// Its font's size in points, and the font's name (from the PDF).
  double size{0};
  std::string font{};
};

/// Where a run of words is drawn: one box per line it covers.
using Found = std::vector<WordBox>;

} // namespace deck::session

namespace deck::session::detail
{

/// Spells out into `out` a ligature at `i` (fi, fl, ff, ffi, ffl), which
/// PDFs often hold as one character. False, with `i` unmoved, when there is
/// none.
[[nodiscard]] bool fold_ligature(std::string_view w, std::size_t& i, std::string& out)
{
  static constexpr std::array<std::string_view, 5> ligatures{"ff", "fi", "fl", "ffi", "ffl"};
  const auto c = static_cast<unsigned char>(w[i]);
  // U+FB00 to U+FB04, as UTF-8: EF AC 80 to EF AC 84.
  if (c == 0xEF && i + 2 < w.size() && static_cast<unsigned char>(w[i + 1]) == 0xAC)
  {
    const auto last = static_cast<unsigned char>(w[i + 2]);
    if (last >= 0x80 && last <= 0x84)
    {
      out += ligatures[last - 0x80];
      i += 2;
      return true;
    }
  }
  return false;
}

/// Skips a TeX punctuation ligature at `i`. False, with `i` unmoved, when
/// there is none.
[[nodiscard]] bool skip_typeset_punctuation(std::string_view w, std::size_t& i)
{
  const auto c = static_cast<unsigned char>(w[i]);
  // Dropped like their ASCII spellings: `--` and `---` drawn as U+2013 and
  // U+2014, and quotes as U+2018/9 and U+201C/D, all E2 80 xx. ™
  // (E2 84 A2) goes too, as © and ® do below.
  if (c == 0xE2 && i + 2 < w.size() && static_cast<unsigned char>(w[i + 1]) == 0x84 &&
      static_cast<unsigned char>(w[i + 2]) == 0xA2)
  {
    i += 2;
    return true;
  }
  if (c == 0xE2 && i + 2 < w.size() && static_cast<unsigned char>(w[i + 1]) == 0x80)
  {
    const auto last = static_cast<unsigned char>(w[i + 2]);
    if (last == 0x93 || last == 0x94 || last == 0x98 || last == 0x99 || last == 0x9C || last == 0x9D)
    {
      i += 2;
      return true;
    }
  }
  return false;
}

/// Skips an accent at `i`, or folds an accented letter into `out` as its
/// plain letter. False, with `i` unmoved, for any other character.
[[nodiscard]] bool fold_accented(std::string_view w, std::size_t& i, std::string& out)
{
  const auto c = static_cast<unsigned char>(w[i]);
  // pdfLaTeX's default OT1 encoding draws an accented letter as the letter
  // plus a spacing accent, so "piñata" reads "pi˜nata". Both sides compare
  // without accents: spacing accents (U+00A8, U+00AF, U+00B4, U+00B8,
  // U+02C6 to U+02DD) and combining ones (U+0300 to U+036F) are dropped,
  // and a Latin letter with one (U+00C0 to U+017F) becomes its letter.
  if (c < 0xC2 || c > 0xDF || i + 1 >= w.size())
    return false;
  const auto next = static_cast<unsigned char>(w[i + 1]);
  const unsigned code = ((c & 0x1Fu) << 6u) | (next & 0x3Fu);
  const bool spacing = code == 0xA8 || code == 0xAF || code == 0xB4 || code == 0xB8 || (code >= 0x2C6 && code <= 0x2DD);
  // © and ® are dropped like punctuation: a command such as
  // \textregistered draws them, not a word of the source.
  const bool mark = code == 0xA9 || code == 0xAE;
  if (spacing || mark || (code >= 0x300 && code <= 0x36F))
  {
    ++i;
    return true;
  }
  // One letter per code point; a space keeps the character as it is.
  static constexpr std::string_view latin1 = "aaaaaaaceeeeiiiidnooooo ouuuuytsaaaaaaaceeeeiiiidnooooo ouuuuyty";
  static constexpr std::string_view extended_a =
    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssss"
    "ttttttuuuuuuuuuuuuwwyyyzzzzzzs";
  static_assert(latin1.size() == 0x40 && extended_a.size() == 0x80);
  char letter = ' ';
  if (code >= 0xC0 && code <= 0xFF)
    letter = latin1[code - 0xC0];
  if (code >= 0x100 && code <= 0x17F)
    letter = extended_a[code - 0x100];
  if (letter == ' ')
    return false;
  out.push_back(letter);
  ++i;
  return true;
}

} // namespace deck::session::detail

export namespace deck::session
{

namespace detail
{

/// A word as compared: ASCII letters lowered, digits kept, punctuation
/// dropped. Ligatures are spelled out; TeX's typeset punctuation, accents,
/// ™, © and ® are dropped; accented Latin letters are made plain. Other
/// characters are kept.
[[nodiscard]] std::string fold(std::string_view w)
{
  std::string out;
  for (std::size_t i = 0; i < w.size(); ++i)
  {
    const auto c = static_cast<unsigned char>(w[i]);
    if (fold_ligature(w, i, out) || skip_typeset_punctuation(w, i) || fold_accented(w, i, out))
      continue;
    if (c >= 0x80 || std::isdigit(c) != 0)
      out.push_back(static_cast<char>(c));
    else if (std::isalpha(c) != 0)
      out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

/// In a phrase, where a footnote's mark is drawn: digits, or nothing.
inline constexpr char footnote_mark = '\x01';

/// A footnote's text, from `at`, just past its name: its braced argument,
/// after any `<…>` and `[…]`, as the offsets of its `{` and `}`.
[[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> footnote_braces(std::string_view tex, std::size_t at)
{
  std::size_t i = at;
  auto skip_space = [&] {
    while (i < tex.size() && (tex[i] == ' ' || tex[i] == '\t' || tex[i] == '\n'))
      ++i;
  };
  skip_space();
  for (const auto& [open, close] : {std::pair{'<', '>'}, std::pair{'[', ']'}})
    if (i < tex.size() && tex[i] == open)
    {
      const std::size_t end = tex.find(close, i);
      if (end == std::string_view::npos)
        return std::nullopt;
      i = end + 1;
      skip_space();
    }
  if (i >= tex.size() || tex[i] != '{')
    return std::nullopt;
  const std::size_t end = closing_brace(tex, i);
  if (end == std::string_view::npos)
    return std::nullopt;
  return std::pair{i, end};
}

} // namespace detail

/// The text of each footnote written in `tex` (`\footnote{…}`, `\thanks{…}`).
[[nodiscard]] std::vector<std::string_view> footnotes(std::string_view tex)
{
  std::vector<std::string_view> out;
  for (std::size_t i = tex.find('\\'); i != std::string_view::npos; i = tex.find('\\', i + 1))
  {
    std::size_t j = i + 1;
    while (j < tex.size() && std::isalpha(static_cast<unsigned char>(tex[j])) != 0)
      ++j;
    const std::string_view name = tex.substr(i + 1, j - i - 1);
    if (name != "footnote" && name != "thanks")
    {
      if (j == i + 1)
        ++i; // an escaped character, \\ among them
      continue;
    }
    const auto braces = detail::footnote_braces(tex, j);
    if (!braces)
      continue;
    out.push_back(tex.substr(braces->first + 1, braces->second - braces->first - 1));
    i = braces->second;
  }
  return out;
}

} // namespace deck::session

namespace deck::session::detail
{

/// Appends `word`, folded, to `out` if anything is left of it, and clears
/// it.
void flush_word(std::string& word, std::vector<std::string>& out)
{
  if (std::string f = fold(word); !f.empty())
    out.push_back(std::move(f));
  word.clear();
}

/// The control sequence at `i` (its backslash) read as `title_words`
/// reads it; `i` left on its last character.
void read_control(std::string_view tex, std::size_t& i, std::string& word, std::vector<std::string>& out)
{
  // A control word ends a word; a control symbol (\' \& \\) is dropped,
  // but \\ and \  separate words. The logos are words: \LaTeX is drawn
  // as LATEX.
  const std::size_t start = i + 1;
  std::size_t j = start;
  while (j < tex.size() && std::isalpha(static_cast<unsigned char>(tex[j])) != 0)
    ++j;
  if (j > start)
  {
    flush_word(word, out);
    const std::string_view name = tex.substr(start, j - start);
    if (name == "LaTeX" || name == "TeX")
    {
      word = name;
      flush_word(word, out);
    }
    if (name == "footnote" || name == "footnotemark" || name == "thanks")
    {
      // The text is drawn at the foot of the page. Here only its mark is,
      // a number run into the word before (公式1) or apart.
      if (const auto braces = footnote_braces(tex, j))
        j = braces->second + 1;
      out.emplace_back(1, footnote_mark);
    }
    i = j - 1;
  }
  else if (start < tex.size())
  {
    if (tex[start] == '\\' || tex[start] == ' ')
      flush_word(word, out);
    i = start;
  }
}

} // namespace deck::session::detail

export namespace deck::session
{

/// The words of a title as written in TeX, folded for comparing with the
/// page: control words, braces, math shifts and comments are left out; a
/// footnote is its mark (`detail::footnote_mark`), its text drawn apart.
[[nodiscard]] std::vector<std::string> title_words(std::string_view tex)
{
  std::vector<std::string> out;
  std::string word;
  for (std::size_t i = 0; i < tex.size(); ++i)
  {
    const char c = tex[i];
    if (c == '\\')
    {
      detail::read_control(tex, i, word, out);
    }
    else if (c == '%')
    {
      detail::flush_word(word, out);
      while (i < tex.size() && tex[i] != '\n')
        ++i;
    }
    else if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '~')
    {
      detail::flush_word(word, out);
    }
    else if (c == '{' || c == '}' || c == '$' || c == '^' || c == '_')
    {
      // Grouping and math: not drawn.
    }
    else
    {
      word.push_back(c);
    }
  }
  detail::flush_word(word, out);
  return out;
}

namespace detail
{

/// `phrase`'s words as one run of letters, to be compared with the page's
/// wherever either puts its spaces.
[[nodiscard]] std::string joined(std::span<const std::string> phrase)
{
  std::string out;
  for (const std::string& w : phrase)
    out += w;
  return out;
}

/// The index past the last word, when the `joined` letters `want` are drawn
/// as whole words from the page's `folded` word `at` on. Letters are
/// compared, not words, because xeCJK spaces Chinese from Latin letters
/// where the source has none ("原始的THU" drawn as 原始的 THU). A footnote
/// mark in `want` matches its drawn mark, run into a word or apart, or
/// nothing.
[[nodiscard]] std::optional<std::size_t> drawn_at(std::span<const std::string> folded, std::string_view want,
                                                  std::size_t at)
{
  if (want.find_first_not_of(footnote_mark) == std::string_view::npos)
    return std::nullopt;
  // From `want`'s letter `w` on, page word `j`, its letter `in`.
  auto from = [&](this auto& self, std::size_t w, std::size_t j, std::size_t in) -> std::optional<std::size_t> {
    // Letter by letter, to a mark or the end.
    for (; w < want.size() && want[w] != footnote_mark; ++w)
    {
      if (j >= folded.size() || folded[j][in] != want[w])
        return std::nullopt;
      if (++in == folded[j].size())
      {
        ++j;
        in = 0;
      }
    }
    if (w == want.size())
      return in == 0 ? std::optional{j} : std::nullopt; // not ending inside a word
    // The mark is nothing, or up to three digits, or letters inside a
    // block, all of one kind.
    if (auto none = self(w + 1, j, in))
      return none;
    if (j >= folded.size())
      return std::nullopt;
    const std::string& word = folded[j];
    const bool digits = std::isdigit(static_cast<unsigned char>(word[in])) != 0;
    for (std::size_t n = 1; n <= 3 && in + n <= word.size(); ++n)
    {
      const auto c = static_cast<unsigned char>(word[in + n - 1]);
      if (digits ? std::isdigit(c) == 0 : (c < 'a' || c > 'z'))
        break;
      const bool whole = in + n == word.size();
      if (auto got = self(w + 1, whole ? j + 1 : j, whole ? 0 : in + n))
        return got;
    }
    return std::nullopt;
  };
  return from(0, at, 0);
}

/// The words of a page that fold to something (`fold`): their indexes
/// into the page's words, and what each folds to.
struct FoldedWords
{
  std::vector<std::size_t> kept;
  std::vector<std::string> folded;
};

[[nodiscard]] FoldedWords folded_words(std::span<const WordBox> words)
{
  FoldedWords out;
  for (std::size_t i = 0; i < words.size(); ++i)
    if (std::string f = fold(words[i].text); !f.empty())
    {
      out.kept.push_back(i);
      out.folded.push_back(std::move(f));
    }
  return out;
}

} // namespace detail

/// Every place on a page where `phrase` (folded words, as `title_words`
/// gives them) is drawn as consecutive words.
[[nodiscard]] std::vector<Found> find_words(std::span<const WordBox> page, std::span<const std::string> phrase)
{
  std::vector<Found> out;
  if (phrase.empty())
    return out;
  const detail::FoldedWords words = detail::folded_words(page);
  const std::string want = detail::joined(phrase);
  for (std::size_t at = 0; at < words.folded.size(); ++at)
  {
    const std::optional<std::size_t> end = detail::drawn_at(words.folded, want, at);
    if (!end)
      continue;
    Found found;
    for (std::size_t k = at; k < *end; ++k)
    {
      const WordBox& w = page[words.kept[k]];
      // A word on the line of the last box (overlapping it vertically)
      // joins it; otherwise it starts a line of its own.
      if (!found.empty() && w.top < found.back().bottom && found.back().top < w.bottom)
      {
        WordBox& line = found.back();
        line.left = std::min(line.left, w.left);
        line.top = std::min(line.top, w.top);
        line.right = std::max(line.right, w.right);
        line.bottom = std::max(line.bottom, w.bottom);
        line.text += ' ';
        line.text += w.text;
      }
      else
      {
        found.push_back(w);
      }
    }
    out.push_back(std::move(found));
    at = *end - 1;
  }
  return out;
}

/// A piece of a frame's own text as drawn: its block, whether it is the
/// block's label, and its words as indexes into the page's words.
struct PieceOnPage
{
  std::vector<std::size_t> path;
  bool label{false};
  std::vector<std::size_t> words;
};

} // namespace deck::session

namespace deck::session::detail
{

/// The search `pieces_on_page` makes: the page's words, the pieces found,
/// and where the next is looked for from.
struct PieceSearch
{
  std::string_view bytes;
  std::span<const WordBox> page;
  FoldedWords words;
  std::size_t from{0};
  std::vector<PieceOnPage> out;

  /// The piece made of the words `at`…`end` of `words`.
  void add(const std::vector<std::size_t>& path, bool label, std::size_t at, std::size_t end)
  {
    PieceOnPage piece{path, label, {}};
    for (std::size_t k = at; k < end; ++k)
      piece.words.push_back(words.kept[k]);
    out.push_back(std::move(piece));
  }

  // A piece's footnotes, drawn at the page's foot, belong to it and are
  // edited with it.
  void look_for_footnotes(const std::vector<std::size_t>& path, bool label, std::string_view written)
  {
    for (const std::string_view note : footnotes(written))
    {
      const std::string mark_and_text = std::string(1, footnote_mark) + joined(title_words(note));
      for (std::size_t at = 0; at < words.folded.size(); ++at)
        if (const auto end = drawn_at(words.folded, mark_and_text, at))
        {
          add(path, label, at, *end);
          break;
        }
    }
  }

  /// The piece written at `span`, and its footnotes, looked for.
  void look(const std::vector<std::size_t>& path, bool label, Span span, bool item)
  {
    const std::string_view written = text(span, bytes);
    const std::string want = joined(title_words(written));
    look_for_footnotes(path, label, written);
    if (want.find_first_not_of(footnote_mark) == std::string::npos)
      return;
    for (std::size_t at = from; at < words.folded.size(); ++at)
    {
      std::optional<std::size_t> end = drawn_at(words.folded, want, at);
      if (!end)
        continue;
      // For an enumerated item whose text is a number ("\item 2"), the
      // first match is the item's label; the same word just after it on
      // the line is the text.
      if (item && words.folded[at].size() <= 3)
        if (const auto next_end = drawn_at(words.folded, want, at + 1))
        {
          const WordBox& number = page[words.kept[at]];
          const WordBox& next = page[words.kept[at + 1]];
          if (next.top < number.bottom && number.top < next.bottom && next.left >= number.left)
          {
            ++at;
            end = next_end;
          }
        }
      add(path, label, at, *end);
      from = *end;
      return;
    }
  }
};

} // namespace deck::session::detail

export namespace deck::session
{

/// Where each piece of `blocks`' text (labels, paragraphs, items) is drawn
/// among `page`'s words. Pieces are looked for in source order, each after
/// the last found, so the same words twice are told apart. A piece not
/// drawn as written, such as math or a deck's macro, is skipped. SyncTeX
/// cannot do this where text is a command's argument (`\frame{…}`), since
/// it gives every line as the closing brace's.
[[nodiscard]] std::vector<PieceOnPage> pieces_on_page(std::string_view bytes, std::span<const Block> blocks,
                                                      std::span<const WordBox> page)
{
  detail::PieceSearch search;
  search.bytes = bytes;
  search.page = page;
  search.words = detail::folded_words(page);
  std::vector<std::size_t> path;
  auto walk = [&](this auto& self, std::span<const Block> level, bool in_item) -> void {
    for (std::size_t i = 0; i < level.size(); ++i)
    {
      const Block& b = level[i];
      path.push_back(i);
      if (b.label)
        search.look(path, true, *b.label, false);
      if (b.kind != BlockKind::image && b.kind != BlockKind::table && beamer::content_block(b) == &b)
        search.look(path, false, b.content, in_item || b.kind == BlockKind::item);
      self(std::span<const Block>{b.children}, b.kind == BlockKind::item);
      path.pop_back();
    }
  };
  walk(blocks, false);
  return std::move(search.out);
}

/// A table cell as drawn: its row and cell as `edit_cell` counts them, and
/// the box to edit it in, in points.
struct CellOnPage
{
  std::size_t row{0};
  std::size_t cell{0};
  double left{0};
  double top{0};
  double right{0};
  double bottom{0};
};

} // namespace deck::session

namespace deck::session::detail
{

/// A rectangle in points, from the top-left of the page.
struct CellBox
{
  double left{0};
  double top{0};
  double right{0};
  double bottom{0};
  [[nodiscard]] CellBox united(const CellBox& o) const
  { return {std::min(left, o.left), std::min(top, o.top), std::max(right, o.right), std::max(bottom, o.bottom)}; }
};

/// A table's cells by row: each cell's words, and its first column.
struct TableCells
{
  std::vector<std::vector<std::vector<std::string>>> phrases;
  std::vector<std::vector<int>> first_column;
};

[[nodiscard]] TableCells table_cells(std::string_view bytes, const Block& table)
{
  TableCells out;
  out.phrases.resize(table.rows.size());
  out.first_column.resize(table.rows.size());
  for (std::size_t r = 0; r < table.rows.size(); ++r)
  {
    int column = 0;
    for (const Cell& c : table.rows[r])
    {
      out.first_column[r].push_back(column);
      column += std::max(1, c.columns);
      out.phrases[r].push_back(title_words(text(c.content, bytes)));
    }
  }
  return out;
}

/// Each cell's box where its words were found from one starting place, how
/// many were found, and the size of the box around them all.
struct CellMatch
{
  std::vector<std::vector<std::optional<CellBox>>> found;
  std::size_t count{0};
  double size{0};
};

[[nodiscard]] std::optional<std::size_t> phrase_at(const FoldedWords& page, std::span<const std::string> phrase,
                                                   std::size_t at)
{ return drawn_at(page.folded, joined(phrase), at); }

/// The cells' words looked for in turn, row by row, from `start`, each
/// after the last one found.
[[nodiscard]] CellMatch match_cells(const TableCells& cells, const FoldedWords& page, std::span<const WordBox> words,
                                    std::size_t start)
{
  CellMatch m;
  m.found.resize(cells.phrases.size());
  std::optional<CellBox> all;
  std::size_t from = start;
  for (std::size_t r = 0; r < cells.phrases.size(); ++r)
    for (const std::vector<std::string>& phrase : cells.phrases[r])
    {
      std::optional<CellBox>& box = m.found[r].emplace_back();
      for (std::size_t at = from; at < page.folded.size(); ++at)
      {
        const std::optional<std::size_t> end = phrase_at(page, phrase, at);
        if (!end)
          continue;
        for (std::size_t k = at; k < *end; ++k)
        {
          const WordBox& w = words[page.kept[k]];
          const CellBox b{w.left, w.top, w.right, w.bottom};
          box = box ? box->united(b) : b;
        }
        from = *end;
        break;
      }
      if (!box)
        continue;
      ++m.count;
      all = all ? all->united(*box) : *box;
    }
  if (all)
    m.size = (all->right - all->left) * (all->bottom - all->top);
  return m;
}

// The words may be the whole page's, so the same text drawn earlier, in a
// title say, could take a cell's place. Each place the table's first words
// are drawn is tried as its start; the most cells found wins, then the
// tightest.
[[nodiscard]] CellMatch best_match(const TableCells& cells, const FoldedWords& page, std::span<const WordBox> words)
{
  CellMatch chosen = match_cells(cells, page, words, 0);
  for (std::size_t r = 0; r < cells.phrases.size(); ++r)
  {
    const auto first = std::ranges::find_if(cells.phrases[r], [](const auto& p) { return !p.empty(); });
    if (first == cells.phrases[r].end())
      continue;
    for (std::size_t at = 1; at < page.folded.size(); ++at)
      if (phrase_at(page, *first, at))
        if (CellMatch m = match_cells(cells, page, words, at);
            m.count > chosen.count || (m.count == chosen.count && m.size < chosen.size))
          chosen = std::move(m);
    break;
  }
  return chosen;
}

/// The extents of a table's rows, and of its columns, from the cells
/// found (a cell across several columns says nothing of each).
struct Bands
{
  std::vector<std::optional<CellBox>> rows;
  std::vector<std::optional<CellBox>> columns;
};

[[nodiscard]] Bands bands_of(const Block& table, const TableCells& cells,
                             const std::vector<std::vector<std::optional<CellBox>>>& found)
{
  Bands out;
  out.rows.resize(table.rows.size());
  for (std::size_t r = 0; r < table.rows.size(); ++r)
    for (std::size_t k = 0; k < found[r].size(); ++k)
    {
      const std::optional<CellBox>& box = found[r][k];
      if (!box)
        continue;
      std::optional<CellBox>& row = out.rows[r];
      row = row ? row->united(*box) : *box;
      if (table.rows[r][k].columns <= 1)
      {
        const auto n = static_cast<std::size_t>(cells.first_column[r][k]);
        if (out.columns.size() <= n)
          out.columns.resize(n + 1);
        std::optional<CellBox>& column = out.columns[n];
        column = column ? column->united(*box) : *box;
      }
    }
  return out;
}

/// A row or column found: which one, and its extent.
struct Band
{
  std::size_t index{0};
  CellBox box;
};

// Under the point, or else the nearest: a click between two cells' words
// is in one of them.
[[nodiscard]] std::optional<Band> nearest_band(const std::vector<std::optional<CellBox>>& bands, double at, bool across)
{
  std::optional<Band> best;
  double best_distance = 0;
  for (std::size_t i = 0; i < bands.size(); ++i)
  {
    const std::optional<CellBox>& band = bands[i];
    if (!band)
      continue;
    const double low = across ? band->left : band->top;
    const double high = across ? band->right : band->bottom;
    const double distance = at < low ? low - at : at > high ? at - high : 0;
    if (!best || distance < best_distance)
    {
      best = Band{i, *band};
      best_distance = distance;
    }
  }
  return best;
}

// A cell whose own words are under the point: that one, whatever the
// columns say (a \multicolumn's text lies across several).
[[nodiscard]] std::optional<CellOnPage> cell_under(const std::vector<std::vector<std::optional<CellBox>>>& found,
                                                   const Bands& bands, double x, double y)
{
  for (std::size_t r = 0; r < found.size(); ++r)
    for (std::size_t k = 0; k < found[r].size(); ++k)
      if (const auto& b = found[r][k];
          b && x >= b->left - 1 && x <= b->right + 1 && y >= b->top - 1 && y <= b->bottom + 1)
      {
        CellBox area = *b;
        if (const auto& row = bands.rows[r])
          area = area.united({b->left, row->top, b->right, row->bottom});
        return CellOnPage{r, k, area.left, area.top, area.right, area.bottom};
      }
  return std::nullopt;
}

// Off the table altogether, since the words may be the whole page's:
// further from its rows and columns than the tallest row. `some` is the
// extent of one row and one column found.
[[nodiscard]] bool off_table(const Bands& bands, const CellBox& some, double x, double y)
{
  CellBox all = some;
  double tallest = 0;
  for (const auto& b : bands.rows)
    if (b)
    {
      all = all.united(*b);
      tallest = std::max(tallest, b->bottom - b->top);
    }
  for (const auto& b : bands.columns)
    if (b)
      all = all.united(*b);
  return x < all.left - tallest || x > all.right + tallest || y < all.top - tallest || y > all.bottom + tallest;
}

/// The cell of `row` across column `wanted`, placed by its row's height
/// and its columns' widths; nothing in a short row.
[[nodiscard]] std::optional<CellOnPage> cell_in_column(const Block& table, const TableCells& cells,
                                                       const std::vector<std::vector<std::optional<CellBox>>>& found,
                                                       const std::vector<std::optional<CellBox>>& columns,
                                                       const Band& row, int wanted)
{
  const std::size_t r = row.index;
  for (std::size_t k = 0; k < table.rows[r].size(); ++k)
  {
    const int start = cells.first_column[r][k];
    const int span = std::max(1, table.rows[r][k].columns);
    if (wanted < start || wanted >= start + span)
      continue;
    // Its row's height, across its columns' widths.
    std::optional<CellBox> across = found[r][k];
    for (int c = start; c < start + span; ++c)
      if (static_cast<std::size_t>(c) < columns.size())
        if (const auto& column = columns[static_cast<std::size_t>(c)])
          across = across ? across->united(*column) : *column;
    if (!across)
      return std::nullopt;
    return CellOnPage{r, k, across->left, row.box.top, across->right, row.box.bottom};
  }
  return std::nullopt; // a short row: no cell there
}

} // namespace deck::session::detail

export namespace deck::session
{

/// The cell of `table` drawn at (`x`, `y`), from the page's `words` or
/// those inside the table, in page order. Each cell's words are looked for
/// in turn, row by row, each after the last found, so two cells of the same
/// text are told apart. A cell that is empty or not drawn as written, such
/// as math or a deck's macro, is placed by its row and column, whose
/// extents come from the cells found. Nothing when the point is in no row
/// or column found.
[[nodiscard]] std::optional<CellOnPage> cell_at(std::string_view bytes, const Block& table,
                                                std::span<const WordBox> words, double x, double y)
{
  const detail::FoldedWords page = detail::folded_words(words);
  const detail::TableCells cells = detail::table_cells(bytes, table);
  const detail::CellMatch chosen = detail::best_match(cells, page, words);
  const std::vector<std::vector<std::optional<detail::CellBox>>>& found = chosen.found;
  const detail::Bands bands = detail::bands_of(table, cells, found);
  const std::optional<detail::Band> row = detail::nearest_band(bands.rows, y, false);
  const std::optional<detail::Band> column = detail::nearest_band(bands.columns, x, true);
  if (auto under = detail::cell_under(found, bands, x, y))
    return under;
  if (!row || !column)
    return std::nullopt;
  if (detail::off_table(bands, row->box.united(column->box), x, y))
    return std::nullopt;
  return detail::cell_in_column(table, cells, found, bands.columns, *row, static_cast<int>(column->index));
}

// Opening a deck. The file a person picks may be its folder, or a frame
// file of a deck in parts rather than the root; built alone, that stops
// TeX at "Missing \begin{document}".

/// Whether a file is a deck's root: `\documentclass` in its preamble.
[[nodiscard]] bool is_root(std::string_view bytes) { return other_detail::own_preamble(bytes, beamer::read(bytes)); }

namespace open_detail
{

/// A file's bytes, when it is a readable file of a size a deck's is.
[[nodiscard]] std::optional<std::string> read_small(const std::filesystem::path& p)
{
  std::error_code ec;
  if (!std::filesystem::is_regular_file(p, ec) || std::filesystem::file_size(p, ec) > std::uintmax_t{8} << 20u || ec)
    return std::nullopt;
  std::ifstream in{p, std::ios::binary};
  if (!in)
    return std::nullopt;
  return std::string{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

[[nodiscard]] bool tex_named(const std::filesystem::path& p)
{
  std::string ext = p.extension().string();
  for (char& c : ext)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return ext == ".tex";
}

/// The `.tex` files directly in `dir` that are roots, in name order.
[[nodiscard]] std::vector<std::filesystem::path> roots_in(const std::filesystem::path& dir)
{
  std::vector<std::filesystem::path> out;
  std::error_code ec;
  for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator{};
       it.increment(ec))
    if (tex_named(it->path()))
      if (const auto bytes = read_small(it->path()); bytes && is_root(*bytes))
        out.push_back(it->path());
  std::ranges::sort(out);
  return out;
}

/// The root a `% !TEX root = …` line names, among the comment lines at the
/// top of a file, from the file's folder.
[[nodiscard]] std::optional<std::filesystem::path> named_root(std::string_view bytes, const std::filesystem::path& file)
{
  for (const auto part : std::views::split(bytes, '\n'))
  {
    std::string_view l{part.begin(), part.end()};
    while (!l.empty() && (l.front() == ' ' || l.front() == '\t'))
      l.remove_prefix(1);
    while (!l.empty() && (l.back() == '\r' || l.back() == ' '))
      l.remove_suffix(1);
    if (l.empty())
      continue;
    if (!l.starts_with('%'))
      break;
    std::string low{l};
    for (char& c : low)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const std::size_t key = low.find("!tex root");
    if (key == std::string::npos)
      continue;
    const std::size_t eq = low.find('=', key);
    if (eq == std::string::npos)
      continue;
    std::string_view name = l.substr(eq + 1);
    while (!name.empty() && name.front() == ' ')
      name.remove_prefix(1);
    if (name.empty())
      continue;
    return (file.parent_path() / std::filesystem::path{std::string{name}}).lexically_normal();
  }
  return std::nullopt;
}

[[nodiscard]] std::filesystem::path same_form(const std::filesystem::path& p)
{
  std::error_code ec;
  const std::filesystem::path c = std::filesystem::weakly_canonical(p, ec);
  return ec ? p.lexically_normal() : c;
}

/// Whether the deck rooted at `root` reads `file`.
[[nodiscard]] bool reads(const std::filesystem::path& root, const std::filesystem::path& file)
{
  const beamer::Deck d = beamer::load(root, [](const std::filesystem::path& p) { return read_small(p); });
  const std::filesystem::path wanted = same_form(file);
  return std::ranges::any_of(d.files, [&](const auto& f) { return same_form(f.first) == wanted; });
}

} // namespace open_detail

/// What opening a file or folder opens.
struct ToOpen
{
  /// The deck's root file; empty when none was found (several to choose
  /// from, or none at all).
  std::filesystem::path root;
  /// The file chosen, when it is a part of the deck, not its root.
  std::optional<std::filesystem::path> part;
  /// The decks it could be, to choose from, when more than one.
  std::vector<std::filesystem::path> choices;
};

/// What to open for `chosen`:
/// - a root: itself;
/// - another `.tex` file: the root its `% !TEX root` line names, else the
///   root that reads it, looked for in its folder and up to three above;
/// - a folder: the root in it, else in the folders directly inside it.
/// Several roots: all of them, to choose from. None: nothing.
[[nodiscard]] ToOpen deck_to_open(const std::filesystem::path& chosen)
{
  namespace fs = std::filesystem;
  ToOpen out;
  std::error_code ec;
  if (fs::is_directory(chosen, ec))
  {
    std::vector<fs::path> roots = open_detail::roots_in(chosen);
    if (roots.empty())
      for (auto it = fs::directory_iterator(chosen, ec); !ec && it != fs::directory_iterator{}; it.increment(ec))
        if (it->is_directory(ec) && !it->path().filename().string().starts_with('.'))
          std::ranges::copy(open_detail::roots_in(it->path()), std::back_inserter(roots));
    std::ranges::sort(roots);
    if (roots.size() == 1)
      out.root = roots.front();
    else
      out.choices = std::move(roots);
    return out;
  }
  const auto bytes = open_detail::read_small(chosen);
  if (!bytes)
    return out;
  if (is_root(*bytes))
  {
    out.root = chosen;
    return out;
  }
  if (const auto named = open_detail::named_root(*bytes, chosen))
    if (const auto r = open_detail::read_small(*named); r && is_root(*r))
    {
      out.root = *named;
      out.part = chosen;
      return out;
    }
  fs::path dir = chosen.parent_path();
  for (int up = 0; up < 4 && !dir.empty(); ++up)
  {
    std::vector<fs::path> roots;
    for (const fs::path& r : open_detail::roots_in(dir))
      if (open_detail::reads(r, chosen))
        roots.push_back(r);
    if (roots.size() == 1)
    {
      out.root = roots.front();
      out.part = chosen;
      return out;
    }
    if (roots.size() > 1)
    {
      out.choices = std::move(roots);
      out.part = chosen;
      return out;
    }
    if (dir == dir.parent_path())
      break;
    dir = dir.parent_path();
  }
  return out;
}

/// A deck's title as plain text, for a menu: TeX's commands, braces and
/// comments left out. Empty when it has none.
[[nodiscard]] std::string plain_title(std::string_view bytes)
{
  const Node tree = beamer::read(bytes);
  for (const beamer::TitleDatum& d : beamer::title_data(bytes, tree))
  {
    if (d.command != "title")
      continue;
    const std::string_view tex = text(d.value, bytes);
    std::string out;
    for (std::size_t i = 0; i < tex.size(); ++i)
    {
      const char c = tex[i];
      if (c == '\\')
      {
        std::size_t j = i + 1;
        while (j < tex.size() && std::isalpha(static_cast<unsigned char>(tex[j])) != 0)
          ++j;
        // \\ and \  are a space; \& \% \$ \# \_ the character; a command
        // word nothing.
        if (j == i + 1 && j < tex.size())
        {
          out += (tex[j] == '\\' || tex[j] == ' ') ? ' ' : tex[j];
          ++j;
        }
        i = j - 1;
      }
      else if (c == '%')
      {
        while (i < tex.size() && tex[i] != '\n')
          ++i;
      }
      else if (c == '{' || c == '}' || c == '$') {}
      else if (c == '~' || c == '\n' || c == '\t' || c == '\r')
      {
        out += ' ';
      }
      else
      {
        out += c;
      }
    }
    // Spaces run together, and none at the ends.
    std::string tidy;
    for (const char c : out)
      if (c != ' ' || (!tidy.empty() && tidy.back() != ' '))
        tidy += c;
    while (!tidy.empty() && tidy.back() == ' ')
      tidy.pop_back();
    return tidy;
  }
  return {};
}

/// The title of the deck whose root is `root`, as plain text; empty when
/// it has none or cannot be read.
[[nodiscard]] std::string deck_title(const std::filesystem::path& root)
{
  const auto bytes = open_detail::read_small(root);
  return bytes ? plain_title(*bytes) : std::string{};
}

} // namespace deck::session

namespace deck::session
{

struct Session::Round
{
  /// The snapshot the round is making, owned by the round so it goes with
  /// it into `read_and_build`.
  Snapshot next;
  bool read_again{false};
  bool checked{false};
  /// The files changed this round, so an edit made to the reading the
  /// round started with no longer applies.
  bool edited{false};
  /// Something worth a snapshot happened without a reading.
  bool tell{false};
  /// TeX runs even where the last build could be read back, as on Reload
  /// from disk, since a package may have been installed.
  bool rebuild{false};
};

Files Session::current() const
{
  Files out;
  for (const auto& [path, bytes] : disk_)
  {
    const auto u = unsaved_.find(path);
    out.emplace(path, u != unsaved_.end() ? u->second : bytes);
  }
  return out;
}

void Session::take(const Files& files)
{
  for (const auto& [path, bytes] : files)
  {
    const auto d = disk_.find(path);
    if (d != disk_.end() && d->second == bytes)
    {
      unsaved_.erase(path);
      conflicts_.erase(path);
    }
    else
    {
      unsaved_.insert_or_assign(path, bytes);
    }
  }
}

engine::Task<void> Session::probe_colours(std::stop_token stop)
{
  require(source_ != nullptr, "colours are worked out for a deck that is read");
  // The theme options first: a few file reads, no TeX.
  if (const auto it = source_->deck.files.find(source_->deck.root); it != source_->deck.files.end())
  {
    const std::string key = theme_options_key(it->second.bytes, it->second.tree);
    if (key != theme_options_key_ || !theme_options_)
    {
      theme_options_key_ = key;
      const engine::ToolSearch tools = compile_options().tools;
      if (!beamer_base_)
        beamer_base_ = beamer_base_files(tools);
      theme_options_ = std::make_shared<const ThemeCatalogue>(
        theme_catalogue_for(it->second.bytes, it->second.tree, source_->deck.root.parent_path(), tools, *beamer_base_));
      publish(*latest());
    }
  }
  const auto probe = colour_probe_for(*source_);
  if (!probe || *probe == probed_)
    co_return;
  // Held here: a request may replace `source_` while TeX runs.
  const std::shared_ptr<const Source> source = source_;
  trace("session", "working out the colours");
  auto colours =
    co_await engine::with_stop(std::move(stop), resolve_colours(source, unsaved_, *probe, compile_options()));
  trace("session", "colours {}", !colours ? colours.error() : std::string{"worked out"});
  if (!colours && colours.error() == compile::stopped)
    co_return; // next time it is idle
  probed_ = *probe;
  colours_ = colours ? std::make_shared<const beamer::ResolvedLook>(std::move(*colours)) : nullptr;
  publish(*latest());
}

void Session::forget_deck()
{
  source_ = nullptr;
  rescued_.clear();
  colours_ = nullptr;
  probed_.clear();
  theme_options_ = nullptr;
  theme_options_key_.clear();
  disk_.clear();
  unsaved_.clear();
  conflicts_.clear();
  history_ = History{};
  autosave_due_.reset();
}

void Session::refuse(const std::filesystem::path& file, engine::SaveRefused why, Round& round)
{
  if (why.reason == engine::SaveRefused::Reason::changed_outside)
    conflicts_.insert(file);
  round.next.refused.push_back({file, std::move(why)});
  round.tell = true;
}

void Session::write_unsaved(Round& round)
{
  const Files pending = unsaved_;
  bool failed = false;
  for (const auto& [path, bytes] : pending)
  {
    if (conflicts_.contains(path))
      continue;
    require(disk_.contains(path), "a file with unsaved edits is written only over the bytes last read");
    if (auto saved = engine::save(path, disk_[path], bytes); !saved)
    {
      failed = failed || saved.error().reason == engine::SaveRefused::Reason::failed;
      refuse(path, std::move(saved.error()), round);
    }
    else
    {
      disk_[path] = bytes;
      unsaved_.erase(path);
    }
    round.tell = true;
  }
  // A write that failed (the disk full, say) is tried again later.
  autosave_due_.reset();
  if (failed && options_.autosave.count() > 0)
    autosave_due_ = std::chrono::steady_clock::now() + options_.autosave;
}

void Session::open_root(const Request& r, Round& round)
{
  root_ = std::filesystem::absolute(r.file).lexically_normal();
  forget_deck();
  round.next.shown = nullptr;
  round.read_again = true;
  // What another deck was to build without is not this one's.
  fonts_allowed_ = {r.fonts.begin(), r.fonts.end()};
}

void Session::save_over_base(const Request& r, Round& round)
{
  // Made to bytes the session no longer holds, so written only over
  // exactly those bytes on disk; the history then no longer describes the
  // files.
  if (auto saved = engine::save(r.file, r.base, r.bytes); !saved)
  {
    round.next.refused.push_back({r.file, saved.error()});
    round.tell = true;
  }
  else
  {
    history_ = History{};
    unsaved_.erase(r.file);
    conflicts_.erase(r.file);
    round.read_again = true;
    round.edited = true;
  }
}

void Session::save_file(const Request& r, Round& round)
{
  Files now = current();
  const auto held = now.find(r.file);
  if (held == now.end() || held->second != r.base)
  {
    save_over_base(r, round);
    return;
  }
  if (r.base != r.bytes)
  {
    Change change{{r.file, {difference(r.base, r.bytes)}}};
    if (auto done = history_.perform(now, std::move(change)); !done)
    {
      round.next.edit_error = done.error();
      round.tell = true;
      return;
    }
    take(now);
    round.edited = true;
  }
  if (!unsaved_.contains(r.file))
  {
    round.tell = true;
    return;
  }
  require(disk_.contains(r.file) && unsaved_.at(r.file) == r.bytes,
          "a save writes the bytes the history holds, over the bytes last read");
  if (auto saved = engine::save(r.file, disk_[r.file], r.bytes); !saved)
  {
    // The edit stays, unsaved, for the user to keep or drop.
    refuse(r.file, std::move(saved.error()), round);
  }
  else
  {
    disk_[r.file] = r.bytes;
    unsaved_.erase(r.file);
    conflicts_.erase(r.file);
  }
  round.read_again = true;
}

void Session::overwrite_file(const Request& r, Round& round)
{
  // Read here, on this thread, so nothing can come between.
  const auto on_disk = engine::read_file(r.file);
  const std::string base = on_disk ? *on_disk : std::string{};
  if (auto saved = engine::save(r.file, base, r.bytes); !saved)
  {
    round.next.refused.push_back({r.file, saved.error()});
    round.tell = true;
    return;
  }
  Files now = current();
  if (const auto held = now.find(r.file); held != now.end() && held->second != r.bytes)
  {
    Change change{{r.file, {difference(held->second, r.bytes)}}};
    if (!history_.perform(now, std::move(change)))
      history_ = History{};
  }
  disk_[r.file] = r.bytes;
  unsaved_.erase(r.file);
  conflicts_.erase(r.file);
  round.read_again = true;
  round.edited = true;
}

void Session::apply_edit(Request& r, Round& round)
{
  if (!source_ || r.revision != source_->revision || round.edited)
  {
    round.next.edit_error =
      QT_TRANSLATE_NOOP("Messages", "the deck changed before the edit arrived; nothing was changed");
    round.tell = true;
    return;
  }
  Files now = current();
  perform(now, std::move(r.change), round);
}

void Session::restore_rescued(const Request& r, Round& round)
{
  const std::filesystem::path saved = rescue_path(r.file);
  Files now = current();
  const auto held = now.find(r.file);
  if (r.keep && held != now.end())
  {
    auto bytes = engine::read_file(saved);
    if (!bytes)
    {
      round.next.edit_error = bytes.error();
      round.tell = true;
      return;
    }
    if (*bytes != held->second)
    {
      Change change{{r.file, {difference(held->second, *bytes)}}};
      if (!perform(now, std::move(change), round))
        return;
    }
  }
  std::error_code ec;
  std::filesystem::remove(saved, ec);
  std::erase(rescued_, r.file);
  round.tell = true;
}

void Session::apply_root_edit(const Request& r, Round& round)
{
  if (root_.empty() || !r.root_edit)
    return;
  Files now = current();
  const auto held = now.find(root_);
  if (held == now.end())
    return;
  const Node tree = beamer::read(held->second);
  beamer::EditResult splices = r.root_edit(held->second, tree);
  if (!splices)
  {
    round.next.edit_error = splices.error();
    round.tell = true;
    return;
  }
  if (splices->empty())
    return;
  perform(now, Change{{root_, std::move(*splices)}}, round);
}

bool Session::perform(Files& now, Change change, Round& round)
{
  if (auto done = history_.perform(now, std::move(change)); !done)
  {
    round.next.edit_error = done.error();
    round.tell = true;
    return false;
  }
  take(now);
  round.edited = true;
  round.read_again = true;
  return true;
}

void Session::step_history(bool undo, Round& round)
{
  if (undo ? !history_.can_undo() : !history_.can_redo())
    return;
  Files now = current();
  if (!(undo ? history_.undo(now) : history_.redo(now)))
  {
    round.next.edit_error = undo ? QT_TRANSLATE_NOOP("Messages", "the last change can no longer be undone")
                                 : QT_TRANSLATE_NOOP("Messages", "the change can no longer be redone");
    round.tell = true;
    return;
  }
  take(now);
  round.edited = true;
  round.read_again = true;
}

void Session::discard_file(const Request& r, Round& round)
{
  if (unsaved_.erase(r.file) > 0)
  {
    conflicts_.erase(r.file);
    history_ = History{};
    round.edited = true;
    round.read_again = true;
  }
}

void Session::reconfigure(const Request& r, Round& round)
{
  require(r.options != nullptr, "a configure request carries options");
  const std::filesystem::path folder = options_.compile.folder;
  options_ = *r.options;
  if (options_.compile.folder.empty())
    options_.compile.folder = folder;
  // Autosave on its new delay, counted from now; or off.
  if (autosave_due_)
    autosave_due_ = options_.autosave.count() > 0 ? std::optional{std::chrono::steady_clock::now() + options_.autosave}
                                                  : std::nullopt;
  // Built again with the new engine, folders and time limit.
  if (!root_.empty())
    round.read_again = true;
}

void Session::handle(Request& r, Round& round)
{
  require(std::this_thread::get_id() == thread_.get_id(), "requests are handled on the engine thread only");
  switch (r.kind)
  {
    case Kind::open:
      open_root(r, round);
      break;
    case Kind::save:
      save_file(r, round);
      break;
    case Kind::overwrite:
      overwrite_file(r, round);
      break;
    case Kind::reload:
      round.read_again = !root_.empty();
      round.rebuild = true;
      break;
    case Kind::build_without:
      fonts_allowed_.insert(r.fonts.begin(), r.fonts.end());
      round.read_again = !root_.empty();
      break;
    case Kind::check:
      round.checked = true;
      break;
    case Kind::edit:
      apply_edit(r, round);
      break;
    case Kind::restore:
      restore_rescued(r, round);
      break;
    case Kind::edit_root:
      apply_root_edit(r, round);
      break;
    case Kind::undo:
    case Kind::redo:
      step_history(r.kind == Kind::undo, round);
      break;
    case Kind::save_all:
      write_unsaved(round);
      break;
    case Kind::discard:
      discard_file(r, round);
      break;
    case Kind::configure:
      reconfigure(r, round);
      break;
  }
}

/// The snapshot a round starts from: the last one's deck and builds,
/// without its one-time reports.
[[nodiscard]] Snapshot carried_over(const Snapshot& before)
{
  Snapshot next;
  next.state = before.state;
  next.source = before.source;
  next.latest = before.latest;
  next.shown = before.shown;
  next.error = before.error;
  return next;
}

void Session::handle_round(std::vector<Request>& requests, const Snapshot& before, Round& round)
{
  if (tracing("session"))
  {
    std::string asked;
    for (const Request& r : requests)
      asked += std::format(" {}", kind_name(r.kind));
    trace("session", "round of{}, after snapshot {} ({})", asked, before.number, state_name(before.state));
  }
  for (Request& r : requests)
    handle(r, round);
  if (round.edited && options_.autosave.count() > 0 && !unsaved_.empty())
    autosave_due_ = std::chrono::steady_clock::now() + options_.autosave;
  if (std::ranges::all_of(unsaved_, [&](const auto& u) { return conflicts_.contains(u.first); }))
    autosave_due_.reset();

  // A reading already due sees every change; checking against the bytes
  // before a save of this round would name the saved file as changed.
  if (round.checked && !round.read_again && source_)
    compare_with_disk(round);
}

void Session::compare_with_disk(Round& round)
{
  Files as_read;
  for (const auto& [path, file] : source_->deck.files)
    if (const auto d = disk_.find(path); d != disk_.end())
      as_read.emplace(path, d->second);
  for (const std::filesystem::path& changed : engine::changed_on_disk(as_read))
  {
    if (!unsaved_.contains(changed))
    {
      // Read again; the history no longer describes the file.
      round.next.changed_outside.push_back(changed);
      round.read_again = true;
      history_ = History{};
    }
    else if (conflicts_.insert(changed).second)
    {
      // The user's edits are kept, and not written over the change.
      round.next.changed_outside.push_back(changed);
      round.tell = true;
    }
  }
}

std::optional<std::string> Session::read_through(const std::filesystem::path& p)
{
  if (const auto u = unsaved_.find(p); u != unsaved_.end())
    return u->second;
  auto bytes = engine::read_file(p);
  if (!bytes)
  {
    disk_.erase(p);
    return std::nullopt;
  }
  disk_.insert_or_assign(p, *bytes);
  return std::move(*bytes);
}

std::shared_ptr<const Source> Session::read_deck(Snapshot& next)
{
  beamer::Deck d = beamer::load(root_, [this](const std::filesystem::path& p) { return read_through(p); });
  if (!d.files.contains(d.root))
  {
    forget_deck();
    next.state = State::closed;
    next.source = nullptr;
    next.latest = nullptr;
    next.error = std::format(QT_TRANSLATE_NOOP("Messages", "{}: cannot be read"), root_.string());
    publish(std::move(next));
    return nullptr;
  }
  auto source = std::make_shared<const Source>(++revision_, std::move(d));
  source_ = source;
  find_rescued();
  return source;
}

bool Session::wait_for_fonts(const std::shared_ptr<const Source>& source, Snapshot& next)
{
  if (!options_.fonts_to_download)
    return false;
  std::vector<std::string> held;
  if (const auto r = source->deck.files.find(source->deck.root); r != source->deck.files.end())
    for (std::string& font : options_.fonts_to_download(r->second.bytes, source->deck.root.parent_path()))
      if (!fonts_allowed_.contains(font))
        held.push_back(std::move(font));
  if (held.empty())
    return false;
  trace("session", "revision {} waits on {} font(s)", source->revision, held.size());
  next.state = State::waiting;
  next.source = source;
  next.latest = nullptr;
  next.error.clear();
  next.fonts_held = std::move(held);
  publish(std::move(next));
  return true;
}

compile::Options Session::start_build(const std::shared_ptr<const Source>& source, Round& round)
{
  Snapshot& next = round.next;
  next.state = State::building;
  next.source = source;
  next.latest = nullptr;
  next.error.clear();

  // Built with the unsaved bytes in place of the disk's.
  compile::Options opt = compile_options();
  opt.reuse = !round.rebuild;
  // With nothing on show yet, as for a deck just opened, show its last
  // build while this one runs. A last build of these very inputs is
  // skipped, since the build reads it back at once.
  if (!next.shown && opt.reuse)
    if (auto last = compile::last_build(source->deck, source->outline, unsaved_, opt); last && !last->current)
    {
      Result earlier;
      earlier.source = source;
      earlier.earlier = true;
      require(last->built.run.pdf.has_value(), "a last build read back names its PDF");
      // In a release build too: without it, nothing earlier is shown.
      if (const auto& pdf = last->built.run.pdf)
        if (auto bytes = engine::read_file(*pdf))
          earlier.pdf = std::make_shared<const std::string>(std::move(*bytes));
      earlier.truth = std::make_shared<const compile::Built>(std::move(last->built));
      if (earlier.pdf)
        next.shown = std::make_shared<const Result>(std::move(earlier));
    }
  publish(next);
  next.changed_outside.clear();
  next.refused.clear();
  next.edit_error.clear();
  return opt;
}

std::optional<Result> Session::take_truth(const std::shared_ptr<const Source>& source,
                                          std::expected<compile::Built, std::string> truth, Snapshot& next)
{
  if (!truth)
  {
    next.state = State::failed;
    next.error = truth.error();
    publish(std::move(next));
    return std::nullopt;
  }
  Result result;
  result.source = source;
  result.truth = std::make_shared<const compile::Built>(std::move(*truth));
  if (result.truth->run.succeeded() && result.truth->run.pdf)
    if (auto bytes = engine::read_file(*result.truth->run.pdf))
      result.pdf = std::make_shared<const std::string>(std::move(*bytes));
  auto done = std::make_shared<const Result>(result);
  next.latest = done;
  if (!done->succeeded())
  {
    next.state = State::failed;
    publish(std::move(next));
    return std::nullopt;
  }
  next.shown = done;
  if (!options_.locate)
  {
    next.state = State::ready;
    publish(std::move(next));
    return std::nullopt;
  }
  next.state = State::locating;
  publish(next);
  return result;
}

void Session::publish_located(Result result, std::expected<compile::Locator, std::string> locator, Snapshot& next)
{
  if (locator)
    result.locator = std::make_shared<const compile::Locator>(std::move(*locator));
  else
    result.locator_error = locator.error();
  auto done = std::make_shared<const Result>(std::move(result));
  next.latest = done;
  next.shown = done;
  next.state = State::ready;
  publish(next);
}

engine::Task<void> Session::read_and_build(std::stop_token stop, std::stop_token build_stop, Round round)
{
  if (root_.empty())
  {
    trace("session", "nothing open to build");
    co_return;
  }
  Snapshot& next = round.next;
  const std::shared_ptr<const Source> source = read_deck(next);
  if (!source || wait_for_fonts(source, next))
    co_return;
  const compile::Options opt = start_build(source, round);
  // Only the truth build says how far it has gone; the locator's is
  // not waited on.
  compile::Options truth_opt = opt;
  if (progress_)
    truth_opt.progress = [this, revision = source->revision](const engine::BuildProgress& p) {
      progress_(revision, p);
    };
  trace("session", "building revision {}{}", source->revision, opt.reuse ? "" : ", TeX run whatever");
  auto truth =
    co_await engine::with_stop(build_stop, compile::build_task(source->deck, source->outline, unsaved_, truth_opt));
  if (!truth && truth.error() == compile::stopped)
  {
    stopped_for_a_reason(stop, "the build");
    co_return;
  }
  trace("session", "built revision {}: {}", source->revision,
        !truth                   ? truth.error()
        : truth->reused          ? std::string{"read back"} // not for translation
        : truth->run.succeeded() ? std::string{"ok"}
                                 : std::string{"failed"});
  std::optional<Result> result = take_truth(source, std::move(truth), next);
  if (!result)
    co_return;

  trace("session", "locating revision {}", source->revision);
  auto locator = co_await engine::with_stop(
    build_stop, compile::build_locator_task(source->deck, source->outline, *result->truth, opt));
  if (!locator && locator.error() == compile::stopped)
  {
    stopped_for_a_reason(stop, "the locator");
    co_return;
  }
  trace("session", "located revision {}{}", source->revision, locator ? "" : ", with an error");
  publish_located(std::move(*result), std::move(locator), next);

  co_await probe_colours(build_stop);
}

engine::Task<void> Session::run()
{
  const std::stop_token stop = co_await engine::stop_token();
  while (true)
  {
    std::vector<Request> requests;
    std::stop_token build_stop;
    // Wait for a request, or for the autosave to fall due.
    bool due = false;
    while (true)
    {
      {
        const std::scoped_lock lock{mutex_};
        if (!queue_.empty() || due)
        {
          requests.assign(std::make_move_iterator(queue_.begin()), std::make_move_iterator(queue_.end()));
          queue_.clear();
          // Requests from now on stop the build this round starts.
          build_stop_ = std::stop_source{};
          build_stop = build_stop_.get_token();
          break;
        }
      }
      // A wake may find the queue already emptied by an earlier round;
      // then this waits again.
      trace("session", "waiting{}", autosave_due_ ? ", the autosave due" : "");
      due = !co_await waker_.wait(autosave_due_);
      trace("session", "{}", due ? "the autosave fell due" : "woken");
      if (stop.stop_requested())
        co_return;
    }
    // Nothing asked, and the unsaved edits have waited long enough.
    if (requests.empty())
      requests.push_back(ask(Kind::save_all));

    const std::shared_ptr<const Snapshot> before = latest();
    Round round{carried_over(*before)};
    handle_round(requests, *before, round);
    // A build stopped by these requests is built again.
    const bool interrupted = before->state == State::building || before->state == State::locating;
    trace("session", "round: read again {}, edited {}, tell {}, interrupted {}", round.read_again, round.edited,
          round.tell, interrupted);
    if (!round.read_again && !interrupted)
    {
      if (round.tell)
        publish(std::move(round.next));
      // Colors a request stopped, with nothing to build since, are worked
      // out now; otherwise they would stay those of the old preamble.
      if (source_ && before->state == State::ready && before->source == source_)
        co_await probe_colours(build_stop);
      continue;
    }
    co_await read_and_build(stop, build_stop, std::move(round));
  }
}

} // namespace deck::session
