// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Locating without TeX. SyncTeX data written by hand, in the shapes pdfLaTeX
// writes, checks the reader, the locator copy's rewrites, and the rules
// `locate` uses to pick a line.

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.test;

namespace fs = std::filesystem;
using namespace deck::beamer;
using deck::test::check;

namespace
{

/// Scaled points for `bp` PDF points.
long long sp(double bp) { return std::llround(bp * 65781.76); }

void test_reader()
{
  const std::string text = std::format("SyncTeX Version:1\n"
                                       "Input:1:/deck/./main.tex\n"
                                       "Output:pdf\n"
                                       "Magnification:1000\n"
                                       "Unit:1\n"
                                       "X Offset:0\n"
                                       "Y Offset:0\n"
                                       "Content:\n"
                                       "!120\n"
                                       "{{1\n"
                                       "[1,3:{0},{1}:{2},{3},0\n"
                                       "({4},4:{0},{1}:{2},{5},{6}\n"
                                       "g4,2:{7},{1}\n"
                                       "k4,2,5:{8},{1}:{9}\n"
                                       "x4,2:{8},{1}\n"
                                       ")\n"
                                       "]\n"
                                       "}}1\n"
                                       "Input:4:/out/main.vrb\n"
                                       "{{2\n"
                                       "$4,7:{0},{1}\n"
                                       "}}2\n"
                                       "Postamble:\n"
                                       "Count:9\n",
                                       sp(10), sp(100), sp(200), sp(90), 1, sp(8), sp(2), sp(40), sp(60), sp(1.5));
  const auto s = read_synctex(text);
  check(s.has_value(), s ? "synctex read" : s.error());
  if (!s)
    return;
  check(s->inputs.size() == 2 && s->inputs.at(1) == "/deck/./main.tex" && s->inputs.at(4) == "/out/main.vrb",
        "inputs, also those between pages");
  check(s->pages.size() == 2 && s->pages[0].number == 1 && s->pages[1].number == 2, "two pages");
  if (s->pages.size() != 2)
    return;
  const auto& rs = s->pages[0].records;
  check(rs.size() == 5, std::format("five records on page 1, got {}", rs.size()));
  if (rs.size() != 5)
    return;
  check(rs[0].kind == SyncKind::vbox && rs[0].tag == 1 && rs[0].line == 3 && !rs[0].parent, "a vertical box");
  check(rs[1].kind == SyncKind::hbox && rs[1].parent == 0 && rs[1].line == 4, "a horizontal box inside it");
  check(rs[2].kind == SyncKind::glue && rs[2].parent == 1 && rs[2].line == 2, "glue inside the horizontal box");
  check(rs[3].kind == SyncKind::kern && rs[3].line == 2 && std::abs(rs[3].width - 1.5) < 1e-4,
        "a kern written with a column");
  check(std::abs(rs[1].x - 10) < 1e-4 && std::abs(rs[1].y - 100) < 1e-4, "positions in PDF points from the top-left");
  const auto [left, top, right, bottom] = rs[1].area();
  check(std::abs(left - 10) < 1e-4 && std::abs(top - 92) < 1e-4 && std::abs(right - 210) < 1e-4 &&
          std::abs(bottom - 102) < 1e-4,
        "a box's area reaches up by its height and down by its depth");
  check(s->pages[1].records.size() == 1 && s->pages[1].records[0].kind == SyncKind::math, "math on page 2");

  check(!read_synctex("Content:\n{1\n(1:2,3\n").has_value(), "a malformed record");
  const auto scaled =
    read_synctex(std::format("Unit:2\nMagnification:500\nX Offset:{}\nContent:\n{{1\nx1,1:{},0\n}}1\n", sp(1), sp(10)));
  check(scaled && std::abs(scaled->pages[0].records[0].x - 11) < 1e-4, "unit, magnification and offset");
}

/// A deck held in memory.
struct Memory
{
  std::map<fs::path, std::string> files;
  Deck deck;
  explicit Memory(std::map<fs::path, std::string> f) : files{std::move(f)}
  {
    deck = load(fs::path{"/deck/main.tex"}, [&](const fs::path& p) -> std::optional<std::string> {
      const auto it = files.find(p);
      if (it == files.end())
        return std::nullopt;
      return it->second;
    });
  }
};

std::size_t lines(std::string_view s) { return static_cast<std::size_t>(std::ranges::count(s, '\n')); }

void test_locator_files()
{
  const std::string source = "\\documentclass{beamer}\n"
                             "\\begin{document}\n"
                             "\\begin{frame}{One}\n" // made fragile
                             "  \\begin{itemize}\n"
                             "  \\uncover<2->{\\item first\n" // spans lines: rewritten
                             "  second}\n"
                             "  \\uncover<3>{\\item inline}\n" // one line: kept
                             "  \\only<4>{\\item a\n"          // rewritten too
                             "  b}\n"
                             "  \\end{itemize}\n"
                             "  \\alt<2>{x\n" // not rewritten
                             "  }{y}\n"
                             "\\end{frame}\n"
                             "\\begin{frame}[t] x \\end{frame}\n" // one line: cannot be fragile
                             "\\begin{frame}[fragile]\n"          // already fragile
                             "  y\n"
                             "\\end{frame}\n"
                             "\\begin{frame}<2>[label=a]\n" // options kept, fragile added
                             "  z\n"
                             "  \\end{frame}\n"
                             "\\begin{frame}{Empty}\n" // a new frame's blank body: Beamer cannot
                             "\n"                      // take it fragile
                             "\\end{frame}\n"
                             "\\end{document}\n";
  const Memory m{{{"/deck/main.tex", source}}};
  const Outline o = outline(m.deck);
  check(o.frames == 5, "five frames");
  const auto files = deck::compile::locator_files(m.deck, o);
  check(files.has_value(), files ? "locator files" : files.error());
  if (!files)
    return;
  const std::string& out = files->at("/deck/main.tex");
  check(lines(out) == lines(source), "no line moves");
  check(out.find("\\begin{frame}[fragile]{One}\n") != std::string::npos, "a frame without options gets [fragile]");
  check(out.find("\\begin{uncoverenv}<2->\\item first\n  second\\end{uncoverenv}\n") != std::string::npos,
        "a wrapper spanning lines becomes its environment");
  check(out.find("\\uncover<3>{\\item inline}") != std::string::npos, "a wrapper on one line is kept");
  check(out.find("\\begin{onlyenv}<4>\\item a\n  b\\end{onlyenv}") != std::string::npos, "\\only becomes onlyenv");
  check(out.find("\\alt<2>{x\n  }{y}") != std::string::npos, "\\alt is kept");
  check(out.find("\\begin{frame}[t] x \\end{frame}") != std::string::npos,
        "a frame ending on a shared line is not made fragile");
  check(out.find("\\begin{frame}[fragile]\n  y") != std::string::npos, "an already fragile frame is left alone");
  check(out.find("[label=a, fragile]") != std::string::npos,
        "fragile joins existing options, with the separator they use");
  check(out.find("\\begin{frame}{Empty}\n\n\\end{frame}") != std::string::npos,
        "a frame whose body is one blank line is not made fragile");

  std::size_t n = 0;
  for (const OutlineEntry& e : o.entries)
  {
    if (e.kind != OutlineKind::frame)
      continue;
    ++n;
    const bool can = deck::compile::can_be_fragile(e.view, e.bytes);
    check(can == (n != 2 && n != 5), std::format("frame {}: can be fragile: {}", n, can));
  }
}

/// A locator made by hand: one fragile frame, its body read from main.vrb.
/// The frame begins on line 3; its body on line 4, so .vrb line N is
/// source line 3 + N.
struct Fake
{
  Memory memory{{{"/deck/main.tex",
                  "\\documentclass{beamer}\n" // 1
                  "\\begin{document}\n"       // 2
                  "\\begin{frame}[fragile]\n" // 3
                  "  First item text here\n"  // 4   vrb 1
                  "  and more of it\n"        // 5   vrb 2
                  "\n"                        // 6   vrb 3
                  "  Second paragraph\n"      // 7   vrb 4
                  "\\end{frame}\n"            // 8
                  "\\end{document}\n"}}};
  Outline o = outline(memory.deck);
  deck::compile::Locator l;

