// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:starter
//
// A new deck's files for File ▸ New Deck and `beambu new`, as text; nothing
// is written here. Three layouts:
//
//   single    one file, the preamble and every frame;
//   sections  main.tex with the preamble, a file per section under
//             sections/ pulled in with \import, and an images/ folder;
//   frames    main.tex with the preamble, a file per frame under frames/,
//             each pulled in with \import, and an images/ folder.
//
// Every file is one the reader takes as written: the tests load each
// layout and build it.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.beamer:starter;

import std;
import :edits;

export namespace deck::beamer
{

enum class StarterLayout : std::uint8_t
{
  single,
  sections,
  frames
};

/// The layouts by the names `beambu new --layout` and settings use.
[[nodiscard]] constexpr std::string_view layout_name(StarterLayout l)
{
  switch (l)
  {
    case StarterLayout::single:
      return "single";
    case StarterLayout::sections:
      return "sections";
    case StarterLayout::frames:
      return "frames";
  }
  return "?";
}

[[nodiscard]] constexpr std::optional<StarterLayout> starter_layout(std::string_view name)
{
  if (name == "single")
    return StarterLayout::single;
  if (name == "sections")
    return StarterLayout::sections;
  if (name == "frames")
    return StarterLayout::frames;
  return std::nullopt;
}

/// Themes a new deck can start with. Beamer's own come first, then TeX Live
/// packages, installed on request where missing. Empty is Beamer's default.
inline constexpr std::array<std::string_view, 18> starter_themes{
  "", "Madrid", "Boadilla", "CambridgeUS", "Singapore", "Berlin", "Copenhagen", "Warsaw", "metropolis", "moloch",
  "focus", "SimplePlus", "SimpleDarkBlue",
  // Carried by the app (resources/templates), their files copied beside
  // the deck that uses them.
  "Execushares", "Blackboard", "Notebook", "DarkConsole", "LightConsole"};

/// The engine a theme needs, for the deck's `% !TEX program` line; empty
/// means any.
[[nodiscard]] constexpr std::string_view starter_engine(std::string_view theme)
{
  // Focus's Fira Math and Execushares' fontspec fonts are in TeX's own tree,
  // where only LuaLaTeX finds them.
  return theme == "focus" || theme == "Execushares" ? "lualatex" : "";
}

/// What a deck's preamble needs for its language: the engine, empty for
/// pdfLaTeX, and the lines after `\documentclass`.
struct LanguageSetup
{
  std::string engine;
  std::vector<std::string> lines;
};

/// The languages a new deck can be set up for, as locale names, beside
/// English. Each is a setup that builds.
inline constexpr std::array<std::pair<std::string_view, std::string_view>, 23> starter_languages{{
  {"de", "ngerman"},      {"fr", "french"}, {"es", "spanish"}, {"it", "italian"},   {"pt", "portuguese"},
  {"pt_BR", "brazilian"}, {"nl", "dutch"},  {"pl", "polish"},  {"cs", "czech"},     {"sk", "slovak"},
  {"sv", "swedish"},      {"da", "danish"}, {"fi", "finnish"}, {"tr", "turkish"},   {"ca", "catalan"},
  {"hr", "croatian"},     {"hu", "magyar"}, {"ru", "russian"}, {"uk", "ukrainian"}, {"bg", "bulgarian"},
  {"zh_CN", ""},          {"ja", ""},       {"ko", ""},
}};

/// The setup for `locale`; nothing for English or a language not offered.
/// Chinese under LuaLaTeX uses ctex's Fandol fonts, since LuaLaTeX does not
/// find the Mac's own.
[[nodiscard]] std::optional<LanguageSetup> language_setup(std::string_view locale, std::string_view theme_engine = {})
{
  const auto it = std::ranges::find(starter_languages, locale, &std::pair<std::string_view, std::string_view>::first);
  if (it == starter_languages.end())
    return std::nullopt;
  if (locale == "zh_CN")
  {
    if (theme_engine == "lualatex")
      return LanguageSetup{"lualatex", {"\\usepackage[fontset=fandol]{ctex}"}};
    return LanguageSetup{"xelatex", {"\\usepackage{ctex}"}};
  }
  if (locale == "ja")
    return LanguageSetup{"lualatex", {"\\usepackage{luatexja}"}};
  // ko.TeX sets Korean under whichever engine the theme has: on pdfLaTeX
  // with the Korean fonts that come with TeX Live.
  if (locale == "ko")
    return LanguageSetup{{}, {"\\usepackage{kotex}"}};
  // XeLaTeX and LuaLaTeX take babel alone, with their Unicode fonts.
  const std::string babel = std::format("\\usepackage[{}]{{babel}}", it->second);
  if (!theme_engine.empty())
    return LanguageSetup{{}, {babel}};
  if (locale == "ru" || locale == "uk" || locale == "bg")
    return LanguageSetup{{}, {"\\usepackage[T2A]{fontenc}", babel}};
  // T1 and Latin Modern keep an accented letter one character in the PDF's
  // text; OT1 makes it two, "Caf´e".
  return LanguageSetup{{}, {"\\usepackage[T1]{fontenc}", "\\usepackage{lmodern}", babel}};
}

/// The words a new deck's frames hold, in its language. The window
/// translates them in context `DeckText`.
struct StarterWords
{
  std::string untitled{QT_TRANSLATE_NOOP("DeckText", "Untitled talk")};
  std::string introduction{QT_TRANSLATE_NOOP("DeckText", "Introduction")};
  std::string question{QT_TRANSLATE_NOOP("DeckText", "The question")};
  std::string matters{QT_TRANSLATE_NOOP("DeckText", "Why it matters")};
  std::string follows{QT_TRANSLATE_NOOP("DeckText", "What follows")};
  std::string conclusion{QT_TRANSLATE_NOOP("DeckText", "Conclusion")};
  std::string shown{QT_TRANSLATE_NOOP("DeckText", "What was shown")};
  std::string next{QT_TRANSLATE_NOOP("DeckText", "What comes next")};
};

struct Starter
{
  StarterLayout layout{StarterLayout::single};
  std::string title{"Title"};
  std::string author;
  /// The deck's language as a locale name; empty for English.
  std::string language;
  /// Its frames' words, in that language.
  StarterWords words;
  /// One of `starter_themes`; empty: the default.
  std::string theme;
  /// The root file's name, for the single layout: `talk` gives
  /// `talk.tex`. The others are always `main.tex`.
  std::string name{"talk"};
  /// 16:9 slides; off: Beamer's 4:3.
  bool wide{true};
};

struct StarterFile
{
  std::filesystem::path path; // relative to the deck's folder
  std::string bytes;
};

struct StarterDeck
{
  std::filesystem::path root; // relative: the file to build and open
  std::vector<StarterFile> files;
  std::vector<std::filesystem::path> folders; // made even when empty
};

} // namespace deck::beamer

