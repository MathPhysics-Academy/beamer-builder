// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Every edit as splices. Each case gives the exact text the edit
// must produce; every successful edit is also checked to keep the file
// readable and to undo back to the original bytes.
//
// Usage: deck_edits_tests <tests/corpus>

import std;
import deck.core;
import deck.beamer;
import deck.test;

namespace fs = std::filesystem;
using namespace deck::beamer;
using deck::Block;
using deck::BlockKind;
using deck::FrameView;
using deck::Node;
using deck::OverlayForm;
using deck::Span;
using deck::Splice;
using deck::TitleForm;
using deck::test::check;

namespace
{

std::vector<FrameView> frames_in(std::string_view bytes)
{
  std::vector<FrameView> out;
  for (const Node& r : read(bytes).children)
    if (r.kind == std::to_underlying(RegionKind::frame))
      out.push_back(view(r, bytes));
  return out;
}

const Block& block_at(const FrameView& f, std::string_view path)
{
  static const Block missing;
  const auto p = parse_path(path);
  const Block* b = p ? find_block(f, *p) : nullptr;
  check(b != nullptr, std::format("block {} exists", path));
  return b ? *b : missing;
}

/// The result of a successful edit, after checking that it keeps the file
/// readable and that undoing it restores the original bytes.
std::string applied(std::string_view before, const EditResult& r, std::string_view label)
{
  check(r.has_value(), std::format("{}: {}", label, r ? std::string{"ok"} : r.error()));
  if (!r)
    return std::string{before};
  const auto after = deck::apply(before, *r);
  check(after.has_value(), std::format("{}: splices apply", label));
  if (!after)
    return std::string{before};
  deck::test::lossless(*after, label);
  const auto back = deck::apply(*after, deck::invert(before, *r));
  check(back && *back == before, std::format("{}: undo restores the bytes", label));
  return *after;
}

void refused(const EditResult& r, std::string_view label)
{ check(!r.has_value(), std::format("{} is refused", label)); }

void same(std::string_view got, std::string_view want, std::string_view label)
{
  check(got == want, std::format("{}: text as expected", label));
  if (got != want)
    std::println(std::cerr, "  got:\n{}\n  want:\n{}", deck::test::printable(got), deck::test::printable(want));
}

/// A deck held in memory, loaded through the same `load` as real decks.
struct MemoryDeck
{
  deck::Files files;
  fs::path root;