  Fake()
  {
    l.built.nav = {{1, 1}};
    l.sync.inputs = {{1, "/copy/main.tex"}, {2, "/out/main.vrb"}};
    l.sources = {{1, fs::path{"/deck/main.tex"}}};
    SyncPage page{1, {}};
    auto add = [&](SyncKind k, int tag, std::size_t line, double x, double y, double w,
                   std::optional<std::size_t> parent) {
      SyncRecord r;
      r.kind = k;
      r.tag = tag;
      r.line = line;
      r.x = x;
      r.y = y;
      r.width = w;
      r.height = w > 0 ? 8 : 0;
      r.depth = w > 0 ? 2 : 0;
      r.parent = parent;
      page.records.push_back(r);
    };
    // Line 1 of the page holds words of vrb lines 1 and 2, in a box from vrb
    // line 4, where the paragraph ended. The words are at x 10–40 and 50–80,
    // then 90–120 and 130–160 from source line 5.
    add(SyncKind::hbox, 2, 4, 10, 100, 300, std::nullopt); // 0
    add(SyncKind::current, 2, 3, 10, 100, 0, 0);           // the mark at the line start
    add(SyncKind::glue, 2, 1, 40, 100, 0, 0);
    add(SyncKind::glue, 2, 1, 80, 100, 0, 0); // end of source line 4
    add(SyncKind::glue, 2, 2, 120, 100, 0, 0);
    add(SyncKind::glue, 2, 4, 160, 100, 0, 0); // the paragraph's end, read on vrb 4
    add(SyncKind::kern, 2, 4, 310, 100, 0, 0); // padding at the right edge
    // Line 2: a word alone, from the paragraph that ended on the blank
    // vrb line 3; then the theme, drawn while line 8 was read.
    add(SyncKind::hbox, 2, 3, 10, 120, 300, std::nullopt); // 7
    add(SyncKind::current, 2, 3, 40, 120, 0, 7);
    add(SyncKind::hbox, 1, 8, 10, 10, 300, std::nullopt); // 9: the title bar
    add(SyncKind::glue, 1, 8, 50, 10, 0, 9);
    l.sync.pages.push_back(std::move(page));
  }
};

void test_locate_rules()
{
  const Fake f;
  auto at = [&](double x, double y) { return deck::compile::locate(f.l, f.o, 1, x, y); };
  auto line = [&](double x, double y) -> std::size_t {
    const auto p = at(x, y);
    return p ? p->line : 0;
  };
  check(line(25, 97) == 4, "the first word: the glue right of it");
  check(line(65, 97) == 4, "the last word of a source line: the glue right of it");
  check(line(105, 97) == 5, "the first word of the next source line");
  check(line(145, 97) == 5, "the paragraph's last word: not the end-of-paragraph glue right of it");
  check(line(25, 117) == 5, "a word alone on a line, given the blank line: the line above with text");
  // When the marks around a click disagree, as line 4's glue at 80 and line
  // 5's at 120 do, the line holding the clicked word wins. A word on neither
  // line leaves the rule's choice.
  auto with = [&](double x, double y, std::string_view word) -> std::size_t {
    const auto p = deck::compile::locate(f.l, f.o, 1, x, y, word);
    return p ? p->line : 0;
  };
  check(with(105, 97, "and") == 5, "the word on the rule's line: kept");
  check(with(105, 97, "First") == 4, "the word on the other mark's line: that line");
  check(with(105, 97, "Second") == 5, "a word on neither line: the rule's choice");
  check(with(105, 97, ":") == 5, "nothing but punctuation to look for: the rule's choice");
  const auto title = at(30, 7);
  check(title && title->theme && title->frame == 1 && title->block.empty(),
        "the theme's title bar: the frame, no line");
  check(!at(30, 200), "nothing drawn there");
  const auto p = at(25, 97);
  check(p && p->file == fs::path{"/deck/main.tex"} && p->frame == 1, "the file and frame");

  // The first paragraph, lines 4–5, spans both line boxes.
  const auto first = deck::compile::drawn(f.l, f.o, 1, "/deck/main.tex", 4, 5);
  check(first.size() == 1 && first[0].page == 1 && first[0].top == 92 && first[0].bottom == 122,
        "a block's area: the line boxes its lines are on");
  check(deck::compile::drawn(f.l, f.o, 1, "/deck/main.tex", 8, 8).empty(), "the theme's marks are no block's");

  deck::compile::Locator broken = f.l;
  broken.unusable = "pages differ";
  check(!deck::compile::locate(broken, f.o, 1, 25, 97), "an unusable locator answers nothing");
}

/// The engine, in order: the caller's, the deck's `% !TEX program`, its
/// latexmkrc, what it loads, the user's setting.
void test_choose_engine()
{
  using deck::compile::EngineFrom;
  const fs::path root{"/no/such/folder/main.tex"};
  auto deck_with = [&](std::string bytes) {
    return deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
      if (p == root)
        return bytes;
      return std::nullopt;
    });
  };
  const std::string plain = "\\documentclass{beamer}\n\\begin{document}\\end{document}\n";
  const std::string spec = "\\documentclass{beamer}\n\\usepackage{fontspec}\n\\begin{document}\\end{document}\n";
  const std::string named = "% !TEX program = lualatex\n" + spec;
  deck::compile::Options o;
  o.default_engine = "xelatex";
  {
    const auto e = deck::compile::choose_engine(deck_with(plain), o);
    check(e.name == "xelatex" && e.from == EngineFrom::settings, "nothing said: the user's setting");
  }
  {
    o.default_engine.clear();
    const auto e = deck::compile::choose_engine(deck_with(plain), o);
    check(e.name == "pdflatex" && e.from == EngineFrom::settings, "no setting either: pdflatex");
  }
  {
    const auto e = deck::compile::choose_engine(deck_with(spec), o);
    check(e.name == "xelatex" && e.from == EngineFrom::packages && e.because == "it loads fontspec",
          std::format("fontspec: XeLaTeX, said as a guess: {}", e.because));
  }
  {
    // An unsaved latexmkrc beside the root, read before the packages.
    const deck::Files files{{root.parent_path() / "latexmkrc", "$pdf_mode = 4;\n"}};
    const auto e = deck::compile::choose_engine(deck_with(spec), o, files);
    check(e.name == "lualatex" && e.from == EngineFrom::latexmkrc, "the latexmkrc, before the packages");
  }
  {
    const auto e = deck::compile::choose_engine(deck_with(named), o);
    check(e.name == "lualatex" && e.from == EngineFrom::comment, "the % !TEX line, before the packages");
  }
  {
    o.engine = "pdflatex";
    const auto e = deck::compile::choose_engine(deck_with(named), o);
    check(e.name == "pdflatex" && e.from == EngineFrom::option, "the caller's engine, before everything");
  }
  {
    // The Japanese classes' way: the class given the uplatex option.
    o.engine.clear();
    const auto e = deck::compile::choose_engine(
      deck_with("\\documentclass[uplatex, dvipdfmx]{beamer}\n\\begin{document}\n\\end{document}\n"), o);
    check(e.name == "uplatex" && e.from == EngineFrom::packages && e.because.contains("uplatex"),
          std::format("upLaTeX, from the class's option: {} ({})", e.name, e.because));
  }
  {
    // What dvipdfmx says without the Japanese font, and what is made of it.
    using deck::compile::detail::writer_stopped;
    const std::string said =
      "talk.dvi -> talk.pdf\n[1\n"
      "dvipdfmx:warning: Could not locate a virtual/physical font for TFM \"uprml-h\".\n"
      "dvipdfmx:warning: >> There are no valid font mapping entry for this font.\n"
      "dvipdfmx:warning: >> Font file name \"uprml-h\" was assumed but failed to locate that font.\n"
      "dvipdfmx:fatal: Cannot proceed without .vf or \"physical\" font for PDF output...\r\n"
      "\nNo output PDF file written.\n";
    const auto japanese = writer_stopped(said, "dvipdfmx");
    check(japanese && japanese->contains("uprml-h") && japanese->contains("haranoaji") &&
            !japanese->contains("Cannot proceed"),
          std::format("dvipdfmx without the Japanese font: {}", japanese.value_or("nothing")));
    const auto other = writer_stopped(said, "xdvipdfmx");
    check(other && other->contains("uprml-h") && !other->contains("haranoaji"),
          std::format("xdvipdfmx without a font: the font named, no Japanese advice: {}", other.value_or("nothing")));
    const auto as_it_is = writer_stopped("xdvipdfmx:fatal: pdf_link_obj(): passed invalid object.\n", "xdvipdfmx");
    check(as_it_is == "The PDF writer, xdvipdfmx, stopped: pdf_link_obj(): passed invalid object.",
          std::format("another reason: said as it is: {}", as_it_is.value_or("nothing")));
    check(!writer_stopped("This is e-upTeX\nOutput written on talk.dvi\n", "dvipdfmx"), "nothing fatal: nothing said");
  }
}

