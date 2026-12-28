// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:settings
//
// The user's settings, `settings.toml` in the settings folder, read and
// written through Glaze. Glaze's headers stay in the global module fragment,
// like Corosio's in :process, so importers see only our own types.
//
// A file from a newer version still loads, skipping keys we do not know. A
// file that does not parse is never written over; the window says why and
// runs on the defaults until the user fixes or replaces it.
module;

#include <glaze/toml.hpp>

// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.engine:settings;

import std;
import :files;
import :tools;
import :build;

export namespace deck::engine
{

/// Where TeX's programs come from. Paths are UTF-8.
struct ToolSettings
{
  /// Folders tried before the search path and the usual install folders.
  std::vector<std::string> tex_folders;
  /// Whether the search path and the usual install folders are tried.
  bool search{true};
};

struct CompileSettings
{
  /// The default engine. A deck's own `% !TEX program` line overrides it.
  std::string engine{"pdflatex"};
  /// A build taking longer than this is stopped.
  int timeout_seconds{300};
};

struct EditingSettings
{
  /// Seconds after the last edit before unsaved edits are written, or 0 for
  /// only on ⌘S.
  int autosave_seconds{30};
  /// Pause in typing before the source pane's text is built, or 0 for only
  /// on ⌘S.
  int pane_send_milliseconds{1000};
  /// The source pane's text size in points, or 0 for the system's
  /// fixed-width font as it comes.
  int source_font_size{0};
};

struct WindowSettings
{
  /// Root files of decks opened, newest first, in UTF-8.
  std::vector<std::string> recent_decks;
  /// The unmaximized window's x, y, width and height when last closed, or
  /// empty for the default.
  std::vector<int> geometry;
  bool maximized{false};
  /// Divider positions, or empty for the defaults. `columns` holds the
  /// widths of the slides list, the middle and Format; `rows` the heights of
  /// the slide and what is under it; `source` the widths of the source pane
  /// and the problems.
  std::vector<int> columns;
  std::vector<int> rows;
  std::vector<int> source;
  /// Panes hidden from the View menu or their buttons. The problems pane
  /// also shows itself for an error and hides for a clean build.
  bool hide_sidebar{false};
  bool hide_problems{true}; // shown by a build with an error
  bool hide_format{false};
  /// Whether panes slide in and out rather than appear at once (Settings ▸
  /// Window).
  bool slide_panes{true};
};

/// The decks the user allowed to run programs, by canonical root file in
/// UTF-8. Kept here, never in the deck, so a deck cannot allow itself.
struct ProgramSettings
{
  /// TeX's safe list (`Programs::safe_list`).
  std::vector<std::string> safe_list;
  /// Any program (`Programs::any`).
  std::vector<std::string> any;
};

/// Presenting.
struct PresentSettings
{
  /// The system's name for the screen the slides go on, or empty for one
  /// other than the window's.
  std::string screen;
  /// Whether the deck can be edited while it is presented.
  bool allow_editing{false};
  /// Whether the presenter view shows Beamer's typeset notes, not the
  /// notes' text.
  bool typeset_notes{false};
};

/// The app's own words. Not named `interface`, which Windows' headers define
/// as a macro.
struct LanguageSettings
{
  /// A locale name such as `de` or `pt_BR`, or empty for the system's.
  /// `pseudo` is the test language, every word accented, bracketed and
  /// longer. Read once, as the app starts.
  std::string app;
};

/// How the app looks. The window knows the themes and treats an unknown name
/// as its default.
struct AppearanceSettings
{
  /// `light` or `dark`, or empty for the system's.
  std::string mode;
  /// The theme, such as `solarized`, for the source pane and the slide's
  /// surround, or empty for the app's own.
  std::string theme;
  /// Another theme for the source's TeX colors, or empty for `theme`.
  std::string syntax;
};

struct Settings
{
  /// The file format's version, for a later release that changes it.
  int version{1};
  ToolSettings tools;
  CompileSettings compile;
  EditingSettings editing;
  WindowSettings window;
  ProgramSettings programs;
  PresentSettings present;
  LanguageSettings language;
  AppearanceSettings appearance;
};

/// Whether `name` could be a language setting. Locale names are letters,
/// with single `_` or `-` between parts.
[[nodiscard]] bool known_language_form(std::string_view name)
{
  if (name.empty() || name == "pseudo")
    return true;
  if (name.size() > 16)
    return false;
  bool letter_before = false;
  for (const char c : name)
  {
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (!letter && !((c == '_' || c == '-') && letter_before))
      return false;
    letter_before = letter;
  }
  return letter_before;
}

/// The engines a setting may name.
[[nodiscard]] bool known_engine(std::string_view e)
{ return e == "pdflatex" || e == "xelatex" || e == "lualatex" || e == "uplatex"; }

/// Control characters taken out of the settings' free text. A TOML escape
/// such as `\e` reads as one, and a file written with it does not read back.
void drop_control_characters(Settings& s)
{
  auto plain = [](std::string& text) {
    std::erase_if(text, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; });
  };
  for (std::vector<std::string>* list :
       {&s.tools.tex_folders, &s.window.recent_decks, &s.programs.safe_list, &s.programs.any})
    for (std::string& text : *list)
      plain(text);
  for (std::string* text : {&s.present.screen, &s.appearance.theme, &s.appearance.syntax})
    plain(*text);
}

