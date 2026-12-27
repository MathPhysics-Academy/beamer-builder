// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:catalog
//
// One table of every Beamer construct the app does more than keep. The reader
// asks it "what is \foo?", the Format sidebar asks it "which controls apply
// here?", and the writer asks it "how is this spelled?". It is plain data: no
// entry holds code, so the same table can later be loaded from a file.
export module deck.beamer:catalog;

import std;

export namespace deck::beamer
{

/// How a construct is written in the source. The code that finds one and
/// writes one back exists once per shape.
enum class Shape : std::uint8_t
{
  command,      // \name with arguments
  environment,  // \begin{name} … \end{name}
  option_key,   // key or key=value in the […] of `host`
  class_option, // key or key=value in \documentclass[…]
};

/// What the reader builds when it meets the construct.
enum class Role : std::uint8_t
{
  none, // only a control in the sidebar; nothing to build
  frame,
  frame_title,
  frame_subtitle,
  note,
  transition,
  list,
  item,
  block,
  columns,
  column,
  image,
  display_math,
  tabular, // tabular and relatives: rows of cells
  generated,
  pause,
  wrapper,        // \uncover<…>{…} and relatives: one overlay, one argument
  overlay_marker, // \onslide<…> with no argument
  alternatives,   // \alt, \temporal: several arguments, one shown at a time
  container,      // an environment whose content is ordinary blocks
  inline_style,   // \alert{…}, \textbf{…}
  section,
  section_hook, // \AtBeginSection and relatives: what each section adds
  title_data,
  document_class,
  include,
  theme_choice,
  theme_setting,
};

/// Which selection the construct belongs to in the Format sidebar.
enum class Scope : std::uint8_t
{
  inline_text,
  block,
  frame,
  deck,
  theme,
};

/// How the sidebar presents it.
enum class Control : std::uint8_t
{
  none,
  toggle,
  choice,
  number,
  length,
  text,
  slides, // "appears on" a range of slides
  file,
  colour,
};

enum class Level : std::uint8_t
{
  edit, // structured editing
  show, // recognized; edited as source
};

/// Where the construct is defined, which decides what the "exists" test
/// looks at.
enum class Origin : std::uint8_t
{
  beamer,
  latex, // the kernel or a standard class
  graphicx,
  amsmath,
  import,   // the `import` package
  tabularx, // the `tabularx` package
  biblatex, // the `biblatex` package
  listings, // the `listings` package
};

struct Entry
{
  /// Stable name used in code, tests and settings.
  std::string_view id;
  Shape shape{Shape::command};
  Role role{Role::none};
  /// Every spelling, separated by spaces. For a choice among several
  /// environments or commands these are the alternatives.
  std::string_view names;
  /// For `option_key`: the command or environment whose option list holds
  /// the key. Empty otherwise.
  std::string_view host;
  /// The arguments in order, one character each:
  ///   *  optional star        <  optional overlay specification
  ///   [  optional […]         {  required {…}
  std::string_view signature;
  Scope scope{Scope::block};
  Control control{Control::none};
  /// Allowed values separated by spaces, when there is a fixed set.
  std::string_view values;
  Level level{Level::show};
  Origin origin{Origin::beamer};
};

/// The names of an entry, one at a time.
[[nodiscard]] std::vector<std::string_view> names_of(const Entry& entry)
{
  std::vector<std::string_view> out;
  for (const auto part : std::views::split(entry.names, ' '))
  {
    const std::string_view name{part.begin(), part.end()};
    if (!name.empty())
      out.push_back(name);
  }
  return out;
}

} // namespace deck::beamer

