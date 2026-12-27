// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Reading what a TeX run leaves behind (deck.beamer:results) and placing its
// messages in the source. The log excerpts copy what pdfLaTeX, XeLaTeX and
// LuaLaTeX write with -file-line-error and a raised max_print_line.

import std;
import deck.core;
import deck.beamer;
import deck.test;

namespace fs = std::filesystem;
using deck::beamer::FramePages;
using deck::beamer::Log;
using deck::beamer::Message;
using deck::beamer::Severity;
using deck::test::check;

namespace
{

void test_errors()
{
  const Log log = deck::beamer::read_log("This is pdfTeX, Version 3.141592653-2.6-1.40.27\n"
                                         "(./main.tex\n"
                                         "LaTeX2e <2024-11-01>\n"
                                         "[1\n"
                                         "\n"
                                         "{/usr/local/texlive/2025/texmf-var/fonts/map/pdftex/updmap/pdftex.map}] [2]\n"
                                         "./sub dir/frame-two.tex:4: Undefined control sequence.\n"
                                         "\\beamer@doifinframe ...only <2>{y} \\alsoundefined \n"
                                         "l.4 \\end{frame}\n"
                                         "[3] (./main.vrb\n"
                                         "./main.vrb:2: Undefined control sequence.\n"
                                         "l.2 \\undefinedmacro\n"
                                         "[4] [5 <./image.png>] [16]\n"
                                         "! Emergency stop.\n");
  check(log.messages.size() == 3, "three errors");
  check(log.pages == 5, "five pages shipped; [16] is not a page");
  if (log.messages.size() != 3)
    return;
  const Message& a = log.messages[0];
  check(a.severity == Severity::error && a.file == "./sub dir/frame-two.tex" && a.line == 4 &&
          a.text == "Undefined control sequence." && a.page == 3,
        "file:line: error, a file name with a space, on page 3");
  const Message& b = log.messages[1];
  check(b.file == "./main.vrb" && b.line == 2 && b.page == 4, "the .vrb error, on page 4");
  const Message& c = log.messages[2];
  check(c.file.empty() && c.line == 0 && c.text == "Emergency stop." && c.page == 6, "an error that names no file");

  // A package's error says what is wrong on the lines after it.
  const Log font =
    deck::beamer::read_log("./beamerthemeauriga.sty:19: Package fontspec Error: \n"
                           "(fontspec)                The font \"Raleway\" cannot be found; this may be\n"
                           "(fontspec)                but usually is not a fontspec bug.\n"
                           "\n"
                           "See the fontspec package documentation for explanation.\n"
                           "! Package beamer Error: one line only.\n"
                           "(other)                   not beamer's.\n");
  check(font.messages.size() == 2 &&
          font.messages[0].text ==
            "Package fontspec Error: The font \"Raleway\" cannot be found; this may be but usually "
            "is not a fontspec bug." &&
          font.messages[0].line == 19,
        std::format("a package's error, with its lines after: {}", font.messages.empty() ? "" : font.messages[0].text));
  check(font.messages.size() == 2 && font.messages[1].text == "Package beamer Error: one line only.",
        "only its own package's lines");
}

void test_warnings()
{
  const Log log =
    deck::beamer::read_log("LaTeX Warning: Reference `fig' on page 2 undefined on input line 31.\n"
                           "Package pgf Warning: Something long that goes on\n"
                           "(pgf)                and on, on input line 7.\n"
                           "Class beamer Warning: no line here\n"
                           "LaTeX Warning: Label(s) may have changed. Rerun to get cross-references right.\n");
  check(log.messages.size() == 4, "four warnings");
  check(log.rerun, "a rerun is asked for");
  if (log.messages.size() != 4)
    return;
  check(log.messages[0].severity == Severity::warning && log.messages[0].line == 31 &&
          log.messages[0].text == "Reference `fig' on page 2 undefined",
        "the input line is taken out of the text");
  check(log.messages[1].line == 7 && log.messages[1].text == "Something long that goes on and on",
        "continuation lines are joined");
  check(log.messages[2].line == 0 && log.messages[2].text == "no line here", "a class warning");
}

void test_not_errors()
{
  const Log log = deck::beamer::read_log("Overfull \\hbox (3.0pt too wide) in paragraph at lines 3--4\n"
                                         "C:/texlive/2025/texmf-dist/tex/latex/beamer/beamer.cls\n"
                                         "time: 12:30: nothing\n"
                                         "(./a.tex) [1] (./b.tex) [2]\n");
  check(log.messages.empty(), "no messages in ordinary log lines");
  check(log.pages == 2, "page markers after a closing parenthesis");

  const Log windows = deck::beamer::read_log("C:/deck/frame.tex:12: Undefined control sequence.\r\n");
  check(windows.messages.size() == 1 && windows.messages[0].file == "C:/deck/frame.tex" &&
          windows.messages[0].line == 12,
        "a drive letter is part of the file name; CR LF lines");
}

// Commands TeX did not run, as each engine writes them; commands it ran
// are not among them.
void test_refused()
{
  const Log off = deck::beamer::read_log("runsystem(kpsewhich article.cls > k.out)...disabled.\n"
                                         "runsystem(touch made-it)...disabled.\n"
                                         "runsystem(touch made-it)...disabled.\n");
  check(off.refused == std::vector<std::string>{"kpsewhich article.cls > k.out", "touch made-it"} &&
          !off.refused_off_list && !off.asks_for_programs,
        "pdfTeX and XeTeX without shell escape: each command once");
  const Log restricted =
    deck::beamer::read_log(" restricted \\write18 enabled.\n"
                           "runsystem(kpsewhich article.cls > k.out)...executed safely (allowed).\n"
                           "runsystem(touch made-it)...disabled (restricted).\n");
  check(restricted.refused == std::vector<std::string>{"touch made-it"} && restricted.refused_off_list,
        "pdfTeX and XeTeX on the safe list: the one off it");
  const Log lua = deck::beamer::read_log("runsystem(kpsewhich article.cls)...(All command execution disabled.).\n"
                                         "runsystem(echo (a) b)...(All command execution disabled.).\n");
  check(lua.refused == std::vector<std::string>{"kpsewhich article.cls", "echo (a) b"} && !lua.refused_off_list,
        "LuaTeX without shell escape; a command holding parentheses");
  const Log lua_restricted =
    deck::beamer::read_log("runsystem(kpsewhich article.cls)...executed.\n"
                           "runsystem(touch made-it)...(Command execution disabled via shell_escape='p').\n");
  check(lua_restricted.refused == std::vector<std::string>{"touch made-it"} && lua_restricted.refused_off_list,
        "LuaTeX on the safe list");
  const Log ran = deck::beamer::read_log("runsystem(touch made-it)...executed.\n");
  check(ran.refused.empty() && !ran.asks_for_programs, "a command run is not refused");
  const Log minted =
    deck::beamer::read_log("./talk.tex:3: Package minted Error: You must invoke LaTeX with the -shell-escape flag.\n");
  check(minted.refused.empty() && minted.asks_for_programs, "a package asking for shell escape");
  // epstopdf warns in every pdfTeX deck that loads graphicx, so the warning
  // alone is not a package asking. A deck with an `.eps` picture asks through
  // the refused command.
  const Log epstopdf =
    deck::beamer::read_log("Package epstopdf Warning: Shell escape feature is not enabled.\n"
                           "\n"
                           "Package epstopdf-base Info: Redefining graphics rule for `.eps' on input line 485.\n");
  check(epstopdf.messages.empty() && !epstopdf.asks_for_programs && epstopdf.refused.empty(),
        "epstopdf's shell escape warning is not listed, and is not a package asking");
  // The same for shellesc, which standalone loads; its refused commands still ask.
  const Log shellesc = deck::beamer::read_log("Package shellesc Warning: Shell escape disabled on input line 73.\n\n");
  check(shellesc.messages.empty() && !shellesc.asks_for_programs && shellesc.refused.empty(),
        "shellesc's warning is not listed, and is not a package asking");
  const Log shellesc_ran = deck::beamer::read_log("Package shellesc Warning: Shell escape disabled on input line 2.\n\n"
                                                  "runsystem(mkdir made-it)...disabled.\n");
  check(shellesc_ran.refused == std::vector<std::string>{"mkdir made-it"},
        "a command shellesc was asked to run is refused, and that asks");
  const Log eps =
    deck::beamer::read_log("Package epstopdf Warning: Shell escape feature is not enabled.\n"
                           "runsystem(repstopdf --outfile=pic-eps-converted-to.pdf pic.eps)...disabled.\n");
  check(eps.refused == std::vector<std::string>{"repstopdf --outfile=pic-eps-converted-to.pdf pic.eps"},
        "an .eps picture: repstopdf refused");
  const Log other = deck::beamer::read_log("Package pythontex Warning: Shell escape feature is not enabled.\n");
  check(other.asks_for_programs, "the same words from another package still ask");
}


void test_unset_characters()
{
  using deck::beamer::Script;
  using deck::beamer::script_of;
  using deck::beamer::unset_character;
  const std::string russian =
    "! LaTeX Error: Unicode character Н (U+041D)\n               not set up for use with LaTeX.\n";
  check(unset_character(russian) == U'\u041D', "the character pdfLaTeX could not set");
  check(unset_character("! LaTeX Error: Unicode character 新 (U+65B0)\n") == U'\u65B0', "a Chinese one");
  check(!unset_character("! LaTeX Error: Unicode character x (U+zz)\n") && !unset_character("nothing here"),
        "none without its code");
  check(script_of(U'\u041D') == Script::cyrillic && script_of(U'\u1EBF') == Script::vietnamese &&
          script_of(U'\u0111') == Script::vietnamese && script_of(U'\u65B0') == Script::han &&
          script_of(U'\u03B1') == Script::other && script_of(U'\u05E9') == Script::right_to_left &&
          script_of(U'\u3042') == Script::kana && script_of(U'\u30AB') == Script::kana &&
          script_of(U'\u0627') == Script::right_to_left && script_of(U'\uAC00') == Script::hangul &&
          script_of(U'\u3131') == Script::hangul && script_of(U'\u0E01') == Script::other,
        "each character's writing system, as far as a fix goes");
  using deck::beamer::has_kana;
  check(has_kana("\xE6\x96\xB0\xE3\x81\x97\xE3\x81\x84") && !has_kana("\xE6\x96\xB0\xE7\x9A\x84") &&
          !has_kana("\xE3\x80\x82"),
        "kana found, not a Chinese character or CJK punctuation");
  using deck::beamer::font_not_found;
  check(font_not_found("! Package fontspec Error: \n(fontspec)                The font \"STHeiti\" cannot be found;") ==
          "STHeiti",
        "the font a deck asked for that is not installed");
  check(!font_not_found("all well"), "no font missing");
  using deck::beamer::ctex_windows_font;
  using deck::beamer::tex_live_font_file;
  check(ctex_windows_font("SimHei") && ctex_windows_font("simhei") && ctex_windows_font("Microsoft YaHei"),
        "ctex's Windows fonts, by family and by file");
  check(!ctex_windows_font("STHeiti") && !ctex_windows_font("Raleway"), "another font is none of them");
  check(tex_live_font_file("FandolSong-Regular") == "FandolSong-Regular.otf", "a Fandol font: its file");
  check(!tex_live_font_file("SimHei") && !tex_live_font_file("Fandol/../x"), "no file for another font");
}
void test_nav()
{
  const auto nav = deck::beamer::read_nav("\\headcommand {\\slideentry {0}{0}{1}{1/1}{}{0}}\n"
                                          "\\headcommand {\\beamer@framepages {1}{1}}\n"
                                          "\\headcommand {\\beamer@framepages {2}{5}}\n"
                                          "\\headcommand {\\beamer@framepages {6}{6}}\n"
                                          "\\headcommand {\\beamer@partpages {1}{6}}\n");
  check(nav == std::vector<FramePages>{{1, 1}, {2, 5}, {6, 6}}, "frame page ranges in order");
  check(deck::beamer::read_nav("\\beamer@framepages {x}{2}").empty(), "a malformed entry is skipped");

  // Where sections begin, as the Tsinghua template's .nav has them.
  const auto sections =
    deck::beamer::read_nav_sections("\\headcommand {\\sectionentry {1}{课题背景}{3}{课题背景}{0}}\n"
                                    "\\headcommand {\\beamer@framepages {3}{3}}\n"
                                    "\\headcommand {\\sectionentry {2}{研究现状}{8}{研究现状}{0}}\n"
                                    "\\headcommand {\\beamer@subsectionentry {0}{2}{1}{9}{Beamer主题分类}}\n"
                                    "\\headcommand {\\beamer@subsubsectionentry {0}{2}{1}{1}{10}{A {\\LaTeX{}} part}}\n"
                                    "\\headcommand {\\sectionentry {3}{broken}{x}{broken}{0}}\n");
  check(sections.size() == 4, std::format("sections read, the malformed one skipped: {}", sections.size()));
  if (sections.size() == 4)
  {
    check(sections[0].page == 3 && sections[0].depth == 1 && sections[0].title == "课题背景", "a section");
    check(sections[2].page == 9 && sections[2].depth == 2 && sections[2].title == "Beamer主题分类", "a subsection");
    check(sections[3].page == 10 && sections[3].depth == 3 && sections[3].title == "A {\\LaTeX{}} part",
          "a subsubsection, its title's braces kept");
  }
}

void test_program()
{
  using deck::beamer::program_comment;
  check(program_comment("% !TEX program = xelatex\n\\documentclass{beamer}") == "xelatex", "% !TEX program");
  check(program_comment("%!TEX TS-program = LuaLaTeX\n") == "lualatex", "TS-program, case folded");
  check(program_comment("% a comment\n%  !TeX program=pdflatex \r\n") == "pdflatex",
        "after another comment line, CR LF");
  check(!program_comment("\\documentclass{beamer}\n% !TEX program = xelatex\n"), "only in the comments at the top");
  check(!program_comment("% !TEX root = ../main.tex\n"), "other magic comments");
}

void test_loads()
{
  using deck::beamer::loads;
  const auto l = loads("\\documentclass[11pt]{beamer}\n"
                       "\\usepackage[T1]{fontenc}\n"
                       "\\usepackage{amsmath, fontspec}\n"
                       "% \\usepackage{luacode}\n"
                       "\\RequirePackage{xcolor}\n"
                       "\\usetheme{auriga}\n"
                       "\\usecolortheme{owl}\n"
                       "\\begin{verbatim}\\directlua{x}\\end{verbatim}\n");
  check(l.classes == std::vector<std::string>{"beamer"}, "the class");
  check(l.packages == std::vector<std::string>{"fontenc", "amsmath", "fontspec", "xcolor"},
        std::format("the packages, a list split, the commented one not: {}", l.packages.size()));
  check(std::ranges::contains(l.theme_files, "beamerthemeauriga.sty") &&
          std::ranges::contains(l.theme_files, "beamercolorthemeowl.sty"),
        "the themes, as the files they are in");
  check(!l.lua, "Lua in verbatim text is not run");
  check(loads("\\directlua{tex.print(1)}").lua, "\\directlua runs Lua");
  check(loads("\\LoadClass{ctexbeamer}").classes == std::vector<std::string>{"ctexbeamer"}, "\\LoadClass");
}

void test_deck_language()
{
  using deck::beamer::deck_language;
  auto is = [](std::string_view preamble, std::string_view want, std::string_view what) {
    const std::string got = deck_language(preamble);
    check(got == want, std::format("deck language, {}: {} (wanted {})", what, got, want));
  };
  is("\\documentclass{beamer}\n", "", "none");
  is("\\documentclass{beamer}\n\\usepackage[ngerman]{babel}\n", "de", "babel's option");
  is("\\usepackage[english, french]{babel}\n", "fr", "babel's last language is the main one");
  is("\\usepackage[main=spanish, english]{babel}\n", "es", "main= wins");
  is("\\usepackage[T1]{fontenc}\n\\usepackage[brazil]{babel}\n", "pt_BR", "a region");
  is("\\documentclass[11pt, italian]{beamer}\n\\usepackage{babel}\n", "it", "the class's options, babel loaded");
  is("\\documentclass[11pt, italian]{beamer}\n", "", "the class's options, no babel");
  is("\\documentclass[dutch]{beamer}\n\\usepackage[polish]{babel}\n", "pl", "babel's own over the class's");
  is("\\usepackage{polyglossia}\n\\setmainlanguage[variant=british]{english}\n\\setotherlanguage{german}\n", "en",
     "polyglossia");
  is("\\usepackage{polyglossia}\n\\setdefaultlanguage{russian}\n", "ru", "polyglossia's other name");
  is("\\usepackage{babel}\n\\babelprovide[import, main]{japanese}\n", "ja", "\\babelprovide[main]");
  is("% \\usepackage[german]{babel}\n\\usepackage[swedish]{babel}\n", "sv", "a comment is skipped");
  is("\\usepackage[klingon]{babel}\n", "", "a language not known here");
  is("\\usepackage[shorthands=off, czech]{babel}\n", "cs", "other options are passed over");
  is("\\documentclass{beamer}\n\\usepackage{ctex, hyperref}\n", "zh_CN", "ctex, no babel: Chinese");
  is("\\documentclass{ctexbeamer}\n", "zh_CN", "a ctex class");
  is("\\documentclass{beamer}\n\\usepackage{luatexja}\n", "ja", "LuaTeX-ja: Japanese");
  is("\\documentclass[uplatex,dvipdfmx]{beamer}\n", "ja", "the uplatex option: Japanese");
  is("\\documentclass{beamer}\n\\usepackage{kotex}\n", "ko", "ko.TeX: Korean");
  is("\\usepackage{ctex}\n\\usepackage[english]{babel}\n", "en", "babel says otherwise: babel's");
}

void test_fonts_asked()
{
  using deck::beamer::fonts_asked;
  using V = std::vector<std::string>;
  const fs::path folder{"/deck"};
  const std::map<fs::path, std::string> files{
    {folder / "beamerthemeplain.sty", "\\RequirePackage{fontspec}\n\\setsansfont[Scale=0.9]{Fira Sans}\n"}};
  const deck::beamer::Reader read = [files](const fs::path& p) -> std::optional<std::string> {
    if (const auto it = files.find(p); it != files.end())
      return it->second;
    return std::nullopt;
  };
  const std::string own = "\\documentclass{beamer}\n\\usetheme{plain}\n\\usepackage{fontspec}\n"
                          "\\setmainfont{Libertinus Serif}\n% \\setmonofont{Commented Out}\n"
                          "\\newfontfamily\\headings[Ligatures=TeX]{Avenir Next}\n\\newfontfamily{\\other}{Gill Sans}\n"
                          "\\setCJKfamilyfont{zhkai}{Kaiti SC}\n\\setmonofont{lmmono10-regular.otf}\n"
                          "\\fontspec{\\myfont}\n\\setmainfont{Libertinus Serif}\n";
  const V got = fonts_asked(own, folder, read, true);
  check(got == V{"Libertinus Serif", "Avenir Next", "Gill Sans", "Kaiti SC", "Fira Sans"},
        std::format("the fonts named, once each, in the theme beside it too: {}", got.size()));
  const std::string ctex = "\\documentclass{beamer}\n\\usepackage{ctex, hyperref}\n";
  check(fonts_asked(ctex, folder, read, true) == V{"Songti SC", "Heiti SC", "Kaiti SC", "PingFang SC", "STFangsong"},
        "ctex on macOS: its Mac fonts");
  check(fonts_asked(ctex, folder, read, true, false) == V{"STSong", "STHeiti", "STXihei", "STKaiti", "STFangsong"},
        "ctex on a macOS without PingFang.ttc: its older Mac fonts, as ctex chooses");
  check(fonts_asked("\\usepackage[fontset=macnew]{ctex}\n", folder, read, true, false).front() == "Songti SC",
        "macnew chosen: its fonts, whatever the Mac has");
  check(fonts_asked("\\usepackage[fontset=macold]{ctex}\n", folder, read, true, true).front() == "STSong",
        "macold chosen: its fonts, whatever the Mac has");
  check(fonts_asked(ctex, folder, read, false).empty(), "ctex elsewhere: none of them");
  check(fonts_asked("\\documentclass[fontset=fandol]{ctexbeamer}\n", folder, read, true).empty(),
        "ctex with a font set of its own: none");
  check(fonts_asked("\\documentclass{ctexbeamer}\n\\ctexset{fontset = macnew}\n", folder, read, true).size() == 5,
        "the class, its Mac set chosen: the Mac fonts");
  check(fonts_asked("\\documentclass{beamer}\n", folder, read, true).empty(), "no fonts named: none");
}

void test_engine_needed()
{
  using deck::beamer::engine_needed;
  const fs::path root{"/deck/main.tex"};
  auto deck_of = [&](std::map<fs::path, std::string> files) {
    const deck::beamer::Reader read = [files](const fs::path& p) -> std::optional<std::string> {
      if (const auto it = files.find(p); it != files.end())
        return it->second;
      return std::nullopt;
    };
    return std::pair{deck::beamer::load(root, read), read};
  };
  {
    const auto [d, read] = deck_of({{root, "\\documentclass{beamer}\n\\usepackage{amsmath}\n"}});
    check(!engine_needed(d, read), "pdfLaTeX's packages: nothing needed");
  }
  {
    const auto [d, read] = deck_of({{root, "\\documentclass{beamer}\n\\usepackage{fontspec}\n"}});
    const auto n = engine_needed(d, read);
    check(n && n->engine == "xelatex" && n->because == "it loads fontspec",
          std::format("fontspec: XeLaTeX: {}", n ? n->because : ""));
  }
  {
    const auto [d, read] = deck_of({{root, "\\documentclass{ctexbeamer}\n"}});
    const auto n = engine_needed(d, read);
    check(n && n->engine == "xelatex" && n->because == "it uses the class ctexbeamer",
          std::format("a ctex class: XeLaTeX: {}", n ? n->because : ""));
  }
  {
    // XeLaTeX would do for fontspec; luatexja needs LuaLaTeX, which runs both.
    const auto [d, read] =
      deck_of({{root, "\\documentclass{beamer}\n\\usepackage{fontspec}\n\\usepackage{luatexja}\n"}});
    const auto n = engine_needed(d, read);
    check(n && n->engine == "lualatex" && n->because == "it loads luatexja",
          std::format("luatexja over fontspec: LuaLaTeX: {}", n ? n->because : ""));
  }
  {
    // A theme kept beside the deck, which loads a package of its own.
    const auto [d, read] = deck_of({{root, "\\documentclass{beamer}\n\\usetheme{auriga}\n"},
                                    {"/deck/beamerthemeauriga.sty", "\\RequirePackage{mytheme}\n"},
                                    {"/deck/mytheme.sty", "\\RequirePackage{fontspec}\n"}});
    const auto n = engine_needed(d, read);
    check(n && n->engine == "xelatex" && n->because == "mytheme.sty loads fontspec",
          std::format("through a local theme and its package: {}", n ? n->because : ""));
  }
  {
    // A package that loads itself does not loop.
    const auto [d, read] = deck_of({{root, "\\documentclass{beamer}\n\\usepackage{a}\n"},
                                    {"/deck/a.sty", "\\RequirePackage{b}\n"},
                                    {"/deck/b.sty", "\\RequirePackage{a}\n"}});
    check(!engine_needed(d, read), "packages loading each other: nothing, and no loop");
  }
}

void test_latexmkrc()
{
  using deck::beamer::latexmkrc_engine;
  check(latexmkrc_engine("$pdf_mode = 5;\n") == "xelatex", "$pdf_mode 5: XeLaTeX");
  check(latexmkrc_engine("$pdf_mode=4;") == "lualatex", "$pdf_mode 4: LuaLaTeX");
  check(latexmkrc_engine("$latex = 'uplatex -synctex=1 %O %S';\n$pdf_mode = 3;\n") == "uplatex",
        "$pdf_mode 3 with upLaTeX as the latex: upLaTeX");
  check(!latexmkrc_engine("$pdf_mode = 3;\n"), "$pdf_mode 3 with no latex named: none");
  check(latexmkrc_engine("$pdf_mode = 1;\n$pdflatex = 'xelatex -synctex=1 %O %S';\n") == "xelatex",
        "$pdf_mode 1 with $pdflatex naming another engine");
  check(latexmkrc_engine("$pdf_mode = 1;\n") == "pdflatex", "$pdf_mode 1 alone: pdfLaTeX");
  check(!latexmkrc_engine("# $pdf_mode = 5;\n$out_dir = 'build';\n"), "a comment, and nothing said");
}

/// What TeX and its helpers leave behind, in the shapes met less often:
/// lines cut short, Windows line ends, BibTeX's two-line errors.
void test_odd_input()
{
  using deck::beamer::bibliography_messages;
  const auto bibtex = bibliography_messages("bibtex", "I couldn't open database file refs.bib\r\n"
                                                      "I found no \\bibstyle command---while reading file talk.aux\n"
                                                      "Repeated entry\n---line 12 of file refs.bib\n"
                                                      "--- a line of dashes, no error\n"
                                                      "Warning--empty journal in smith\n");
  check(bibtex.size() == 4, std::format("BibTeX: four messages, {} read", bibtex.size()));
  if (bibtex.size() == 4)
  {
    check(bibtex[0].text == "bibtex: I couldn't open database file refs.bib" && bibtex[0].severity == Severity::error,
          "a file BibTeX could not open, its \\r taken off");
    check(bibtex[1].text.starts_with("bibtex: I found no \\bibstyle"), "a command BibTeX found none of");
    check(bibtex[2].text == "bibtex: Repeated entry---line 12 of file refs.bib", "a ---line joined to the line before");
    check(bibtex[3].severity == Severity::warning, "a warning");
  }
  check(bibliography_messages("bibtex", "---line 3 of file x.bib").size() == 1,
        "a ---line with no line before it stands alone");
  const auto biber =
    bibliography_messages("biber", "[0] INFO - fine\n[1] WARN - Duplicate entry\n[2] ERROR - Cannot find refs.bib");
  check(biber.size() == 2 && biber[0].severity == Severity::warning && biber[1].text == "biber: Cannot find refs.bib",
        "Biber's warnings and errors, after its time stamps");

  const Log log =
    deck::beamer::read_log(":12: a colon first is not a file\n"
                           "C:12x: digits then more\n"
                           "Package Warning without a name\n"
                           "LaTeX Warning: Label(s) may have changed. Rerun to get cross-references right.\n"
                           "Package hyperref Warning: Token not allowed on input line .\n"
                           "[x] [1] (a)[2]x[3]\n"
                           "Output written on talk.pdf (no count here).\n");
  check(log.rerun, "a label that may have changed asks for a rerun");
  for (const Message& m : log.messages)
    check(m.severity != Severity::error, std::format("not an error: {}", m.text));
  check(log.pages == 2, std::format("pages counted from [n marks that follow a space, ] or ): {}", log.pages));

  using deck::beamer::read_nav;
  check(read_nav("\\headcommand {\\beamer@framepages {1}{2}}\n"
                 "\\headcommand {\\beamer@framepages {3} {4}}\n"
                 "\\headcommand {\\beamer@framepages {5}{x}}\n"
                 "\\headcommand {\\beamer@framepages {}{6}}\n"
                 "\\headcommand {\\beamer@framepages {7}{8\n")
            .size() == 2,
        "nav lines cut short or not numbers are passed over");

  using deck::beamer::loads;
  const auto l = loads("\\usepackage[opt=[nested]]{ a ,\n b }\n\\RequirePackage[unclosed\n"
                       "\\usepackage{}\n\\usepackage{cut\n\\luaexec{x}\n\\usetheme[x]{one,two}\n");
  check(l.packages == std::vector<std::string>{"a", "b"},
        std::format("packages past nested options, trimmed: {}", deck::test::printable(std::format("{}", l.packages))));
  check(l.lua, "\\luaexec runs Lua");
  check(l.theme_files == std::vector<std::string>{"beamerthemeone.sty", "beamerthemetwo.sty"},
        "two themes on one line");

  using deck::beamer::program_comment;
  check(!program_comment("% !TEX program\n") && !program_comment("% !TEX program = \n") &&
          !program_comment("% !TEX programme = x\n"),
        "a program comment without a value, or a longer word");
  check(program_comment("\n\t% !TEX program = lualatex\n") == "lualatex", "after a blank line and a tab");

  using deck::beamer::latexmkrc_engine;
  check(latexmkrc_engine("$pdflatex = \"lualatex %O %S\";\n") == "lualatex", "no $pdf_mode, $pdflatex naming LuaLaTeX");
  check(!latexmkrc_engine("$pdflatex = 'latexmk';\n"), "$pdflatex naming no engine");
  check(!latexmkrc_engine("$pdf_mode_x = 5;\n$pdf_mode 5;\n$pdf_mode = ;\n"), "a longer name, no =, no value");
  check(latexmkrc_engine("$pdf_mode = 5;\n$pdf_mode = 4;\n") == "lualatex", "the last setting wins");
  check(!latexmkrc_engine("$pdf_mode = 2;\n"), "PostScript mode names no engine here");
}

void test_engine_odd()
{
  using deck::beamer::engine_needed;
  const fs::path root{"/deck/main.tex"};
  auto deck_of = [&](std::map<fs::path, std::string> files) {
    const deck::beamer::Reader read = [files](const fs::path& p) -> std::optional<std::string> {
      if (const auto it = files.find(p); it != files.end())
        return it->second;
      return std::nullopt;
    };
    return std::pair{deck::beamer::load(root, read), read};
  };
  {
    const auto [d, read] =
      deck_of({{root, "\\documentclass{beamer}\n\\usetheme{lua}\n"}, {"/deck/beamerthemelua.sty", "\\directlua{x}\n"}});
    const auto n = engine_needed(d, read);
    check(n && n->engine == "lualatex" && n->because == "beamerthemelua.sty runs Lua",
          std::format("Lua in a local theme: {}", n ? n->because : ""));
  }
  {
    // Local files are followed four deep from the deck's own.
    const auto [d, read] = deck_of({{root, "\\documentclass{beamer}\n\\usepackage{p1}\n"},
                                    {"/deck/p1.sty", "\\RequirePackage{p2}"},
                                    {"/deck/p2.sty", "\\RequirePackage{p3}"},
                                    {"/deck/p3.sty", "\\RequirePackage{p4}"},
                                    {"/deck/p4.sty", "\\RequirePackage{fontspec}"}});
    const auto n = engine_needed(d, read);
    check(n && n->because == "p4.sty loads fontspec",
          std::format("four files deep is read: {}", n ? n->because : "none"));
  }
  {
    const auto [d, read] = deck_of({{root, "\\documentclass{beamer}\n\\usepackage{p1}\n"},
                                    {"/deck/p1.sty", "\\RequirePackage{p2}"},
                                    {"/deck/p2.sty", "\\RequirePackage{p3}"},
                                    {"/deck/p3.sty", "\\RequirePackage{p4}"},
                                    {"/deck/p4.sty", "\\RequirePackage{p5}"},
                                    {"/deck/p5.sty", "\\RequirePackage{fontspec}"}});
    check(!engine_needed(d, read), "five files deep is not");
  }
}

/// A fragile frame with an error on the line marked `\undefinedX`; the
/// `.vrb` line TeX reported for it.
struct VrbCase
{
  std::string_view frame;
  std::size_t vrb;
};

void test_vrb_lines()
{
  const std::array cases{
    VrbCase{"\\begin{frame}[fragile]{T} text\n  \\undefinedX\n\\end{frame}\n", 3},
    VrbCase{"\\begin{frame}[fragile]{T}{S}\n  one\n  \\undefinedX\n\\end{frame}\n", 3},
    VrbCase{"\\begin{frame}[fragile] text\n  \\undefinedX\n\\end{frame}\n", 2},
    VrbCase{"\\begin{frame}[fragile]\n  \\undefinedX\n\\end{frame}\n", 1},
    VrbCase{"\\begin{frame}<1>[fragile]\n  {T}\n\n  \\undefinedX\n\\end{frame}\n", 3},
    VrbCase{"\\begin{frame}[fragile]{T}\n\n  \\undefinedX\n\\end{frame}\n", 3},
    VrbCase{"\\begin{frame}[fragile,label=x]\n  \\frametitle{T}\n  \\begin{itemize}\n"
            "  \\item<1-> a\n  \\item<2-> \\undefinedX\n  \\end{itemize}\n\\end{frame}\n",
            4},
  };
  for (const VrbCase& c : cases)
  {
    const std::string source =
      std::format("\\documentclass{{beamer}}\n\\begin{{document}}\n{}\\end{{document}}\n", c.frame);
    const deck::Node tree = deck::beamer::read(source);
    const auto marked = std::ranges::count(std::string_view{source}.substr(0, source.find("\\undefinedX")), '\n') + 1;
    bool found = false;
    for (const deck::Node& region : tree.children)
    {
      if (!deck::test::is(region, deck::beamer::RegionKind::frame))
        continue;
      found = true;
      const deck::FrameView v = deck::beamer::view(region, source);
      const std::size_t line = deck::beamer::vrb_line(v, source, c.vrb);
      check(line == static_cast<std::size_t>(marked),
            std::format(".vrb line {} is source line {} (got {}): {}", c.vrb, marked, line, c.frame));
    }
    check(found, "the case has a frame");
  }
}

/// Placing messages, and folding repeats, against a deck read from memory.
void test_report()
{
  const std::string root_bytes = "\\documentclass{beamer}\n"         // 1
                                 "\\begin{document}\n"               // 2
                                 "\\begin{frame}{A}\n"               // 3
                                 "  \\only<1>{x}\\only<2>{y}\\bad\n" // 4
                                 "\\end{frame}\n"                    // 5
                                 "\\begin{frame}[fragile]\n"         // 6
                                 "  \\bad\n"                         // 7
                                 "\\end{frame}\n"                    // 8
                                 "\\begin{frame}[fragile]\n"         // 9
                                 "  \\bad\n"                         // 10
                                 "\\end{frame}\n"                    // 11
                                 "\\end{document}\n";
  const fs::path root = fs::path{"/deck/main.tex"};
  const deck::beamer::Deck d = deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
    if (p == root)
      return root_bytes;
    return std::nullopt;
  });
  const deck::beamer::Outline o = deck::beamer::outline(d);
  // Frames make pages 1–2, 3 and 4. A message belongs to the page after
  // the last one shipped.
  const Log log = deck::beamer::read_log("./main.tex:1: Missing \\begin{document}.\n"  // page 1, the preamble
                                         "./main.tex:5: Undefined control sequence.\n" // page 1: frame 1
                                         "[1]\n"
                                         "./main.tex:5: Undefined control sequence.\n" // page 2: frame 1
                                         "[2]\n"
                                         "./main.vrb:1: Undefined control sequence.\n" // page 3: frame 2
                                         "[3]\n"
                                         "./main.vrb:1: Undefined control sequence.\n"             // page 4: frame 3
                                         "/usr/share/texmf/tex/latex/foo.sty:9: Missing number.\n" // page 4
                                         "[4]\n"
                                         "/usr/share/texmf/tex/latex/foo.sty:9: Missing number.\n"); // page 5
  const std::vector<FramePages> nav{{1, 2}, {3, 3}, {4, 4}};
  auto to_source = [](std::string_view name) -> std::optional<fs::path> {
    if (name.starts_with("./"))
      return fs::path{"/deck"} / name.substr(2);
    return std::nullopt;
  };
  const auto reports = deck::beamer::report(log, nav, o, to_source);
  check(reports.size() == 6, std::format("six reports, got {}", reports.size()));
  if (reports.size() != 6)
    return;
  check(reports[0].at.file == root && reports[0].at.line == 1 && !reports[0].at.frame,
        "a preamble line is in no frame, though page 1 is frame 1's");
  check(reports[1].at.file == root && reports[1].at.line == 5 && reports[1].at.frame == 1 && reports[1].count == 2,
        "frame 1's error, once per slide, folded");
  check(reports[2].at.file == root && reports[2].at.line == 7 && reports[2].at.frame == 2 && reports[3].at.line == 10 &&
          reports[3].at.frame == 3,
        "one .vrb line in two fragile frames: two source lines");
  check(reports[4].at.file.empty() && reports[4].at.frame == 3 &&
          reports[4].message.file == "/usr/share/texmf/tex/latex/foo.sty",
        "a package's error takes its frame from the page");
  check(reports[5].at.file.empty() && !reports[5].at.frame, "after the last frame's pages, no frame");

  const Log repeated = deck::beamer::read_log("[1]\n"
                                              "./main.tex:5: Undefined control sequence.\n"
                                              "./main.tex:5: Undefined control sequence.\n"
                                              "[2]\n"
                                              "/usr/share/texmf/tex/latex/foo.sty:9: Missing number.\n"
                                              "/usr/share/texmf/tex/latex/foo.sty:9: Missing number.\n");
  const auto folded = deck::beamer::report(repeated, nav, o, to_source);
  check(folded.size() == 2 && folded[0].count == 2 && folded[1].count == 2 && folded[1].at.file.empty(),
        "repeats in one frame fold, also outside the deck");
}