namespace deck::beamer
{

namespace starter_detail
{

/// Why `s` cannot start a deck, apart from its language: a title or theme
/// name TeX would misread, or a name that is not a plain file name.
[[nodiscard]] std::optional<std::string> starter_problem(const Starter& s)
{
  using commands_detail::argument_problem;
  if (s.title.empty())
    return QT_TRANSLATE_NOOP("Messages", "a deck needs a title");
  if (auto bad = argument_problem(s.title))
    return QT_TRANSLATE_NOOP("Messages", "the title: ") + *bad;
  if (auto bad = argument_problem(s.author))
    return QT_TRANSLATE_NOOP("Messages", "the author: ") + *bad;
  // Any theme TeX can load by name is allowed, as the picker's previews are
  // built this way; a name TeX would misread is refused.
  auto word_char = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
  };
  if (!std::ranges::all_of(s.theme, word_char))
    return std::format(QT_TRANSLATE_NOOP("Messages", "no theme \"{}\" to start from"), s.theme);
  const bool plain_name =
    !s.name.empty() && std::ranges::all_of(s.name, [&](char c) { return word_char(c) || c == '_'; });
  if (s.layout == StarterLayout::single && !plain_name)
    return QT_TRANSLATE_NOOP("Messages", "the file name: letters, digits, - and _ only");
  return std::nullopt;
}

/// The root file up to `\begin{document}`.
[[nodiscard]] std::string starter_preamble(const Starter& s, std::string_view theme_engine,
                                           const std::optional<LanguageSetup>& language)
{
  std::string preamble;
  const std::string engine = language && !language->engine.empty() ? language->engine : std::string{theme_engine};
  if (!engine.empty())
    preamble += std::format("% !TEX program = {}\n", engine);
  preamble += std::format("\\documentclass{}{{beamer}}\n", s.wide ? "[aspectratio=169]" : "");
  if (language)
    for (const std::string& line : language->lines)
      preamble += line + "\n";
  if (!s.theme.empty())
    preamble += std::format("\\usetheme{{{}}}\n", s.theme);
  preamble += "\\usepackage{graphicx}\n";
  // Files under sections/ or frames/ come in by \import, which reads their
  // includes from their own folder. import.sty keeps the graphics path, so
  // pictures are still found from the deck's.
  if (s.layout != StarterLayout::single)
    preamble += "\\usepackage{import}\n\\graphicspath{{images/}}\n";
  preamble += std::format("\n\\title{{{}}}\n", s.title);
  if (!s.author.empty())
    preamble += std::format("\\author{{{}}}\n", s.author);
  preamble += "\\date{\\today}\n\n\\begin{document}\n\n";
  return preamble;
}

constexpr std::string_view title_frame = "\\begin{frame}\n  \\titlepage\n\\end{frame}\n";
constexpr std::string_view document_end = "\n\\end{document}\n";

/// A new deck's two sections and their frames, in its language.
struct StarterFrames
{
  std::string introduction;
  std::string conclusion;
  std::string intro_frame;
  std::string end_frame;
};

[[nodiscard]] StarterFrames starter_frames(const StarterWords& w)
{
  // The frames' words in the deck's language, TeX's special characters
  // escaped (a translation may hold `&`).
  StarterFrames f;
  f.introduction = tex_escaped(w.introduction);
  f.conclusion = tex_escaped(w.conclusion);
  f.intro_frame =
    std::format("\\begin{{frame}}{{{}}}\n  \\begin{{itemize}}\n    \\item {}\n    \\item {}\n    \\item {}\n"
                "  \\end{{itemize}}\n\\end{{frame}}\n",
                f.introduction, tex_escaped(w.question), tex_escaped(w.matters), tex_escaped(w.follows));
  f.end_frame = std::format("\\begin{{frame}}{{{}}}\n  \\begin{{itemize}}\n    \\item {}\n    \\item {}\n"
                            "  \\end{{itemize}}\n\\end{{frame}}\n",
                            f.conclusion, tex_escaped(w.shown), tex_escaped(w.next));
  return f;
}

/// The deck's files in `s.layout`: the preamble and frames in one file,
/// a file per section, or a file per frame.
[[nodiscard]] StarterDeck starter_files(const Starter& s, const std::string& preamble, const StarterFrames& f)
{
  StarterDeck out;
  switch (s.layout)
  {
    case StarterLayout::single:
      out.root = s.name + ".tex";
      out.files.push_back({out.root, std::format("{}{}\n\\section{{{}}}\n\n{}\n"
                                                 "\\section{{{}}}\n\n{}{}",
                                                 preamble, title_frame, f.introduction, f.intro_frame, f.conclusion,
                                                 f.end_frame, document_end)});
      break;
    case StarterLayout::sections:
      out.root = "main.tex";
      out.files.push_back({out.root, std::format("{}{}\n\\import{{sections/}}{{01-introduction}}\n"
                                                 "\\import{{sections/}}{{02-conclusion}}\n{}",
                                                 preamble, title_frame, document_end)});
      out.files.push_back(
        {"sections/01-introduction.tex", std::format("\\section{{{}}}\n\n{}", f.introduction, f.intro_frame)});
      out.files.push_back(
        {"sections/02-conclusion.tex", std::format("\\section{{{}}}\n\n{}", f.conclusion, f.end_frame)});
      out.folders = {"sections", "images"};
      break;
    case StarterLayout::frames:
      out.root = "main.tex";
      out.files.push_back({out.root, std::format("{}\\import{{frames/}}{{01-title}}\n"
                                                 "\\import{{frames/}}{{02-introduction}}\n"
                                                 "\\import{{frames/}}{{03-conclusion}}\n{}",
                                                 preamble, document_end)});
      out.files.push_back({"frames/01-title.tex", std::string{title_frame}});
      out.files.push_back({"frames/02-introduction.tex", f.intro_frame});
      out.files.push_back({"frames/03-conclusion.tex", f.end_frame});
      out.folders = {"frames", "images"};
      break;
  }
  return out;
}

} // namespace starter_detail

} // namespace deck::beamer

export namespace deck::beamer
{

/// The files of a new deck, or why it cannot be made.
[[nodiscard]] std::expected<StarterDeck, std::string> starter(const Starter& s)
{
  using namespace starter_detail;
  if (auto problem = starter_problem(s))
    return std::unexpected(std::move(*problem));
  const std::string_view theme_engine = starter_engine(s.theme);
  const std::optional<LanguageSetup> language = language_setup(s.language, theme_engine);
  if (!s.language.empty() && !language)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "no setup for the language \"{}\""), s.language));
  return starter_files(s, starter_preamble(s, theme_engine, language), starter_frames(s.words));
}

} // namespace deck::beamer