namespace deck::beamer
{

namespace rows
{

using enum Shape;
using enum Role;

inline constexpr auto table = std::to_array<Entry>({
  // --- Frame ------------------------------------------------------------
  {"frame", environment, frame, "frame", "", "<[[{{", Scope::frame, Control::none, "", Level::edit, Origin::beamer},
  {"frame.title", command, frame_title, "frametitle", "", "<[{", Scope::frame, Control::text, "", Level::edit,
   Origin::beamer},
  {"frame.subtitle", command, frame_subtitle, "framesubtitle", "", "<{", Scope::frame, Control::text, "", Level::edit,
   Origin::beamer},
  {"frame.option.plain", option_key, none, "plain", "frame", "", Scope::frame, Control::toggle, "", Level::edit,
   Origin::beamer},
  {"frame.option.squeeze", option_key, none, "squeeze", "frame", "", Scope::frame, Control::toggle, "", Level::edit,
   Origin::beamer},
  {"frame.option.noframenumbering", option_key, none, "noframenumbering", "frame", "", Scope::frame, Control::toggle,
   "", Level::edit, Origin::beamer},
  {"frame.option.fragile", option_key, none, "fragile", "frame", "", Scope::frame, Control::choice, "singleslide",
   Level::edit, Origin::beamer},
  {"frame.option.allowframebreaks", option_key, none, "allowframebreaks", "frame", "", Scope::frame, Control::number,
   "", Level::edit, Origin::beamer},
  {"frame.option.allowdisplaybreaks", option_key, none, "allowdisplaybreaks", "frame", "", Scope::frame,
   Control::number, "", Level::edit, Origin::beamer},
  {"frame.option.shrink", option_key, none, "shrink", "frame", "", Scope::frame, Control::number, "", Level::edit,
   Origin::beamer},
  {"frame.option.label", option_key, none, "label", "frame", "", Scope::frame, Control::text, "", Level::edit,
   Origin::beamer},
  {"frame.option.environment", option_key, none, "environment", "frame", "", Scope::frame, Control::text, "",
   Level::show, Origin::beamer},
  {"frame.align", option_key, none, "t c b s", "frame", "", Scope::frame, Control::choice, "t c b s", Level::edit,
   Origin::beamer},
  {"frame.transition", command, transition,
   "transblindshorizontal transblindsvertical transboxin transboxout "
   "transcover transdissolve transfade transfly transglitter transpush "
   "transreplace transsplitverticalin transsplitverticalout "
   "transsplithorizontalin transsplithorizontalout transwipe",
   "", "<[", Scope::frame, Control::choice, "", Level::edit, Origin::beamer},
  {"frame.transition.duration", command, transition, "transduration", "", "<{", Scope::frame, Control::number, "",
   Level::edit, Origin::beamer},
  {"frame.note", command, note, "note", "", "<[{", Scope::frame, Control::text, "", Level::edit, Origin::beamer},

  // --- Overlays ---------------------------------------------------------
  {"overlay.wrapper", command, wrapper, "uncover only visible invisible", "", "<{", Scope::block, Control::slides, "",
   Level::edit, Origin::beamer},
  {"overlay.onslide", command, overlay_marker, "onslide", "", "<", Scope::block, Control::slides, "", Level::edit,
   Origin::beamer},
  {"overlay.alt", command, alternatives, "alt", "", "<{{", Scope::block, Control::slides, "", Level::show,
   Origin::beamer},
  {"overlay.temporal", command, alternatives, "temporal", "", "<{{{", Scope::block, Control::slides, "", Level::show,
   Origin::beamer},
  {"overlay.pause", command, pause, "pause", "", "[", Scope::block, Control::none, "", Level::edit, Origin::beamer},
  {"overlay.environment", environment, container, "onlyenv uncoverenv visibleenv invisibleenv actionenv altenv", "",
   "<", Scope::block, Control::slides, "", Level::show, Origin::beamer},
  {"overlay.area", environment, container, "overlayarea overprint", "", "", Scope::block, Control::none, "",
   Level::show, Origin::beamer},

  // --- Content inside a frame --------------------------------------------
  {"list.kind", environment, list, "itemize enumerate description", "", "[", Scope::block, Control::choice,
   "itemize enumerate description", Level::edit, Origin::beamer},
  {"item", command, item, "item", "", "<[", Scope::block, Control::slides, "", Level::edit, Origin::beamer},
  {"block.kind", environment, block, "block alertblock exampleblock", "", "<{<", Scope::block, Control::choice,
   "block alertblock exampleblock", Level::edit, Origin::beamer},
  {"theorem.kind", environment, block,
   "theorem corollary lemma fact problem solution definition definitions "
   "example examples proof",
   "", "<[<", Scope::block, Control::choice,
   "theorem corollary lemma fact problem solution definition definitions "
   "example examples proof",
   Level::edit, Origin::beamer},
  {"columns", environment, columns, "columns", "", "[", Scope::block, Control::none, "", Level::edit, Origin::beamer},
  {"columns.align", option_key, none, "t c b T", "columns", "", Scope::block, Control::choice, "t c b T", Level::edit,
   Origin::beamer},
  {"columns.onlytextwidth", option_key, none, "onlytextwidth", "columns", "", Scope::block, Control::toggle, "",
   Level::edit, Origin::beamer},
  {"columns.totalwidth", option_key, none, "totalwidth", "columns", "", Scope::block, Control::length, "", Level::edit,
   Origin::beamer},
  {"column", environment, column, "column", "", "[{", Scope::block, Control::length, "", Level::edit, Origin::beamer},
  {"column.command", command, column, "column", "", "[{", Scope::block, Control::length, "", Level::edit,
   Origin::beamer},
  {"image", command, image, "includegraphics", "", "<[{", Scope::block, Control::file, "", Level::edit,
   Origin::graphicx},
  {"image.width", option_key, none, "width", "includegraphics", "", Scope::block, Control::length, "", Level::edit,
   Origin::graphicx},
  {"image.height", option_key, none, "height", "includegraphics", "", Scope::block, Control::length, "", Level::edit,
   Origin::graphicx},
  {"image.scale", option_key, none, "scale", "includegraphics", "", Scope::block, Control::number, "", Level::edit,
   Origin::graphicx},
  {"image.keepaspectratio", option_key, none, "keepaspectratio", "includegraphics", "", Scope::block, Control::toggle,
   "", Level::edit, Origin::graphicx},
  {"image.angle", option_key, none, "angle", "includegraphics", "", Scope::block, Control::number, "", Level::show,
   Origin::graphicx},
  // A code listing's language and line numbers. The languages are the
  // commonest of `listings`' own.
  {"listing.language", option_key, none, "language", "lstlisting", "", Scope::block, Control::choice,
   "Python C C++ Java Haskell Lua Matlab R Ruby bash SQL HTML XML TeX", Level::edit, Origin::listings},
  {"listing.numbers", option_key, none, "numbers", "lstlisting", "", Scope::block, Control::choice, "left right",
   Level::edit, Origin::listings},
  {"math.display", environment, display_math, "equation equation* displaymath", "", "", Scope::block, Control::text, "",
   Level::edit, Origin::latex},
  {"math.display.ams", environment, display_math,
   "align align* gather gather* multline multline* flalign flalign* "
   "alignat alignat*",
   "", "", Scope::block, Control::text, "", Level::edit, Origin::amsmath},
  // Tables: the column spec is the last argument; the cells are edited
  // in a grid.
  {"table.tabular", environment, tabular, "tabular", "", "[{", Scope::block, Control::none, "", Level::edit,
   Origin::latex},
  {"table.tabular.width", environment, tabular, "tabular*", "", "{[{", Scope::block, Control::none, "", Level::edit,
   Origin::latex},
  {"table.tabularx", environment, tabular, "tabularx", "", "{[{", Scope::block, Control::none, "", Level::edit,
   Origin::tabularx},
  // A block's alignment, an environment around it that is renamed, never
  // nested.
  {"block.align", environment, container, "flushleft center flushright", "", "", Scope::block, Control::choice,
   "flushleft center flushright", Level::edit, Origin::latex},
  {"container.latex", environment, container, "figure table minipage quote quotation verse", "", "", Scope::block,
   Control::none, "", Level::show, Origin::latex},
  {"container.beamer", environment, container, "structureenv alertenv beamercolorbox beamerboxesrounded", "", "",
   Scope::block, Control::none, "", Level::show, Origin::beamer},
  {"generated.titlepage", command, generated, "titlepage maketitle", "", "", Scope::block, Control::none, "",
   Level::edit, Origin::beamer},
  {"generated.contents", command, generated, "tableofcontents", "", "[", Scope::block, Control::none, "", Level::edit,
   Origin::beamer},
  {"generated.sectionpage", command, generated, "sectionpage subsectionpage partpage", "", "", Scope::block,
   Control::none, "", Level::edit, Origin::beamer},
  // The bibliography, typeset from the deck's .bib files, where its entries
  // are edited.
  {"generated.bibliography", command, generated, "bibliography bibliographystyle", "", "{", Scope::block, Control::none,
   "", Level::show, Origin::latex},
  {"generated.printbibliography", command, generated, "printbibliography", "", "[", Scope::block, Control::none, "",
   Level::show, Origin::biblatex},

  // --- Inline -----------------------------------------------------------
  {"style.alert", command, inline_style, "alert", "", "<{", Scope::inline_text, Control::toggle, "", Level::edit,
   Origin::beamer},
  {"style.structure", command, inline_style, "structure", "", "<{", Scope::inline_text, Control::toggle, "",
   Level::edit, Origin::beamer},
  {"style.emphasis", command, inline_style, "emph", "", "<{", Scope::inline_text, Control::toggle, "", Level::edit,
   Origin::latex},
  {"style.bold", command, inline_style, "textbf", "", "<{", Scope::inline_text, Control::toggle, "", Level::edit,
   Origin::latex},
  {"style.italic", command, inline_style, "textit", "", "<{", Scope::inline_text, Control::toggle, "", Level::edit,
   Origin::latex},
  {"style.typewriter", command, inline_style, "texttt", "", "<{", Scope::inline_text, Control::toggle, "", Level::edit,
   Origin::latex},
  {"style.colour", command, inline_style, "textcolor", "", "<{{", Scope::inline_text, Control::colour, "", Level::edit,
   Origin::latex},

  // --- Deck -------------------------------------------------------------
  {"deck.class", command, document_class, "documentclass", "", "[{", Scope::deck, Control::none, "", Level::show,
   Origin::latex},
  {"deck.aspectratio", class_option, none, "aspectratio", "documentclass", "", Scope::deck, Control::choice,
   "2013 1610 169 149 141 54 43 32", Level::edit, Origin::beamer},
  {"deck.fontsize", class_option, none, "8pt 9pt 10pt smaller 11pt 12pt bigger 14pt 17pt 20pt", "documentclass", "",
   Scope::deck, Control::choice, "8pt 9pt 10pt smaller 11pt 12pt bigger 14pt 17pt 20pt", Level::edit, Origin::beamer},
  {"deck.variant", class_option, none, "handout trans", "documentclass", "", Scope::deck, Control::choice,
   "handout trans", Level::edit, Origin::beamer},
  {"deck.draft", class_option, none, "draft", "documentclass", "", Scope::deck, Control::toggle, "", Level::edit,
   Origin::beamer},
  {"deck.ignorenonframetext", class_option, none, "ignorenonframetext", "documentclass", "", Scope::deck,
   Control::toggle, "", Level::edit, Origin::beamer},
  {"deck.align", class_option, none, "t c", "documentclass", "", Scope::deck, Control::choice, "t c", Level::edit,
   Origin::beamer},
  {"deck.compress", class_option, none, "compress", "documentclass", "", Scope::deck, Control::toggle, "", Level::edit,
   Origin::beamer},
  {"deck.onlytextwidth", class_option, none, "onlytextwidth", "documentclass", "", Scope::deck, Control::toggle, "",
   Level::edit, Origin::beamer},
  {"deck.theorems", class_option, none, "envcountsect notheorems noamsthm noamssymb", "documentclass", "", Scope::deck,
   Control::toggle, "", Level::edit, Origin::beamer},
  {"deck.equations", class_option, none, "leqno fleqn", "documentclass", "", Scope::deck, Control::toggle, "",
   Level::edit, Origin::beamer},
  {"deck.title", command, title_data, "title", "", "[{", Scope::deck, Control::text, "", Level::edit, Origin::beamer},
  {"deck.subtitle", command, title_data, "subtitle", "", "[{", Scope::deck, Control::text, "", Level::edit,
   Origin::beamer},
  {"deck.author", command, title_data, "author", "", "[{", Scope::deck, Control::text, "", Level::edit, Origin::beamer},
  {"deck.institute", command, title_data, "institute", "", "[{", Scope::deck, Control::text, "", Level::edit,
   Origin::beamer},
  {"deck.date", command, title_data, "date", "", "[{", Scope::deck, Control::text, "", Level::edit, Origin::beamer},
  {"deck.titlegraphic", command, title_data, "titlegraphic", "", "{", Scope::deck, Control::text, "", Level::edit,
   Origin::beamer},
  {"deck.subject", command, title_data, "subject", "", "{", Scope::deck, Control::text, "", Level::edit,
   Origin::beamer},
  {"deck.keywords", command, title_data, "keywords", "", "{", Scope::deck, Control::text, "", Level::edit,
   Origin::beamer},
  {"deck.section", command, section, "part section subsection subsubsection", "", "*<[{", Scope::deck, Control::text,
   "", Level::edit, Origin::beamer},
  {"deck.lecture", command, section, "lecture", "", "[{{", Scope::deck, Control::text, "", Level::show, Origin::beamer},
  {"deck.appendix", command, section, "appendix", "", "<", Scope::deck, Control::none, "", Level::edit, Origin::beamer},
  // What each \section (and so on) adds, typically a contents frame. The
  // optional argument is for starred sections (beamerbasesection.sty).
  {"deck.section_hook", command, section_hook, "AtBeginSection AtBeginSubsection AtBeginSubsubsection", "", "[{",
   Scope::deck, Control::none, "", Level::show, Origin::beamer},
  {"deck.part_hook", command, section_hook, "AtBeginPart AtBeginLecture", "", "{", Scope::deck, Control::none, "",
   Level::show, Origin::beamer},
  {"deck.include", command, include, "input include", "", "{", Scope::deck, Control::file, "", Level::edit,
   Origin::latex},
  {"deck.import", command, include, "import subimport inputfrom subinputfrom includefrom subincludefrom", "", "{{",
   Scope::deck, Control::file, "", Level::edit, Origin::import},

  // --- Themes -----------------------------------------------------------
  {"theme.choose", command, theme_choice, "usetheme usecolortheme usefonttheme useinnertheme useoutertheme", "", "[{",
   Scope::theme, Control::choice, "", Level::edit, Origin::beamer},
  {"theme.colour", command, theme_setting, "setbeamercolor", "", "*{{", Scope::theme, Control::colour, "", Level::edit,
   Origin::beamer},
  {"theme.font", command, theme_setting, "setbeamerfont", "", "*{{", Scope::theme, Control::text, "", Level::edit,
   Origin::beamer},
  {"theme.template", command, theme_setting, "setbeamertemplate", "", "{[", Scope::theme, Control::choice, "",
   Level::edit, Origin::beamer},
  {"theme.covered", command, theme_setting, "setbeamercovered", "", "{", Scope::theme, Control::choice,
   "invisible transparent dynamic", Level::edit, Origin::beamer},
});

} // namespace rows

using rows::table;

struct Index
{
  std::unordered_map<std::string_view, const Entry*> commands;
  std::unordered_map<std::string_view, const Entry*> environments;
  // Keyed by "host key".
  std::unordered_map<std::string, const Entry*> options;
};

const Index& index()
{
  static const Index built = [] {
    Index ix;
    for (const Entry& e : table)
    {
      for (const std::string_view name : names_of(e))
      {
        switch (e.shape)
        {
          case Shape::command:
            ix.commands.emplace(name, &e);
            break;
          case Shape::environment:
            ix.environments.emplace(name, &e);
            break;
          case Shape::option_key:
          case Shape::class_option:
            ix.options.emplace(std::format("{} {}", e.host, name), &e);
            break;
        }
      }
    }
    return ix;
  }();
  return built;
}

} // namespace deck::beamer