void test_variant_files()
{
  using deck::compile::Variant;
  using deck::compile::variant_files;
  using deck::compile::VariantOptions;
  const std::string root = "\\documentclass[aspectratio=169]{beamer}\n"
                           "\\usetheme{Madrid}\n"
                           "\\begin{document}\n"
                           "\\input{part}\n"
                           "\\end{document}\n";
  const std::string part = "\\begin{frame}{One}\\note{Say this.}\\end{frame}\n";
  const Memory m{{{"/deck/main.tex", root}, {"/deck/part.tex", part}}};
  const deck::Files edited{{"/deck/part.tex", part + "% unsaved\n"}};

  const auto handout = variant_files(m.deck, edited, {});
  check(handout.has_value(), handout ? "a handout" : handout.error());
  if (handout)
  {
    check(handout->at("/deck/main.tex")
            .starts_with("\\documentclass[aspectratio=169, handout]{beamer}\n"
                         "\\usetheme{Madrid}\n"),
          handout->at("/deck/main.tex"));
    check(handout->at("/deck/part.tex").ends_with("% unsaved\n"), "the unsaved edits kept");
  }

  VariantOptions four;
  four.per_sheet = 4;
  four.paper = "letterpaper";
  const auto sheets = variant_files(m.deck, {}, four);
  check(sheets && sheets->at("/deck/main.tex") == "\\documentclass[aspectratio=169, handout]{beamer}\n"
                                                  "\\usepackage{pgfpages}\n"
                                                  "\\pgfpagesuselayout{4 on 1}[letterpaper,border shrink=5mm]\n"
                                                  "\\usetheme{Madrid}\n"
                                                  "\\begin{document}\n"
                                                  "\\input{part}\n"
                                                  "\\end{document}\n",
        sheets ? sheets->at("/deck/main.tex") : sheets.error());

  // A deck already in `trans` mode is made a handout, not both.
  const Memory trans{{{"/deck/main.tex", "\\documentclass[trans]{beamer}\n\\begin{document}\n\\end{document}\n"}}};
  const auto from_trans = variant_files(trans.deck, {}, {});
  check(from_trans && from_trans->at("/deck/main.tex").starts_with("\\documentclass[handout]{beamer}\n"),
        from_trans ? from_trans->at("/deck/main.tex") : from_trans.error());

  VariantOptions beside;
  beside.variant = Variant::notes_beside;
  const auto notes = variant_files(m.deck, {}, beside);
  check(notes && notes->at("/deck/main.tex")
                   .starts_with("\\documentclass[aspectratio=169]{beamer}\n"
                                "\\setbeameroption{show notes on second screen=right}\n"),
        notes ? notes->at("/deck/main.tex") : notes.error());
  VariantOptions pages;
  pages.variant = Variant::notes_pages;
  const auto notes_pages = variant_files(m.deck, {}, pages);
  check(notes_pages && notes_pages->at("/deck/main.tex").contains("\n\\setbeameroption{show notes}\n"), "notes pages");

  VariantOptions three;
  three.per_sheet = 3;
  check(!variant_files(m.deck, {}, three), "3 a sheet refused");
  VariantOptions legal;
  legal.per_sheet = 2;
  legal.paper = "legalpaper";
  check(!variant_files(m.deck, {}, legal), "a paper other than A4 or letter refused");
  check(m.files.at("/deck/main.tex") == root, "the deck itself untouched");
}

} // namespace

int main()
{
  test_reader();
  test_locator_files();
  test_variant_files();
  test_locate_rules();
  test_choose_engine();
  return deck::test::finish();
}
