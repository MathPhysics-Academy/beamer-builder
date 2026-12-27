// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The third reading layer: what is inside a frame. Each case is a small
// frame written one particular way, with what the view must say about it.

import std;
import deck.core;
import deck.beamer;
import deck.test;

using deck::Block;
using deck::BlockKind;
using deck::FrameView;
using deck::Node;
using deck::OverlayForm;
using deck::SlideRange;
using deck::Span;
using deck::TitleForm;
using deck::beamer::RegionKind;
using deck::test::check;

namespace
{

/// One frame's source with its view. The source is kept alive because the
/// view points into it.
struct Sample
{
  std::string source;
  FrameView view;

  explicit Sample(std::string_view body_and_all, std::span<const std::string> theorems = {}) : source(body_and_all)
  {
    const Node tree = deck::beamer::read(source);
    deck::test::lossless(source, source);
    for (const Node& region : tree.children)
    {
      if (!deck::test::is(region, RegionKind::frame))
        continue;
      view = deck::beamer::view(region, source, theorems);
      return;
    }
    check(false, std::format("no frame in: {}", source));
  }

  [[nodiscard]] std::string_view text(Span s) const { return deck::text(s, source); }
  [[nodiscard]] std::string_view text(const std::optional<Span>& s) const
  { return s ? deck::text(*s, source) : std::string_view{"(none)"}; }
};

/// Shorthand for the usual wrapping.
Sample frame(std::string_view body) { return Sample{std::format("\\begin{{frame}}\n{}\n\\end{{frame}}\n", body)}; }

std::vector<BlockKind> kinds(std::span<const Block> blocks)
{
  std::vector<BlockKind> out;
  for (const Block& b : blocks)
    out.push_back(b.kind);
  return out;
}

bool appears(const Block& b, std::initializer_list<SlideRange> ranges)
{ return b.overlay.evaluated && std::ranges::equal(b.overlay.ranges, ranges); }

constexpr SlideRange from(int n) { return {n, std::nullopt}; }
constexpr SlideRange only(int n) { return {n, n}; }

void test_overlay_specs()
{
  using deck::beamer::parse_overlay_spec;
  using deck::beamer::resolve;

  auto ranges = [](std::string_view spec, int step = 1) {
    const auto parsed = parse_overlay_spec(spec);
    return parsed ? resolve(*parsed, step) : std::nullopt;
  };
  using R = std::vector<SlideRange>;

  check(ranges("2-") == R{from(2)}, "2-");
  check(ranges("3") == R{only(3)}, "3");
  check(ranges("-3") == R{{1, 3}}, "-3");
  check(ranges("2-4") == R{{2, 4}}, "2-4");
  check(ranges("1,3-") == R{only(1), from(3)}, "1,3-");
  check(ranges(" 2 - 4 , 6 ") == R{{2, 4}, only(6)}, "spaces are allowed");
  check(ranges("+-", 4) == R{from(4)}, "+- at step 4");
  check(ranges("+", 2) == R{only(2)}, "+ at step 2");
  check(parse_overlay_spec("+-").value().uses_plus(), "+- uses the counter");
  check(!parse_overlay_spec("2-").value().uses_plus(), "2- does not");

  check(!parse_overlay_spec(""), "empty");
  check(!parse_overlay_spec("0"), "slide zero");
  check(!parse_overlay_spec("2-|alert@2"), "action specification");
  check(!parse_overlay_spec("beamer:2"), "mode");
  check(!parse_overlay_spec(".-"), "dot");
  check(!parse_overlay_spec("+(1)-"), "offset");
  check(!parse_overlay_spec("2,,3"), "empty term");
  check(parse_overlay_spec("4-2").has_value() && !ranges("4-2"), "a backwards range parses but stands for nothing");
}

void test_titles_and_options()
{
  {
    const Sample s{"\\begin{frame}{The title}{And more}\nbody\n\\end{frame}"};
    check(s.text(s.view.title) == "The title", "title as an argument");
    check(s.view.title_form == TitleForm::argument, "argument form");
    check(s.text(s.view.subtitle) == "And more", "subtitle as an argument");
    check(s.text(s.view.body) == "\nbody\n", "body starts after the arguments");
  }
  {
    const Sample s = frame("\\frametitle{By command}\n\\framesubtitle{Sub}\nx");
    check(s.text(s.view.title) == "By command", "\\frametitle");
    check(s.view.title_form == TitleForm::command, "command form");
    check(s.text(s.view.subtitle) == "Sub", "\\framesubtitle");
    check(kinds(s.view.blocks) == std::vector{BlockKind::text}, "the title is not a block");
  }
  {
    const Sample s = frame("\\frametitle<2>[Short]{Long title}");
    check(s.text(s.view.title) == "Long title", "title after <spec>[short]");
    check(s.view.slides == 2, "the title's overlay counts");
  }
  {
    const Sample s{"\\begin{frame}[t, plain,shrink=5 ,label={a,b}]{T}x\\end{frame}"};
    check(s.text(s.view.options_span) == "t, plain,shrink=5 ,label={a,b}", "option list");
    check(s.view.options.size() == 4, "four options");
    if (s.view.options.size() == 4)
    {
      check(s.text(s.view.options[0].key) == "t", "t");
      check(s.text(s.view.options[1].key) == "plain", "plain");
      check(s.text(s.view.options[2].key) == "shrink" && s.text(s.view.options[2].value) == "5", "shrink=5");
      check(s.text(s.view.options[3].key) == "label" && s.text(s.view.options[3].value) == "{a,b}",
            "a comma inside braces does not split");
    }
    check(s.text(s.view.title) == "T", "title after options");
  }
  {
    const Sample s{"\\begin{frame}<2->[<+->][plain]{T}x\\end{frame}"};
    check(s.text(s.view.overlay) == "2-", "frame overlay");
    check(s.text(s.view.default_overlay) == "+-", "default overlay");
    check(s.text(s.view.options_span) == "plain", "options after the default");
    check(!s.view.slides, "a frame-wide default is not worked out");
  }
  {
    const Sample s{"\\begin{frame}\n\n{\\Large not a title}\n\\end{frame}"};
    check(!s.view.title, "a blank line ends the search for a title");
  }
  {
    const Sample s{"\\begin{frame}[allowframebreaks]{T}long\\end{frame}"};
    check(!s.view.slides, "frame breaks: slide count unknown");
  }
  {
    const Sample s = frame("\\note{say this}\n\\transfade<2>\ntext");
    check(s.view.notes.size() == 1 && s.text(s.view.notes[0]) == "say this", "note");
    check(s.text(s.view.transition) == "transfade", "transition");
    check(kinds(s.view.blocks) == std::vector{BlockKind::text}, "notes and transitions are not blocks");
  }
}

void test_lists()
{
  {
    const Sample s = frame("\\begin{itemize}\n  \\item one\n  \\item<2-> two\n"
                           "  \\item<3>[lab] three\n\\end{itemize}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::list}, "one list");
    const Block& list = s.view.blocks.at(0);
    check(s.text(list.name) == "itemize", "list kind");
    check(list.children.size() == 3, "three items");
    if (list.children.size() == 3)
    {
      check(s.text(list.children[0].content) == "one", "first item text");
      check(!list.children[0].overlay.present(), "first item always shown");
      check(s.text(list.children[1].content) == "two", "second item text");
      check(list.children[1].overlay.form == OverlayForm::on_command && appears(list.children[1], {from(2)}),
            "\\item<2->");
      check(s.text(list.children[2].label) == "lab", "item label");
      check(s.text(list.children[2].content) == "three", "third item text");
      check(appears(list.children[2], {only(3)}), "\\item<3>");
      check(s.text(list.children[1].span) == "\\item<2-> two", "an item's span stops before the next item");
    }
    check(s.view.slides == 3, "three slides");
  }
  { // the sample deck's idiom
    const Sample s = frame("\\begin{itemize}\n"
                           "  % a comment\n"
                           "  \\uncover<2->{\\item first}\n\n"
                           "  \\uncover<3>{\\vspace{-2em}\\item second}\\uncover<4->{; more}\n"
                           "\\end{itemize}");
    const Block& list = s.view.blocks.at(0);
    check(list.children.size() == 2, "two wrapped items");
    if (list.children.size() == 2)
    {
      const Block& a = list.children[0];
      const Block& b = list.children[1];
      check(a.overlay.form == OverlayForm::wrapper && appears(a, {from(2)}), "wrapper overlay");
      check(s.text(a.overlay.command) == "uncover", "wrapper command");
      check(s.text(a.content) == "first", "wrapped item text");
      check(s.text(a.span) == "\\uncover<2->{\\item first}", "the item's span is the whole wrapper");
      check(s.text(b.content) == "second", "text after a spacing command");
      check(appears(b, {only(3)}), "second wrapper");
      check(b.children.size() == 2 && b.children[1].kind == BlockKind::text && appears(b.children[1], {from(4)}),
            "what follows the wrapper still belongs to the item");
    }
    check(s.view.slides == 4, "four slides");
  }
  { // a default for the whole list
    const Sample s = frame("\\begin{enumerate}[<+->]\n\\item a\n\\item b\n\\item<5> c\n"
                           "\\item d\n\\end{enumerate}");
    const Block& list = s.view.blocks.at(0);
    check(s.text(list.options) == "<+->", "list default kept as written");
    check(list.children.size() == 4, "four items");
    if (list.children.size() == 4)
    {
      check(list.children[0].overlay.form == OverlayForm::inherited && appears(list.children[0], {from(1)}),
            "first item inherits 1-");
      check(appears(list.children[1], {from(2)}), "second inherits 2-");
      check(list.children[2].overlay.form == OverlayForm::on_command && appears(list.children[2], {only(5)}),
            "an item's own specification wins");
      check(appears(list.children[3], {from(3)}), "the counter carries on after it");
    }
    check(s.view.slides == 5, "five slides");
  }
  { // nesting
    const Sample s = frame("\\begin{itemize}\n\\item outer\n  \\begin{itemize}\n"
                           "  \\item inner one\n  \\item inner two\n  \\end{itemize}\n"
                           "\\item last\n\\end{itemize}");
    const Block& list = s.view.blocks.at(0);
    check(list.children.size() == 2, "inner items are not outer items");
    if (list.children.size() == 2)
    {
      const Block& outer = list.children[0];
      check(kinds(outer.children) == std::vector{BlockKind::text, BlockKind::list},
            "the item holds its text and the inner list");
      check(outer.children.size() == 2 && outer.children[1].children.size() == 2, "two inner items");
    }
  }
  { // \item in a comment or outside a list
    const Sample s = frame("% \\item no\n\\begin{itemize}\n\\item yes % \\item no\n"
                           "\\end{itemize}");
    check(s.view.blocks.at(0).children.size() == 1, "commented items ignored");
  }
  {
    const Sample s = frame("\\begin{description}\n\\item[Term] meaning\n"
                           "\\end{description}");
    const Block& list = s.view.blocks.at(0);
    check(s.text(list.name) == "description", "description list");
    check(list.children.size() == 1 && s.text(list.children[0].label) == "Term" &&
            s.text(list.children[0].content) == "meaning",
          "description item");
  }
}

void test_blocks_and_columns()
{
  {
    const Sample s = frame("\\begin{block}<2->{A title}\ninside\n\\end{block}\n"
                           "\\begin{alertblock}{Careful}<3>\nx\n\\end{alertblock}\n"
                           "\\begin{theorem}[Pythagoras]\n$a^2+b^2=c^2$\n\\end{theorem}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::block, BlockKind::block, BlockKind::block}, "three blocks");
    if (s.view.blocks.size() == 3)
    {
      const Block& a = s.view.blocks[0];
      check(s.text(a.name) == "block" && s.text(a.label) == "A title", "block title");
      check(a.overlay.form == OverlayForm::on_environment && appears(a, {from(2)}), "overlay before the title");
      check(s.text(a.content) == "inside", "block content");
      check(kinds(a.children) == std::vector{BlockKind::text}, "block child");
      check(s.text(s.view.blocks[1].name) == "alertblock" && appears(s.view.blocks[1], {only(3)}),
            "overlay after the title");
      check(s.text(s.view.blocks[2].label) == "Pythagoras", "a theorem's optional title");
    }
    check(s.view.slides == 3, "three slides");
  }
  {
    const Sample s = frame("\\begin{columns}[t]\n"
                           "\\begin{column}{0.5\\textwidth}\nleft\n\\end{column}\n"
                           "\\begin{column}{0.5\\textwidth}\n\\includegraphics{a}\n\\end{column}\n"
                           "\\end{columns}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::columns}, "columns");
    const Block& cols = s.view.blocks.at(0);
    check(s.text(cols.options) == "t", "columns options");
    check(cols.children.size() == 2, "two columns");
    if (cols.children.size() == 2)
    {
      check(s.text(cols.children[0].label) == "0.5\\textwidth", "column width");
      check(kinds(cols.children[1].children) == std::vector{BlockKind::image}, "image in the second column");
    }
  }
  {
    const Sample s = frame("\\begin{columns}\n\\column{.4\\textwidth}\nleft\n\n"
                           "\\column{.6\\textwidth}\nright\n\\end{columns}");
    const Block& cols = s.view.blocks.at(0);
    check(cols.children.size() == 2, "two \\column commands");
    if (cols.children.size() == 2)
    {
      check(s.text(cols.children[0].label) == ".4\\textwidth", "first width");
      check(s.text(cols.children[0].content) == "left", "first content");
      check(s.text(cols.children[1].content) == "right", "second content");
    }
  }
}

void test_images_math_generated()
{
  {
    const Sample s = frame("\\includegraphics<2>[width=.5\\textwidth, height=3cm]{fig/a.pdf}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::image}, "image");
    const Block& img = s.view.blocks.at(0);
    check(s.text(img.content) == "fig/a.pdf", "image file");
    check(s.text(img.options) == "width=.5\\textwidth, height=3cm", "image options");
    check(appears(img, {only(2)}), "image overlay");
  }
  {
    const Sample s = frame("before\n\\[\n  E = mc^2\n\\]\nafter\n"
                           "\\begin{align*}\na &= b\n\\end{align*}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::text, BlockKind::math, BlockKind::text, BlockKind::math},
          "text, math, text, math");
    if (s.view.blocks.size() == 4)
    {
      check(s.text(s.view.blocks[1].content) == "E = mc^2", "\\[ \\] body");
      check(s.text(s.view.blocks[3].content) == "a &= b", "align* body");
      check(s.text(s.view.blocks[3].name) == "align*", "starred name");
    }
  }
  {
    const Sample s = frame("\\titlepage");
    check(kinds(s.view.blocks) == std::vector{BlockKind::generated}, "title page");
    check(s.text(s.view.blocks.at(0).name) == "titlepage", "its name");
  }
  {
    const Sample s = frame("\\tableofcontents[currentsection]");
    check(s.text(s.view.blocks.at(0).options) == "currentsection", "contents options");
  }
}

void test_paragraphs_and_wrappers()
{
  {
    const Sample s = frame("one\nstill one\n\ntwo % note\n\n\nthree");
    check(kinds(s.view.blocks) == std::vector{BlockKind::text, BlockKind::text, BlockKind::text},
          "blank lines separate paragraphs");
    if (s.view.blocks.size() == 3)
    {
      check(s.text(s.view.blocks[0].content) == "one\nstill one", "a single line end stays inside");
      check(s.text(s.view.blocks[1].content) == "two", "comment not included");
    }
  }
  {
    const Sample s = frame("a\n% just a comment\n\nb");
    check(s.view.blocks.size() == 2, "a blank line after a comment line still ends the paragraph");
  }
  {
    const Sample s = frame("\\uncover<2->{alone}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::text}, "one paragraph");
    const Block& t = s.view.blocks.at(0);
    check(t.overlay.form == OverlayForm::wrapper && appears(t, {from(2)}), "a wrapped paragraph carries the overlay");
    check(s.text(t.content) == "alone" && s.text(t.span) == "\\uncover<2->{alone}",
          "content is the inside, span the whole");
  }
  {
    const Sample s = frame("see \\only<2>{this} and \\alert<3>{that}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::text}, "inline overlays stay in the paragraph");
    check(!s.view.blocks.at(0).overlay.present(), "the paragraph itself is always shown");
    check(s.view.slides == 3, "but they count towards the slides");
  }
  {
    const Sample s = frame("\\only<2>{intro\n\\begin{itemize}\\item x\\end{itemize}}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::group}, "several blocks under one overlay are a group");
    const Block& g = s.view.blocks.at(0);
    check(kinds(g.children) == std::vector{BlockKind::text, BlockKind::list} && appears(g, {only(2)}),
          "group children and overlay");
  }
  {
    const Sample s = frame("\\visible<2->{\\begin{block}{T}x\\end{block}}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::block}, "a wrapper around one block is that block");
    check(s.view.blocks.at(0).overlay.form == OverlayForm::wrapper &&
            s.text(s.view.blocks.at(0).overlay.command) == "visible",
          "with the wrapper as its overlay");
  }
  {
    const Sample s = frame("a\n\\pause\nb\n\\pause\n\nc");
    check(kinds(s.view.blocks) ==
            std::vector{BlockKind::text, BlockKind::pause, BlockKind::text, BlockKind::pause, BlockKind::text},
          "pauses between paragraphs");
    check(s.view.slides == 3, "two pauses make three slides");
    if (s.view.blocks.size() == 5)
      check(appears(s.view.blocks[3], {from(3)}), "what follows the second pause is on slide 3 onwards");
  }
  {
    const Sample s = frame("a\n\\onslide<2->\nb\n\\onslide<3->{c}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::text, BlockKind::pause, BlockKind::text},
          "\\onslide without text is a marker; with text it is inline");
    check(s.view.slides == 3, "three slides");
  }
}

void test_slide_counts()
{
  auto slides = [](std::string_view body) { return frame(body).view.slides; };

  check(slides("plain text") == 1, "no overlays: one slide");
  check(slides("\\textbf<3>{x}") == 3, "a cataloged inline command");
  check(slides("\\foo<4>{x}") == 4, "any command directly followed by <…>");
  check(slides("$\\alpha<3>2$") == 1, "less-than in math is not an overlay");
  check(slides("\\[ a \\beta<5>b \\]") == 1, "nor in display math");
  check(slides("$a \\only<2>{b}$") == 2, "a real overlay command in math is");
  check(slides("a < b > c and \\LaTeX") == 1, "angle brackets in text");
  check(slides("% \\only<9>{x}\ntext") == 1, "comments do not count");
  check(!slides("\\only<beamer:2>{x}"), "a mode: not worked out");
  check(!slides("\\begin{itemize}\\item<.-> x\\end{itemize}"), "a dot: not worked out");
  check(!slides("\\alert<2-|handout:0>{x}"), "alternatives: not worked out");
  check(!slides("\\multiinclude{file}"), "a command that makes its own slides");
  check(slides("\\begin{tikzpicture}\\node<2-> {a};\\end{tikzpicture}") == 2,
        "an overlay inside an environment we do not interpret");
  check(slides("\\pause[4] x") == 4, "\\pause with a number");
  check(slides("\\begin{itemize}[<+->]\\item a\\item b\\end{itemize}\\pause c") == 4,
        "a pause after a <+-> list skips a slide, as TeX does");
  check(slides("\\begin{itemize}[<+->]\\item a\n\\begin{itemize}\\item b"
               "\\item c\\end{itemize}\\end{itemize}") == 3,
        "an inner list inherits the outer default");
  check(slides("\\alt<2>{a}{b}\\temporal<3>{a}{b}{c}") == 3, "\\alt, \\temporal");

  { // verbatim content is never looked at
    const Sample s{"\\begin{frame}[fragile]\n\\begin{verbatim}\n\\only<7>{x} \\item\n"
                   "\\end{verbatim}\n\\end{frame}"};
    check(s.view.slides == 1, "overlays in verbatim do not count");
    check(kinds(s.view.blocks) == std::vector{BlockKind::listing}, "verbatim is a listing, its lines not looked at");
  }
}

/// Listings: lstlisting, verbatim, Verbatim and minted, read as the code
/// they show, their lines whole and as written.
void test_listings()
{
  {
    const Sample s = frame("\\begin{lstlisting}[language=TeX]\n"
                           "  \\begin{table}\n"
                           "\n"
                           "    \\caption{x} % kept\n"
                           "  \\end{lstlisting}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::listing}, "lstlisting: a listing");
    const Block& b = s.view.blocks.at(0);
    check(s.text(b.content) == "  \\begin{table}\n\n    \\caption{x} % kept\n",
          std::format("its lines, indents, a blank line and a comment kept: '{}'", s.text(b.content)));
    check(b.options && s.text(*b.options) == "language=TeX", "its options");
    check(!deck::beamer::listing_lets_tex_in(s.text(*b.options)), "TeX not let in");
  }
  {
    const Sample s = frame("\\begin{minted}[linenos]{python}\nprint(1)\n\\end{minted}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::listing} &&
            s.text(s.view.blocks.at(0).content) == "print(1)\n",
          "minted: past its options and its language");
  }
  {
    const Sample s = frame("\\begin{Verbatim}\n\\end{Verbatim}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::listing} && s.view.blocks.at(0).content.empty(),
          "an empty listing: no lines");
  }
  {
    // As the metropolis demo writes it: verbatim prints code on both lines.
    const Sample s = frame("\\begin{verbatim}    \\section{A}\\end{verbatim}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::listing} &&
            s.text(s.view.blocks.at(0).content) == "    \\section{A}",
          "verbatim on one line: what lies between, its spaces kept");
  }
  {
    const Sample s = frame("\\begin{verbatim}first\nsecond\\end{verbatim}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::listing} &&
            s.text(s.view.blocks.at(0).content) == "first\nsecond",
          "verbatim's code on the \\begin and \\end lines");
  }
  {
    const Sample s = frame("\\begin{lstlisting}dropped by listings\nx\n\\end{lstlisting}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::raw}, "lstlisting's code on the \\begin line: kept raw");
  }
  {
    const Sample s = frame("\\begin{Verbatim}\ncode before the end\\end{Verbatim}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::raw}, "Verbatim's code before \\end on its line: kept raw");
  }
  {
    const Sample s = frame("\\begin{comment}\nhidden\n\\end{comment}");
    check(kinds(s.view.blocks) == std::vector{BlockKind::raw}, "comment: no listing");
  }
  check(deck::beamer::listing_lets_tex_in("language=C, escapeinside={(*}{*)}") &&
          deck::beamer::listing_lets_tex_in("mathescape") &&
          deck::beamer::listing_lets_tex_in("commandchars=\\\\\\{\\}"),
        "options that let TeX into the code");
}

/// Theorem-like environments the deck declares read like beamer's own
/// `theorem`: a block whose `[…]` is its title and whose body is editable.
void test_declared_theorems()
{
  const std::string source =
    "\\begin{frame}\n\\begin{thm}<2->[Pythagoras]\n  $a^2 + b^2 = c^2$.\n\\end{thm}\n\\end{frame}\n";
  const std::vector<std::string> theorems{"prop", "thm"};
  {
    const Sample s{source};
    check(kinds(s.view.blocks) == std::vector{BlockKind::raw}, "undeclared: raw");
  }
  const Sample s{source, theorems};
  check(kinds(s.view.blocks) == std::vector{BlockKind::block}, "declared: a block");
  const Block& b = s.view.blocks.at(0);
  check(b.label && s.text(*b.label) == "Pythagoras", "its title");
  check(appears(b, {from(2)}), "its overlay");
  check(kinds(b.children) == std::vector{BlockKind::text}, "its body read inside it");
  check(s.view.theorems == theorems, "the names kept with the frame");
}

void test_commands()
{
  const std::string source = "\\documentclass[aspectratio=169, 11pt]{beamer}\n"
                             "\\usetheme[secheader]{Madrid}\n"
                             "\\usecolortheme{beaver}\n"
                             "\\title[Short]{A long title}\n"
                             "\\author{Someone}\n"
                             "\\AtBeginSection[]{\\section{not this one}}\n"
                             "% \\date{nor this}\n"
                             "\\setbeamercolor{structure}{fg=red}\n"
                             "\\begin{document}\n"
                             "\\section*{Starred}\n\\subsection[s]{Sub}\n"
                             "\\begin{frame}x\\end{frame}\n\\end{document}\n";
  const Node tree = deck::beamer::read(source);
  deck::test::lossless(source, "commands sample");

  std::vector<std::string> seen;
  for (const Node& region : tree.children)
  {
    if (deck::test::is(region, RegionKind::frame))
      continue;
    for (const auto& c : deck::beamer::commands(region, source))
    {
      std::string line{deck::text(c.name, source)};
      if (c.star)
        line += "*";
      for (const auto& arg : c.args)
        line += arg ? std::format(" |{}|", deck::text(*arg, source)) : " -";
      seen.push_back(std::move(line));
    }
  }
  const std::vector<std::string> expected{
    "documentclass |aspectratio=169, 11pt| |beamer| - - - -",
    "usetheme |secheader| |Madrid| - - - -",
    "usecolortheme - |beaver| - - - -",
    "title |Short| |A long title| - - - -",
    "author - |Someone| - - - -",
    // The hook is seen; the \section inside it is not.
    "AtBeginSection || |\\section{not this one}| - - - -",
    "setbeamercolor |structure| |fg=red| - - - -",
    "section* - - |Starred| - - -",
    "subsection - |s| |Sub| - - -",
  };
  check(seen == expected, "commands found in the preamble and between frames");
  if (seen != expected)
    for (const std::string& line : seen)
      std::println(std::cerr, "  {}", line);
}

} // namespace

/// Frames written as the command \frame[…]{…}, as UCL's template does, are
/// read as frames. The braces hold the body, and only \frametitle gives a
/// title.
void test_frame_command()
{
  const Sample plain{"\\frame{\n  \\frametitle{Third}\n  Words.\n}\n"};
  check(plain.view.command_form && plain.text(plain.view.title) == "Third" &&
          plain.view.title_form == TitleForm::command,
        "\\frame{…}: a frame, its \\frametitle its title");
  check(plain.text(plain.view.body).contains("Words.") && plain.text(plain.view.body).ends_with("Words.\n") &&
          plain.view.body.end + 1 == plain.view.span.end,
        "the body is inside the braces");
  const Sample opts{"\\frame<2->[<+->][plain,t]{\n  \\begin{itemize}\\item a \\item b\\end{itemize}\n}\n"};
  check(opts.view.command_form && opts.text(opts.view.overlay) == "2-" &&
          opts.text(opts.view.default_overlay) == "+-" && opts.text(opts.view.options_span) == "plain,t" &&
          opts.view.options.size() == 2,
        "its overlay, default overlay and options read");
  check(!opts.view.blocks.empty() && opts.view.blocks[0].kind == BlockKind::list, "its blocks read");
  const Sample counted{"\\frame{\n  \\uncover<2>{x}\n}\n"};
  check(counted.view.slides == 2, "its slides counted");

  // Beside environment frames, and not every \frame… is one.
  const std::string mixed = "\\begin{document}\n\\begin{frame}{A}x\\end{frame}\n\\frame{\\frametitle{B} y}\n"
                            "\\framebreak\n\\frame [t] {z}\n\\end{document}\n";
  const Node tree = deck::beamer::read(mixed);
  deck::test::lossless(mixed, mixed);
  const auto frames =
    std::ranges::count_if(tree.children, [](const Node& r) { return deck::test::is(r, RegionKind::frame); });
  check(frames == 3, std::format("three frames among both forms: {}", frames));
  // A \frame with no braced body is not a frame.
  const std::string bare = "\\begin{document}\n\\frame\n\\end{document}\n";
  const Node none = deck::beamer::read(bare);
  check(std::ranges::none_of(none.children, [](const Node& r) { return deck::test::is(r, RegionKind::frame); }),
        "\\frame with no body: not a frame");
}

int main()
{
  test_frame_command();
  test_overlay_specs();
  test_titles_and_options();
  test_lists();
  test_blocks_and_columns();
  test_images_math_generated();
  test_paragraphs_and_wrappers();
  test_slide_counts();
  test_listings();
  test_declared_theorems();
  test_commands();
  return deck::test::finish();
}