export namespace deck::beamer
{

/// Every entry, in table order.
[[nodiscard]] std::span<const Entry> catalog() { return table; }

/// The entry for `\name`, given without the backslash.
[[nodiscard]] const Entry* find_command(std::string_view name)
{
  const auto& map = index().commands;
  const auto it = map.find(name);
  return it == map.end() ? nullptr : it->second;
}

/// The entry for `\begin{name}`.
[[nodiscard]] const Entry* find_environment(std::string_view name)
{
  const auto& map = index().environments;
  const auto it = map.find(name);
  return it == map.end() ? nullptr : it->second;
}

/// The entry for `key` in the option list of `host`, e.g. ("frame",
/// "plain") or ("documentclass", "aspectratio").
[[nodiscard]] const Entry* find_option(std::string_view host, std::string_view key)
{
  const auto& map = index().options;
  const auto it = map.find(std::format("{} {}", host, key));
  return it == map.end() ? nullptr : it->second;
}

[[nodiscard]] constexpr std::string_view name_of(Shape shape)
{
  switch (shape)
  {
    case Shape::command:
      return "command";
    case Shape::environment:
      return "environment";
    case Shape::option_key:
      return "option key";
    case Shape::class_option:
      return "class option";
  }
  return "?";
}

[[nodiscard]] constexpr std::string_view name_of(Scope scope)
{
  switch (scope)
  {
    case Scope::inline_text:
      return "inline";
    case Scope::block:
      return "block";
    case Scope::frame:
      return "frame";
    case Scope::deck:
      return "deck";
    case Scope::theme:
      return "theme";
  }
  return "?";
}

[[nodiscard]] constexpr std::string_view name_of(Level level) { return level == Level::edit ? "Edit" : "Show"; }

} // namespace deck::beamer