/// `s` with every value brought into range.
[[nodiscard]] Settings checked(Settings s)
{
  drop_control_characters(s);
  if (!known_engine(s.compile.engine))
    s.compile.engine = "pdflatex";
  s.compile.timeout_seconds = std::max(s.compile.timeout_seconds, 10);
  s.editing.autosave_seconds = std::max(s.editing.autosave_seconds, 0);
  s.editing.pane_send_milliseconds = std::max(s.editing.pane_send_milliseconds, 0);
  if (s.editing.source_font_size != 0)
    s.editing.source_font_size = std::clamp(s.editing.source_font_size, 6, 72);
  std::vector<std::string> seen;
  for (std::string& d : s.window.recent_decks)
    if (!d.empty() && !std::ranges::contains(seen, d) && seen.size() < 10)
      seen.push_back(std::move(d));
  s.window.recent_decks = std::move(seen);
  // A layout that could not be a window's is dropped, not half used.
  const auto& g = s.window.geometry;
  if (g.size() != 4 || g[2] < 200 || g[3] < 150 || g[2] > 100000 || g[3] > 100000)
    s.window.geometry.clear();
  auto sizes = [](std::vector<int>& v, std::size_t n) {
    if (v.size() != n || std::ranges::any_of(v, [](int x) { return x < 0 || x > 100000; }) ||
        std::ranges::all_of(v, [](int x) { return x == 0; }))
      v.clear();
  };
  sizes(s.window.columns, 3);
  sizes(s.window.rows, 2);
  sizes(s.window.source, 2);
  // A deck in both lists gets the lesser permission.
  auto unique = [](std::vector<std::string>& v, const std::vector<std::string>& lesser) {
    std::vector<std::string> kept;
    for (std::string& d : v)
      if (!d.empty() && !std::ranges::contains(kept, d) && !std::ranges::contains(lesser, d))
        kept.push_back(std::move(d));
    v = std::move(kept);
  };
  unique(s.programs.safe_list, {});
  unique(s.programs.any, s.programs.safe_list);
  if (!known_language_form(s.language.app))
    s.language.app.clear();
  if (s.appearance.mode != "light" && s.appearance.mode != "dark")
    s.appearance.mode.clear();
  return s;
}

/// Parse the text of a `settings.toml`. Unknown keys are skipped and
/// missing keys keep their defaults.
[[nodiscard]] std::expected<Settings, std::string> read_settings(std::string_view text)
{
  Settings s;
  // Glaze refuses an empty buffer, but an empty file just sets nothing.
  if (text.empty())
    return s;
  glz::context ctx{};
  const std::string buffer{text};
  const glz::error_ctx ec = glz::read<glz::opts{.format = glz::TOML, .error_on_unknown_keys = false}>(s, buffer, ctx);
  if (ec)
    return std::unexpected(glz::format_error(ec, buffer));
  return checked(std::move(s));
}