/// TeX's frames matched to the written frames by the lines their pages hold,
/// when the theme adds a title page and section pages and one frame breaks in
/// two.
void test_match_nav()
{
  using deck::beamer::PageLine;
  const std::string bytes = "\\documentclass{beamer}\n"             // 1
                            "\\begin{document}\n"                   // 2
                            "\\maketitle\n"                         // 3
                            "\\begin{frame}{A}\n"                   // 4
                            "  x\n"                                 // 5
                            "\\end{frame}\n"                        // 6
                            "\\section{S}\n"                        // 7
                            "\\begin{frame}[allowframebreaks]{B}\n" // 8
                            "  y\n"                                 // 9
                            "\\end{frame}\n"                        // 10
                            "\\begin{frame}{C}\n"                   // 11
                            "  z\n"                                 // 12
                            "\\end{frame}\n"                        // 13
                            "\\end{document}\n";
  const fs::path root{"/deck/main.tex"};
  const deck::beamer::Deck d = deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
    if (p == root)
      return bytes;
    return std::nullopt;
  });
  const deck::beamer::Outline o = deck::beamer::outline(d);
  auto at = [&](std::initializer_list<std::size_t> lines) {
    std::vector<PageLine> out;
    for (const std::size_t l : lines)
      out.push_back({root, l});
    return out;
  };
  // Measured from Metropolis: a page holds the line that made it.
  const std::vector<FramePages> nav{{1, 1}, {2, 2}, {3, 3}, {4, 4}, {4, 5}, {6, 6}};
  const std::vector<std::vector<PageLine>> lines{at({3}), at({6}), at({7}), at({10}), at({9, 10}), at({13})};
  const auto matched = deck::beamer::match_nav(nav, lines, o);
  check(matched && matched->written == std::vector<FramePages>{{2, 2}, {4, 5}, {6, 6}},
        "each written frame gets its pages, a frame made of two joined");
  check(matched && matched->others == std::vector<FramePages>{{1, 1}, {3, 3}},
        "the title page and the section page are the theme's");
  // Lines of other files, or of no frame, give a page to no frame.
  const std::vector<std::vector<PageLine>> elsewhere{
    {{"/other.tex", 6}}, at({6}), at({7}), at({10}), at({10}), at({13})};
  const auto other_file = deck::beamer::match_nav(nav, elsewhere, o);
  check(other_file && other_file->others.size() == 2 && other_file->written.size() == 3,
        "a line of another file is not the frame's");
  // Out of order, a frame with none, a frame's parts apart: nothing.
  check(!deck::beamer::match_nav(nav, std::vector{at({3}), at({13}), at({7}), at({10}), at({10}), at({6})}, o),
        "frames out of order");
  check(!deck::beamer::match_nav(nav, std::vector{at({3}), at({6}), at({7}), at({10}), at({10}), at({3})}, o),
        "a written frame with no pages");
  const std::vector<FramePages> apart{{1, 1}, {2, 2}, {3, 3}, {4, 4}, {5, 5}, {6, 6}, {7, 7}};
  check(
    !deck::beamer::match_nav(apart, std::vector{at({3}), at({6}), at({7}), at({10}), at({3}), at({10}), at({13})}, o),
    "one frame's pages with another's between");
  check(!deck::beamer::match_nav(nav, std::vector<std::vector<PageLine>>{at({3})}, o),
        "lines for some of TeX's frames only");
}

} // namespace

