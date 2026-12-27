// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The theme readers and edits (deck.beamer:theme) on unusual input, such as
// theme files written oddly or cut short and probe logs that are not as
// expected. edits_tests holds the ordinary cases.

import std;
import deck.core;
import deck.beamer;
import deck.test;

using namespace deck::beamer;
using deck::Node;
using deck::Splice;
using deck::test::check;

namespace
{

void refused(const EditResult& r, std::string_view label)
{ check(!r.has_value(), std::format("{} is refused", label)); }

/// True when an edit succeeds with nothing to change.
[[nodiscard]] bool nothing_to_do(const EditResult& r) { return r.has_value() && r->empty(); }

/// The edit applied, checked to keep the file readable and to undo.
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

[[nodiscard]] std::vector<std::string> names(const std::vector<ThemeOption>& options)
{
  std::vector<std::string> out;
  for (const ThemeOption& o : options)
    out.push_back(o.name);
  return out;
}

void test_declared_options()
{
  const std::string sty = "\\DeclareOptionBeamerX{longer}{x}\n"    // another command
                          "\\DeclareOptionBeamer*{star}{x}\n"      // not an option's name
                          "\\DeclareOptionBeamer[bracket]{a}{b}\n" // no name in braces
                          "\\DeclareOptionBeamer{}{empty name}\n"
                          "\\DeclareOptionBeamer{dup}{first}\n"
                          "\\DeclareOptionBeamer{dup}{second #1}\n"        // the first is kept
                          "\\DeclareOptionBeamer{blank}[]{\\def\\x{#1}}\n" // an empty default: a flag
                          "\\DeclareOptionBeamer{spaced} [ yes ] {#1}\n"
                          "\\DeclareOptionBeamer{braced}[{a]b}]{#1}\n" // ] inside braces
                          "\\DeclareOptionBeamer{escaped}{\\}#1}\n"    // an escaped brace in the code
                          "\\DeclareOptionBeamer{nocode}\n"
                          "\\DeclareOptionBeamer{unclosed}[{x";
  const auto o = declared_options(sty);
  check(names(o) == std::vector<std::string>{"dup", "blank", "spaced", "braced", "escaped"},
        "odd declarations are passed over, a repeated one read once");
  if (o.size() == 5)
  {
    check(!o[0].takes_value, "the first of two declarations is the one kept");
    check(!o[1].takes_value && o[1].fallback == "", "an empty default makes a flag");
    check(o[2].takes_value && o[2].fallback == "yes", "spaces around a default");
    check(o[3].fallback == "{a]b}", "a ] inside braces stays in the default");
    check(o[4].takes_value, "an escaped brace does not end the code");
  }
  check(declared_options("\\DeclareOptionBeamer{cut}{#1").empty(), "code cut short");
  check(declared_options("% only a comment\\DeclareOptionBeamer{x}{y}").empty(), "a declaration inside a comment");
  check(declared_options("\\DeclareOptionBeamer").empty(), "the command at the end of the file");
}

void test_pgf_family()
{
  check(pgf_options_family("\\ProcessPgfOptions\n\\ProcessPgfPackageOptions{/fam/}") == "fam",
        "the package form, slashes taken off, after a form with no group");
  check(!pgf_options_family("\\ProcessPgfOptions{//}"), "a family of slashes only");
  check(!pgf_options_family("\\ProcessPgfOptions{/a"), "a family cut short");
}

void test_pgf_options()
{
  const std::string sty = "\\pgfkeysalso{/fam/also/.code=x}\n"        // another command
                          "\\pgfkeys[x]{/fam/bracket/.code=x}\n"      // no braced body
                          "\\pgfkeys{/fam/empty/.is choice}\n"        // a choice with no values
                          "\\pgfkeys{/fam/styled/.style={font=#1}}\n" // a style taking a value
                          "\\pgfkeys{/fam/plain/.style=bold}\n"       // a style without one
                          "\\pgfkeys{/other/x/.code=#1}\n"            // another family
                          "\\pgfkeys{/fam/.code=top}\n"               // the family itself
                          "\\pgfkeys{loose/.code=#1}\n"               // no path set: not the family's
                          "\\pgfkeys{/fam/no handler here}\n"
                          "\\pgfkeys{/fam/title format/.code=#1, /fam/titleformat/.code=#1}\n" // an alias
                          "\\pgfkeys{/fam/inner/deep/a/.code=x}\n" // too deep: a choice's value
                          "\\pgfkeys{/fam/color/shade/.code=#1}\n" // one level below, as .search also reaches
                          "\\pgfkeys{/fam/cut/.code=";
  check(names(pgf_options(sty, "fam")) == std::vector<std::string>{"styled", "plain", "title format", "shade"},
        "only the family's keys, one level down, aliases once");
  const auto o = pgf_options(sty, "fam");
  if (o.size() == 4)
    check(o[0].takes_value && !o[1].takes_value && o[3].takes_value,
          "a style with #1 takes a value, one without does not");
}

void test_loaded_and_named()
{
  const auto loaded = loaded_themes("\\usethemes{x}\n\\usetheme[opt]{a, b}\n\\usecolortheme[cut{x}\n\\useinnertheme");
  check(loaded == std::vector<std::pair<std::string, std::string>>{{"usetheme", "a"}, {"usetheme", "b"}},
        "two themes on one line; a line cut short and another command passed over");

  const auto files = named_files("\\usepackage[opt]{a, b}\n\\RequirePackages{no}\n"
                                 "\\pgfdeclareimage[width=1cm]{logo}{pics/logo}\n"
                                 "\\includegraphicsx{no}\n\\includegraphics[width=2cm]{pics/face}\n"
                                 "\\pgfdeclareimage{lone}\n\\includegraphics{cut");
  check(files.packages == std::vector<std::string>{"a", "b"}, "packages past their options");
  check(files.pictures == std::vector<std::string>{"pics/face", "pics/logo"},
        "pictures: the second group of an image declaration; cut lines passed over");
}

void test_options_lists()
{
  check(with_option("a=1, a=2", "a", std::optional<std::string>{"3"}) == "a=3",
        "a key written twice: set once, the other taken out");
  check(with_option("a=1, b", "zz", std::nullopt) == "a=1, b", "taking out a key not there");
  const auto pairs = option_pairs("x = {1,2} , y,, z=");
  check(pairs.size() == 3 && pairs[0].second == "{1,2}" && !pairs[1].second && pairs[2].second == "",
        "a braced value keeps its comma; an empty part is left out; an empty value");
}

void test_templates_and_fonts()
{
  const std::vector<std::string> files{"\\defbeamertemplatealias{lonely}\n" // no second group
                                       "\\defbeamertemplatealias{x}{y}{z}\n"
                                       "\\defbeamertemplates{no}{no}\n"             // another command
                                       "\\defbeamertemplate<presentation{no}{no}\n" // a mode cut short
                                       "\\defbeamertemplate{name}[x]{no}\n"         // a bracket, not a choice
                                       "\\defbeamertemplate{}{empty}\n"
                                       "\\defbeamertemplate{t}{bare}[0]{x}\n"
                                       "\\defbeamertemplate{t}{args}[2]{#1#2}\n"   // needs arguments: not offered
                                       "\\defbeamertemplate{t}{dflt}[1] [d]{#1}\n" // a default after a space
                                       "\\defbeamertemplate{t}{empty count}[]{x}\n"
                                       "\\defbeamertemplate{t}{bare}{again}\n" // offered once
                                       "\\defbeamertemplate{t}{cut}[1\n",
                                       "\\defbeamertemplate{k1}{shared}{x}\\defbeamertemplate{k1}{one}{x}\n"
                                       "\\defbeamertemplate{k2}{shared}{x}\n"
                                       "\\defbeamertemplateparent{both}[ignored]{k1,k2}\n"
                                       "\\defbeamertemplateparent{gone}{k1,missing}\n" // a child nothing defines
                                       "\\defbeamertemplateparent{nothing shared}{k1,t}\n"
                                       "\\defbeamertemplateparent{cut}[x\n"
                                       "\\defbeamertemplateparent{alone}\n"};
  const auto t = defined_templates(files);
  auto choices = [&](std::string_view n) -> std::vector<std::string> {
    for (const TemplateDefinition& d : t)
      if (d.name == n)
        return d.choices;
    return {};
  };
  check(choices("x") == std::vector<std::string>{"y"}, "an alias");
  check(choices("t") == std::vector<std::string>{"bare", "dflt", "empty count"},
        "bare when there are no arguments or a default, once each");
  check(choices("both") == std::vector<std::string>{"shared"}, "a parent: what its children share");
  check(choices("gone").empty() && choices("nothing shared").empty() && choices("name").empty() &&
          choices("lonely").empty(),
        "nothing offered where nothing can be chosen");

  const std::vector<std::string> fonts{
    "\\setbeamerfontx{no}\n\\setbeamerfont[x]{no}\n\\setbeamerfont{}{x}\n"
    "\\setbeamerfont* {spaced}{x}\n\\setbeamerfont{has \\macro}{x}\n\\setbeamerfont{cut"};
  check(defined_fonts(fonts) == std::vector<std::string>{"spaced"}, "a starred line with a space; others passed over");
}

void test_colours()
{
  check(!rgb_of("{rgb,255:red,1;green,2}"), "a color missing its blue");
  check(!rgb_of("{rgb,255:red,x;green,2;blue,3}"), "a part that is not a number");
  check(!rgb_of("{rgb,255:red,1;green,2;blue,3z}"), "a number with more after it");
  check(rgb_of(" rgb,255:red,1;green,2;blue,3 ") == std::array<int, 3>{1, 2, 3}, "without its braces, spaces around");

  const std::map<std::string, std::array<int, 3>, std::less<>> defined{{"ink", {10, 20, 30}}};
  check(!resolve_colour("red!150", defined) && !resolve_colour("red!-5", defined) && !resolve_colour("red!5x", defined),
        "a percentage out of range, or not a number");
  check(!resolve_colour("red!50!mystery", defined), "a mix with a color nothing names");
  check(resolve_colour("{ ink }", defined) == std::array<int, 3>{10, 20, 30}, "a defined name in braces and spaces");
  check(resolve_colour("black!50!white!50", defined) == std::array<int, 3>{192, 192, 192},
        "a mix of a mix, the rest white");
  check(resolve_colour("blue!0!red", defined) == std::array<int, 3>{255, 0, 0} &&
          resolve_colour("blue!100", defined) == std::array<int, 3>{0, 0, 255},
        "nothing of the first, and all of it");

  const std::string deck = "\\documentclass{beamer}\n"
                           "\\definecolor[named]{n1}{RGB}{1,2,3}\n"
                           "\\definecolor{n2}{rgb}{0.5,1,0}\n"
                           "\\definecolor{n3}{gray}{0.25}\n"
                           "\\definecolor{n4}{HTML}{0A0B0C}\n"
                           "\\definecolor{bad}{RGB}{1,x,3}\n"     // not numbers
                           "\\definecolor{short}{rgb}{1,1}\n"     // too few values
                           "\\definecolor{cmyk}{cmyk}{0,0,0,1}\n" // a model not read
                           "\\definecolor{hex}{HTML}{12345}\n"    // a short hex
                           "\\definecolor{cut}{RGB}\n"
                           "\\colorlet{mix}{n1!50}\n"
                           "\\colorlet{lonely}\n"
                           "% \\definecolor{commented}{RGB}{9,9,9}\n"
                           "\\begin{document}\n\\end{document}\n";
  const auto c = defined_colours(deck, read(deck));
  check(c.contains("n1") && c.at("n1") == std::array<int, 3>{1, 2, 3}, "[named] passed over");
  check(c.contains("n2") && c.at("n2") == std::array<int, 3>{128, 255, 0}, "rgb as fractions");
  check(c.contains("n3") && c.at("n3") == std::array<int, 3>{64, 64, 64}, "gray");
  check(c.contains("n4") && c.at("n4") == std::array<int, 3>{10, 11, 12}, "HTML");
  check(c.contains("mix") && c.at("mix") == std::array<int, 3>{128, 129, 129}, "a colorlet mix");
  for (const std::string_view gone : {"bad", "short", "cmyk", "hex", "cut", "lonely", "commented"})
    check(!c.contains(gone), std::format("{} is not read", gone));
}

void test_probe_logs()
{
  const auto colours = read_colour_probe("BBCOLOR|a|fg|1,2,3\r\n"
                                         "BBCOLOR|a|bg|\n"        // left empty by the theme
                                         "BBCOLOR|b|fg|1,2\n"     // too few
                                         "BBCOLOR|b|bg|1,2,3,4\n" // too many
                                         "BBCOLOR|c|fg|x,2,3\n"
                                         "BBCOLOR|nobars\n"
                                         "BBCOLOR|d|fg\n"
                                         "noise\n");
  check(colours.contains("a") && colours.at("a").fg == std::array<int, 3>{1, 2, 3} && !colours.at("a").bg,
        "a line ending in \\r, and an empty half");
  check(colours.contains("b") && !colours.at("b").fg && !colours.at("b").bg && colours.contains("c") &&
          !colours.at("c").fg,
        "values that do not read are no color");
  check(!colours.contains("nobars") && !colours.contains("d"), "lines without their bars");

  const auto look = read_theme_probe("BBTEMPLATE|items|ball\nBBTEMPLATE|items|circle\n" // the first is kept
                                     "BBSIZE|\\large|12\r\n"
                                     "BBFONT|f1|12|bx|n\n"
                                     "BBFONT|f2|13|sb|sc\n"
                                     "BBFONT|f3|9|m|sl\n"
                                     "BBFONT|f4|8|c|ui\n"
                                     "BBFONT|short|1\n");
  check(look.templates.contains("items") && look.templates.at("items") == "ball", "the first template that matches");
  auto font = [&](const std::string& n) { return look.fonts.contains(n) ? look.fonts.at(n) : ResolvedFont{}; };
  check(font("f1").size == "\\large" && font("f1").series == "\\bfseries" && font("f1").shape == "\\upshape",
        "a size by its command, bold extended, upright");
  check(font("f2").size == "13pt" && font("f2").series == "\\bfseries" && font("f2").shape == "\\scshape",
        "a size with no command, semibold, small caps");
  check(font("f3").series == "\\mdseries" && font("f3").shape == "\\slshape", "medium, slanted");
  check(font("f4").series == "c" && font("f4").shape == "ui", "series and shape TeX names otherwise");
  check(!look.fonts.contains("short"), "a font line cut short");

  check(!colour_probe("% \\begin{document}\n", std::vector<std::string>{"a"}), "a \\begin{document} in a comment only");
  check(colour_probe("x %\n\\begin{document}", std::vector<std::string>{"a"}).has_value(),
        "a comment on the line before does not count");
  for (const std::string_view bad : {"", "a{", "a}", "a\\b", "a%", "a|b", "a\nb"})
    check(!colour_probe("\\begin{document}", std::vector<std::string>{std::string{bad}}),
          std::format("a name TeX would misread: {}", deck::test::printable(bad)));
  check(!theme_probe("no document", std::vector<std::string>{}), "a theme probe with no document");
}

void test_edits_refused_or_idle()
{
  const std::string deck = "\\documentclass{beamer}\n\\usetheme[compress]{Berlin}\n"
                           "\\setbeamercolor{structure}{fg=red}\n"
                           "\\setbeamertemplate{itemize item}[ball]\n"
                           "\\setbeamerfont{title}{size=\\Large}\n"
                           "\\begin{document}\n\\begin{frame}x\\end{frame}\n\\end{document}\n";
  const Node tree = read(deck);

  refused(set_theme(deck, tree, "usetheme", ""), "an empty theme name");
  refused(set_theme_options(deck, tree, "usetheme", "a}"), "options with an unbalanced brace");
  check(applied(deck, set_theme_options(deck, tree, "usetheme", "{a]b}"), "a ] in braces")
          .contains("\\usetheme[{a]b}]{Berlin}"),
        "a ] inside braces is allowed in options");
  check(nothing_to_do(set_theme_options(deck, tree, "usetheme", " compress ")), "the same options: nothing to do");
  check(nothing_to_do(set_theme(deck, tree, "usecolortheme", std::nullopt)), "removing a theme line that is not there");

  refused(set_colour(deck, tree, "", "red", std::nullopt), "a color with no name");
  refused(set_colour(deck, tree, "x", std::nullopt, "a}"), "a background with a brace");
  check(nothing_to_do(set_colour(deck, tree, "structure", "red", std::nullopt)), "the same color: nothing to do");
  check(nothing_to_do(set_colour(deck, tree, "nowhere", std::nullopt, std::nullopt)), "no color for a name with none");
  check(applied(deck, set_colour(deck, tree, "x", std::nullopt, "blue"), "a background only")
          .contains("\\setbeamercolor{x}{bg=blue}\n"),
        "a background alone");

  refused(set_template(deck, tree, "", "x"), "a template with no name");
  refused(set_template(deck, tree, "x", ""), "an empty choice");
  for (const std::string_view bad : {"a{", "a}", "a[", "a]", "a%", "a\\b"})
    refused(set_template(deck, tree, "x", bad), std::format("a choice with {}", bad));
  check(nothing_to_do(set_template(deck, tree, "itemize item", "ball")), "the same template: nothing to do");
  check(nothing_to_do(set_template(deck, tree, "nowhere", std::nullopt)), "the theme's template where it already is");

  refused(set_font(deck, tree, "", std::nullopt, std::nullopt, std::nullopt), "a font with no name");
  refused(set_font(deck, tree, "a{", std::nullopt, std::nullopt, std::nullopt), "a font name with a brace");
  refused(set_font(deck, tree, "title", "\\big", std::nullopt, std::nullopt), "not a size");
  refused(set_font(deck, tree, "title", std::nullopt, "\\boldseries", std::nullopt), "not a series");
  refused(set_font(deck, tree, "title", std::nullopt, std::nullopt, "\\oblique"), "not a shape");
  check(nothing_to_do(set_font(deck, tree, "title", "\\Large", std::nullopt, std::nullopt)),
        "the same font: nothing to do");

  check(nothing_to_do(set_navigation_symbols(deck, tree, true)), "navigation symbols shown already");
  const std::vector<LookLine> bad_look{{LookKind::theme, "x", "\\usetheme{x", {}}};
  refused(apply_look(deck, tree, bad_look), "a look line with an unbalanced brace");

  // No place for a new line: \documentclass does not end its line, and
  // \begin{document} does not start one.
  const std::string cramped =
    "\\documentclass{beamer} \\begin{document}\n\\begin{frame}x\\end{frame}\n\\end{document}\n";
  const Node c = read(cramped);
  refused(set_theme(cramped, c, "usetheme", "Madrid"), "a theme with no place for its line");
  refused(set_colour(cramped, c, "x", "red", std::nullopt), "a color with no place for its line");
  refused(set_template(cramped, c, "x", "y"), "a template with no place for its line");
  refused(set_font(cramped, c, "x", "\\Large", std::nullopt, std::nullopt), "a font with no place for its line");
  refused(set_navigation_symbols(cramped, c, false), "navigation symbols with no place for the line");
  refused(add_preamble_lines(cramped, c, std::vector<std::string>{"\\x"}), "preamble lines with no place for them");
}

/// The edits the notice for a script pdfLaTeX cannot set offers: an
/// encoding, the engine, ctex's options.
void test_script_fixes()
{
  const std::string plain = "\\documentclass{beamer}\n\\usepackage{graphicx}\n\\begin{document}\n\\begin{frame}x\\end{"
                            "frame}\n\\end{document}\n";
  const Node tree = read(plain);
  check(applied(plain, add_font_encoding(plain, tree, "T2A"), "T2A")
          .starts_with("\\documentclass{beamer}\n\\usepackage[T2A]{fontenc}\n\\usepackage{graphicx}\n"),
        "an encoding after \\documentclass when the deck has none");
  const std::string t1 = "\\documentclass{beamer}\n\\usepackage[T1]{fontenc}\n\\usepackage{lmodern}\n"
                         "\\begin{document}\nx\n\\end{document}\n";
  check(applied(t1, add_font_encoding(t1, read(t1), "T5"), "T5 after T1")
          .contains("\\usepackage[T1]{fontenc}\n\\usepackage[T5]{fontenc}\n\\usepackage{lmodern}\n"),
        "after the deck's own fontenc, so the new one is used");

  check(applied(plain, set_program_line(plain, "xelatex"), "a program line")
          .starts_with("% !TEX program = xelatex\n\\documentclass"),
        "a % !TEX program line put first");
  const std::string named =
    "% A talk\n%  !TEX program = lualatex\n\\documentclass{beamer}\n\\begin{document}\nx\n\\end{document}\n";
  const std::string renamed = applied(named, set_program_line(named, "xelatex"), "the program line changed");
  check(renamed.starts_with("% A talk\n%  !TEX program = xelatex\n\\documentclass") ||
          renamed.starts_with("% A talk\n% !TEX program = xelatex\n\\documentclass"),
        std::format("the deck's own program line changed, not a second added: {}", renamed));
  check(program_comment(renamed) == "xelatex", "and read back so");

  const std::string ctex =
    "\\documentclass{beamer}\n\\usepackage{ctex, hyperref}\n\\begin{document}\nx\n\\end{document}\n";
  check(loads_package(ctex, read(ctex), "ctex") && loads_package(ctex, read(ctex), "hyperref") &&
          !loads_package(plain, tree, "ctex"),
        "ctex found in a list of packages");
  const std::string cls = "\\documentclass[11pt]{ctexbeamer}\n\\begin{document}\nx\n\\end{document}\n";
  check(loads_package(cls, read(cls), "ctex"), "ctex loaded by its document class");
  check(applied(ctex, pass_package_options(ctex, read(ctex), "ctex", "fontset=fandol"), "ctex's options")
          .starts_with("\\PassOptionsToPackage{fontset=fandol}{ctex}\n\\documentclass{beamer}\n"),
        "ctex's options passed before \\documentclass");
  const std::string crlf = "\\documentclass{beamer}\r\n\\begin{document}\r\nx\r\n\\end{document}\r\n";
  check(applied(crlf, add_font_encoding(crlf, read(crlf), "T2A"), "CRLF").contains("{fontenc}\r\n"),
        "a new line ended as the file ends its lines");
}

} // namespace

int main()
{
  test_declared_options();
  test_pgf_family();
  test_pgf_options();
  test_loaded_and_named();
  test_options_lists();
  test_templates_and_fonts();
  test_colours();
  test_probe_logs();
  test_edits_refused_or_idle();
  test_script_fixes();
  return deck::test::finish();
}