/// The text of a `settings.toml` for `s`.
[[nodiscard]] std::string write_settings(const Settings& s)
{
  auto out = glz::write_toml(s);
  // Writing plain structs should not fail. If it did, an empty file would
  // lose the user's settings, so write a note instead.
  if (!out)
    return "# beamer-builder could not write its settings\n";
  return "# beamer-builder settings, written by the app: comments are not kept.\n" + *out;
}

/// The settings file in `folder`.
[[nodiscard]] std::filesystem::path settings_file(const std::filesystem::path& folder)
{ return folder / "settings.toml"; }

/// The settings to run on, and why the file was not used, if it was not.
struct Loaded
{
  Settings settings;
  std::optional<std::string> problem;
};

/// The settings in `folder`, or the defaults when there is no file yet.
[[nodiscard]] Loaded load_settings(const std::filesystem::path& folder)
{
  const std::filesystem::path file = settings_file(folder);
  std::error_code ec;
  if (!std::filesystem::exists(file, ec))
    return {};
  const auto bytes = read_file(file);
  if (!bytes)
    return {{}, std::format("{}: {}", file.string(), bytes.error())};
  auto s = read_settings(*bytes);
  if (!s)
    return {{},
            std::format(QT_TRANSLATE_NOOP("Messages", "{} was not read, and is left as it is: {}"), file.string(),
                        s.error())};
  return {std::move(*s), std::nullopt};
}

/// Write `s` to `folder`, making the folder if needed.
[[nodiscard]] std::expected<void, std::string> save_settings(const std::filesystem::path& folder, const Settings& s)
{
  std::error_code ec;
  std::filesystem::create_directories(folder, ec);
  if (ec)
    return std::unexpected(std::format("{}: {}", folder.string(), ec.message()));
  return write_file(settings_file(folder), write_settings(s));
}

/// Where to look for TeX's programs: the chosen folders first, then the
/// search path and install folders unless `s` turns them off.
[[nodiscard]] ToolSearch tool_search(const Settings& s)
{
  ToolSearch t;
  for (const std::string& f : s.tools.tex_folders)
    t.chosen.push_back(from_utf8(f));
  if (!s.tools.search)
  {
    t.search_path = "";
    t.install_folders = false;
  }
  return t;
}

/// The deck's name in `ProgramSettings`. It is canonical, so the same deck
/// reached by another path matches.
[[nodiscard]] std::string deck_key(const std::filesystem::path& root)
{
  std::error_code ec;
  const std::filesystem::path c = std::filesystem::weakly_canonical(root, ec);
  return to_utf8(ec ? root.lexically_normal() : c);
}

/// What programs the deck with root file `root` may run.
[[nodiscard]] Programs programs_for(const ProgramSettings& p, const std::filesystem::path& root)
{
  if (root.empty())
    return Programs::none;
  const std::string key = deck_key(root);
  if (std::ranges::contains(p.safe_list, key))
    return Programs::safe_list;
  if (std::ranges::contains(p.any, key))
    return Programs::any;
  return Programs::none;
}

/// `s` with the deck at `root` allowed `p`.
[[nodiscard]] Settings with_programs(Settings s, const std::filesystem::path& root, Programs p)
{
  const std::string key = deck_key(root);
  std::erase(s.programs.safe_list, key);
  std::erase(s.programs.any, key);
  if (p == Programs::safe_list)
    s.programs.safe_list.push_back(key);
  if (p == Programs::any)
    s.programs.any.push_back(key);
  return checked(std::move(s));
}

/// `s` with `root` first among the recent decks.
[[nodiscard]] Settings with_recent(Settings s, const std::string& root)
{
  std::erase(s.window.recent_decks, root);
  s.window.recent_decks.insert(s.window.recent_decks.begin(), root);
  return checked(std::move(s));
}

} // namespace deck::engine
