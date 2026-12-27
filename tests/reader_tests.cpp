// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The first two reading layers: tokens and regions, on small hand-written
// inputs chosen for what could confuse them.

import std;
import deck.core;
import deck.beamer;
import deck.test;

using deck::Node;
using deck::beamer::read;
using deck::beamer::RegionKind;
using deck::beamer::TokenKind;
using deck::test::check;
using deck::test::count;
using deck::test::is;
using deck::test::lossless;

int main()
{
  { // nothing at all
    const Node t = read("");
    check(t.children.empty(), "empty file has no regions");
    check(lossless("", "empty"), "empty file round trips");
  }
  { // a plain frame in a fragment
    const std::string_view s = "\\begin{frame}\n  hi\n\\end{frame}\n";
    const Node t = read(s);
    check(count(t, RegionKind::frame) == 1, "one frame");
    check(count(t, RegionKind::prologue) == 0, "fragment has no prologue");
    check(deck::text(t.children.front().span, s) == "\\begin{frame}\n  hi\n\\end{frame}",
          "frame span is begin through end");
  }
  { // full document
    const std::string_view s = "\\documentclass{beamer}\n\\begin{document}\n\\section{A}\n"
                               "\\begin{frame}[fragile]{T}x\\end{frame}\n\\end{document}\ntrailing";
    const Node t = read(s);
    check(count(t, RegionKind::prologue) == 1, "prologue");
    check(count(t, RegionKind::frame) == 1, "frame");
    check(count(t, RegionKind::epilogue) == 1, "epilogue");
    check(is(t.children.back(), RegionKind::epilogue) &&
            deck::text(t.children.back().span, s) == "\\end{document}\ntrailing",
          "epilogue runs to end of file");
  }
  { // \begin{frame} in a comment is not a frame; \% is not a comment
    const std::string_view s = "% \\begin{frame}\n50\\% done \\begin{frame}a\\end{frame}\n";
    const Node t = read(s);
    check(count(t, RegionKind::frame) == 1, "commented frame ignored");
    check(count(t, RegionKind::opaque) == 0, "nothing opaque");
  }
  { // verbatim hides everything up to its literal terminator
    const std::string_view s = "\\begin{frame}[fragile]\n\\begin{verbatim}\n% } \\end{frame} "
                               "\\begin{frame}\n\\end{verbatim}\n\\end{frame}\n";
    const Node t = read(s);
    check(count(t, RegionKind::frame) == 1, "frame with verbatim");
    check(t.children.size() == 2, "frame then trailing newline");
    const bool has_verbatim = std::ranges::any_of(t.children.front().children, [&](const Node& tok) {
      return is(tok, TokenKind::verbatim) && deck::text(tok.span, s) == "\n% } \\end{frame} \\begin{frame}\n";
    });
    check(has_verbatim, "verbatim body is one token");
  }
  { // \verb with a brace and a percent sign
    const std::string_view s = "\\begin{frame}\\verb|}%|\\end{frame}";
    check(count(read(s), RegionKind::frame) == 1, "\\verb argument is raw");
  }
  { // never closed: opaque to the end, nothing guessed
    const std::string_view s = "a\\begin{frame}b\n\\begin{frame}c\\end{frame}";
    const Node t = read(s);
    check(count(t, RegionKind::frame) == 0, "unclosed frame is not a frame");
    check(is(t.children.back(), RegionKind::opaque) && t.children.back().span.end == s.size(), "opaque to end of file");
  }
  { // unbalanced braces inside a frame
    const std::string_view s = "\\begin{frame}{\\end{frame}\n";
    check(count(read(s), RegionKind::frame) == 0, "unbalanced frame is opaque");
  }
  { // stray closing brace between frames
    const std::string_view s = "}\\begin{frame}a\\end{frame}";
    const Node t = read(s);
    check(count(t, RegionKind::frame) == 0 && count(t, RegionKind::opaque) == 1, "stray brace makes the rest opaque");
  }
  { // CRLF and a BOM are bytes like any other
    const std::string_view s = "\xEF\xBB\xBF\\begin{frame}\r\n% c\r\nx\r\n\\end{frame}\r\n";
    check(count(read(s), RegionKind::frame) == 1, "CRLF frame");
    check(lossless(s, "crlf"), "CRLF round trips");
  }
  { // includes
    const std::string_view s = "\\input{a}\n% \\input{no}\n\\import{../f1/}{f-1.tex}\n"
                               "\\subimport{sub/}{g}\n\\input plain\n";
    const Node t = read(s);
    const auto incs = deck::beamer::includes(t, s);
    check(incs.size() == 3, "three includes, comment and brace-less skipped");
    if (incs.size() == 3)
    {
      check(deck::beamer::resolve(incs[0], "/d/all", "/d/all") == "/d/all/a.tex", "\\input adds .tex");
      check(deck::beamer::resolve(incs[1], "/d/all", "/d/x") == "/d/f1/f-1.tex",
            "\\import is relative to the root folder");
      check(deck::beamer::resolve(incs[2], "/d/all", "/d/x") == "/d/x/sub/g.tex",
            "\\subimport is relative to the current file");
      check(deck::text(incs[1].span, s) == "\\import{../f1/}{f-1.tex}", "include span covers the command");
    }
  }
  { // a frame in a group of its own is a frame; in a command's argument, not
    auto frames = [](std::string_view body) {
      const std::string s = std::format("\\documentclass{{beamer}}\n\\begin{{document}}\n{}\\end{{document}}\n", body);
      const Node t = read(s);
      return std::pair{count(t, RegionKind::frame), lossless(s, "grouped frame")};
    };
    auto check_frames = [&](std::string_view body, std::size_t want, std::string_view what) {
      const auto [n, round_trips] = frames(body);
      check(n == want && round_trips, std::format("{}: {} frames, want {}", what, n, want));
    };
    check_frames("\\begin{frame}a\\end{frame}\n\n{\n  \\setbeamercolor{x}{fg=red}\n"
                 "\\begin{frame}b\\end{frame}\n}\n",
                 2, "a group after a blank line (Metropolis)");
    check_frames("{%\n\\setbeamertemplate{frame footer}{x}\n\\begin{frame}b\\end{frame}\n}\n", 1,
                 "a group at the start of the body");
    check_frames("\\begin{frame}a\\end{frame}\n{\n\\begin{frame}b\\end{frame}\n}\n{\n"
                 "\\begin{frame}c\\end{frame}\n}\n",
                 3, "groups straight after a frame and after another group");
    check_frames("{\n{\n\\begin{frame}b\\end{frame}\n}\n}\n", 1, "a group in a group");
    check_frames("\\section{A}\n{\n\\begin{frame}b\\end{frame}\n}\n", 0,
                 "a brace on the line after a command: maybe its argument");
    check_frames("\\AtBeginSection[]\n{\n\\begin{frame}b\\end{frame}\n}\n", 0, "a hook's argument");
    check_frames("\\mode<presentation>\n{\n\\begin{frame}b\\end{frame}\n}\n", 0, "after an overlay");
    check_frames("\\newcommand{\\x}{\n\\begin{frame}b\\end{frame}\n}\n", 0, "a definition");
    check_frames("\\only<2>{\\begin{frame}b\\end{frame}}\n", 0, "an argument on the same line");
    check_frames("x {\n\\begin{frame}b\\end{frame}\n}\n", 0, "a brace not starting its line");
    check_frames("\\section{A}\n\n{\n\\frame{b}\n}\n", 1, "\\frame{…} in a group of its own");
  }
  { // A deck built to be slow (the fuzzer's find): 30 files, each including
    // the next twice, would be outlined 2^30 times; it stops at the limit.
    std::map<std::filesystem::path, std::string> files;
    for (int k = 0; k < 30; ++k)
      files[std::format("/deck/f{}.tex", k)] =
        std::format("\\begin{{frame}}{{F{0}}}x\\end{{frame}}\n\\input{{f{1}}}\n\\input{{f{1}}}\n", k, k + 1);
    files["/deck/talk.tex"] = "\\documentclass{beamer}\n\\begin{document}\n\\input{f0}\n\\end{document}\n";
    const auto read_files = [&](const std::filesystem::path& p) -> std::optional<std::string> {
      const auto it = files.find(p);
      return it == files.end() ? std::nullopt : std::optional{it->second};
    };
    const auto started = std::chrono::steady_clock::now();
    const deck::beamer::Deck d = deck::beamer::load("/deck/talk.tex", read_files);
    const deck::beamer::Outline o = deck::beamer::outline(d);
    const auto took = std::chrono::steady_clock::now() - started;
    check(d.files.size() == 31 && !d.too_many_files, "the chain's files read once each");
    check(o.includes_cut && o.frames > 0 && o.frames <= deck::beamer::max_expansions,
          std::format("outlined up to the limit, and said so: {} frames", o.frames));
    check(took < std::chrono::seconds{10}, "and quickly");

    // A folder linked into itself through \subimport gives ever longer paths
    // that each read; the deck stops at its limit of files.
    const auto any_file = [](const std::filesystem::path&) -> std::optional<std::string> {
      return std::string{"\\subimport{a/}{talk}\n\\subimport{b/}{talk}\n"};
    };
    const deck::beamer::Deck looped = deck::beamer::load("/deck/talk.tex", any_file);
    check(looped.too_many_files && looped.files.size() == deck::beamer::max_files,
          std::format("a folder in itself: {} files read, and said so", looped.files.size()));
    // Each file includes the next. The chain is cut at a depth TeX would
    // never reach; without the cut, a 1 MB stack overflowed.
    check(deck::beamer::outline(looped).includes_cut, "a folder in itself: outlined to the depth limit, and said so");

    // An ordinary deck is not cut.
    files["/deck/f29.tex"] = "\\begin{frame}x\\end{frame}\n";
    for (int k = 0; k < 29; ++k)
      files[std::format("/deck/f{}.tex", k)] = std::format("\\begin{{frame}}x\\end{{frame}}\n\\input{{f{}}}\n", k + 1);
    const deck::beamer::Deck plain = deck::beamer::load("/deck/talk.tex", read_files);
    const deck::beamer::Outline plain_outline = deck::beamer::outline(plain);
    check(!plain_outline.includes_cut && plain_outline.frames == 30, "a chain included once each: all outlined");
  }
  { // Theorems the deck declares: in its root, in a file it includes, and in
    // a package of its own beside the root; read as blocks.
    std::map<std::filesystem::path, std::string> files;
    files["/deck/talk.tex"] =
      "\\documentclass{beamer}\n\\usepackage{amsmath, mystyle}\n\\input{setup}\n"
      "\\newtheorem{thm}{Theorem}% \\newtheorem{commented}{X}\n"
      "\\begin{document}\n\\begin{frame}\n\\begin{prop}[P]\nx\n\\end{prop}\n\\begin{thm}\ny\n\\end{thm}\n"
      "\\begin{assumption}\nz\n\\end{assumption}\n\\end{frame}\n\\end{document}\n";
    files["/deck/setup.tex"] = "\\newtheorem*{prop}{Proposition}\n";
    files["/deck/mystyle.sty"] = "\\declaretheorem[name=Assumption]{assumption, remark}\n";
    const auto read_files = [&](const std::filesystem::path& p) -> std::optional<std::string> {
      const auto it = files.find(p);
      return it == files.end() ? std::nullopt : std::optional{it->second};
    };
    const deck::beamer::Deck d = deck::beamer::load("/deck/talk.tex", read_files);
    check(d.theorems == std::vector<std::string>{"assumption", "prop", "remark", "thm"},
          std::format("the theorems declared, a comment's left out: {}", d.theorems));
    check(!d.files.contains("/deck/mystyle.sty"), "the package is read for them, not made a file of the deck");
    const deck::beamer::Outline o = deck::beamer::outline(d);
    const auto frame =
      std::ranges::find_if(o.entries, [](const auto& e) { return e.kind == deck::beamer::OutlineKind::frame; });
    check(
      frame != o.entries.end() && frame->view.blocks.size() == 3 &&
        std::ranges::all_of(frame->view.blocks, [](const deck::Block& b) { return b.kind == deck::BlockKind::block; }),
      "each read as a block");
  }
  { // The bibliography: the files a deck names, their entries, the .bbl.
    namespace b = deck::beamer;
    check(b::bib_resources("\\addbibresource[label=x]{refs.bib}\n% \\addbibresource{no.bib}\n"
                           "\\bibliographystyle{plain}\\bibliography{a, sub/b}\n\\addbibresource{refs.bib}\n") ==
            std::vector<std::string>{"refs.bib", "a.bib", "sub/b.bib"},
          std::format("the .bib files named, once each, a comment's left out: {}",
                      b::bib_resources("\\addbibresource[label=x]{refs.bib}\n% \\addbibresource{no.bib}\n"
                                       "\\bibliographystyle{plain}\\bibliography{a, sub/b}\n")));
    const std::string bib =
      "Text outside entries is a comment.\n"
      "@string{tcj = \"The Computer Journal\"}\n"
      "@comment{@article{hidden, title={No}}}\n"
      "@Article{knuth1984,\n"
      "  author = {Knuth, Donald E.},\n"
      "  title = {Literate {P}rogramming},\n"
      "  journal = tcj,\n"
      "  year = 1984\n"
      "}\n"
      "@book(lamport1994, author = \"Leslie Lamport and Duane Bibby\", title = \"{\\LaTeX}: A\n  System\",\n"
      "      date = {1994-06})\n"
      "@misc{broken, title = {never closed\n";
    const std::vector<b::BibEntry> entries = b::bib_entries(bib);
    check(entries.size() == 2,
          std::format("two entries; @string, @comment and an unclosed one are not: {}", entries.size()));
    if (entries.size() == 2)
    {
      check(deck::text(entries[0].key, bib) == "knuth1984" && deck::text(entries[0].type, bib) == "Article",
            "key and type");
      check(deck::text(entries[0].span, bib).starts_with("@Article{") &&
              deck::text(entries[0].span, bib).ends_with("1984\n}"),
            "its span, @ through the closing brace");
      check(b::bib_summary(entries[0], bib) == "Knuth 1984 \u00b7 Literate Programming",
            std::format("summary, family name before a comma: {}", b::bib_summary(entries[0], bib)));
      check(b::bib_summary(entries[1], bib) == "Lamport et al. 1994 \u00b7 \\LaTeX: A System",
            std::format("summary, in parentheses, quotes, a date: {}", b::bib_summary(entries[1], bib)));
      check(b::find_bib_entry(entries, bib, "Knuth1984") == &entries[0], "found without case");
      check(b::find_bib_entry(entries, bib, "hidden") == nullptr, "a commented entry is not found");
    }
    const std::string bbl = "\\begin{thebibliography}{1}\n\n\\bibitem{knuth1984}\nDonald~E. Knuth.\n\n"
                            "\\bibitem[Lam94]{lamport1994}\nLeslie Lamport.\n\\end{thebibliography}\n";
    check(!b::bbl_key_at(bbl, 2), "before the first item: none");
    check(b::bbl_key_at(bbl, 4) == "knuth1984", "a line of the first item");
    check(b::bbl_key_at(bbl, 7) == "lamport1994", "\\bibitem with a label");
    check(b::bbl_key_at("\\entry{smith}{article}{}\n  \\name{author}\n", 2) == "smith", "biber's \\entry");

    // Bibliography files loaded with the deck are among its files, not a
    // frame's. One outside its folder, or missing, is left out.
    std::map<std::filesystem::path, std::string> files;
    files["/deck/talk.tex"] =
      "\\documentclass{beamer}\n\\addbibresource{refs.bib}\n\\addbibresource{../elsewhere.bib}\n"
      "\\addbibresource{missing.bib}\n\\begin{document}\n\\begin{frame}x\\end{frame}\n"
      "\\begin{frame}\\printbibliography\\end{frame}\n\\end{document}\n";
    files["/deck/refs.bib"] = bib;
    files["/elsewhere.bib"] = bib;
    const auto read_files = [&](const std::filesystem::path& p) -> std::optional<std::string> {
      const auto it = files.find(p);
      return it == files.end() ? std::nullopt : std::optional{it->second};
    };
    const b::Deck d = b::load("/deck/talk.tex", read_files);
    check(d.bibliographies == std::vector<std::filesystem::path>{"/deck/refs.bib"} &&
            d.files.contains("/deck/refs.bib") && !d.files.contains("/elsewhere.bib") && d.missing.empty(),
          "the deck's .bib read with it; outside its folder or missing, not");
    check(d.order == std::vector<std::filesystem::path>{"/deck/talk.tex", "/deck/refs.bib"}, "the .bib last in order");
    const b::Outline o = b::outline(d);
    check(o.frames == 2, "no frame from the .bib");

    // The files in the order TeX reads them: each where it is included,
    // the files it includes before the next.
    std::map<std::filesystem::path, std::string> nested;
    nested["/n/main.tex"] = "\\documentclass{beamer}\n\\begin{document}\n\\input{a}\n\\input{c}\n\\end{document}\n";
    nested["/n/a.tex"] = "\\input{b}\n\\begin{frame}A\\end{frame}\n";
    nested["/n/b.tex"] = "\\begin{frame}B\\end{frame}\n";
    nested["/n/c.tex"] = "\\begin{frame}C\\end{frame}\n";
    const b::Deck n = b::load("/n/main.tex", [&](const std::filesystem::path& p) -> std::optional<std::string> {
      const auto it = nested.find(p);
      return it == nested.end() ? std::nullopt : std::optional{it->second};
    });
    check(n.order == std::vector<std::filesystem::path>{"/n/main.tex", "/n/a.tex", "/n/b.tex", "/n/c.tex"},
          "the files in the order TeX reads them");
    const auto last = std::ranges::find_if(o.entries | std::views::reverse,
                                           [](const auto& e) { return e.kind == b::OutlineKind::frame; });
    check(last != (o.entries | std::views::reverse).end() && last->view.blocks.size() == 1 &&
            last->view.blocks[0].kind == deck::BlockKind::generated,
          "\\printbibliography: made by TeX");
  }
  return deck::test::finish();
}