/// The page count from TeX's own last line. pgfpages' sheets need it, since
/// they put no `[n` marks in the log.
void test_output_pages()
{
  const Log sheets = deck::beamer::read_log("(./main.tex\n"
                                            "Package pgfpages Info: ...\n"
                                            ")\n"
                                            "Output written on /private/tmp/a/very/long/folder/name/handout-out/mai\n"
                                            "n.pdf (12 pages, 31205 bytes).\n");
  check(sheets.pages == 12, std::format("12 pages, from the last line broken in its name: {}", sheets.pages));
  const Log one = deck::beamer::read_log("[1] [2]\nOutput written on main.pdf (1 page, 9 bytes).\n");
  check(one.pages == 1, "TeX's count over the marks: 1 page");
  const Log marks = deck::beamer::read_log("[1] [2] [3]\n! Emergency stop.\nNo pages of output.\n");
  check(marks.pages == 3, "no last line: the marks");
  const Log bad = deck::beamer::read_log("[1]\nOutput written on x.pdf (lots of pages).\n");
  check(bad.pages == 1, "a last line without a count: the marks");
}

int main()
{
  test_errors();
  test_output_pages();
  test_warnings();
  test_not_errors();
  test_refused();
  test_nav();
  test_unset_characters();
  test_match_nav();
  test_program();
  test_loads();
  test_deck_language();
  test_fonts_asked();
  test_engine_needed();
  test_latexmkrc();
  test_odd_input();
  test_engine_odd();
  test_vrb_lines();
  test_report();
  return deck::test::finish();
}