  [[nodiscard]] Deck load() const
  {
    const Reader reader = [this](const fs::path& p) -> std::optional<std::string> {
      const auto it = files.find(p);
      if (it == files.end())
        return std::nullopt;
      return it->second;
    };
    return deck::beamer::load(root, reader);
  }
};

std::vector<std::string> titles(const Deck& d)
{
  std::vector<std::string> out;
  for (const OutlineEntry& e : outline(d).entries)
    if (e.kind == OutlineKind::frame)
      out.emplace_back(e.view.title ? deck::text(*e.view.title, e.bytes) : "");
  return out;
}

// ---------------------------------------------------------------------------

void test_history()
{
  const std::string s = "0123456789";
  const std::vector<Splice> sp{{{2, 4}, "abc"}, {{7, 7}, "X"}};
  using deck::Bias;
  using deck::map_position;
  check(map_position(1, sp, Bias::before) == 1, "before any splice");
  check(map_position(3, sp, Bias::before) == 2, "inside: start of replacement");
  check(map_position(3, sp, Bias::after) == 5, "inside: end of replacement");
  check(map_position(5, sp, Bias::before) == 6, "between splices");
  check(map_position(7, sp, Bias::before) == 8, "at an insertion, before it");
  check(map_position(7, sp, Bias::after) == 9, "at an insertion, after it");
  check(map_position(9, sp, Bias::after) == 11, "after both");

  const auto after = deck::apply(s, sp);
  check(after && *after == "01abc456X789", "applied");
  const auto back = deck::apply(*after, deck::invert(s, sp));
  check(back && *back == s, "inverse gives the original back");

  deck::Files files{{"/a", "aaaa"}, {"/b", "bbbb"}};
  deck::History history;
  const deck::Change both{{"/a", {{{0, 1}, "A"}}}, {"/b", {{{3, 4}, "B"}}}};
  check(history.perform(files, both).has_value(), "a change to two files");
  check(files["/a"] == "Aaaa" && files["/b"] == "bbbB", "both files changed");
  check(history.undo(files) && files["/a"] == "aaaa" && files["/b"] == "bbbb", "one undo restores both");
  check(history.redo(files) && files["/a"] == "Aaaa", "redo");
  const deck::Change bad{{"/a", {{{0, 1}, "Z"}}}, {"/b", {{{3, 9}, ""}}}};
  check(!history.perform(files, bad).has_value(), "a change that does not fit");
  check(files["/a"] == "Aaaa" && files["/b"] == "bbbB", "is not applied to any file");
  const deck::Change unknown{{"/c", {}}};
  check(!history.perform(files, unknown).has_value(), "an unknown file");
  check(history.undo(files) && !history.undo(files), "one step to undo");
}

/// An undo or redo whose file is gone is refused and leaves both stacks as
/// they were, so the step can be tried again.
void test_history_refused()
{
  deck::Files files{{"/a", "aaaa"}};
  deck::History history;
  check(history.perform(files, {{"/a", {{{0, 1}, "A"}}}}).has_value(), "a change");
  files.erase("/a");
  check(!history.undo(files) && history.can_undo() && !history.can_redo(), "an undo that cannot apply is refused");
  files["/a"] = "Aaaa";
  check(history.undo(files) && files["/a"] == "aaaa", "then undone once it can be");
  check(!history.can_undo() && !history.undo(files), "and nothing is left to undo");
  files.erase("/a");
  check(!history.redo(files) && history.can_redo() && !history.can_undo(), "a redo that cannot apply is refused");
  files["/a"] = "aaaa";
  check(history.redo(files) && files["/a"] == "Aaaa", "then redone once it can be");
  check(!history.can_redo() && !history.redo(files), "and nothing is left to redo");
}

/// A listing's lines are replaced as written, with a final newline so \end
/// keeps its line. Text that would end the listing, or options that would
/// let TeX in, are refused.
void test_listing()
{
  const std::string base = "\\begin{frame}[fragile]\n"
                           "\\begin{lstlisting}[language=TeX]\n"
                           "  old\n"
                           "\\end{lstlisting}\n"
                           "\\end{frame}\n";
  const FrameView f = frames_in(base).at(0);
  same(applied(base, set_listing(base, f, block_at(f, "1"), "  \\begin{x}\n\n    % y\n  \\end{x}"), "listing"),
       "\\begin{frame}[fragile]\n\\begin{lstlisting}[language=TeX]\n"
       "  \\begin{x}\n\n    % y\n  \\end{x}\n\\end{lstlisting}\n\\end{frame}\n",
       "a listing's lines as typed, a newline added before \\end");
  refused(set_listing(base, f, block_at(f, "1"), "a\n\\end{lstlisting}\nb"), "its \\end typed into it");
  refused(set_content(base, f, block_at(f, "1"), "x"), "a listing is no paragraph");
  const std::string escaped =
    "\\begin{frame}[fragile]\n\\begin{lstlisting}[escapeinside={(*}{*)}]\nx\n\\end{lstlisting}\n\\end{frame}\n";
  const FrameView g = frames_in(escaped).at(0);
  refused(set_listing(escaped, g, block_at(g, "1"), "y"), "a listing that lets TeX in");
}

void test_theorem_and_one_line_verbatim()
{
  // Text inside a theorem the deck declares: edited, and the frame read
  // back the same way (with the names it was read with).
  const std::string base = "\\begin{frame}\n\\begin{thm}[T]\n  old\n\\end{thm}\n\\end{frame}\n";
  const std::vector<std::string> theorems{"thm"};
  FrameView f;
  for (const Node& r : read(base).children)
    if (r.kind == std::to_underlying(RegionKind::frame))
      f = view(r, base, theorems);
  same(applied(base, set_content(base, f, block_at(f, "1.1"), "new"), "theorem text"),
       "\\begin{frame}\n\\begin{thm}[T]\n  new\n\\end{thm}\n\\end{frame}\n", "a declared theorem's text");
  // verbatim written on one line stays on one line.
  const std::string one = "\\begin{frame}[fragile]\n\\begin{verbatim}    \\section{A}\\end{verbatim}\n\\end{frame}\n";
  const FrameView g = frames_in(one).at(0);
  same(applied(one, set_listing(one, g, block_at(g, "1"), "    \\section{B}"), "one-line verbatim"),
       "\\begin{frame}[fragile]\n\\begin{verbatim}    \\section{B}\\end{verbatim}\n\\end{frame}\n",
       "a one-line verbatim kept on one line");
}

void test_delete_and_duplicate_block()
{
  const std::string base = "\\begin{frame}{T}\n"
                           "  First words.\n"
                           "\n"
                           "  \\begin{block}{B}\n"
                           "    Inside.\n"
                           "  \\end{block}\n"
                           "\n"
                           "  Last words.\n"
                           "  \\begin{itemize}\n"
                           "    \\item one\n"
                           "  \\end{itemize}\n"
                           "\\end{frame}\n";
  const FrameView f = frames_in(base).at(0);
  // The block, its lines and one of the blank lines round it.
  same(applied(base, delete_block(base, f, block_at(f, "2")), "delete a block"),
       "\\begin{frame}{T}\n  First words.\n\n  Last words.\n  \\begin{itemize}\n    \\item one\n"
       "  \\end{itemize}\n\\end{frame}\n",
       "a block deleted, one blank line left between the paragraphs");
  // A copy right after it, a blank line between; an item's copy, none.
  same(applied(base, duplicate_block(base, f, block_at(f, "2")), "duplicate a block"),
       "\\begin{frame}{T}\n  First words.\n\n  \\begin{block}{B}\n    Inside.\n  \\end{block}\n\n"
       "  \\begin{block}{B}\n    Inside.\n  \\end{block}\n\n  Last words.\n  \\begin{itemize}\n"
       "    \\item one\n  \\end{itemize}\n\\end{frame}\n",
       "a block copied after itself");
  same(applied(base, duplicate_block(base, f, block_at(f, "4.1")), "duplicate an item"),
       "\\begin{frame}{T}\n  First words.\n\n  \\begin{block}{B}\n    Inside.\n  \\end{block}\n\n"
       "  Last words.\n  \\begin{itemize}\n    \\item one\n    \\item one\n  \\end{itemize}\n\\end{frame}\n",
       "an item copied after itself, in its list");
  same(applied(base, duplicate_block(base, f, block_at(f, "1")), "duplicate a paragraph"),
       "\\begin{frame}{T}\n  First words.\n\n  First words.\n\n  \\begin{block}{B}\n    Inside.\n"
       "  \\end{block}\n\n  Last words.\n  \\begin{itemize}\n    \\item one\n  \\end{itemize}\n\\end{frame}\n",
       "a paragraph copied as a paragraph of its own");
  // Text that would run into the paragraph after it: refused.
  const std::string joined =
    "\\begin{frame}\n  Above.\n  \\begin{block}{B}\n    In.\n  \\end{block}\n  Below.\n\\end{frame}\n";
  const FrameView j = frames_in(joined).at(0);
  refused(delete_block(joined, j, block_at(j, "2")), "a block whose paragraphs either side would join");
  // A block sharing its line with other text: refused.
  const std::string inline_block = "\\begin{frame}\n  \\begin{block}{B}x\\end{block} more\n\\end{frame}\n";
  const FrameView k = frames_in(inline_block).at(0);
  refused(delete_block(inline_block, k, block_at(k, "1")), "a block sharing its line");
  refused(duplicate_block(inline_block, k, block_at(k, "1")), "a block sharing its line, copied");
}

/// Aligning a block wraps it in an environment, renames that environment
/// rather than nesting another, or takes it away. An environment holding
/// several blocks changes for them all.
void test_align()
{
  const std::string base = "\\begin{frame}{A}\n"
                           "  Intro text.\n"
                           "\n"
                           "  \\includegraphics{a.pdf}\n"
                           "\n"
                           "  \\begin{center}\n"
                           "    One.\n"
                           "\n"
                           "    Two.\n"
                           "  \\end{center}\n"
                           "  \\begin{itemize}\n"
                           "    \\item x\n"
                           "  \\end{itemize}\n"
                           "  \\pause\n"
                           "\\end{frame}\n";
  const FrameView f = frames_in(base).at(0);
  const Block& image = block_at(f, "2");
  const std::string centred = applied(base, set_alignment(base, f, image, nullptr, "center"), "center an image");
  same(centred,
       "\\begin{frame}{A}\n  Intro text.\n\n  \\begin{center}\n    \\includegraphics{a.pdf}\n  \\end{center}\n\n"
       "  \\begin{center}\n    One.\n\n    Two.\n  \\end{center}\n  \\begin{itemize}\n    \\item x\n"
       "  \\end{itemize}\n  \\pause\n\\end{frame}\n",
       "the image's line wrapped in center, indented a step");
  // Selected inside its environment: renamed, then taken away.
  const FrameView c = frames_in(centred).at(0);
  const Block& wrapper = block_at(c, "2");
  const Block& inner = block_at(c, "2.1");
  check(alignment_of(centred, inner, &wrapper).wrapper == &wrapper &&
          alignment_of(centred, inner, &wrapper).blocks == 1,
        "the image shows its environment's alignment");
  check(alignment_of(centred, wrapper, nullptr).wrapper == &wrapper, "the environment shows its own");
  const std::string right = applied(centred, set_alignment(centred, c, inner, &wrapper, "flushright"), "to the right");
  check(right.contains("  \\begin{flushright}\n    \\includegraphics{a.pdf}\n  \\end{flushright}\n") &&
          !right.contains("\\begin{center}\n    \\begin"),
        "renamed, not nested");
  same(applied(centred, set_alignment(centred, c, inner, &wrapper, std::nullopt), "unaligned"), base,
       "taking the alignment away gives the original bytes");
  refused(set_alignment(centred, c, inner, &wrapper, "center"), "the alignment it has already");

  // An environment holding two blocks: both change with it.
  const Block& both = block_at(f, "3");
  const Block& one = block_at(f, "3.1");
  check(alignment_of(base, one, &both).blocks == 2, "the environment holds two blocks");
  check(applied(base, set_alignment(base, f, one, &both, "flushleft"), "both to the left")
          .contains("  \\begin{flushleft}\n    One.\n\n    Two.\n  \\end{flushleft}\n"),
        "the one environment renamed, for both");
  check(applied(base, set_alignment(base, f, one, &both, std::nullopt), "both unaligned")
          .contains("  Intro text.\n\n  \\includegraphics{a.pdf}\n\n  One.\n\n  Two.\n  \\begin{itemize}"),
        "the environment's lines gone, both brought back to its indent");

  refused(set_alignment(base, f, block_at(f, "4.1"), &block_at(f, "4"), "center"), "an item");
  refused(set_alignment(base, f, block_at(f, "5"), nullptr, "center"), "a pause");
  refused(set_alignment(base, f, image, nullptr, std::nullopt), "no alignment to take away");
  refused(set_alignment(base, f, image, nullptr, "figure"), "an environment that is not an alignment");
  const std::string one_line = "\\begin{frame}{B}\\includegraphics{a.pdf}\\end{frame}\n";
  const FrameView o = frames_in(one_line).at(0);
  refused(set_alignment(one_line, o, block_at(o, "1"), nullptr, "center"), "a block sharing its line");

  // \centering is a switch, not an environment: no alignment shown.
  const std::string switched = "\\begin{frame}{C}\n  \\centering\n  Words.\n\\end{frame}\n";
  const FrameView sw = frames_in(switched).at(0);
  for (const Block& b : sw.blocks)
    check(alignment_of(switched, b, nullptr).wrapper == nullptr, "after \\centering: no alignment");

  // Code shows its spaces: its lines are not indented again.
  const std::string code = "\\begin{frame}[fragile]\n\\begin{lstlisting}\nx = 1\n\\end{lstlisting}\n\\end{frame}\n";
  const FrameView l = frames_in(code).at(0);
  const std::string code_centred = applied(code, set_alignment(code, l, block_at(l, "1"), nullptr, "center"), "code");
  same(code_centred,
       "\\begin{frame}[fragile]\n\\begin{center}\n\\begin{lstlisting}\nx = 1\n\\end{lstlisting}\n\\end{center}\n"
       "\\end{frame}\n",
       "a listing wrapped, its lines as they were");
  const FrameView lc = frames_in(code_centred).at(0);
  same(applied(code_centred, set_alignment(code_centred, lc, block_at(lc, "1"), nullptr, std::nullopt), "code back"),
       code, "and unwrapped again");
}

/// A block put before another: indented as it is, a blank line after it,
/// and one before where a paragraph ends just above.
void test_insert_before()
{
  const std::string base = "\\begin{frame}{T}\n"
                           "  First words.\n"
                           "  \\begin{itemize}\n"
                           "    \\item one\n"
                           "  \\end{itemize}\n"
                           "\n"
                           "  Last words.\n"
                           "\\end{frame}\n";
  const FrameView f = frames_in(base).at(0);
  same(applied(base, insert_block_before(base, f, block_at(f, "1"), new_block_source(NewBlock::text)), "first"),
       "\\begin{frame}{T}\n  New text.\n\n  First words.\n  \\begin{itemize}\n    \\item one\n  \\end{itemize}\n\n"
       "  Last words.\n\\end{frame}\n",
       "before the first block, a blank line after");
  same(applied(base, insert_block_before(base, f, block_at(f, "2"), new_block_source(NewBlock::equation)), "list"),
       "\\begin{frame}{T}\n  First words.\n\n  \\begin{equation}\n    x = 1\n  \\end{equation}\n\n"
       "  \\begin{itemize}\n    \\item one\n  \\end{itemize}\n\n  Last words.\n\\end{frame}\n",
       "before a list just below a paragraph: a blank line either side");
  same(applied(base, insert_block_before(base, f, block_at(f, "3"), new_block_source(NewBlock::text)), "last"),
       "\\begin{frame}{T}\n  First words.\n  \\begin{itemize}\n    \\item one\n  \\end{itemize}\n\n  New text.\n\n"
       "  Last words.\n\\end{frame}\n",
       "between a blank line and a paragraph");
  refused(insert_block_before(base, f, block_at(f, "1"), ""), "inserting nothing before");
  const std::string one_line = "\\begin{frame}{B}\\includegraphics{a.pdf}\n\\end{frame}\n";
  const FrameView o = frames_in(one_line).at(0);
  refused(insert_block_before(one_line, o, block_at(o, "1"), new_block_source(NewBlock::text)),
          "before a block sharing its first line");
}

void test_content()
{
  const std::string base = "\\begin{frame}\n"
                           "  \\frametitle{T}\n"
                           "  Hello world.\n"
                           "  \\begin{itemize}\n"
                           "    \\item one\n"
                           "      \\begin{itemize}\\item inner\\end{itemize}\n"
                           "    \\item two\n"
                           "  \\end{itemize}\n"
                           "\\end{frame}\n";
  const FrameView f = frames_in(base).at(0);

  same(applied(base, set_content(base, f, block_at(f, "1"), "Goodbye."), "paragraph"),
       "\\begin{frame}\n  \\frametitle{T}\n  Goodbye.\n  \\begin{itemize}\n"
       "    \\item one\n      \\begin{itemize}\\item inner\\end{itemize}\n"
       "    \\item two\n  \\end{itemize}\n\\end{frame}\n",
       "paragraph");
  const std::string item = applied(base, set_content(base, f, block_at(f, "2.1"), "uno"), "item");
  check(item.contains("\\item uno\n      \\begin{itemize}\\item inner"),
        "an item's text changes and the list inside it stays");

  refused(set_content(base, f, block_at(f, "1"), "a\n\nb"), "text that splits a paragraph");
  refused(set_content(base, f, block_at(f, "1"), "x}"), "an unbalanced brace");
  refused(set_content(base, f, block_at(f, "1"), "50% done"), "a percent sign that comments out the rest");
  refused(set_content(base, f, block_at(f, "2"), "x"), "a list's content");
  refused(set_content(base, f, block_at(f, "1"), "  "), "empty text");
}

void test_theme_options()
{
  // Beamer's own option style, as Berlin, miniframes, sidebar and rounded use it.
  const std::string berlin = "\\DeclareOptionBeamer{compress}{\\beamer@compresstrue}\n"
                             "% \\DeclareOptionBeamer{commented}{x}\n"
                             "\\ProcessOptionsBeamer\n\\useoutertheme[footline=authorinstitutetitle]{miniframes}\n";
  const auto b = declared_options(berlin);
  check(b.size() == 1 && b[0].name == "compress" && !b[0].takes_value,
        "a switch option is read, a commented one is not");
  const std::string sidebar =
    "\\DeclareOptionBeamer{hideothersubsections}[]{\\beamer@nav@subsectionstyle{show/show/hide}}\n"
    "\\DeclareOptionBeamer{width}{\\beamer@sidebarwidth=#1}\n"
    "\\DeclareOptionBeamer{left}{\\def\\beamer@sidebarside{left}}\n"
    "\\DeclareOptionBeamer{shadow}[true]{\\def\\beamer@themerounded@shadow{#1}}\n";
  const auto s = declared_options(sidebar);
  check(s.size() == 4 && !s[0].takes_value && s[1].takes_value && !s[1].fallback && !s[2].takes_value &&
          s[3].is_switch() && s[3].fallback == "true",
        "flags, a value and a true/false option are told apart");
  check(!pgf_options_family(berlin), "Berlin takes no pgfkeys options");

  // The pgfkeys way: metropolis, its keys in the theme files it loads.
  const std::string metropolis =
    "\\pgfkeys{/metropolis/.cd,\n  .search also={\n    /metropolis/inner,\n    /metropolis/outer,\n  }\n}\n"
    "\\pgfkeys{\n  /metropolis/titleformat/.code=\\pgfkeysalso{font/titleformat title=#1},\n}\n"
    "\\pgfkeys{/metropolis/.cd,\n  noslidenumbers/.code=\\pgfkeysalso{outer/numbering=none},\n}\n"
    "\\useinnertheme{metropolis}\n\\useoutertheme{metropolis}\n"
    "\\ProcessPgfOptions{/metropolis}\n";
  check(pgf_options_family(metropolis) == "metropolis", "the pgfkeys family is read");
  const auto loaded = loaded_themes(metropolis);
  check(loaded.size() == 2 && loaded[0] == std::pair<std::string, std::string>{"useinnertheme", "metropolis"},
        "the theme files it loads are read");
  const auto top = pgf_options(metropolis, "metropolis");
  check(top.size() == 2 && top[0].name == "titleformat" && top[0].takes_value && top[1].name == "noslidenumbers" &&
          !top[1].takes_value,
        "a key taking a value and a bare key");
  const std::string outer = "\\pgfkeys{\n  /metropolis/outer/numbering/.cd,\n    .is choice,\n"
                            "    none/.code=\\setbeamertemplate{frame numbering}[none],\n"
                            "    counter/.code=\\setbeamertemplate{frame numbering}[counter],\n"
                            "  /metropolis/outer/progressbar/.cd,\n    .is choice,\n    none/.code={%\n  x},\n"
                            "    head/.code={\\pgfkeys{/metropolis/outer/progressbar=none}},\n}\n";
  const auto o = pgf_options(outer, "metropolis");
  check(o.size() == 2 && o[0].name == "numbering" && o[0].choices == std::vector<std::string>{"none", "counter"} &&
          o[1].name == "progressbar" && o[1].choices == std::vector<std::string>{"none", "head"},
        "choice keys with their values, one level below the family");

  check(with_option("compress, footline=empty", "footline", std::optional<std::string>{"x"}) == "compress, footline=x",
        "an option's value changed in place");
  check(with_option("compress", "progressbar", std::optional<std::string>{"head"}) == "compress, progressbar=head",
        "an option added at the end");
  check(with_option("compress, a=1", "compress", std::nullopt) == "a=1", "an option taken out");
  check(with_option("", "compress", std::optional<std::string>{}) == "compress", "a flag written bare");

  const std::string deck = "\\documentclass{beamer}\n\\usetheme{Berlin}\n\\useoutertheme[left]{sidebar}\n"
                           "\\begin{document}\n\\begin{frame}{A}x\\end{frame}\n\\end{document}\n";
  const Node tree = read(deck);
  check(theme_options_of(deck, tree, "useoutertheme") == "left" && theme_options_of(deck, tree, "usetheme").empty(),
        "a theme line's options are read");
  const std::string with = applied(deck, set_theme_options(deck, tree, "usetheme", "compress"), "options written");
  check(with.contains("\\usetheme[compress]{Berlin}\n"), "options added to a theme line");
  check(applied(deck, set_theme_options(deck, tree, "useoutertheme", ""), "options cleared")
          .contains("\\useoutertheme{sidebar}\n"),
        "no options: the brackets go");
  check(applied(deck, set_theme_options(deck, tree, "useoutertheme", "right, width={2cm}"), "options changed")
          .contains("\\useoutertheme[right, width={2cm}]{sidebar}\n"),
        "options changed in place");
  refused(set_theme_options(deck, tree, "usetheme", "a]b"), "a ] in options");
  refused(set_theme_options(deck, tree, "usecolortheme", "x"), "options for a theme line not there");
}

void test_template_catalogue()
{
  const std::vector<std::string> files{"\\defbeamertemplate*{itemize item}{default}{\\usebeamerfont*{itemize item}x}\n"
                                       "\\defbeamertemplate{itemize item}{ball}{b}\n"
                                       "\\defbeamertemplatealias{itemize item}{triangle}{default}\n"
                                       "\\defbeamertemplate{itemize subitem}{ball}{b}\n"
                                       "\\defbeamertemplate*{itemize subitem}{default}{x}\n"
                                       "\\defbeamertemplate{headline}{text line}[1]{#1}\n"
                                       "\\defbeamertemplate{background canvas}{vertical shading}[1][]{x}\n"
                                       "\\defbeamertemplate<presentation>{note page}{plain}{x}\n"
                                       "% \\defbeamertemplate{quote}{commented}{x}\n"
                                       "\\defbeamertemplate{sidebar \\beamer@sidebarside}{sidebar theme}{x}\n"
                                       "\\defbeamertemplateparent{itemize items}{itemize item,itemize subitem}\n"
                                       "\\setbeamerfont{frametitle}{size=\\Large}\n\\setbeamerfont*{block title}{}\n"
                                       "\\setbeamerfont{#1 in head/foot}{}\n"};
  const auto t = defined_templates(files);
  auto find = [&](std::string_view n) -> const TemplateDefinition* {
    for (const TemplateDefinition& d : t)
      if (d.name == n)
        return &d;
    return nullptr;
  };
  const auto* item = find("itemize item");
  check(item != nullptr && item->choices == std::vector<std::string>{"default", "ball", "triangle"},
        "a template's choices, an alias among them");
  check(find("headline") == nullptr, "a choice needing an argument is not offered");
  check(find("background canvas") != nullptr, "one whose argument has a default is");
  check(find("note page") != nullptr, "a choice for one mode");
  check(find("quote") == nullptr, "a commented definition is not read");
  check(find("sidebar \\beamer@sidebarside") == nullptr, "a name made by a macro is passed over");
  const auto* parent = find("itemize items");
  check(parent != nullptr && parent->choices == std::vector<std::string>{"default", "ball"},
        "a parent takes the choices its children share");
  const auto fonts = defined_fonts(files);
  check(fonts == std::vector<std::string>{"block title", "frametitle"}, "the fonts named");
}

void test_furniture()
{
  // A 64x36 page: white, a blue head bar (rows 0-5), a footline (last 2
  // rows), and text-like specks that change from page to page.
  auto page = [](std::uint32_t bar, std::uint32_t foot, int speck) {
    std::vector<std::uint32_t> px(640 * 360, 0xFFFFFFFFu);
    for (int y = 0; y < 360; ++y)
      for (int x = 0; x < 640; ++x)
      {
        if (y < 60)
          px[static_cast<std::size_t>(y * 640 + x)] = bar;
        if (y >= 340)
          px[static_cast<std::size_t>(y * 640 + x)] = foot;
        if (y > 100 && y < 300 && (x + speck) % 37 == 0)
          px[static_cast<std::size_t>(y * 640 + x)] = 0xFF000000u;
      }
    return px;
  };
  // A block on one page only: not furniture.
  auto p1 = page(0xFF3333B2u, 0xFF191970u, 0);
  auto p2 = page(0xFF3333B2u, 0xFF191970u, 5);
  auto p3 = page(0xFF3333B2u, 0xFF191970u, 9);
  for (int y = 150; y < 250; ++y)
    for (int x = 100; x < 400; ++x)
      p2[static_cast<std::size_t>(y * 640 + x)] = 0xFFEEEEFFu;
  const std::array<Pixels, 3> pages{{{640, 360, p1}, {640, 360, p2}, {640, 360, p3}}};
  const Furniture f = furniture_of(pages, 64, 36);
  check(f.background == 0xFFFFFFFFu, "the page's own color is white");
  check(f.cells[0] == 0xFF3333B2u && f.cells[35 * 64] == 0xFF191970u && f.cells[20 * 64 + 20] == 0,
        "the bars are furniture; a block on one page is not");
  check(f.filled() == 64 * 6 + 64 * 2, std::format("bar and foot cells only: {}", f.filled()));
  // The same layout recolored: alike in layout, the colors paired.
  auto r = page(0xFF146E3Cu, 0xFF0A371Eu, 3);
  const Pixels one{640, 360, r};
  const Furniture g = furniture_of(std::span{&one, 1}, 64, 36);
  check(layout_alike(f, g) > 0.99, "the same bars in other colors: alike in layout");
  check(colours_alike(f, g) < colours_alike(f, f), "but less alike in color than itself");
  const auto pairs = colour_pairs(g, f);
  check(pairs.size() == 2 && pairs[0].reference == std::array<int, 3>{0x33, 0x33, 0xB2} &&
          pairs[0].found == std::array<int, 3>{0x14, 0x6E, 0x3C},
        "the head bar's color paired with what fills it now");
  std::vector<std::uint32_t> bare(640 * 360, 0xFFFFFFFFu);
  const Pixels plain{640, 360, bare};
  const Furniture none = furniture_of(std::span{&plain, 1}, 64, 36);
  check(layout_alike(f, none) == 0.0 && layout_alike(none, none) == 1.0,
        "no bars against bars: not alike; two bare pages: alike");

  // The pairs as color lines for the theme's colors, then applied.
  ResolvedColours theme;
  theme["palette primary"] = {std::array<int, 3>{255, 255, 255}, std::array<int, 3>{0x33, 0x33, 0xB2}};
  theme["frametitle"] = {std::array<int, 3>{255, 255, 255}, std::array<int, 3>{0x33, 0x33, 0xB2}};
  theme["normal text"] = {std::array<int, 3>{0, 0, 0}, std::nullopt};
  theme["structure"] = {std::array<int, 3>{0x33, 0x33, 0xB2}, std::nullopt};
  const auto lines = recolour_lines(pairs, theme);
  check(lines.size() == 3 && lines[2] == "\\setbeamercolor{structure}{fg={rgb,255:red,20;green,110;blue,60}}" &&
          lines[0] == "\\setbeamercolor{frametitle}{bg={rgb,255:red,20;green,110;blue,60}}",
        std::format("each color of the theme with that background: {}", lines.size()));
  std::vector<std::string> look{"\\usetheme{Madrid}"};
  look.insert(look.end(), lines.begin(), lines.end());
  const std::string deck = "\\documentclass[aspectratio=169]{beamer}\n\\title{Mine}\n\\begin{document}\n"
                           "\\begin{frame}{One}\\begin{itemize}\\item a\\end{itemize}\\end{frame}\n\\end{document}\n";
  const Node tree = read(deck);
  check(applied(deck, apply_look(deck, tree, look_from_lines(look)), "a look from a PDF")
          .contains("\\usetheme{Madrid}\n\\setbeamercolor{frametitle}"),
        "and applied as a look");
}

void test_theme()
{
  const std::string base = "\\documentclass{beamer}\n"
                           "\\usetheme[compress]{Berlin}\n"
                           "\\setbeamercolor{structure}{fg={rgb,255:red,10;green,20;blue,30}}\n"
                           "\\title{T}\n"
                           "\\begin{document}\n"
                           "\\begin{frame}{A}x\\end{frame}\n"
                           "\\end{document}\n";
  const Node tree = read(base);
  check(theme_of(base, tree, "usetheme") == "Berlin", "the theme is read");
  check(!theme_of(base, tree, "usecolortheme"), "no color theme");
  const auto colours = colour_uses(base, tree);
  check(colours.size() == 1 && colours[0].name == "structure" && colours[0].fg &&
          rgb_of(*colours[0].fg) == std::array<int, 3>{10, 20, 30} && !colours[0].bg,
        "a color override is read, its value as red, green, blue");

  same(applied(base, set_theme(base, tree, "usetheme", "Madrid"), "theme changed"),
       "\\documentclass{beamer}\n\\usetheme{Madrid}\n"
       "\\setbeamercolor{structure}{fg={rgb,255:red,10;green,20;blue,30}}\n"
       "\\title{T}\n\\begin{document}\n\\begin{frame}{A}x\\end{frame}\n\\end{document}\n",
       "a theme changed in place, the old theme's options gone");
  check(applied(base, set_theme(base, tree, "usecolortheme", "whale"), "color theme")
          .contains("\\usetheme[compress]{Berlin}\n\\usecolortheme{whale}\n\\setbeamercolor"),
        "a color theme goes after the theme line");
  check(!applied(base, set_theme(base, tree, "usetheme", std::nullopt), "theme removed").contains("usetheme"),
        "a theme removed, its whole line");
  check(set_theme(base, tree, "usetheme", "Berlin").value_or(std::vector<Splice>{{}}).empty(),
        "the same theme: nothing to do");
  refused(set_theme(base, tree, "usetheme", "x}"), "a theme name with a brace");
  refused(set_theme(base, tree, "title", "x"), "a command that is not a theme's");

  const std::string red = rgb_colour(200, 0, 0);
  check(applied(base, set_colour(base, tree, "structure", red, std::nullopt), "accent changed")
          .contains("\\setbeamercolor{structure}{fg={rgb,255:red,200;green,0;blue,0}}\n"),
        "a color changed in its own line");
  check(applied(base, set_colour(base, tree, "frametitle", red, rgb_colour(1, 2, 3)), "new color")
          .contains("{fg={rgb,255:red,10;green,20;blue,30}}\n\\setbeamercolor{frametitle}"
                    "{fg={rgb,255:red,200;green,0;blue,0}, bg={rgb,255:red,1;green,2;blue,3}}\n"
                    "\\title{T}"),
        "a new color after the others, foreground and background");
  check(!applied(base, set_colour(base, tree, "structure", std::nullopt, std::nullopt), "removed")
           .contains("setbeamercolor"),
        "neither given: the line goes, the theme's color back");
  check(!rgb_of("deepgold") && !rgb_of("red!50!black"), "a named color is TeX's to resolve");

  // Colors named the way the sample deck's preamble names them.
  const std::string named = "\\documentclass{beamer}\n"
                            "\\usetheme{Copenhagen}\n"
                            "\\definecolor{ruby}{RGB}{125,25,34}\n"
                            "\\definecolor{halfgray}{gray}{0.5}\n"
                            "\\definecolor{sky}{HTML}{3366CC}\n"
                            "% \\definecolor{ruby}{RGB}{0,0,0}  a comment, not read\n"
                            "\\colorlet{deep}{ruby!50!black}\n"
                            "\\setbeamercolor{palette primary}{bg=ruby,fg=white}\n"
                            "\\setbeamercolor{block title example}{fg=ruby, bg=ruby!40!white}\n"
                            "\\begin{document}\n\\end{document}\n";
  const Node named_tree = read(named);
  const auto defined = defined_colours(named, named_tree);
  check(defined.at("ruby") == std::array<int, 3>{125, 25, 34} &&
          defined.at("halfgray") == std::array<int, 3>{128, 128, 128} &&
          defined.at("sky") == std::array<int, 3>{0x33, 0x66, 0xCC},
        "\\definecolor in RGB, gray and HTML, a commented one left out");
  check(defined.contains("deep") && defined.at("deep") == std::array<int, 3>{63, 13, 17}, "\\colorlet of a mix");
  check(resolve_colour("ruby!40!white", defined) == std::array<int, 3>{203, 163, 167} &&
          resolve_colour("red!50", defined) == std::array<int, 3>{255, 128, 128} &&
          resolve_colour("white", defined) == std::array<int, 3>{255, 255, 255},
        "mixes and base names worked out as xcolor does");
  check(!resolve_colour("mystery", defined) && !resolve_colour("ruby!x", defined), "what only TeX knows is left to it");
  const auto named_uses = colour_uses(named, named_tree);
  check(named_uses.size() == 2 && named_uses[1].name == "block title example" && named_uses[1].bg == "ruby!40!white",
        "colors set under Beamer's own names are read");

  // The probe of what TeX resolves, and its log read back.
  const std::vector<std::string> names{"structure", "palette primary"};
  const auto probe = colour_probe(named, names);
  check(probe && probe->starts_with(named.substr(0, named.find("\\begin{document}"))) &&
          probe->contains("\\bbprobe{structure}\n\\bbprobe{palette primary}\n") &&
          probe->ends_with("\\end{document}\n"),
        "the probe: the preamble as written, then each color asked for");
  check(!colour_probe(named, std::vector<std::string>{"bad}name"}), "a name TeX would misread is refused");
  check(!colour_probe("\\documentclass{beamer}\n", names), "no \\begin{document}: no probe");
  const auto read_back =
    read_colour_probe("noise\nBBCOLOR|structure|fg|51,51,178\nBBCOLOR|structure|bg|\n"
                      "BBCOLOR|palette primary|fg|255,255,255\r\nBBCOLOR|palette primary|bg|125,25,34\n");
  check(read_back.size() == 2 && read_back.at("structure").fg == std::array<int, 3>{51, 51, 178} &&
          !read_back.at("structure").bg && read_back.at("palette primary").bg == std::array<int, 3>{125, 25, 34},
        "the log read back: each half, an empty one left empty");

  // Templates: a predefined choice set, changed, back to the theme's; one
  // written as code is the source's.
  const std::string tpl = "\\documentclass{beamer}\n"
                          "\\usetheme{Madrid}\n"
                          "\\setbeamertemplate{headline}{\\insertframetitle}\n"
                          "\\begin{document}\n\\end{document}\n";
  const Node tpl_tree = read(tpl);
  const std::string with_foot = applied(tpl, set_template(tpl, tpl_tree, "footline", "frame number"), "footline set");
  check(with_foot.contains("{\\insertframetitle}\n\\setbeamertemplate{footline}[frame number]\n"),
        "a template choice after the other template lines");
  const auto foot_uses = template_uses(with_foot, read(with_foot));
  check(foot_uses.size() == 2 && foot_uses[0].code && !foot_uses[0].choice && foot_uses[1].choice == "frame number" &&
          !foot_uses[1].code,
        "read back: one written as code, one a choice");
  check(applied(with_foot, set_template(with_foot, read(with_foot), "footline", "page number"), "footline changed")
          .contains("\\setbeamertemplate{footline}[page number]\n\\begin{document}"),
        "changed in its line");
  check(!applied(with_foot, set_template(with_foot, read(with_foot), "footline", std::nullopt), "footline gone")
           .contains("footline"),
        "back to the theme's: the line goes");
  refused(set_template(tpl, tpl_tree, "headline", "default"), "a template written as code");
  refused(set_template(tpl, tpl_tree, "footline", "x]y"), "a choice TeX would misread");

  // Fonts: size and style in one line, keys the deck wrote kept.
  const std::string fnt = "\\documentclass{beamer}\n"
                          "\\setbeamerfont{title}{family=\\rmfamily, size=\\large}\n"
                          "\\begin{document}\n\\end{document}\n";
  const Node fnt_tree = read(fnt);
  check(applied(fnt, set_font(fnt, fnt_tree, "title", "\\Huge", "\\bfseries", std::nullopt), "title font")
          .contains("\\setbeamerfont{title}{family=\\rmfamily, size=\\Huge, series=\\bfseries}\n"),
        "size and series set, the family the deck wrote kept");
  check(applied(fnt, set_font(fnt, fnt_tree, "frametitle", std::nullopt, std::nullopt, "\\itshape"), "frame title font")
          .contains("size=\\large}\n\\setbeamerfont{frametitle}{shape=\\itshape}\n"),
        "a new element's font after the others");
  const auto fonts_read = font_uses(fnt, fnt_tree);
  check(fonts_read.size() == 1 && fonts_read[0].size == "\\large" && !fonts_read[0].series, "read back");
  refused(set_font(fnt, fnt_tree, "title", "\\enormous", std::nullopt, std::nullopt), "a size that is not one");

  // A deck's look, and another deck's brought in.
  const std::string from = "\\documentclass{beamer}\n"
                           "\\usetheme{Copenhagen}\n"
                           "\\definecolor{ruby}{RGB}{125,25,34}\n"
                           "\\definecolor{unused}{RGB}{1,2,3}\n"
                           "\\colorlet{deep}{ruby!50!black}\n"
                           "\\setbeamercolor{palette primary}{bg=deep,fg=white}\n"
                           "\\setbeamertemplate{navigation symbols}{}\n"
                           "\\setbeamerfont{title}{size=\\Huge}\n"
                           "\\title{Other}\n"
                           "\\begin{document}\n\\end{document}\n";
  const auto look = look_of(from, read(from));
  std::vector<std::string> look_texts;
  for (const LookLine& l : look)
    look_texts.push_back(l.text);
  check(look_texts == std::vector<std::string>{"\\usetheme{Copenhagen}", "\\definecolor{ruby}{RGB}{125,25,34}",
                                               "\\colorlet{deep}{ruby!50!black}",
                                               "\\setbeamercolor{palette primary}{bg=deep,fg=white}",
                                               "\\setbeamertemplate{navigation symbols}{}",
                                               "\\setbeamerfont{title}{size=\\Huge}"},
        "a look: its lines in order, the definitions they use followed through, none other");
  check(look[4].kind == LookKind::template_code && look[1].kind == LookKind::colour_definition, "each line's kind");

  const std::string into = "\\documentclass{beamer}\n"
                           "\\usetheme{Madrid}\n"
                           "\\definecolor{ruby}{RGB}{200,0,0}\n"
                           "\\definecolor{mine}{RGB}{9,9,9}\n"
                           "\\setbeamercolor{structure}{fg=mine}\n"
                           "\\title{Mine}\n"
                           "\\begin{document}\n\\begin{frame}{A}\\textcolor{mine}{x}\\end{frame}\n\\end{document}\n";
  same(applied(into, apply_look(into, read(into), look), "look applied"),
       "\\documentclass{beamer}\n"
       "\\usetheme{Copenhagen}\n"
       "\\definecolor{ruby}{RGB}{125,25,34}\n"
       "\\colorlet{deep}{ruby!50!black}\n"
       "\\setbeamercolor{palette primary}{bg=deep,fg=white}\n"
       "\\setbeamertemplate{navigation symbols}{}\n"
       "\\setbeamerfont{title}{size=\\Huge}\n"
       "\\definecolor{mine}{RGB}{9,9,9}\n"
       "\\title{Mine}\n"
       "\\begin{document}\n\\begin{frame}{A}\\textcolor{mine}{x}\\end{frame}\n\\end{document}\n",
       "the look replaced; a definition of the same name comes with it, before its use; "
       "the deck's own kept");

  // A preset's lines read as a look of their own; a theme file of it.
  const std::vector<std::string> preset_lines{"\\usetheme{Warsaw}", "\\definecolor{sky}{HTML}{3366CC}",
                                              "\\setbeamercolor{structure}{fg=sky}"};
  const auto preset_look = look_from_lines(preset_lines);
  check(preset_look.size() == 3 && preset_look[0].kind == LookKind::theme &&
          preset_look[1].kind == LookKind::colour_definition && preset_look[2].kind == LookKind::colour,
        "a preset's lines read back with their kinds");
  const std::string sty = theme_file_text("Academy", preset_look);
  check(sty.contains("\\mode<presentation>\n\n\\usetheme{Warsaw}\n") &&
          sty.ends_with("\\setbeamercolor{structure}{fg=sky}\n\n\\mode<all>\n"),
        "a theme file: the lines between Beamer's mode markers");

  // The whole look's probe, and its log read back.
  const auto look_probe = theme_probe(named, names);
  check(look_probe && look_probe->contains("\\bbtemplate{itemize items}{itemize item}{ball}\n") &&
          look_probe->contains("\\bbfont{frametitle}\n") && look_probe->contains("\\bbsize\\Huge\n") &&
          look_probe->ends_with("\\makeatother\n\\end{document}\n"),
        "the look's probe asks templates (bullets at their first level) and fonts too");
  const auto look_read = read_theme_probe("BBCOLOR|structure|fg|51,51,178\n"
                                          "BBTEMPLATE|itemize items|square\nBBTEMPLATE|itemize items|default\n"
                                          "BBSIZE|\\large|12\nBBSIZE|\\Large|14.4\n"
                                          "BBFONT|title|14.4|bx|it\nBBFONT|footline|7.3|m|n\n");
  check(look_read.colours.size() == 1 && look_read.templates.at("itemize items") == "square",
        "a template's choice: the first that matched");
  check(look_read.fonts.at("title") == ResolvedFont{"\\Large", "\\bfseries", "\\itshape"} &&
          look_read.fonts.at("footline").size == "7.3pt",
        "fonts: a size by its name where one fits, else its points");

  // Navigation symbols.
  check(!navigation_symbols_hidden(named, named_tree), "shown by default");
  const std::string hidden = applied(named, set_navigation_symbols(named, named_tree, false), "navigation hidden");
  check(hidden.contains("bg=ruby!40!white}\n\\setbeamertemplate{navigation symbols}{}\n"
                        "\\begin{document}") &&
          navigation_symbols_hidden(hidden, read(hidden)),
        "hidden: one line after the colors");
  check(!applied(hidden, set_navigation_symbols(hidden, read(hidden), true), "navigation shown")
           .contains("navigation symbols"),
        "shown again: the line goes");

  // A deck with no theme line yet: after \documentclass.
  const std::string bare = "\\documentclass{beamer}\n\\begin{document}\n\\end{document}\n";
  const Node bare_tree = read(bare);
  same(applied(bare, set_theme(bare, bare_tree, "usetheme", "Madrid"), "first theme"),
       "\\documentclass{beamer}\n\\usetheme{Madrid}\n\\begin{document}\n\\end{document}\n",
       "the first theme line, after \\documentclass");
}

void test_starter()
{
  for (const StarterLayout layout : {StarterLayout::single, StarterLayout::sections, StarterLayout::frames})
  {
    for (const std::string_view theme : starter_themes)
    {
      Starter s;
      s.layout = layout;
      s.title = "A Talk";
      s.author = "Someone";
      s.theme = std::string{theme};
      const auto made = starter(s);
      const std::string label = std::format("{} layout, theme '{}'", layout_name(layout), theme);
      check(made.has_value(), std::format("{}: made{}", label, made ? "" : ": " + made.error()));
      if (!made)
        continue;
      MemoryDeck d;
      d.root = fs::path{"/new"} / made->root;
      for (const StarterFile& f : made->files)
        d.files[fs::path{"/new"} / f.path] = f.bytes;
      const Deck loaded = d.load();
      check(loaded.missing.empty(), std::format("{}: every \\input found", label));
      const std::vector<std::string> t = titles(loaded);
      check(t == std::vector<std::string>{"", "Introduction", "Conclusion"},
            std::format("{}: the title page, Introduction and Conclusion", label));
      const Outline o = outline(loaded);
      check(std::ranges::none_of(o.entries, [](const OutlineEntry& e) { return e.kind == OutlineKind::opaque; }),
            std::format("{}: nothing the reader could not read", label));
      for (const StarterFile& f : made->files)
        deck::test::lossless(f.bytes, label);
      const std::string& root_bytes = made->files.front().bytes;
      check(root_bytes.contains("\\title{A Talk}") && root_bytes.contains("\\author{Someone}") &&
              root_bytes.contains("aspectratio=169") &&
              (theme.empty() ? !root_bytes.contains("\\usetheme")
                             : root_bytes.contains(std::format("\\usetheme{{{}}}", theme))),
            std::format("{}: its title, author, shape and theme", label));
      check(root_bytes.starts_with("% !TEX program = lualatex\n") == !starter_engine(theme).empty(),
            std::format("{}: an engine named only where the theme needs one", label));
      // Files under a folder come in by \import, which import.sty gives.
      const std::string_view folder = layout == StarterLayout::sections ? "sections" : "frames";
      check(layout == StarterLayout::single ||
              (root_bytes.contains("\\usepackage{import}\n") &&
               root_bytes.contains(std::format("\\import{{{}/}}{{", folder)) && !root_bytes.contains("\\input{")),
            std::format("{}: its files included by \\import", label));
      if (layout == StarterLayout::frames)
      {
        // Each frame its own file: a frame deleted takes out its \input.
        const auto removed = remove_frame(loaded, o, 1);
        check(removed.has_value() && removed->size() == 1 && removed->front().file == d.root,
              std::format("{}: deleting a frame takes out its include", label));
      }
    }
  }
  Starter narrow;
  narrow.wide = false;
  narrow.name = "my_talk-2";
  const auto n = starter(narrow);
  check(n && n->root == "my_talk-2.tex" && !n->files.front().bytes.contains("aspectratio"),
        "4:3, and the single file's name");
  Starter bad;
  bad.title = "x}";
  check(!starter(bad).has_value(), "a title with an unbalanced brace is refused");
  bad.title = "50% done";
  check(!starter(bad).has_value(), "a title with a % is refused");
  bad = {};
  bad.theme = "No}Theme";
  check(!starter(bad).has_value(), "a theme name TeX would misread is refused");
  Starter installed;
  installed.theme = "AnnArbor";
  check(starter(installed).has_value(), "an installed theme by name: made");
  bad = {};
  bad.name = "../escape";
  check(!starter(bad).has_value(), "a file name with a path is refused");
  bad = {};
  bad.title = "";
  check(!starter(bad).has_value(), "an empty title is refused");

  // A deck's language: its setup in the preamble, its words in the frames.
  auto made_in = [](std::string_view language, std::string_view theme = {}) {
    Starter s;
    s.language = std::string{language};
    s.theme = std::string{theme};
    const auto m = starter(s);
    return m ? m->files.front().bytes : std::string{};
  };
  const std::string german = made_in("de");
  check(german.contains("\\usepackage[T1]{fontenc}\n\\usepackage{lmodern}\n\\usepackage[ngerman]{babel}\n") &&
          !german.contains("!TEX program"),
        "German: T1, Latin Modern and babel, on pdfLaTeX");
  const std::string russian = made_in("ru");
  check(russian.contains("\\usepackage[T2A]{fontenc}\n\\usepackage[russian]{babel}\n"), "Russian: T2A and babel");
  const std::string chinese = made_in("zh_CN");
  check(chinese.starts_with("% !TEX program = xelatex\n") && chinese.contains("\\usepackage{ctex}\n"),
        "Chinese: XeLaTeX and ctex");
  const std::string japanese = made_in("ja");
  check(japanese.starts_with("% !TEX program = lualatex\n") && japanese.contains("\\usepackage{luatexja}\n"),
        "Japanese: LuaLaTeX and LuaTeX-ja");
  const std::string korean = made_in("ko");
  check(korean.contains("\\usepackage{kotex}\n") && !korean.contains("!TEX program") && !korean.contains("babel"),
        "Korean: ko.TeX, on pdfLaTeX");
  check(made_in("ko", "focus").starts_with("% !TEX program = lualatex\n") &&
          made_in("ko", "focus").contains("\\usepackage{kotex}\n"),
        "Korean with a theme that needs LuaLaTeX: ko.TeX still");
  const std::string focus = made_in("zh_CN", "focus");
  check(focus.starts_with("% !TEX program = lualatex\n") && focus.contains("\\usepackage[fontset=fandol]{ctex}\n"),
        "Chinese with a theme that needs LuaLaTeX: ctex's Fandol fonts");
  check(made_in("de", "focus").contains("\\usepackage[ngerman]{babel}\n") &&
          !made_in("de", "focus").contains("fontenc"),
        "a Latin language under LuaLaTeX: babel, no fontenc");
  check(made_in("xx").empty(), "a language with no setup is refused");
  Starter worded;
  worded.words.introduction = "Einleitung";
  worded.words.question = "Fragen & Antworten";
  const auto w = starter(worded);
  check(w && w->files.front().bytes.contains("\\section{Einleitung}") &&
          w->files.front().bytes.contains("\\begin{frame}{Einleitung}") &&
          w->files.front().bytes.contains("\\item Fragen \\& Antworten"),
        "the frames' words as given, TeX's special characters escaped");
}

void test_labels()
{
  const std::string base = "\\begin{frame}\n"
                           "  \\begin{alertblock}{Help!}\n"
                           "    text here\n"
                           "    \\begin{description}\n"
                           "    \\item[First step:] one\n"
                           "    \\end{description}\n"
                           "  \\end{alertblock}\n"
                           "  \\begin{theorem}\n"
                           "    A result.\n"
                           "  \\end{theorem}\n"
                           "\\end{frame}\n";
  const FrameView f = frames_in(base).at(0);
  const Block& alert = block_at(f, "1");
  const Block& item = block_at(f, "1.2.1");
  const Block& theorem = block_at(f, "2");
  same(applied(base, set_label(base, f, alert, "Look here"), "a block's title"),
       "\\begin{frame}\n  \\begin{alertblock}{Look here}\n    text here\n"
       "    \\begin{description}\n    \\item[First step:] one\n    \\end{description}\n"
       "  \\end{alertblock}\n  \\begin{theorem}\n    A result.\n  \\end{theorem}\n\\end{frame}\n",
       "a block's title");
  check(applied(base, set_label(base, f, item, "Step one:"), "an item's label").contains("\\item[Step one:] one"),
        "an item's label");
  check(set_label(base, f, alert, " Help! ").value_or(std::vector<Splice>{{}}).empty(), "the same text: no splices");
  refused(set_label(base, f, theorem, "Mine"), "a block without a title");
  refused(set_label(base, f, alert, ""), "an empty title");
  refused(set_label(base, f, alert, "a}"), "an unbalanced brace");
  refused(set_label(base, f, item, "a] b"), "a ] that ends an item's label early");
  refused(set_label(base, f, alert, "a\n\nb"), "a blank line");
}

void test_tables()
{
  const std::string base = "\\begin{frame}\n"
                           "  \\begin{tabular}{l|cc}\n"
                           "    \\toprule\n"
                           "    Name & $x^2$ & {a & b} \\\\ \\midrule\n"
                           "    \\multicolumn{2}{c}{Both} & last \\\\[2pt]\n"
                           "    \\cmidrule(lr){1-2}\n"
                           "    one &  & \\textbf{three} % note\n"
                           "    \\\\ \\bottomrule\n"
                           "  \\end{tabular}\n"
                           "\\end{frame}\n";
  const FrameView f = frames_in(base).at(0);
  const Block& t = block_at(f, "1");
  check(t.kind == BlockKind::table, "a tabular is read as a table");
  auto cell = [&](const Block& b, std::size_t r, std::size_t c) {
    return r < b.rows.size() && c < b.rows[r].size() ? std::string{deck::text(b.rows[r][c].content, base)}
                                                     : std::string{"<none>"};
  };
  check(t.rows.size() == 3, std::format("three rows, the rules left out ({})", t.rows.size()));
  check(cell(t, 0, 0) == "Name" && cell(t, 0, 1) == "$x^2$" && cell(t, 0, 2) == "{a & b}",
        "an & in braces is not a cell's end");
  check(t.rows.at(1).size() == 2 && t.rows[1][0].columns == 2 && cell(t, 1, 0) == "Both",
        "\\multicolumn: its text, and two columns");
  check(cell(t, 1, 1) == "last", "\\\\[2pt] ends the row");
  check(cell(t, 2, 0) == "one" && cell(t, 2, 1).empty() && cell(t, 2, 2) == "\\textbf{three}",
        "after \\cmidrule(lr){…}: an empty cell, and a comment left out");
  check(!deck::check_view(f, base.size()), "the view is well formed");

  same(applied(base, set_cell(base, f, t, 0, 0, "Who"), "a cell"),
       "\\begin{frame}\n  \\begin{tabular}{l|cc}\n    \\toprule\n"
       "    Who & $x^2$ & {a & b} \\\\ \\midrule\n"
       "    \\multicolumn{2}{c}{Both} & last \\\\[2pt]\n    \\cmidrule(lr){1-2}\n"
       "    one &  & \\textbf{three} % note\n    \\\\ \\bottomrule\n"
       "  \\end{tabular}\n\\end{frame}\n",
       "a cell");
  check(applied(base, set_cell(base, f, t, 1, 0, "All"), "multicolumn").contains("\\multicolumn{2}{c}{All} & last"),
        "a \\multicolumn's text, its arguments kept");
  check(applied(base, set_cell(base, f, t, 2, 1, "two"), "empty cell").contains("one & two & \\textbf"),
        "an empty cell filled");
  check(applied(base, set_cell(base, f, t, 2, 2, ""), "emptied").contains("one &  &  % note"),
        "a cell emptied, the comment kept");
  check(set_cell(base, f, t, 0, 0, "Name").value_or(std::vector<Splice>{{}}).empty(), "the same text: no splices");
  refused(set_cell(base, f, t, 0, 0, "a & b"), "an & that makes a new cell");
  refused(set_cell(base, f, t, 0, 0, "a \\\\ b"), "a \\\\ that makes a new row");
  refused(set_cell(base, f, t, 0, 0, "x}"), "an unbalanced brace");
  refused(set_cell(base, f, t, 0, 0, "a\n\nb"), "a blank line");
  refused(set_cell(base, f, t, 5, 0, "x"), "a row that is not there");

  // No \\ after the last row, and \tabularnewline.
  const std::string bare = "\\begin{frame}\\begin{tabular}{cc}a & b\\tabularnewline c & d\\end{tabular}\\end{frame}\n";
  const FrameView g = frames_in(bare).at(0);
  const Block& u = block_at(g, "1");
  check(u.rows.size() == 2 && u.rows[1].size() == 2 && deck::text(u.rows[1][1].content, bare) == "d",
        "a last row without \\\\, and \\tabularnewline");
}

void test_titles()
{
  const std::string command = "\\begin{frame}\n  \\frametitle{Old}\n  Body\n\\end{frame}\n";
  const std::string none = "\\begin{frame}\n  Body\n\\end{frame}\n";
  const std::string argument = "\\begin{frame}{T}\n  Body\n\\end{frame}\n";
  const FrameView fc = frames_in(command).at(0);
  const FrameView fn = frames_in(none).at(0);
  const FrameView fa = frames_in(argument).at(0);
  using enum TitlePart;

  same(applied(command, set_title(command, fc, title, "New"), "change"),
       "\\begin{frame}\n  \\frametitle{New}\n  Body\n\\end{frame}\n", "change");
  same(applied(command, set_title(command, fc, title, std::nullopt), "remove"), none,
       "removing a \\frametitle line removes the line");
  same(applied(none, set_title(none, fn, title, "New"), "add command"),
       "\\begin{frame}\n  \\frametitle{New}\n  Body\n\\end{frame}\n", "a new title is indented like the body");
  same(applied(none, set_title(none, fn, title, "New", TitleForm::argument), "add argument"),
       "\\begin{frame}{New}\n  Body\n\\end{frame}\n", "argument form");
  same(applied(argument, set_title(argument, fa, title, std::nullopt), "remove argument"), none,
       "removing an argument title");
  same(applied(command, set_title(command, fc, subtitle, "Sub"), "sub command"),
       "\\begin{frame}\n  \\frametitle{Old}\n  \\framesubtitle{Sub}\n  Body\n"
       "\\end{frame}\n",
       "a subtitle follows a \\frametitle");
  // \frame{…}: its braces are its body, so a new title is \frametitle,
  // whatever form is preferred.
  const std::string command_frame = "\\frame{\n  Body\n}\n";
  const FrameView fcf = frames_in(command_frame).at(0);
  same(applied(command_frame, set_title(command_frame, fcf, title, "New", TitleForm::argument), "add to \\frame"),
       "\\frame{\n  \\frametitle{New}\n  Body\n}\n", "a new title in \\frame{…} is \\frametitle");
  same(applied(argument, set_title(argument, fa, subtitle, "Sub"), "sub arg"),
       "\\begin{frame}{T}{Sub}\n  Body\n\\end{frame}\n", "a subtitle follows an argument title");

  const std::string both = "\\begin{frame}{T}{S}\n  Body\n\\end{frame}\n";
  refused(set_title(both, frames_in(both).at(0), title, std::nullopt),
          "removing a title with a subtitle argument after it");
  refused(set_title(none, fn, title, std::nullopt), "removing a missing title");
  refused(set_title(command, fc, title, "a%b"), "a percent sign in a title");
  refused(set_title(command, fc, title, "a}b{"), "braces that end the title early");
  const std::string brace_body = "\\begin{frame}{T}\n{\\Large x}\n\\end{frame}\n";
  refused(set_title(brace_body, frames_in(brace_body).at(0), title, std::nullopt),
          "removing a title that would make the body's group the title");
}

void test_options()
{
  const std::string none = "\\begin{frame}\n  Body\n\\end{frame}\n";
  const FrameView fn = frames_in(none).at(0);
  const std::string plain = applied(none, set_option(none, frame_options(fn), "plain", std::nullopt), "plain");
  same(plain, "\\begin{frame}[plain]\n  Body\n\\end{frame}\n", "a new list");
  same(applied(plain, unset_option(plain, frame_options(frames_in(plain).at(0)), "plain"), "unset plain"), none,
       "unsetting the only option removes the brackets");

  const std::string t = "\\begin{frame}[t]{T}\nx\n\\end{frame}\n";
  const std::string tp = applied(t, set_option(t, frame_options(frames_in(t).at(0)), "plain", std::nullopt), "add");
  same(tp, "\\begin{frame}[t, plain]{T}\nx\n\\end{frame}\n", "added at the end");
  const std::string tps = applied(tp, set_option(tp, frame_options(frames_in(tp).at(0)), "shrink", "5"), "add value");
  same(tps, "\\begin{frame}[t, plain, shrink=5]{T}\nx\n\\end{frame}\n", "a key with a value");
  same(applied(tps, set_option(tps, frame_options(frames_in(tps).at(0)), "shrink", "10"), "change value"),
       "\\begin{frame}[t, plain, shrink=10]{T}\nx\n\\end{frame}\n", "a value changed in place");
  same(applied(tps, unset_option(tps, frame_options(frames_in(tps).at(0)), "t"), "unset first"),
       "\\begin{frame}[plain, shrink=5]{T}\nx\n\\end{frame}\n", "unset the first");
  same(applied(tps, unset_option(tps, frame_options(frames_in(tps).at(0)), "plain"), "unset middle"),
       "\\begin{frame}[t, shrink=5]{T}\nx\n\\end{frame}\n", "unset the middle");

  const std::string tight = "\\begin{frame}[t,plain]{T}\nx\n\\end{frame}\n";
  same(applied(tight, set_option(tight, frame_options(frames_in(tight).at(0)), "squeeze", std::nullopt), "separator"),
       "\\begin{frame}[t,plain,squeeze]{T}\nx\n\\end{frame}\n", "the list's own separator is copied");

  const std::string overlay = "\\begin{frame}<2->{T}\nx\n\\end{frame}\n";
  same(applied(overlay, set_option(overlay, frame_options(frames_in(overlay).at(0)), "plain", std::nullopt),
               "after overlay"),
       "\\begin{frame}<2->[plain]{T}\nx\n\\end{frame}\n", "options go after the frame's overlay");
  const std::string dflt = "\\begin{frame}[<+->]{T}\nx\n\\end{frame}\n";
  same(applied(dflt, set_option(dflt, frame_options(frames_in(dflt).at(0)), "plain", std::nullopt), "after default"),
       "\\begin{frame}[<+->][plain]{T}\nx\n\\end{frame}\n", "and after the default overlay");
  same(applied(none, set_option(none, frame_options(fn), "label", "a,b"), "braced"),
       "\\begin{frame}[label={a,b}]\n  Body\n\\end{frame}\n", "a value with a comma is braced");

  constexpr std::array<std::string_view, 4> align{"t", "c", "b", "s"};
  same(applied(t, set_choice_option(t, frame_options(frames_in(t).at(0)), align, "c"), "choice replace"),
       "\\begin{frame}[c]{T}\nx\n\\end{frame}\n", "a choice replaces the other");
  same(applied(none, set_choice_option(none, frame_options(fn), align, "b"), "choice add"),
       "\\begin{frame}[b]\n  Body\n\\end{frame}\n", "a choice is added");

  refused(unset_option(t, frame_options(frames_in(t).at(0)), "plain"), "unsetting what is not set");

  // Several at once, as one edit (an image's size): what stays keeps its
  // text and order; with nothing left, the brackets go too.
  constexpr std::array<std::string_view, 2> pair{"t", "shrink"};
  same(applied(tps, unset_options(tps, frame_options(frames_in(tps).at(0)), pair), "unset two"),
       "\\begin{frame}[plain]{T}\nx\n\\end{frame}\n", "two unset, the one between kept");
  constexpr std::array<std::string_view, 3> all{"t", "plain", "shrink"};
  same(applied(tps, unset_options(tps, frame_options(frames_in(tps).at(0)), all), "unset all"),
       "\\begin{frame}{T}\nx\n\\end{frame}\n", "all unset: the brackets go");
  constexpr std::array<std::string_view, 1> absent{"squeeze"};
  refused(unset_options(tps, frame_options(frames_in(tps).at(0)), absent), "unsetting none that is set");
  refused(set_option(none, frame_options(fn), "a b", std::nullopt), "a bad key");
  refused(set_option(none, frame_options(fn), "label", "{"), "a value with an unbalanced brace");

  const std::string cls = "\\documentclass{beamer}\n\\begin{document}\n\\end{document}\n";
  const auto list = class_options(cls, read(cls));
  check(list.has_value(), "\\documentclass has an option list place");
  const std::string ratio = applied(cls, set_option(cls, *list, "aspectratio", "169"), "class option");
  same(ratio,
       "\\documentclass[aspectratio=169]{beamer}\n\\begin{document}\n"
       "\\end{document}\n",
       "class option");
  constexpr std::array<std::string_view, 4> sizes{"10pt", "11pt", "12pt", "14pt"};
  same(applied(ratio, set_choice_option(ratio, *class_options(ratio, read(ratio)), sizes, "11pt"), "class choice"),
       "\\documentclass[aspectratio=169, 11pt]{beamer}\n\\begin{document}\n"
       "\\end{document}\n",
       "class choice");

  const std::string img = "\\begin{frame}\n  \\includegraphics{a.pdf}\n\\end{frame}\n";
  const FrameView fi = frames_in(img).at(0);
  same(applied(img, set_option(img, *block_options(img, block_at(fi, "1")), "width", "3cm"), "image"),
       "\\begin{frame}\n  \\includegraphics[width=3cm]{a.pdf}\n\\end{frame}\n", "image options");
  const std::string img2 = "\\begin{frame}\n  \\includegraphics<2>{a.pdf}\n\\end{frame}\n";
  const FrameView fi2 = frames_in(img2).at(0);
  same(applied(img2, set_option(img2, *block_options(img2, block_at(fi2, "1")), "width", "3cm"), "image after overlay"),
       "\\begin{frame}\n  \\includegraphics<2>[width=3cm]{a.pdf}\n\\end{frame}\n", "image options after the overlay");
  const std::string cols = "\\begin{frame}\n\\begin{columns}\n\\column{.5\\textwidth}a\n"
                           "\\end{columns}\n\\end{frame}\n";
  const FrameView fcol = frames_in(cols).at(0);
  same(applied(cols, set_option(cols, *block_options(cols, block_at(fcol, "1")), "t", std::nullopt), "columns"),
       "\\begin{frame}\n\\begin{columns}[t]\n\\column{.5\\textwidth}a\n"
       "\\end{columns}\n\\end{frame}\n",
       "columns options");
}

const std::string wrapped = "\\begin{frame}\n"
                            "\t\\begin{itemize}\n"
                            "\t\t\\uncover<2->{\\item one}\n"
                            "\t\t\n"
                            "\t\t\\uncover<3->{\\item two}\n"
                            "\t\\end{itemize}\n"
                            "\\end{frame}\n";
const std::string plain_list = "\\begin{frame}\n"
                               "  \\begin{itemize}\n"
                               "    \\item a\n"
                               "    \\item b\n"
                               "    \\item c\n"
                               "  \\end{itemize}\n"
                               "\\end{frame}\n";

void test_items()
{
  const FrameView fw = frames_in(wrapped).at(0);
  const Block& lw = block_at(fw, "1");
  same(applied(wrapped, insert_item(wrapped, fw, lw, 2, "three"), "end"),
       "\\begin{frame}\n\t\\begin{itemize}\n\t\t\\uncover<2->{\\item one}\n\t\t\n"
       "\t\t\\uncover<3->{\\item two}\n\t\t\n\t\t\\uncover<3->{\\item three}\n"
       "\t\\end{itemize}\n\\end{frame}\n",
       "a new last item copies the wrapper, its slides and the blank line");
  same(applied(wrapped, insert_item(wrapped, fw, lw, 2, "three", "4-"), "spec"),
       "\\begin{frame}\n\t\\begin{itemize}\n\t\t\\uncover<2->{\\item one}\n\t\t\n"
       "\t\t\\uncover<3->{\\item two}\n\t\t\n\t\t\\uncover<4->{\\item three}\n"
       "\t\\end{itemize}\n\\end{frame}\n",
       "with its own slides");
  same(applied(wrapped, insert_item(wrapped, fw, lw, 0, "zero"), "first"),
       "\\begin{frame}\n\t\\begin{itemize}\n\t\t\\uncover<2->{\\item zero}\n\t\t\n"
       "\t\t\\uncover<2->{\\item one}\n\t\t\n\t\t\\uncover<3->{\\item two}\n"
       "\t\\end{itemize}\n\\end{frame}\n",
       "a new first item");
  same(applied(wrapped, delete_item(wrapped, fw, lw, 0), "delete first"),
       "\\begin{frame}\n\t\\begin{itemize}\n\t\t\\uncover<3->{\\item two}\n"
       "\t\\end{itemize}\n\\end{frame}\n",
       "deleting the first item takes the blank line after it");
  same(applied(wrapped, delete_item(wrapped, fw, lw, 1), "delete last"),
       "\\begin{frame}\n\t\\begin{itemize}\n\t\t\\uncover<2->{\\item one}\n"
       "\t\\end{itemize}\n\\end{frame}\n",
       "deleting the last item takes the blank line before it");
  same(applied(wrapped, move_item(wrapped, fw, lw, 0, 2), "move wrapped"),
       "\\begin{frame}\n\t\\begin{itemize}\n\t\t\\uncover<3->{\\item two}\n\t\t\n"
       "\t\t\\uncover<2->{\\item one}\n\t\\end{itemize}\n\\end{frame}\n",
       "moving keeps the item's own wrapper");

  const FrameView fp = frames_in(plain_list).at(0);
  const Block& lp = block_at(fp, "1");
  same(applied(plain_list, insert_item(plain_list, fp, lp, 1, "x"), "middle"),
       "\\begin{frame}\n  \\begin{itemize}\n    \\item a\n    \\item x\n"
       "    \\item b\n    \\item c\n  \\end{itemize}\n\\end{frame}\n",
       "a plain item in the middle");
  same(applied(plain_list, delete_item(plain_list, fp, lp, 1), "delete middle"),
       "\\begin{frame}\n  \\begin{itemize}\n    \\item a\n    \\item c\n"
       "  \\end{itemize}\n\\end{frame}\n",
       "delete the middle item");
  same(applied(plain_list, move_item(plain_list, fp, lp, 0, 3), "to end"),
       "\\begin{frame}\n  \\begin{itemize}\n    \\item b\n    \\item c\n"
       "    \\item a\n  \\end{itemize}\n\\end{frame}\n",
       "move the first item to the end");
  same(applied(plain_list, move_item(plain_list, fp, lp, 2, 0), "to start"),
       "\\begin{frame}\n  \\begin{itemize}\n    \\item c\n    \\item a\n"
       "    \\item b\n  \\end{itemize}\n\\end{frame}\n",
       "move the last item to the start");
  refused(move_item(plain_list, fp, lp, 1, 1), "a move to where it is");
  refused(move_item(plain_list, fp, lp, 1, 2), "a move to just after itself");
  refused(insert_item(plain_list, fp, lp, 4, "x"), "an index past the end");
  refused(insert_item(plain_list, fp, lp, 0, "a \\item b"), "text that makes two items");

  const std::string empty = "\\begin{frame}\n  \\begin{itemize}\n  \\end{itemize}\n\\end{frame}\n";
  const FrameView fe = frames_in(empty).at(0);
  same(applied(empty, insert_item(empty, fe, block_at(fe, "1"), 0, "x"), "empty"),
       "\\begin{frame}\n  \\begin{itemize}\n    \\item x\n  \\end{itemize}\n"
       "\\end{frame}\n",
       "the first item of an empty list");

  const std::string marked = "\\begin{frame}\n  \\begin{itemize}\n    \\item<2-> a\n    \\item<3-> b\n"
                             "  \\end{itemize}\n\\end{frame}\n";
  const FrameView fm = frames_in(marked).at(0);
  check(applied(marked, insert_item(marked, fm, block_at(fm, "1"), 2, "x"), "on item")
          .contains("    \\item<3-> b\n    \\item<3-> x\n"),
        "\\item<…> items get \\item<…>");

  const std::string inline_list = "\\begin{frame}\\begin{itemize}\\item a\\item b\\end{itemize}\\end{frame}\n";
  const FrameView fl = frames_in(inline_list).at(0);
  same(applied(inline_list, insert_item(inline_list, fl, block_at(fl, "1"), 2, "x"), "inline"),
       "\\begin{frame}\\begin{itemize}\\item a\\item b \\item x\\end{itemize}"
       "\\end{frame}\n",
       "items on one line stay on one line");
}

/// Blocks of every kind moved among their siblings: the space between
/// them stays, their texts change places.
void test_block_kinds_move()
{
  const std::string kinds = "\\begin{frame}{Kinds}\n"
                            "  First paragraph.\n\n"
                            "  \\[ x^2 \\]\n\n"
                            "  \\begin{tabular}{cc} a & b \\end{tabular}\n\n"
                            "  \\begin{tikzpicture}\\draw (0,0) -- (1,1);\\end{tikzpicture}\n\n"
                            "  \\begin{block}{Title}\n"
                            "    Inside one.\n\n"
                            "    Inside two.\n"
                            "  \\end{block}\n"
                            "\\end{frame}\n";
  const FrameView f = frames_in(kinds).at(0);
  check(f.blocks.size() == 5 && f.blocks[0].kind == BlockKind::text && f.blocks[1].kind == BlockKind::math &&
          f.blocks[2].kind == BlockKind::table && f.blocks[4].kind == BlockKind::block,
        "a paragraph, an equation, a table, a picture and a block");
  check(!keeps_its_place(f.blocks[3]), "a picture moves");
  same(applied(kinds, move_block(kinds, f, nullptr, 0, 2), "paragraph down"),
       "\\begin{frame}{Kinds}\n  \\[ x^2 \\]\n\n  First paragraph.\n\n"
       "  \\begin{tabular}{cc} a & b \\end{tabular}\n\n"
       "  \\begin{tikzpicture}\\draw (0,0) -- (1,1);\\end{tikzpicture}\n\n"
       "  \\begin{block}{Title}\n    Inside one.\n\n    Inside two.\n  \\end{block}\n\\end{frame}\n",
       "a paragraph past an equation");
  same(applied(kinds, move_block(kinds, f, nullptr, 3, 0), "picture to the top"),
       "\\begin{frame}{Kinds}\n  \\begin{tikzpicture}\\draw (0,0) -- (1,1);\\end{tikzpicture}\n\n"
       "  First paragraph.\n\n  \\[ x^2 \\]\n\n"
       "  \\begin{tabular}{cc} a & b \\end{tabular}\n\n"
       "  \\begin{block}{Title}\n    Inside one.\n\n    Inside two.\n  \\end{block}\n\\end{frame}\n",
       "a picture to the top");
  same(applied(kinds, move_block(kinds, f, nullptr, 4, 2), "block up"),
       "\\begin{frame}{Kinds}\n  First paragraph.\n\n  \\[ x^2 \\]\n\n"
       "  \\begin{block}{Title}\n    Inside one.\n\n    Inside two.\n  \\end{block}\n\n"
       "  \\begin{tabular}{cc} a & b \\end{tabular}\n\n"
       "  \\begin{tikzpicture}\\draw (0,0) -- (1,1);\\end{tikzpicture}\n\\end{frame}\n",
       "a block past a picture and a table");
  same(applied(kinds, move_block(kinds, f, &block_at(f, "5"), 1, 0), "inside a block"),
       "\\begin{frame}{Kinds}\n  First paragraph.\n\n  \\[ x^2 \\]\n\n"
       "  \\begin{tabular}{cc} a & b \\end{tabular}\n\n"
       "  \\begin{tikzpicture}\\draw (0,0) -- (1,1);\\end{tikzpicture}\n\n"
       "  \\begin{block}{Title}\n    Inside two.\n\n    Inside one.\n  \\end{block}\n\\end{frame}\n",
       "paragraphs inside a block");
  refused(move_block(kinds, f, nullptr, 1, 1), "a block moved to where it is");
  refused(move_block(kinds, f, nullptr, 1, 2), "a block moved to just after itself");
  refused(move_block(kinds, f, nullptr, 5, 0), "a block past the last");
  refused(move_block(kinds, f, nullptr, 0, 6), "a place past the end");

  const std::string columns = "\\begin{frame}\n"
                              "  \\begin{columns}\n"
                              "    \\begin{column}{0.5\\textwidth}\n"
                              "      Left.\n\n"
                              "      \\[ y \\]\n"
                              "    \\end{column}\n"
                              "    \\begin{column}{0.5\\textwidth}\n"
                              "      Right.\n"
                              "    \\end{column}\n"
                              "  \\end{columns}\n"
                              "\\end{frame}\n";
  const FrameView fc = frames_in(columns).at(0);
  same(applied(columns, move_block(columns, fc, &block_at(fc, "1"), 0, 2), "columns"),
       "\\begin{frame}\n  \\begin{columns}\n"
       "    \\begin{column}{0.5\\textwidth}\n      Right.\n    \\end{column}\n"
       "    \\begin{column}{0.5\\textwidth}\n      Left.\n\n      \\[ y \\]\n    \\end{column}\n"
       "  \\end{columns}\n\\end{frame}\n",
       "a column past the other");
  same(applied(columns, move_block(columns, fc, &block_at(fc, "1.1"), 1, 0), "in a column"),
       "\\begin{frame}\n  \\begin{columns}\n"
       "    \\begin{column}{0.5\\textwidth}\n      \\[ y \\]\n\n      Left.\n    \\end{column}\n"
       "    \\begin{column}{0.5\\textwidth}\n      Right.\n    \\end{column}\n"
       "  \\end{columns}\n\\end{frame}\n",
       "an equation up inside a column");
  refused(move_block(columns, fc, &block_at(fc, "1.1"), 0, 1), "a column's first block to where it is");
}

/// Blocks that keep their places, pauses passed, and paragraphs that
/// would come together kept apart.
void test_block_places()
{
  const std::string paragraphs = "\\begin{frame}\n"
                                 "  Text one.\n"
                                 "  \\begin{itemize}\n"
                                 "    \\item a\n"
                                 "  \\end{itemize}\n"
                                 "  Text two.\n"
                                 "\\end{frame}\n";
  const FrameView fp = frames_in(paragraphs).at(0);
  same(applied(paragraphs, move_block(paragraphs, fp, nullptr, 1, 3), "list to the end"),
       "\\begin{frame}\n  Text one.\n\n  Text two.\n"
       "  \\begin{itemize}\n    \\item a\n  \\end{itemize}\n\\end{frame}\n",
       "two paragraphs brought together get a blank line between them");
  refused(move_block(paragraphs, fp, &block_at(fp, "2"), 0, 1), "a list's item through move_block");

  const std::string contents = "\\begin{frame}\n"
                               "  A para.\n\n"
                               "  \\tableofcontents\n\n"
                               "  B para.\n"
                               "\\end{frame}\n";
  const FrameView ft = frames_in(contents).at(0);
  check(ft.blocks.size() == 3 && keeps_its_place(ft.blocks[1]), "a table of contents keeps its place");
  same(applied(contents, move_block(contents, ft, nullptr, 0, 3), "past contents"),
       "\\begin{frame}\n  B para.\n\n  \\tableofcontents\n\n  A para.\n\\end{frame}\n",
       "a paragraph past the table of contents, which stays");
  refused(move_block(contents, ft, nullptr, 1, 0), "the table of contents moved");

  const std::string paused = "\\begin{frame}\n"
                             "  A para.\n"
                             "  \\pause\n"
                             "  B para.\n"
                             "\\end{frame}\n";
  const FrameView fs = frames_in(paused).at(0);
  check(fs.blocks.size() == 3 && fs.blocks[1].kind == BlockKind::pause, "a pause between paragraphs");
  same(applied(paused, move_block(paused, fs, nullptr, 0, 2), "past a pause"),
       "\\begin{frame}\n  \\pause\n  A para.\n\n  B para.\n\\end{frame}\n",
       "a paragraph moved past a pause shows on the next step");

  const std::string touching = "\\begin{frame} \\begin{itemize}\\item a\\end{itemize}\\pause c \\end{frame}\n";
  const FrameView fo = frames_in(touching).at(0);
  same(applied(touching, move_block(touching, fo, nullptr, 0, 3), "touching"),
       "\\begin{frame} \\pause c \\begin{itemize}\\item a\\end{itemize} \\end{frame}\n",
       "a space keeps \\pause from running into the word after it");
}

void test_overlays()
{
  const FrameView fw = frames_in(wrapped).at(0);
  const Block& one = block_at(fw, "1.1");
  same(applied(wrapped, set_overlay(wrapped, fw, one, "4-"), "change"),
       "\\begin{frame}\n\t\\begin{itemize}\n\t\t\\uncover<4->{\\item one}\n\t\t\n"
       "\t\t\\uncover<3->{\\item two}\n\t\\end{itemize}\n\\end{frame}\n",
       "a wrapper's slides change in place");
  same(applied(wrapped, set_overlay(wrapped, fw, one, std::nullopt), "remove"),
       "\\begin{frame}\n\t\\begin{itemize}\n\t\t\\item one\n\t\t\n"
       "\t\t\\uncover<3->{\\item two}\n\t\\end{itemize}\n\\end{frame}\n",
       "removing the wrapper leaves the item");

  const FrameView fp = frames_in(plain_list).at(0);
  check(applied(plain_list, set_overlay(plain_list, fp, block_at(fp, "1.1"), "2-"), "add wrapper")
          .contains("    \\uncover<2->{\\item a}\n"),
        "added as a wrapper by default");
  check(
    applied(plain_list,
            set_overlay(plain_list, fp, block_at(fp, "1.1"), "2-", OverlayStyle{OverlayForm::on_command, "uncover"}),
            "add on item")
      .contains("    \\item<2-> a\n"),
    "or on the item");
  check(sibling_style(wrapped, block_at(fw, "1").children).form == OverlayForm::wrapper,
        "the siblings' style is found");

  const std::string dflt = "\\begin{frame}\n  \\begin{itemize}[<+->]\n    \\item a\n    \\item b\n"
                           "  \\end{itemize}\n\\end{frame}\n";
  const FrameView fd = frames_in(dflt).at(0);
  refused(set_overlay(dflt, fd, block_at(fd, "1.1"), std::nullopt), "removing an inherited overlay");
  check(applied(dflt, set_overlay(dflt, fd, block_at(fd, "1.1"), "3"), "own").contains("    \\item<3> a\n"),
        "an item in a <+-> list gets its own");

  const std::string blk = "\\begin{frame}\n  \\begin{block}{T}\n    x\n  \\end{block}\n\\end{frame}\n";
  const FrameView fb = frames_in(blk).at(0);
  const std::string with = applied(
    blk, set_overlay(blk, fb, block_at(fb, "1"), "2-", OverlayStyle{OverlayForm::on_command, "uncover"}), "block");
  same(with,
       "\\begin{frame}\n  \\begin{block}<2->{T}\n    x\n  \\end{block}\n"
       "\\end{frame}\n",
       "on the environment");
  const FrameView fbw = frames_in(with).at(0);
  same(applied(with, set_overlay(with, fbw, block_at(fbw, "1"), std::nullopt), "block remove"), blk,
       "and removed again");

  const std::string para = "\\begin{frame}\n  Hello\n\\end{frame}\n";
  const FrameView fpa = frames_in(para).at(0);
  const std::string wrapped_para = applied(para, set_overlay(para, fpa, block_at(fpa, "1"), "2"), "paragraph");
  same(wrapped_para, "\\begin{frame}\n  \\uncover<2>{Hello}\n\\end{frame}\n", "a paragraph is wrapped");
  const FrameView fwp = frames_in(wrapped_para).at(0);
  same(applied(wrapped_para, set_overlay(wrapped_para, fwp, block_at(fwp, "1"), std::nullopt), "unwrap"), para,
       "and unwrapped");

  const std::string img = "\\begin{frame}\n  \\includegraphics{a}\n\\end{frame}\n";
  const FrameView fi = frames_in(img).at(0);
  check(applied(img, set_overlay(img, fi, block_at(fi, "1"), "2", OverlayStyle{OverlayForm::on_command, "uncover"}),
                "image")
          .contains("\\includegraphics<2>{a}"),
        "an image takes it on the command");
  refused(set_overlay(img, fi, block_at(fi, "1"), "2>"), "a bad specification");
  refused(set_overlay(img, fi, block_at(fi, "1"), std::nullopt), "removing an overlay that is not there");
}

/// Paste Frame After: the copied frames after the frame, in its file's
/// line endings; a file of one frame with no final line end included.
void test_paste_frames()
{
  const std::string copied = "\\begin{frame}{B}\n  y\n\\end{frame}\n";
  const std::string one = "\\begin{frame}{A}\n  x\n\\end{frame}\n";
  same(applied(one, paste_frames(one, frames_in(one).at(0), copied), "paste after"),
       "\\begin{frame}{A}\n  x\n\\end{frame}\n\\begin{frame}{B}\n  y\n\\end{frame}\n", "pasted after the frame");
  const std::string unended = "\\begin{frame}{A}\n  x\n\\end{frame}";
  same(applied(unended, paste_frames(unended, frames_in(unended).at(0), copied), "paste, no final line end"),
       "\\begin{frame}{A}\n  x\n\\end{frame}\n\\begin{frame}{B}\n  y\n\\end{frame}\n",
       "a file of one frame with no final line end: a line end, then the frame");
  const std::string shared = "Text \\begin{frame}{A}\n  x\n\\end{frame}\n";
  refused(paste_frames(shared, frames_in(shared).at(0), copied), "a frame sharing its first line");
  const std::string after = "\\begin{frame}{A}\n  x\n\\end{frame} Text\n";
  refused(paste_frames(after, frames_in(after).at(0), copied), "a frame sharing its last line");
  refused(paste_frames(one, frames_in(one).at(0), "\\frametitle{B}\n"), "text that is not a frame");
}

void test_frames()
{
  const std::string three = "\\begin{document}\n\n"
                            "\\begin{frame}{A}\nx\n\\end{frame}\n\n"
                            "\\begin{frame}{B}\ny\n\\end{frame}\n\n"
                            "\\begin{frame}{C}\nz\n\\end{frame}\n\n"
                            "\\end{document}\n";
  const std::vector<FrameView> fs3 = frames_in(three);
  same(applied(three, delete_frame(three, fs3.at(1)), "delete"),
       "\\begin{document}\n\n\\begin{frame}{A}\nx\n\\end{frame}\n\n"
       "\\begin{frame}{C}\nz\n\\end{frame}\n\n\\end{document}\n",
       "a deleted frame takes one blank line with it");
  same(applied(three, duplicate_frame(three, fs3.at(0)), "duplicate"),
       "\\begin{document}\n\n\\begin{frame}{A}\nx\n\\end{frame}\n\n"
       "\\begin{frame}{A}\nx\n\\end{frame}\n\n"
       "\\begin{frame}{B}\ny\n\\end{frame}\n\n"
       "\\begin{frame}{C}\nz\n\\end{frame}\n\n\\end{document}\n",
       "a copy follows, spaced like the original");

  MemoryDeck one{{{"/mem/deck.tex", three}}, "/mem/deck.tex"};
  {
    const Deck d = one.load();
    const auto change = move_frame(d, outline(d), 0, 3);
    check(change.has_value() && change->size() == 1, "move within a file");
    deck::Files files = one.files;
    deck::History h;
    check(change && h.perform(files, *change).has_value(), "applies");
    same(files["/mem/deck.tex"],
         "\\begin{document}\n\n\\begin{frame}{B}\ny\n\\end{frame}\n\n"
         "\\begin{frame}{C}\nz\n\\end{frame}\n\n"
         "\\begin{frame}{A}\nx\n\\end{frame}\n\n\\end{document}\n",
         "first frame to the end");
    check(h.undo(files) && files == one.files, "undone");
    const auto back = move_frame(d, outline(d), 2, 0);
    check(back && h.perform(files, *back).has_value(), "last to first applies");
    same(files["/mem/deck.tex"],
         "\\begin{document}\n\n\\begin{frame}{C}\nz\n\\end{frame}\n\n"
         "\\begin{frame}{A}\nx\n\\end{frame}\n\n"
         "\\begin{frame}{B}\ny\n\\end{frame}\n\n\\end{document}\n",
         "last frame to the start");
    check(!move_frame(d, outline(d), 1, 2).has_value(), "a move to nowhere");
  }

  // One frame per file, included from the root: moves reorder the includes.
  MemoryDeck split{{{"/mem/root.tex", "\\documentclass{beamer}\n\\begin{document}\n% one\n\\input{f1}\n"
                                      "% two\n\\input{f2}\n% three\n\\input{f3}\n\\end{document}\n"},
                    {"/mem/f1.tex", "\\begin{frame}{One}\na\n\\end{frame}\n"},
                    {"/mem/f2.tex", "\\begin{frame}{Two}\nb\n\\end{frame}\n"},
                    {"/mem/f3.tex", "\\begin{frame}{Three}\nc\n\\end{frame}\n"}},
                   "/mem/root.tex"};
  {
    const Deck d = split.load();
    check(titles(d) == std::vector<std::string>{"One", "Two", "Three"}, "three frames from three files");
    const auto change = move_frame(d, outline(d), 0, 3);
    check(change && change->size() == 1 && change->front().file == "/mem/root.tex", "only the root changes");
    deck::Files files = split.files;
    deck::History h;
    check(change && h.perform(files, *change).has_value(), "applies");
    same(files["/mem/root.tex"],
         "\\documentclass{beamer}\n\\begin{document}\n% two\n\\input{f2}\n"
         "% three\n\\input{f3}\n% one\n\\input{f1}\n\\end{document}\n",
         "the include moves with the comment above it");
    const MemoryDeck moved{files, split.root};
    check(titles(moved.load()) == std::vector<std::string>{"Two", "Three", "One"}, "the deck reads in the new order");

    const auto removed = remove_frame(d, outline(d), 1);
    check(removed && removed->front().file == "/mem/root.tex", "removing a file's only frame edits the root");
    deck::Files after_remove = split.files;
    check(removed && deck::apply(after_remove, *removed).has_value(), "applies");
    same(after_remove["/mem/root.tex"],
         "\\documentclass{beamer}\n\\begin{document}\n% one\n\\input{f1}\n"
         "% three\n\\input{f3}\n\\end{document}\n",
         "the include and its comment go; the file stays");
    check(after_remove["/mem/f2.tex"] == split.files.at("/mem/f2.tex"), "the frame file is untouched");
  }

  // A frame moving from one file into another.
  MemoryDeck across{{{"/mem/root.tex", "\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{R}\nr\n"
                                       "\\end{frame}\n\\input{part}\n\\end{document}\n"},
                     {"/mem/part.tex", "\\begin{frame}{P1}\np\n\\end{frame}\n\\begin{frame}{P2}\nq\n"
                                       "\\end{frame}\n"}},
                    "/mem/root.tex"};
  {
    const Deck d = across.load();
    const auto change = move_frame(d, outline(d), 0, 2);
    check(change && change->size() == 2, "two files change");
    deck::Files files = across.files;
    deck::History h;
    check(change && h.perform(files, *change).has_value(), "applies");
    check(titles(MemoryDeck{files, across.root}.load()) == std::vector<std::string>{"P1", "R", "P2"},
          "the frame now sits between the other two");
    check(h.undo(files) && files == across.files, "one undo restores both files");
  }
}

/// `change` made to `d`'s files: the files after it, checked to undo to
/// the bytes before.
deck::Files sectioned(const MemoryDeck& d, const DeckEdit& change, std::string_view label)
{
  check(change.has_value(), std::format("{}: {}", label, change ? std::string{"made"} : change.error()));
  deck::Files files = d.files;
  deck::History h;
  if (!change || !h.perform(files, *change).has_value())
  {
    check(false, std::format("{}: applies", label));
    return files;
  }
  for (const auto& [path, bytes] : files)
    deck::test::lossless(bytes, label);
  deck::Files back = files;
  check(h.undo(back) && back == d.files, std::format("{}: undo restores the bytes", label));
  return files;
}

/// A new section's edit, or why there is none, as a `DeckEdit`.
DeckEdit edit_of(const std::expected<SectionEdit, std::string>& made)
{
  if (!made)
    return std::unexpected(made.error());
  return made->change;
}

std::vector<std::string> section_titles(const Deck& d)
{
  std::vector<std::string> out;
  for (const OutlineEntry& e : outline(d).entries)
    if (e.kind == OutlineKind::section)
      out.push_back(std::format("{}:{}", e.command, e.title ? deck::text(*e.title, e.bytes) : ""));
  return out;
}

void test_sections_one_file()
{
  const std::string bytes = "\\documentclass{beamer}\n\\begin{document}\n\n"
                            "\\begin{frame}{A}\nx\n\\end{frame}\n\n"
                            "\\begin{frame}{B}\ny\n\\end{frame}\n\n\\end{document}\n";
  const MemoryDeck one{{{"/mem/deck.tex", bytes}}, "/mem/deck.tex"};
  const Deck d = one.load();
  const Outline o = outline(d);
  const auto made = insert_section(d, o, 1, 1, "Middle");
  check(made && made->section == 0, "one file: section 1");
  const deck::Files after = sectioned(one, edit_of(made), "section");
  same(after.at("/mem/deck.tex"),
       "\\documentclass{beamer}\n\\begin{document}\n\n\\begin{frame}{A}\nx\n\\end{frame}\n\n"
       "\\section{Middle}\n\n\\begin{frame}{B}\ny\n\\end{frame}\n\n\\end{document}\n",
       "a \\section line before the frame, a blank line after it");
  same(sectioned(one, edit_of(insert_section(d, o, 0, 2, "Start")), "subsection").at("/mem/deck.tex"),
       "\\documentclass{beamer}\n\\begin{document}\n\n\\subsection{Start}\n\n\\begin{frame}{A}\nx\n\\end{frame}\n\n"
       "\\begin{frame}{B}\ny\n\\end{frame}\n\n\\end{document}\n",
       "a \\subsection line likewise");

  const MemoryDeck with{after, one.root};
  const Deck w = with.load();
  const Outline wo = outline(w);
  check(section_titles(w) == std::vector<std::string>{"section:Middle"}, "read back as a section");
  same(sectioned(with, rename_section(w, wo, 0, "Results"), "rename").at("/mem/deck.tex"),
       std::string{after.at("/mem/deck.tex")}.replace(after.at("/mem/deck.tex").find("Middle"), 6, "Results"),
       "renamed: only its title changes");
  same(sectioned(with, remove_section(w, wo, 0), "remove").at("/mem/deck.tex"), bytes,
       "removed: its line and the blank line after it go");

  check(!insert_section(d, o, 1, 1, "50% done").has_value(), "a title with % is refused");
  check(!insert_section(d, o, 1, 1, "").has_value(), "an empty title is refused");
  check(!insert_section(d, o, 1, 3, "Deep").has_value(), "a subsubsection is not offered");
  check(!insert_section(d, o, 2, 1, "Past").has_value(), "no frame 3 to go before");
  check(!rename_section(w, wo, 0, "").has_value() && !rename_section(w, wo, 0, "x}").has_value(),
        "an empty or unbalanced title is refused");
  check(!rename_section(w, wo, 1, "x").has_value() && !remove_section(w, wo, 1).has_value(), "no section 2");
}

/// An include of `name` in `folder`, written in `style`.
std::string include_line(std::string_view style, std::string_view folder, std::string_view name)
{
  return style == "input" ? std::format("\\input{{{}/{}}}\n", folder, name)
                          : std::format("\\import{{{}/}}{{{}}}\n", folder, name);
}

void test_sections_frame_files()
{
  for (const std::string_view style : {"input", "import"})
  {
    const auto include = [&](std::string_view name) { return include_line(style, "frames", name); };
    const std::string root = "\\documentclass{beamer}\n\\usepackage{import}\n\\begin{document}\n" + include("01-a") +
                             "% the second\n" + include("02-b") + "\\end{document}\n";
    const MemoryDeck split{{{"/mem/main.tex", root},
                            {"/mem/frames/01-a.tex", "\\begin{frame}{A}\nx\n\\end{frame}\n"},
                            {"/mem/frames/02-b.tex", "% B\n\n\\begin{frame}{B}\ny\n\\end{frame}\n"}},
                           "/mem/main.tex"};
    const Deck d = split.load();
    const Outline o = outline(d);
    const std::string label = std::format("a file per frame, \\{}", style);
    const auto made = insert_section(d, o, 1, 1, "Two");
    check(made && made->section == 0 && made->change.size() == 1, label + ": section 1, one file");
    const deck::Files after = sectioned(split, edit_of(made), label);
    same(after.at("/mem/main.tex"),
         "\\documentclass{beamer}\n\\usepackage{import}\n\\begin{document}\n" + include("01-a") + "\\section{Two}\n" +
           "% the second\n" + include("02-b") + "\\end{document}\n",
         label + ": the \\section line in the root, before the frame's include and its comment");
    const auto sub = insert_section(d, o, 1, 2, "Part");
    const deck::Files sub_after = sectioned(split, edit_of(sub), label + " subsection");
    same(sub_after.at("/mem/main.tex"),
         "\\documentclass{beamer}\n\\usepackage{import}\n\\begin{document}\n" + include("01-a") +
           "\\subsection{Part}\n% the second\n" + include("02-b") + "\\end{document}\n",
         label + ": a subsection likewise, past the comment at the top of the frame's file");
    check(sub_after.at("/mem/frames/02-b.tex") == split.files.at("/mem/frames/02-b.tex"),
          label + ": the frame's file untouched");
  }
}

/// A deck of a file per section, its includes written in `style`; the
/// first section has two frames.
MemoryDeck section_files(std::string_view style)
{
  return MemoryDeck{{{"/mem/main.tex", "\\documentclass{beamer}\n\\usepackage{import}\n\\begin{document}\n" +
                                         include_line(style, "sections", "01-intro") +
                                         include_line(style, "sections", "02-end") + "\\end{document}\n"},
                     {"/mem/sections/01-intro.tex", "\\section{Intro}\n\n\\begin{frame}{A}\nx\n\\end{frame}\n\n"
                                                    "\\begin{frame}{A2}\nz\n\\end{frame}\n"},
                     {"/mem/sections/02-end.tex", "\\section{End}\n\n\\begin{frame}{B}\ny\n\\end{frame}\n"}},
                    "/mem/main.tex"};
}

/// New sections in a deck of a file per section: before a section file's
/// first frame, in the root before its include.
void test_section_file_first(const MemoryDeck& deck, std::string_view style, const std::string& label)
{
  const Deck d = deck.load();
  const Outline o = outline(d);
  const auto first = insert_section(d, o, 0, 1, "Results");
  check(first && first->section == 0 && first->change.size() == 1 && first->change.front().file == "/mem/main.tex",
        label + ": before the first frame, section 1, in the root");
  const deck::Files after = sectioned(deck, edit_of(first), label + " first");
  check(after.at("/mem/main.tex")
          .contains("\\begin{document}\n\\section{Results}\n" + include_line(style, "sections", "01-intro")),
        label + ": the \\section line before the section file's include");
  const auto later = insert_section(d, o, 2, 1, "Later");
  check(later && later->section == 1, label + ": before the second file's frame, section 2");
  const deck::Files later_after = sectioned(deck, edit_of(later), label + " later");
  const Deck read_back = MemoryDeck{later_after, deck.root}.load();
  check(later_after.at("/mem/main.tex")
            .contains(include_line(style, "sections", "01-intro") + "\\section{Later}\n" +
                      include_line(style, "sections", "02-end")) &&
          titles(read_back) == std::vector<std::string>{"A", "A2", "B"} &&
          section_titles(read_back) == std::vector<std::string>{"section:Intro", "section:Later", "section:End"},
        label + ": read back between the two section files, no frame added");
}

/// New sections further down a section file, and a section file's
/// section removed, its frames staying.
void test_section_file_within(const MemoryDeck& deck, const std::string& label)
{
  const Deck d = deck.load();
  const Outline o = outline(d);
  const auto mid = insert_section(d, o, 1, 1, "Middle");
  check(mid && mid->section == 1, label + ": mid-file, section 2");
  same(sectioned(deck, edit_of(mid), label + " mid").at("/mem/sections/01-intro.tex"),
       "\\section{Intro}\n\n\\begin{frame}{A}\nx\n\\end{frame}\n\n\\section{Middle}\n\n"
       "\\begin{frame}{A2}\nz\n\\end{frame}\n",
       label + ": a frame further down: the line in its file, before it");
  const auto sub = insert_section(d, o, 0, 2, "Detail");
  check(sub && sub->section == 1, label + ": a subsection after the section, section 2");
  same(sectioned(deck, edit_of(sub), label + " subsection").at("/mem/sections/01-intro.tex"),
       "\\section{Intro}\n\n\\subsection{Detail}\n\n\\begin{frame}{A}\nx\n\\end{frame}\n\n"
       "\\begin{frame}{A2}\nz\n\\end{frame}\n",
       label + ": a subsection right after the section file's \\section");
  const deck::Files removed = sectioned(deck, remove_section(d, o, 1), label + " remove");
  const Deck read_back = MemoryDeck{removed, deck.root}.load();
  check(removed.at("/mem/main.tex") == deck.files.at("/mem/main.tex") &&
          removed.at("/mem/sections/02-end.tex") == "\n\\begin{frame}{B}\ny\n\\end{frame}\n" &&
          titles(read_back) == std::vector<std::string>{"A", "A2", "B"} &&
          section_titles(read_back) == std::vector<std::string>{"section:Intro"},
        label + ": removing a section file's section takes only its line; its frame stays, in the section before");
}

void test_sections_section_files()
{
  for (const std::string_view style : {"input", "import"})
  {
    const MemoryDeck deck = section_files(style);
    const std::string label = std::format("a file per section, \\{}", style);
    test_section_file_first(deck, style, label);
    test_section_file_within(deck, label);
  }
}

/// Up past every file with only comments and sectioning commands above
/// the frame or the include: a part file of frame files.
void test_sections_nested()
{
  const MemoryDeck deck{{{"/mem/main.tex", "\\documentclass{beamer}\n\\begin{document}\n\\input{parts/one}\n"
                                           "\\end{document}\n"},
                         {"/mem/parts/one.tex", "% Part one\n\\part{One}\n\n\\input{frames/a}\n\\input{frames/b}\n"},
                         {"/mem/frames/a.tex", "\\begin{frame}{A}\nx\n\\end{frame}\n"},
                         {"/mem/frames/b.tex", "\\begin{frame}{B}\ny\n\\end{frame}\n"}},
                        "/mem/main.tex"};
  const Deck d = deck.load();
  const Outline o = outline(d);
  const auto top = insert_section(d, o, 0, 1, "Top");
  check(top && top->section == 0, "nested: section 1, before the part");
  check(sectioned(deck, edit_of(top), "nested section")
          .at("/mem/main.tex")
          .contains("\\begin{document}\n\\section{Top}\n\\input{parts/one}\n"),
        "nested: up to the root, past the part file's comment and \\part");
  const auto sub = insert_section(d, o, 0, 2, "Sub");
  check(sub && sub->section == 1, "nested: a subsection after the part");
  same(sectioned(deck, edit_of(sub), "nested subsection").at("/mem/parts/one.tex"),
       "% Part one\n\\part{One}\n\n\\subsection{Sub}\n\\input{frames/a}\n\\input{frames/b}\n",
       "nested: a subsection up one file only, the \\part above it");
  same(sectioned(deck, edit_of(insert_section(d, o, 1, 1, "Second")), "nested second").at("/mem/parts/one.tex"),
       "% Part one\n\\part{One}\n\n\\input{frames/a}\n\\section{Second}\n\\input{frames/b}\n",
       "nested: the second frame's file, an include above its own");
}

void test_rename()
{
  const std::string blk = "\\begin{frame}\n  \\begin{block}{T}\n    x\n  \\end{block}\n"
                          "  \\begin{itemize}\\item a\\end{itemize}\n  Text\n\\end{frame}\n";
  const FrameView f = frames_in(blk).at(0);
  same(applied(blk, rename_environment(blk, f, block_at(f, "1"), "alertblock"), "block"),
       "\\begin{frame}\n  \\begin{alertblock}{T}\n    x\n  \\end{alertblock}\n"
       "  \\begin{itemize}\\item a\\end{itemize}\n  Text\n\\end{frame}\n",
       "both names change");
  check(applied(blk, rename_environment(blk, f, block_at(f, "2"), "enumerate"), "list")
          .contains("\\begin{enumerate}\\item a\\end{enumerate}"),
        "itemize to enumerate");
  refused(rename_environment(blk, f, block_at(f, "1"), "itemize"), "a name from another entry");
  refused(rename_environment(blk, f, block_at(f, "3"), "x"), "not an environment");
}

/// Each option in the catalog is set to every value, read back and unset,
/// which must restore the original bytes. Each environment with several
/// spellings is renamed through all of them and back.
void test_catalogue_round_trip()
{
  struct Host
  {
    std::string_view name;
    std::string sample;
    std::function<std::optional<OptionList>(std::string_view)> list;
  };
  const auto first_block = [](std::string_view b) -> std::optional<OptionList> {
    const auto fs = frames_in(b);
    if (fs.empty() || fs[0].blocks.empty())
      return std::nullopt;
    return block_options(b, fs[0].blocks[0]);
  };
  const std::vector<Host> hosts{
    {"frame", "\\begin{frame}{T}\nx\n\\end{frame}\n",
     [](std::string_view b) -> std::optional<OptionList> {
       const auto fs = frames_in(b);
       if (fs.empty())
         return std::nullopt;
       return frame_options(fs[0]);
     }},
    {"documentclass", "\\documentclass{beamer}\n\\begin{document}\n\\end{document}\n",
     [](std::string_view b) { return class_options(b, read(b)); }},
    {"includegraphics", "\\begin{frame}\n\\includegraphics{a.pdf}\n\\end{frame}\n", first_block},
    {"columns",
     "\\begin{frame}\n\\begin{columns}\n\\column{.5\\textwidth}a\n"
     "\\end{columns}\n\\end{frame}\n",
     first_block},
    {"lstlisting", "\\begin{frame}[fragile]\n\\begin{lstlisting}\nx = 1\n\\end{lstlisting}\n\\end{frame}\n",
     first_block},
  };

  std::size_t entries = 0;
  std::size_t values = 0;
  for (const Entry& e : catalog())
  {
    if (e.shape != Shape::option_key && e.shape != Shape::class_option)
      continue;
    const auto host = std::ranges::find(hosts, e.host, &Host::name);
    check(host != hosts.end(), std::format("{}: a sample for host {}", e.id, e.host));
    if (host == hosts.end())
      continue;
    ++entries;
    const std::string& base = host->sample;
    const std::vector<std::string_view> names = names_of(e);

    // (key, value) pairs to try.
    std::vector<std::pair<std::string_view, std::optional<std::string>>> tries;
    const bool choice_of_keys = names.size() > 1;
    if (choice_of_keys)
    {
      for (const std::string_view n : names)
        tries.emplace_back(n, std::nullopt);
    }
    else if (!e.values.empty())
    {
      for (const auto part : std::views::split(e.values, ' '))
        tries.emplace_back(names[0], std::string{part.begin(), part.end()});
    }
    else
    {
      switch (e.control)
      {
        case Control::toggle:
          tries.emplace_back(names[0], std::nullopt);
          break;
        case Control::number:
          tries.emplace_back(names[0], "5");
          break;
        case Control::length:
          tries.emplace_back(names[0], "3cm");
          break;
        default:
          tries.emplace_back(names[0], "x");
          break;
      }
    }

    for (const auto& [key, value] : tries)
    {
      ++values;
      const std::string label = std::format("{} = {}", e.id, value ? *value : std::string{key});
      const auto list = host->list(base);
      check(list.has_value(), label + ": option list found");
      if (!list)
        continue;
      const EditResult set =
        choice_of_keys ? set_choice_option(base, *list, names, key)
                       : set_option(base, *list, key, value ? std::optional<std::string_view>{*value} : std::nullopt);
      const std::string after = applied(base, set, label + ": set");
      const auto again = host->list(after);
      check(again && again->inner.has_value(), label + ": read back");
      if (!again)
        continue;
      const std::string cleared = applied(after, unset_option(after, *again, key), label + ": unset");
      check(cleared == base, label + ": unsetting gives the original bytes");
    }
  }

  std::size_t renamed = 0;
  for (const Entry& e : catalog())
  {
    if (e.shape != Shape::environment)
      continue;
    const std::vector<std::string_view> names = names_of(e);
    if (names.size() < 2)
      continue;
    std::string bytes = std::format("\\begin{{frame}}\n\\begin{{{0}}}a\\end{{{0}}}\n"
                                    "\\end{{frame}}\n",
                                    names[0]);
    const std::string base = bytes;
    for (std::size_t k = 1; k <= names.size(); ++k)
    {
      const std::string_view to = names[k % names.size()];
      const auto fs = frames_in(bytes);
      if (fs.empty() || fs[0].blocks.empty())
      {
        check(false, std::format("{}: a block to rename", e.id));
        break;
      }
      bytes = applied(bytes, rename_environment(bytes, fs[0], fs[0].blocks[0], to),
                      std::format("{}: rename to {}", e.id, to));
      ++renamed;
    }
    check(bytes == base, std::format("{}: renaming all the way round", e.id));
  }
  std::println("catalog round trip: {} option entries, {} values; {} renames", entries, values, renamed);
}

/// Edits asked of the wrong block, out of range, or with text that can't be
/// written are refused before anything changes.
void test_refusals()
{
  const std::string base = "\\documentclass{beamer}\n\\begin{document}\n"
                           "\\begin{frame}{A}\n"
                           "  \\begin{itemize}\n    \\item one\n    \\item two\n  \\end{itemize}\n"
                           "  \\begin{tabular}{cc}\n    a & b \\\\\n  \\end{tabular}\n"
                           "  \\pause\n"
                           "  text\n"
                           "\\end{frame}\n"
                           "\\begin{frame}{B}\n  y\n  \\note{first}\n  \\note{second}\n\\end{frame}\n"
                           "\\end{document}\n";
  const auto fs = frames_in(base);
  check(fs.size() == 2, "two frames");
  if (fs.size() != 2)
    return;
  const FrameView& f = fs[0];
  const Block& list = block_at(f, "1");
  const Block& table = block_at(f, "2");
  const Block& pause = block_at(f, "3");
  check(list.kind == BlockKind::list && table.kind == BlockKind::table && pause.kind == BlockKind::pause,
        "a list, a table and a pause");

  refused(set_cell(base, f, list, 0, 0, "x"), "a cell of a list");
  refused(set_cell(base, f, table, 5, 0, "x"), "a row past the last");
  refused(set_cell(base, f, table, 0, 5, "x"), "a cell past the last");
  refused(set_cell(base, f, table, 0, 0, "a\n\nb"), "a cell with a blank line");

  refused(insert_item(base, f, table, 0, "x"), "an item in a table");
  refused(insert_item(base, f, list, 0, ""), "an empty item");
  refused(delete_item(base, f, table, 0), "deleting an item of a table");
  refused(delete_item(base, f, list, 2), "deleting an item past the last");
  refused(move_item(base, f, table, 0, 1), "moving an item of a table");
  refused(move_item(base, f, list, 2, 0), "moving an item from past the last");
  refused(move_item(base, f, list, 0, 3), "moving an item to past the end");

  refused(set_overlay(base, f, pause, "2-"), "an overlay on a pause");
  refused(set_overlay(base, f, list, ""), "an empty overlay");
  refused(set_overlay(base, f, list, "<2>"), "an overlay with its brackets");

  const OptionList none = frame_options(f);
  refused(set_option(base, none, "", std::nullopt), "an option with no key");
  refused(set_option(base, none, "a b", std::nullopt), "a key with a space");
  refused(set_option(base, none, "a=b", std::nullopt), "a key with =");
  refused(unset_option(base, none, "fragile"), "unsetting where nothing is set");
  const std::array<std::string_view, 2> keys{"t", "c"};
  refused(set_choice_option(base, none, keys, "b"), "a choice not offered");

  refused(set_transition(base, f, "transnothing"), "a transition Beamer has not");
  refused(set_transition_duration(base, f, "soon"), "a duration that is not a number");
  refused(set_transition_duration(base, f, "1.2.3"), "a duration with two points");
  refused(set_note(base, fs[1], "x"), "a note where the frame has two");
  refused(set_note(base, f, ""), "an empty note");
  refused(set_note(base, f, "a}"), "a note with an unbalanced brace");
  refused(set_note(base, f, "50%"), "a note with a bare percent sign");

  refused(insert_block(base, f, &list, ""), "inserting nothing");
  refused(insert_frame(base, &f, "a{"), "a frame title with an open brace");

  MemoryDeck two{{{"/mem/deck.tex", base}}, "/mem/deck.tex"};
  const Deck d = two.load();
  const Outline o = outline(d);
  check(!move_frame(d, o, 2, 0).has_value(), "moving a frame past the last is refused");
  check(!move_frame(d, o, 0, 3).has_value(), "moving a frame to past the end is refused");
  check(!move_frame(d, o, 0, 1).has_value() && !move_frame(d, o, 1, 1).has_value(),
        "moving a frame to where it is is refused");
  check(!remove_frame(d, o, 2).has_value(), "removing a frame past the last is refused");

  check(!parse_path("") && !parse_path("0") && !parse_path("1.x") && !parse_path("1..2") && !parse_path("-1"),
        "paths that do not read");
  check(parse_path("2.1") == BlockPath{1, 0}, "a path counts from 1");
}

/// Each edit on every frame of the corpus where it applies, always from
/// the original bytes.
void test_corpus(const fs::path& corpus)
{
  std::vector<fs::path> paths;
  for (const auto& entry : fs::recursive_directory_iterator(corpus))
    if (entry.path().extension() == ".tex")
      paths.push_back(entry.path());
  std::ranges::sort(paths);

  // Edits that must be refused. Unwrapping the last item of frame 9 would
  // leave its leading \vspace in the item before it, which changes what the
  // frame holds.
  const std::set<std::string> expected_refusals{
    "frame-9.tex frame 1 block 1.3: remove overlay",
  };
  std::size_t refusals = 0;
  std::map<std::string, std::size_t> done;
  for (const fs::path& file : paths)
  {
    const std::string bytes = deck::test::read_file(file);
    const std::string name = file.filename().string();
    const std::vector<FrameView> frames = frames_in(bytes);
    for (std::size_t fi = 0; fi < frames.size(); ++fi)
    {
      const FrameView& f = frames[fi];
      const std::string where = std::format("{} frame {}", name, fi + 1);
      auto run = [&](std::string_view what, const EditResult& r, std::string_view block = "") {
        const std::string label =
          block.empty() ? std::format("{}: {}", where, what) : std::format("{} block {}: {}", where, block, what);
        if (expected_refusals.contains(label))
        {
          check(!r.has_value(), label + " is refused, as expected");
          ++refusals;
          return;
        }
        applied(bytes, r, label);
        ++done[std::string{what}];
      };

      run("title", set_title(bytes, f, TitlePart::title, "Edited title"));
      const bool has_plain =
        std::ranges::any_of(f.options, [&](const auto& o) { return deck::text(o.key, bytes) == "plain"; });
      if (!has_plain)
      {
        const EditResult set = set_option(bytes, frame_options(f), "plain", std::nullopt);
        const std::string after = applied(bytes, set, where + ": plain");
        ++done["option"];
        const auto again = frames_in(after);
        if (fi < again.size())
        {
          const std::string back =
            applied(after, unset_option(after, frame_options(again[fi]), "plain"), where + ": unset plain");
          check(back == bytes, where + ": plain set and unset is a no-op");
        }
      }
      run("duplicate frame", duplicate_frame(bytes, f));
      run("delete frame", delete_frame(bytes, f));

      auto walk = [&](this auto&& self, std::span<const Block> blocks, const std::string& parent) -> void {
        // The first block that moves, moved to the end of its siblings
        // (a list's items move with move_item, below).
        const Block* holder = parent.empty() ? nullptr : &block_at(f, parent);
        const auto first = std::ranges::find_if(blocks, [](const Block& b) { return !keeps_its_place(b); });
        const bool movers = holder == nullptr || (holder->kind != BlockKind::list && holder->kind != BlockKind::item);
        if (movers && blocks.size() >= 2 && first != blocks.end() && first + 1 != blocks.end())
          run("move block",
              move_block(bytes, f, holder, static_cast<std::size_t>(first - blocks.begin()), blocks.size()),
              parent.empty() ? "frame" : parent);
        for (std::size_t k = 0; k < blocks.size(); ++k)
        {
          const Block& b = blocks[k];
          const std::string path = parent.empty() ? std::format("{}", k + 1) : std::format("{}.{}", parent, k + 1);
          if (b.kind == BlockKind::list)
          {
            run("insert item", insert_item(bytes, f, b, b.children.size(), "Inserted"), path);
            if (!b.children.empty())
              run("delete item", delete_item(bytes, f, b, 0), path);
            if (b.children.size() >= 2)
              run("move item", move_item(bytes, f, b, 0, b.children.size()), path);
          }
          const OverlayForm form = b.overlay.form;
          const bool own =
            form == OverlayForm::wrapper || form == OverlayForm::on_command || form == OverlayForm::on_environment;
          if (own && b.kind != BlockKind::pause)
          {
            run("change overlay", set_overlay(bytes, f, b, "9"), path);
            run("remove overlay", set_overlay(bytes, f, b, std::nullopt), path);
          }
          if (b.kind == BlockKind::text || b.kind == BlockKind::item)
            run("content", set_content(bytes, f, b, "Edited"), path);
          if (!b.end_name.empty())
          {
            if (const Entry* e = find_environment(deck::text(b.name, bytes)))
            {
              const auto names = names_of(*e);
              if (names.size() > 1)
              {
                const auto at = std::ranges::find(names, deck::text(b.name, bytes));
                const std::size_t next = (static_cast<std::size_t>(at - names.begin()) + 1) % names.size();
                run("rename", rename_environment(bytes, f, b, names[next]), path);
              }
            }
          }
          self(b.children, path);
        }
      };
      walk(f.blocks, "");
    }
  }
  std::string summary;
  for (const auto& [what, n] : done)
    summary += std::format(" {} {},", what, n);
  std::println("corpus edits:{} refused as expected {}", summary, refusals);
  check(refusals == expected_refusals.size(), "every expected refusal happened");
}

void test_sample_deck_move(const fs::path& corpus)
{
  MemoryDeck sample;
  sample.root = (corpus / "sample-deck" / "all" / "all.tex").lexically_normal();
  for (const auto& entry : fs::recursive_directory_iterator(corpus / "sample-deck"))
    if (entry.path().extension() == ".tex")
      sample.files[entry.path().lexically_normal()] = deck::test::read_file(entry.path());
  const Deck d = sample.load();
  const std::vector<std::string> before = titles(d);
  check(before.size() == 13, "the sample deck has 13 frames");

  const auto change = move_frame(d, outline(d), 1, 13);
  check(change && change->size() == 1 && change->front().file == sample.root,
        "moving frame 2 to the end changes only all.tex");
  deck::Files files = sample.files;
  check(change && deck::apply(files, *change).has_value(), "applies");
  std::vector<std::string> expected = before;
  std::ranges::rotate(expected.begin() + 1, expected.begin() + 2, expected.end());
  check(titles(MemoryDeck{files, sample.root}.load()) == expected, "frame 2 now comes last");
  for (const auto& [path, bytes] : sample.files)
    if (path != sample.root)
      check(files[path] == bytes, "frame files untouched");
}

} // namespace

int main(int argc, char** argv)
{
  if (argc != 2)
  {
    std::println(std::cerr, "usage: {} <tests/corpus>", argv[0]);
    return 2;
  }
  test_history();
  test_history_refused();
  test_content();
  test_tables();
  test_labels();
  test_starter();
  test_theme();
  test_theme_options();
  test_template_catalogue();
  test_furniture();
  test_listing();
  test_delete_and_duplicate_block();
  test_align();
  test_insert_before();
  test_theorem_and_one_line_verbatim();
  test_titles();
  test_options();
  test_items();
  test_block_kinds_move();
  test_block_places();
  test_overlays();
  test_frames();
  test_paste_frames();
  test_rename();
  test_sections_one_file();
  test_sections_frame_files();
  test_sections_section_files();
  test_sections_nested();
  test_refusals();
  test_catalogue_round_trip();
  test_corpus(argv[1]);
  test_sample_deck_move(argv[1]);
  return deck::test::finish();
}
