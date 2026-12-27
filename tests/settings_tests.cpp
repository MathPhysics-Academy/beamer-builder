// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The user's settings (deck.engine:settings), read and written as TOML
// through Glaze. A file may lack keys, carry keys from a newer version, hold
// values out of range, or not parse at all.

import std;
import deck.engine;
import deck.test;

namespace fs = std::filesystem;
using deck::engine::read_settings;
using deck::engine::Settings;
using deck::engine::write_settings;
using deck::test::check;

int main()
{
  // Nothing written: the defaults.
  const auto empty = read_settings("");
  check(empty.has_value(), std::format("an empty file reads: {}", empty ? "" : empty.error()));
  const auto comments = read_settings("# only a comment\n\n");
  check(comments.has_value(), std::format("a file of comments reads: {}", comments ? "" : comments.error()));
  if (empty)
  {
    check(empty->compile.engine == "pdflatex" && empty->editing.autosave_seconds == 30 &&
            empty->editing.pane_send_milliseconds == 1000 && empty->tools.search &&
            empty->editing.source_font_size == 0 && empty->tools.tex_folders.empty() &&
            empty->window.recent_decks.empty(),
          "the defaults");
  }

  // Every value written comes back.
  Settings s;
  s.tools.tex_folders = {"/opt/tex/bin", "/Users/é/TeX folder/bin"};
  s.tools.search = false;
  s.compile.engine = "xelatex";
  s.compile.timeout_seconds = 90;
  s.editing.autosave_seconds = 0;
  s.editing.pane_send_milliseconds = 250;
  s.editing.source_font_size = 18;
  s.window.recent_decks = {"/a/deck.tex", "/b/talk \"quoted\".tex"};
  const std::string text = write_settings(s);
  const auto back = read_settings(text);
  check(back.has_value(), std::format("what is written reads back: {}", back ? "" : back.error()));
  if (back)
  {
    check(back->tools.tex_folders == s.tools.tex_folders && !back->tools.search && back->compile.engine == "xelatex" &&
            back->compile.timeout_seconds == 90 && back->editing.autosave_seconds == 0 &&
            back->editing.pane_send_milliseconds == 250 && back->editing.source_font_size == 18 &&
            back->window.recent_decks == s.window.recent_decks,
          std::format("every value comes back:\n{}", text));
    check(write_settings(*back) == text, "and is written the same again");
  }
  check(text.contains("[compile]") && text.contains("engine = \"xelatex\""),
        std::format("written as TOML tables:\n{}", text));

  // A file written by hand, in part, with keys from a later version.
  const auto partial = read_settings("[compile]\n"
                                     "engine = \"lualatex\"\n"
                                     "colour = \"blue\"\n"
                                     "[future]\n"
                                     "thing = 3\n");
  check(partial.has_value(), std::format("unknown keys are skipped: {}", partial ? "" : partial.error()));
  if (partial)
    check(partial->compile.engine == "lualatex" && partial->compile.timeout_seconds == 300 &&
            partial->editing.autosave_seconds == 30,
          "what it names is read; the rest are defaults");

  // Out of range: made safe.
  const auto odd = read_settings("[compile]\nengine = \"troff\"\ntimeout_seconds = 1\n"
                                 "[editing]\nautosave_seconds = -5\nsource_font_size = 300\n"
                                 "[window]\nrecent_decks = [\"/x.tex\", \"/x.tex\", \"\", \"/y.tex\"]\n");
  check(odd.has_value(), "odd values read");
  if (odd)
    check(odd->compile.engine == "pdflatex" && odd->compile.timeout_seconds == 10 &&
            odd->editing.autosave_seconds == 0 && odd->editing.source_font_size == 72 &&
            odd->window.recent_decks == std::vector<std::string>{"/x.tex", "/y.tex"},
          "an unknown engine, a short timeout, a negative delay, repeated decks");

  // The app's language: empty by default, a locale's name or `pseudo`
  // read and written back, anything else dropped.
  check(empty && empty->language.app.empty(), "language: the system's by default");
  for (const std::string_view name : {"de", "pt_BR", "zh-Hant", "pseudo"})
  {
    Settings l;
    l.language.app = std::string{name};
    const std::string written = write_settings(l);
    const auto read = read_settings(written);
    check(read && read->language.app == name && written.contains("[language]"),
          std::format("language: {} comes back:\n{}", name, written));
  }
  for (const std::string_view name : {"de_", "_de", "../de", "d e", "de__AT", "abcdefghijklmnopq"})
  {
    const auto read = read_settings(std::format("[language]\napp = \"{}\"\n", name));
    check(read && read->language.app.empty(), std::format("language: {} is not a language, dropped", name));
  }

  // A file that does not parse: why, and nothing read.
  const auto broken = read_settings("[compile\nengine = \n");
  check(!broken.has_value() && !broken.error().empty(),
        std::format("a broken file says why: {}", broken ? "" : broken.error()));

  // Recent decks: newest first, no repeats, ten at most.
  Settings r;
  for (int k = 0; k < 12; ++k)
    r = deck::engine::with_recent(std::move(r), std::format("/d{}.tex", k));
  r = deck::engine::with_recent(std::move(r), "/d5.tex");
  check(r.window.recent_decks.size() == 10 && r.window.recent_decks[0] == "/d5.tex" &&
          r.window.recent_decks[1] == "/d11.tex" &&
          std::ranges::count(r.window.recent_decks, std::string{"/d5.tex"}) == 1,
        "recent decks: the newest first, once, ten at most");

  // No deck runs programs unless allowed, deck by deck. The setting survives
  // a write and read, and a deck reached by another path is the same deck.
  {
    using deck::engine::Programs;
    using deck::engine::programs_for;
    const fs::path pdir = fs::temp_directory_path() /
                          std::format("deck-programs-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    fs::create_directories(pdir / "sub");
    const fs::path talk = pdir / "talk.tex";
    const fs::path other = pdir / "other.tex";
    Settings p;
    check(programs_for(p.programs, talk) == Programs::none, "programs: none by default");
    p = deck::engine::with_programs(std::move(p), talk, Programs::safe_list);
    check(programs_for(p.programs, talk) == Programs::safe_list &&
            programs_for(p.programs, pdir / "sub" / ".." / "talk.tex") == Programs::safe_list &&
            programs_for(p.programs, other) == Programs::none,
          "programs: allowed for that deck alone, however it is named");
    p = deck::engine::with_programs(std::move(p), talk, Programs::any);
    check(programs_for(p.programs, talk) == Programs::any && p.programs.safe_list.empty() && p.programs.any.size() == 1,
          "programs: raised, in one list");
    const auto read = read_settings(write_settings(p));
    check(read && programs_for(read->programs, talk) == Programs::any, "programs: written and read back");
    p = deck::engine::with_programs(std::move(p), talk, Programs::none);
    check(p.programs.safe_list.empty() && p.programs.any.empty(), "programs: taken back");
    // A file naming a deck in both lists, twice, or empty: the lesser, once.
    const auto both =
      read_settings("[programs]\nsafe_list = [\"/d.tex\", \"/d.tex\", \"\"]\nany = [\"/d.tex\", \"/e.tex\"]\n");
    check(both && both->programs.safe_list == std::vector<std::string>{"/d.tex"} &&
            both->programs.any == std::vector<std::string>{"/e.tex"},
          "programs: a deck in both lists gets the lesser");
    std::error_code ec;
    fs::remove_all(pdir, ec);
  }

  // On disk: none yet is the defaults; saved, it loads; broken, it is left.
  const fs::path dir = fs::temp_directory_path() /
                       std::format("deck-settings-{}", std::chrono::steady_clock::now().time_since_epoch().count());
  const auto none = deck::engine::load_settings(dir);
  check(!none.problem && none.settings.compile.engine == "pdflatex", "no file: the defaults");
  check(deck::engine::save_settings(dir / "made", s).has_value(), "saved, the folder made");
  const auto loaded = deck::engine::load_settings(dir / "made");
  check(!loaded.problem && loaded.settings.compile.engine == "xelatex", "and loaded");
  const fs::path bad = dir / "made" / "settings.toml";
  check(deck::engine::write_file(bad, "[compile\n").has_value(), "a broken file written");
  const auto refused = deck::engine::load_settings(dir / "made");
  check(refused.problem.has_value() && refused.settings.compile.engine == "pdflatex",
        "a broken file: the defaults, and why");
  check(deck::test::read_file(bad) == "[compile\n", "the broken file is left as it was");
  // Where TeX is looked for under the settings.
  Settings t;
  t.tools.tex_folders = {"/first", "/second"};
  const auto search = deck::engine::tool_search(t);
  check(search.chosen.size() == 2 && search.chosen[0] == "/first" && !search.search_path && search.install_folders,
        "the settings' folders first, then the usual places");
  t.tools.search = false;
  const auto only = deck::engine::tool_search(t);
  check(only.search_path == std::string{} && !only.install_folders, "or those folders only");
  check(deck::engine::from_utf8(deck::engine::to_utf8(fs::path{u8"/Users/é/x"})) == fs::path{u8"/Users/é/x"},
        "a path through UTF-8 and back");

#if !defined(_WIN32)
  // A program found and asked its version; one that fails; none at all.
  const fs::path bin = dir / "bin";
  fs::create_directories(bin);
  check(deck::engine::write_file(bin / "pdflatex", "#!/bin/sh\necho 'pdfTeX 3.14 (fake)'\necho second line\n")
            .has_value() &&
          deck::engine::write_file(bin / "xelatex", "#!/bin/sh\nexit 3\n").has_value(),
        "fake programs");
  fs::permissions(bin / "pdflatex", fs::perms::owner_all);
  fs::permissions(bin / "xelatex", fs::perms::owner_all);
  deck::engine::ToolSearch here;
  here.chosen = {bin};
  here.search_path = "";
  here.install_folders = false;
  const auto pdf = deck::engine::check_tool("pdflatex", here);
  check(pdf.found && pdf.problem.empty() && pdf.version == "pdfTeX 3.14 (fake)",
        std::format("found, its first line: '{}' {}", pdf.version, pdf.problem));
  const auto xe = deck::engine::check_tool("xelatex", here);
  check(xe.found && xe.problem == "exited with 3", std::format("a failing one: {}", xe.problem));
  const auto lua = deck::engine::check_tool("lualatex", here);
  check(!lua.found && lua.problem == "not found", "none at all");
#endif

  std::error_code ec;
  fs::remove_all(dir, ec);
  // The window's layout survives a write and read; one no window could have
  // is dropped.
  {
    Settings laid;
    laid.window.geometry = {40, 50, 1100, 800};
    laid.window.maximized = true;
    laid.window.columns = {240, 700, 300};
    laid.window.rows = {500, 300};
    laid.window.source = {600, 200};
    const auto layout = read_settings(write_settings(laid));
    check(layout && layout->window.geometry == laid.window.geometry && layout->window.maximized &&
            layout->window.columns == laid.window.columns && layout->window.rows == laid.window.rows &&
            layout->window.source == laid.window.source,
          std::format("the layout comes back: {}", write_settings(laid)));
    const auto bad_layout =
      read_settings("[window]\ngeometry = [1, 2, 3]\ncolumns = [100, -5, 100]\nrows = [0, 0]\nsource = [10, 20]\n");
    check(bad_layout && bad_layout->window.geometry.empty() && bad_layout->window.columns.empty() &&
            bad_layout->window.rows.empty(),
          "a geometry not of four, a negative width and all zeros: dropped");
    check(bad_layout && bad_layout->window.source == std::vector<int>{10, 20}, "the good part kept");
    const auto tiny = read_settings("[window]\ngeometry = [0, 0, 20, 20]\n");
    check(tiny && tiny->window.geometry.empty(), "a window too small to use: dropped");
  }

  // Theme presets: preamble lines, backslashes, braces and quotes, through
  // TOML and back unchanged.
  {
    const deck::engine::ThemePreset p{"Math/Physics Academy",
                                      {"\\usetheme[compress]{Copenhagen}", "\\definecolor{ruby}{RGB}{125,25,34}",
                                       "\\setbeamercolor{palette primary}{bg=ruby,fg=white}",
                                       "\\setbeamertemplate{footline}{\\hfill\"quoted\" \\insertframenumber}",
                                       "\\setbeamerfont{title}{size=\\Huge, series=\\bfseries}"}};
    const std::string preset_text = deck::engine::write_preset(p);
    const auto preset = deck::engine::read_preset(preset_text);
    check(preset && preset->name == p.name && preset->lines == p.lines,
          std::format("a preset comes back as written: {}", preset_text));
    check(deck::engine::preset_file_name("Math/Physics Academy!") == "math-physics-academy.toml", "its file name");
    check(!deck::engine::read_preset("lines = []\n"), "a preset with no name is refused");
    const fs::path themes = dir / "presets" / "themes";
    const auto saved = deck::engine::save_preset(themes, p, false);
    check(saved && saved->filename() == "math-physics-academy.toml", "saved in the themes folder");
    check(!deck::engine::save_preset(themes, p, false).has_value(),
          "saved again under the same name: refused unless replacing");
    check(deck::engine::save_preset(themes, p, true).has_value(), "replacing: written");
    check(!deck::engine::save_preset(themes, {"Empty", {}}, false).has_value(),
          "a deck with no look of its own: nothing to save");
    const auto all = deck::engine::theme_presets(themes);
    check(all.size() == 1 && all[0].second.lines == p.lines, "listed, read back");
    check(deck::engine::theme_presets(dir / "nowhere").empty(), "no folder: none");
  }
  return deck::test::finish();
}
