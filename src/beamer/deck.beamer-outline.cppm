// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:outline
//
// A whole deck: its files, followed through \input and \import, and an
// outline of what they hold in presentation order: title data, sections,
// frames and each frame's blocks.
//
// Nothing here opens a file. `load` is handed a function that returns a
// file's bytes; the caller decides where they come from.
export module deck.beamer:outline;

import std;
import deck.core;
import :tokens;
import :syntax;
import :catalog;
import :regions;
import :views;
import :bib;

export namespace deck::beamer
{

struct SourceFile
{
  std::string bytes;
  Node tree;
};

/// Returns a file's bytes, or nothing if it cannot be read.
using Reader = std::function<std::optional<std::string>(const std::filesystem::path&)>;

/// Files outlined at most, counting each include as TeX does, once for
/// every time it is reached. A real deck is far below it.
inline constexpr std::size_t max_expansions = 5'000;
/// Files a deck reads at most; past it, more files are reported missing.
/// Otherwise a folder linked into itself with `\subimport` gives ever
/// longer paths.
inline constexpr std::size_t max_files = 2'000;
/// Includes followed one inside another at most. TeX stops at 15, so a
/// deeper deck does not compile, and the recursive walk would overflow
/// Windows' 1 MB main thread stack at `max_files` deep.
inline constexpr std::size_t max_include_depth = 64;

namespace detail
{

/// The commands that declare theorem-like environments.
inline constexpr std::array<std::string_view, 3> theorem_commands{"newtheorem", "spnewtheorem", "declaretheorem"};
/// The commands that load packages by name (`\usepackage[…]{a, b}`).
inline constexpr std::array<std::string_view, 2> package_commands{"usepackage", "RequirePackage"};

/// The names `commands` give in `bytes`, in their first `{…}`.
[[nodiscard]] inline std::vector<std::string> names_after(std::string_view b,
                                                          std::span<const std::string_view> commands)
{
  std::vector<std::string> out;
  each_command(b, commands, [&](std::string_view, std::size_t p) {
    if (const auto names = brace_after(b, p))
      each_name(*names, [&](std::string_view n) { out.emplace_back(n); });
  });
  return out;
}

} // namespace detail

struct Deck
{
  std::filesystem::path root;
  /// Every file reached from the root, by normalized path.
  std::map<std::filesystem::path, SourceFile> files;
  /// The same files in the order TeX reads them: the root, each included
  /// file where it is included, then the bibliographies.
  std::vector<std::filesystem::path> order;
  /// Included files that could not be read.
  std::vector<std::filesystem::path> missing;
  /// More files were included than a deck reads (`max_files`).
  bool too_many_files{false};
  /// The theorem-like environments the deck declares, in its files or its
  /// own packages beside the root, read as blocks like Beamer's `theorem`.
  std::vector<std::string> theorems;
  /// The .bib files the deck names that are in its folder, in the order
  /// named. Each is also in `files`, to be shown and edited; one that cannot
  /// be read is left out for TeX to report.
  std::vector<std::filesystem::path> bibliographies;
};

} // namespace deck::beamer

namespace deck::beamer
{

/// Read `path` into `deck`'s files, in the order TeX reads it.
SourceFile& add_deck_file(Deck& deck, const std::filesystem::path& path, std::string&& bytes)
{
  SourceFile& file = deck.files[path];
  file.bytes = std::move(bytes);
  file.tree = beamer::read(file.bytes);
  deck.order.push_back(path);
  return file;
}

/// The root and the files it includes, directly or not.
void read_included(Deck& deck, const Reader& read, const std::filesystem::path& root_dir)
{
  std::vector<std::filesystem::path> todo{deck.root};
  std::set<std::filesystem::path> tried;
  while (!todo.empty())
  {
    const std::filesystem::path path = todo.back();
    todo.pop_back();
    if (!tried.insert(path).second)
      continue;
    if (deck.files.size() >= max_files)
    {
      deck.too_many_files = true;
      break;
    }

    std::optional<std::string> bytes = read(path);
    if (!bytes)
    {
      deck.missing.push_back(path);
      continue;
    }
    const SourceFile& file = add_deck_file(deck, path, std::move(*bytes));
    // Taken from the back: pushed last to first, so read first to last.
    const std::vector<Include> found = includes(file.tree, file.bytes);
    for (const Include& inc : found | std::views::reverse)
      todo.push_back(resolve(inc, root_dir, path.parent_path()));
  }
}

/// Theorems declared in the deck's files or its own packages. Only one
/// level of packages is read, since deeper ones are rare.
void find_theorems(Deck& deck, const Reader& read, const std::filesystem::path& root_dir)
{
  std::set<std::string> packages;
  for (const auto& [path, file] : deck.files)
  {
    for (std::string& t : detail::names_after(file.bytes, detail::theorem_commands))
      deck.theorems.push_back(std::move(t));
    for (std::string& p : detail::names_after(file.bytes, detail::package_commands))
      packages.insert(std::move(p));
  }
  for (const std::string& p : packages)
  {
    if (p.find_first_of("/\\.") != std::string::npos)
      continue;
    if (const auto sty = read(root_dir / (p + ".sty")))
      for (std::string& t : detail::names_after(*sty, detail::theorem_commands))
        deck.theorems.push_back(std::move(t));
  }
  std::ranges::sort(deck.theorems);
  const auto dup = std::ranges::unique(deck.theorems);
  deck.theorems.erase(dup.begin(), dup.end());
}

/// The bibliography's files, found beside the root as BibTeX and biber
/// find them. Only those in the deck's folder count, since a build copies
/// only that.
void read_bibliographies(Deck& deck, const Reader& read, const std::filesystem::path& root_dir)
{
  std::vector<std::filesystem::path> named;
  for (const auto& [path, file] : deck.files)
    for (const std::string& n : bib_resources(file.bytes))
    {
      const std::filesystem::path bib = (root_dir / n).lexically_normal();
      const std::filesystem::path inside = bib.lexically_relative(root_dir);
      if (inside.empty() || *inside.begin() == "..")
        continue;
      if (!std::ranges::contains(named, bib))
        named.push_back(bib);
    }
  for (const std::filesystem::path& bib : named)
  {
    if (deck.files.contains(bib) || deck.files.size() >= max_files)
      continue;
    std::optional<std::string> bytes = read(bib);
    if (!bytes)
      continue;
    add_deck_file(deck, bib, std::move(*bytes));
    deck.bibliographies.push_back(bib);
  }
}

} // namespace deck::beamer

export namespace deck::beamer
{

/// Read the root file and everything it includes, directly or not.
[[nodiscard]] Deck load(const std::filesystem::path& root, const Reader& read)
{
  Deck deck;
  deck.root = root.lexically_normal();
  const std::filesystem::path root_dir = deck.root.parent_path();
  read_included(deck, read, root_dir);
  find_theorems(deck, read, root_dir);
  read_bibliographies(deck, read, root_dir);
  return deck;
}

enum class OutlineKind : std::uint8_t
{
  section,
  frame,
  opaque,    // a stretch the reader would not interpret
  generated, // a frame a section hook (\AtBeginSection…) makes there
};

struct OutlineEntry
{
  OutlineKind kind{OutlineKind::opaque};
  /// The file the entry is in: a key of `Deck::files`.
  const std::filesystem::path* file{nullptr};
  /// That file's bytes; every span below indexes them.
  std::string_view bytes;
  Span span;
  std::size_t line{1};
  /// Sections: 0 for a part or lecture, 1 section, 2 subsection, 3
  /// subsubsection.
  int level{0};
  /// Sections: the command, e.g. "subsection". Generated frames: the hook,
  /// e.g. "AtBeginSection"; `file`, `span` and `line` are the hook's.
  std::string_view command;
  /// Sections: the title. Generated frames: the title the hook's frame is
  /// given, when it is written out.
  std::optional<Span> title;
  /// Frames: what is inside.
  FrameView view;
};

struct ThemeChoice
{
  std::string_view command; // usetheme, usecolortheme, …
  std::string_view name;
};

struct Outline
{
  std::string_view document_class;
  std::string_view class_options;
  std::optional<std::string_view> title;
  std::optional<std::string_view> subtitle;
  std::optional<std::string_view> author;
  std::optional<std::string_view> institute;
  std::optional<std::string_view> date;
  std::vector<ThemeChoice> themes;

  std::vector<OutlineEntry> entries;
  /// Frames written in the deck.
  std::size_t frames{0};
  /// Frames section hooks make: TeX makes `frames + generated`.
  std::size_t generated{0};
  /// The sum of the frames' slide counts, when every one is known.
  std::optional<int> slides;
  /// The includes were not all followed, past `max_expansions` files or
  /// `max_include_depth` levels. What came before is outlined.
  bool includes_cut{false};
};

} // namespace deck::beamer

namespace deck::beamer
{

/// Whether `s` has control word `w` at `i`, not the start of a longer one.
bool hook_word_at(std::string_view s, std::size_t i, std::string_view w)
{
  if (s.substr(i, w.size()) != w)
    return false;
  const std::size_t end = i + w.size();
  return end >= s.size() || std::isalpha(static_cast<unsigned char>(s[end])) == 0;
}

/// Past `<…>` and `[…]` groups and spaces from `i`.
std::size_t skip_hook_options(std::string_view s, std::size_t i)
{
  while (i < s.size())
  {
    if (is_space(s[i]))
    {
      ++i;
    }
    else if (s[i] == '<' || s[i] == '[')
    {
      const char close = s[i] == '<' ? '>' : ']';
      const std::size_t at = s.find(close, i);
      if (at == std::string_view::npos)
        return s.size();
      i = at + 1;
    }
    else
    {
      break;
    }
  }
  return i;
}

} // namespace deck::beamer

export namespace deck::beamer
{

namespace detail
{

/// The inside of the `{…}` group starting at `open`, and just past it.
[[nodiscard]] std::optional<std::pair<Span, std::size_t>> braced(std::string_view s, std::size_t open)
{
  if (open >= s.size() || s[open] != '{')
    return std::nullopt;
  int depth = 0;
  for (std::size_t i = open; i < s.size(); ++i)
  {
    if (s[i] == '\\')
    {
      ++i;
    }
    else if (s[i] == '{')
    {
      ++depth;
    }
    else if (s[i] == '}' && --depth == 0)
    {
      return std::pair{Span{open + 1, i}, i + 1};
    }
  }
  return std::nullopt;
}

/// The titles of the frames in a hook's text, as spans from its start,
/// when written out. Frames a macro of the deck makes are not seen.
[[nodiscard]] std::vector<std::optional<Span>> hook_frames(std::string_view s)
{
  std::vector<std::optional<Span>> titles;
  // The current frame's title, from a `{…}` at `from` (after options).
  auto title_at = [&](std::size_t from) {
    if (titles.empty() || titles.back())
      return;
    if (const auto g = braced(s, skip_hook_options(s, from)); g && g->first.size() > 0)
      titles.back() = g->first;
  };
  for (std::size_t i = 0; i < s.size(); ++i)
  {
    if (s[i] == '%')
    {
      while (i < s.size() && s[i] != '\n')
        ++i;
      continue;
    }
    if (s[i] != '\\')
      continue;
    if (hook_word_at(s, i, "\\begin{frame}"))
    {
      titles.emplace_back();
      title_at(i + 13);
      i += 12;
    }
    else if (hook_word_at(s, i, "\\frame"))
    {
      titles.emplace_back();
      i += 5;
    }
    else if (hook_word_at(s, i, "\\frametitle"))
    {
      title_at(i + 11);
      i += 10;
    }
    else
    {
      ++i; // a control symbol such as \% or \\ is passed over whole
    }
  }
  return titles;
}

} // namespace detail

} // namespace deck::beamer

namespace deck::beamer
{

/// The titles of the frames a hook's argument `arg` makes, as spans of
/// the file.
std::vector<std::optional<Span>> hook_titles(const std::optional<Span>& arg, std::string_view bytes)
{
  std::vector<std::optional<Span>> titles;
  if (!arg)
    return titles;
  for (const std::optional<Span>& t : detail::hook_frames(text(*arg, bytes)))
    titles.push_back(t ? std::optional{Span{arg->begin + t->begin, arg->begin + t->end}} : std::nullopt);
  return titles;
}

/// A section hook in force: a template entry, and how many frames it makes
/// for an ordinary and a starred section, with the title of the first.
struct OutlineHook
{
  OutlineEntry entry;
  /// One per frame made, its title as a span of the file.
  std::vector<std::optional<Span>> titles;
  std::vector<std::optional<Span>> starred_titles;
};

/// The deck's files walked in presentation order, into an outline.
struct OutlineWalk
{
  const Deck& deck;
  std::filesystem::path root_dir;
  Outline out{};
  int slides{0};
  bool slides_known{true};
  std::vector<const std::filesystem::path*> active{};
  // The hooks in force, by the command they follow ("section", "part"…).
  std::map<std::string, OutlineHook, std::less<>> hooks{};
  std::size_t expansions{0};

  void record_hook(const Command& c, const std::filesystem::path* file, std::string_view bytes)
  {
    const std::string_view name = text(c.name, bytes);
    std::string follows{name.substr(std::string_view{"AtBegin"}.size())};
    for (char& ch : follows)
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    OutlineHook h;
    h.entry.kind = OutlineKind::generated;
    h.entry.file = file;
    h.entry.bytes = bytes;
    h.entry.span = c.span;
    h.entry.line = line_of(bytes, c.span.begin);
    h.entry.command = name;
    // "[{": the starred text, then the text; "{": the text alone. Without
    // the optional argument, starred sections get the text too.
    const bool optional = c.entry->signature == "[{";
    const std::optional<Span> body = optional ? c.args[1] : c.args[0];
    const std::optional<Span> star = optional && c.args[0] ? c.args[0] : body;
    h.titles = hook_titles(body, bytes);
    h.starred_titles = hook_titles(star, bytes);
    hooks.insert_or_assign(std::move(follows), std::move(h));
  }

  /// The frames the hook for `command` makes after it.
  void generate(std::string_view command, bool starred)
  {
    const auto it = hooks.find(command);
    if (it == hooks.end())
      return;
    const OutlineHook& h = it->second;
    for (const std::optional<Span>& title : starred ? h.starred_titles : h.titles)
    {
      OutlineEntry e = h.entry;
      e.title = title;
      out.entries.push_back(std::move(e));
      ++out.generated;
    }
  }

  /// The root's prologue: hooks, the class, title data and themes.
  void preamble(const Node& region, std::string_view bytes, const std::filesystem::path* file)
  {
    for (const Command& c : commands(region, bytes))
    {
      const std::string_view name = text(c.name, bytes);
      auto arg = [&](std::size_t k) -> std::optional<std::string_view> {
        if (!c.args[k])
          return std::nullopt;
        return text(trim(*c.args[k], bytes), bytes);
      };
      switch (c.entry->role)
      {
        case Role::section_hook:
          record_hook(c, file, bytes);
          break;
        case Role::document_class:
          out.document_class = arg(1).value_or("");
          out.class_options = arg(0).value_or("");
          break;
        case Role::title_data:
        {
          // Signatures are "[{" or "{": the text is the last argument.
          const auto value = c.entry->signature == "{" ? arg(0) : arg(1);
          if (name == "title")
            out.title = value;
          if (name == "subtitle")
            out.subtitle = value;
          if (name == "author")
            out.author = value;
          if (name == "institute")
            out.institute = value;
          if (name == "date")
            out.date = value;
          break;
        }
        case Role::theme_choice:
          if (const auto theme = arg(1))
            out.themes.push_back({name, *theme});
          break;
        default:
          break;
      }
    }
  }

  /// A sectioning command, and the frames its hook makes after it.
  void add_section(const Command& c, const OutlineEntry& entry)
  {
    const std::string_view bytes = entry.bytes;
    const std::string_view name = text(c.name, bytes);
    OutlineEntry section = entry;
    section.kind = OutlineKind::section;
    section.span = c.span;
    section.line = line_of(bytes, c.span.begin);
    section.command = name;
    if (name == "section")
      section.level = 1;
    if (name == "subsection")
      section.level = 2;
    if (name == "subsubsection")
      section.level = 3;
    // \section*<mode>[short]{title}; \lecture[short]{title}{label}
    if (name == "lecture")
      section.title = c.args[1];
    else if (name != "appendix")
      section.title = c.args[2];
    // Starred for the hook: a star, or an empty title (beamer
    // tests the title, which \section* leaves empty).
    const bool starred = c.star || !section.title || trim(*section.title, bytes).size() == 0;
    const bool hooked = name != "appendix";
    out.entries.push_back(std::move(section));
    if (hooked)
      generate(name, starred && name != "part" && name != "lecture");
  }

  /// An include in file `path`, walked where it is written.
  void follow_include(const Command& c, std::string_view bytes, const std::filesystem::path& path)
  {
    Include inc;
    inc.command = text(c.name, bytes);
    inc.span = c.span;
    const bool two = c.entry->signature == "{{";
    if (const std::optional<Span>& dir = c.args[0]; two && dir)
      inc.dir = text(*dir, bytes);
    const auto& file = two ? c.args[1] : c.args[0];
    if (!file)
      return;
    inc.file = text(*file, bytes);
    walk(resolve(inc, root_dir, path.parent_path()));
  }

  /// What is between frames: hooks, sections and includes.
  void interlude(const Node& region, const OutlineEntry& entry, const std::filesystem::path& path)
  {
    for (const Command& c : commands(region, entry.bytes))
    {
      if (c.entry->role == Role::section_hook)
        record_hook(c, entry.file, entry.bytes);
      else if (c.entry->role == Role::section)
        add_section(c, entry);
      else if (c.entry->role == Role::include)
        follow_include(c, entry.bytes, path);
    }
  }

  /// One region of file `path`, which is `deck.files`' key `file`.
  void read_region(const Node& region, const std::filesystem::path& path, const std::filesystem::path* file,
                   std::string_view bytes)
  {
    OutlineEntry entry;
    entry.file = file;
    entry.bytes = bytes;
    entry.span = region.span;
    entry.line = line_of(bytes, region.span.begin);

    switch (static_cast<RegionKind>(region.kind))
    {
      case RegionKind::prologue:
        if (path == deck.root)
          preamble(region, bytes, file);
        break;
      case RegionKind::interlude:
        interlude(region, entry, path);
        break;
      case RegionKind::frame:
        entry.kind = OutlineKind::frame;
        entry.view = view(region, bytes, deck.theorems);
        ++out.frames;
        if (entry.view.slides)
          slides += *entry.view.slides;
        else
          slides_known = false;
        out.entries.push_back(std::move(entry));
        break;
      case RegionKind::opaque:
        entry.kind = OutlineKind::opaque;
        slides_known = false;
        out.entries.push_back(std::move(entry));
        break;
      default:
        break;
    }
  }

  void walk(const std::filesystem::path& path)
  {
    const auto it = deck.files.find(path);
    if (it == deck.files.end())
      return;
    if (std::ranges::contains(active, &it->first))
      return; // an include loop
    if (active.size() >= max_include_depth || ++expansions > max_expansions)
    {
      out.includes_cut = true;
      return;
    }
    active.push_back(&it->first);
    for (const Node& region : it->second.tree.children)
      read_region(region, path, &it->first, it->second.bytes);
    active.pop_back();
  }
};

} // namespace deck::beamer

export namespace deck::beamer
{

/// The deck in presentation order. Views point into `deck`, which must
/// outlive the result and must not change.
[[nodiscard]] Outline outline(const Deck& deck)
{
  OutlineWalk walker{deck, deck.root.parent_path()};
  walker.walk(deck.root);
  if (walker.slides_known)
    walker.out.slides = walker.slides;
  return std::move(walker.out);
}

/// One line of text from a stretch of source: white space collapsed, cut
/// to `width` bytes without splitting a UTF-8 character.
[[nodiscard]] std::string snippet(std::string_view source, std::size_t width)
{
  std::string out;
  bool gap = false;
  for (const char c : source)
  {
    if (is_space(c))
    {
      gap = !out.empty();
      continue;
    }
    if (gap)
      out += ' ';
    gap = false;
    out += c;
  }
  if (out.size() <= width)
    return out;
  std::size_t cut = width;
  while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0u) == 0x80)
    --cut;
  out.resize(cut);
  out += "...";
  return out;
}

/// The slides an overlay stands for, as text: "2-", "3", "1-2, 4".
[[nodiscard]] std::string describe(std::span<const SlideRange> ranges)
{
  std::string out;
  for (const SlideRange& r : ranges)
  {
    if (!out.empty())
      out += ", ";
    if (!r.to)
      out += std::format("{}-", r.from);
    else if (*r.to == r.from)
      out += std::format("{}", r.from);
    else
      out += std::format("{}-{}", r.from, *r.to);
  }
  return out;
}

} // namespace deck::beamer

namespace deck::beamer
{

/// When a block is shown, as noted after it: "  [slides 2-]".
std::string overlay_note(const Overlay& ov, std::string_view bytes)
{
  if (!ov.present())
    return std::string{};
  std::string how;
  switch (ov.form)
  {
    case OverlayForm::wrapper:
      how = std::format(", \\{}", text(ov.command, bytes));
      break;
    case OverlayForm::inherited:
      how = ", list default";
      break;
    default:
      break;
  }
  if (ov.evaluated)
    return std::format("  [slides {}{}]", describe(ov.ranges), how);
  return std::format("  [<{}> not worked out{}]", text(ov.spec, bytes), how);
}

/// An outline being written as indented text.
struct OutlineText
{
  static constexpr std::size_t width = 72;

  bool paths{false};
  std::string out{};
  /// The sections and subsections so far.
  std::size_t sections{0};

  void line(int indent, std::string_view textual)
  {
    out.append(static_cast<std::size_t>(indent) * 2, ' ');
    out += textual;
    out += '\n';
  }

  /// The title data, class, themes and counts.
  void heading(const Outline& o)
  {
    if (o.title)
      line(0, std::format("Title:     {}", snippet(*o.title, width)));
    if (o.subtitle && !o.subtitle->empty())
      line(0, std::format("Subtitle:  {}", snippet(*o.subtitle, width)));
    if (o.author)
      line(0, std::format("Author:    {}", snippet(*o.author, width)));
    if (o.institute)
      line(0, std::format("Institute: {}", snippet(*o.institute, width)));
    if (o.date && !o.date->empty())
      line(0, std::format("Date:      {}", snippet(*o.date, width)));
    if (!o.document_class.empty())
      line(0, o.class_options.empty()
                ? std::format("Class:     {}", o.document_class)
                : std::format("Class:     {} [{}]", o.document_class, snippet(o.class_options, width)));
    for (const ThemeChoice& t : o.themes)
      line(0, std::format("Theme:     {} ({})", t.name, t.command));
    line(0, o.slides ? std::format("Frames:    {}, slides: {}", o.frames, *o.slides)
                     : std::format("Frames:    {}, slides: not known without "
                                   "compiling",
                                   o.frames));
    if (o.generated > 0)
      line(0, std::format("Made by section hooks: {} more frame{}", o.generated, o.generated == 1 ? "" : "s"));
  }

  /// An item's line, showing its first paragraph, which is taken out of
  /// `children` so it is not shown again.
  static std::string item_text(const Block& b, std::string_view bytes, const std::string& label,
                               const std::string& when, std::span<const Block>& children, std::size_t& skipped)
  {
    std::string own;
    if (!children.empty() && children[0].kind == BlockKind::text && children[0].span.begin == b.content.begin &&
        !children[0].overlay.present())
    {
      own = snippet(text(children[0].content, bytes), width);
      children = children.subspan(1);
      skipped = 1;
    }
    return label.empty() ? std::format("item     {}{}", own, when)
                         : std::format("item     [{}] {}{}", label, own, when);
  }

  /// A table's line: its size and its first row.
  static std::string table_text(const Block& b, std::string_view bytes, std::string_view name, const std::string& when)
  {
    std::size_t columns = 0;
    for (const auto& row : b.rows)
    {
      std::size_t n = 0;
      for (const Cell& c : row)
        n += static_cast<std::size_t>(c.columns);
      columns = std::max(columns, n);
    }
    std::string first;
    if (!b.rows.empty())
      for (const Cell& c : b.rows[0])
        first += std::format("{}{}", first.empty() ? "" : " | ", text(c.content, bytes));
    return std::format("{}  {}x{}  {}{}", name, b.rows.size(), columns, snippet(first, width), when);
  }

  /// A block's line. Children it shows on it are taken out of `children`,
  /// and counted in `skipped`.
  static std::string block_text(const Block& b, std::string_view bytes, std::span<const Block>& children,
                                std::size_t& skipped)
  {
    const std::string when = overlay_note(b.overlay, bytes);
    const std::string_view name = text(b.name, bytes);
    const std::string label = b.label ? snippet(text(*b.label, bytes), width) : std::string{};
    switch (b.kind)
    {
      case BlockKind::text:
        return std::format("text     {}{}", snippet(text(b.content, bytes), width), when);
      case BlockKind::item:
        return item_text(b, bytes, label, when, children, skipped);
      case BlockKind::list:
        return b.options ? std::format("{} [{}]{}", name, text(*b.options, bytes), when)
                         : std::format("{}{}", name, when);
      case BlockKind::block:
        return label.empty() ? std::format("{}{}", name, when) : std::format("{} \"{}\"{}", name, label, when);
      case BlockKind::columns:
        return std::format("columns{}", when);
      case BlockKind::column:
        return std::format("column   {}{}", label, when);
      case BlockKind::image:
        return b.options ? std::format("image    {} [{}]{}", text(b.content, bytes),
                                       snippet(text(*b.options, bytes), width), when)
                         : std::format("image    {}{}", text(b.content, bytes), when);
      case BlockKind::math:
        return std::format("math     {}{}", snippet(text(b.content, bytes), width), when);
      case BlockKind::table:
        return table_text(b, bytes, name, when);
      case BlockKind::generated:
      case BlockKind::pause:
      case BlockKind::container:
        return std::format("{}{}", name, when);
      case BlockKind::group:
        return std::format("group{}", when);
      case BlockKind::listing:
        return std::format("listing  {}{}", name, when);
      case BlockKind::raw:
        return name.empty() ? std::format("raw{}", when) : std::format("raw      {}{}", name, when);
    }
    return std::string{};
  }

  /// A block and, below it, its children; `path` is its address.
  void block(const Block& b, std::string_view bytes, int indent, const std::string& path)
  {
    std::span<const Block> children = b.children;
    std::size_t skipped = 0;
    const std::string textual = block_text(b, bytes, children, skipped);
    line(indent, paths ? std::format("{:<8}{}", path, textual) : textual);
    for (std::size_t k = 0; k < children.size(); ++k)
      block(children[k], bytes, indent + 1, std::format("{}.{}", path, k + 1 + skipped));
  }

  /// Frame `number`, with what is in it.
  void frame(const OutlineEntry& e, std::size_t number, const std::string& where)
  {
    const FrameView& v = e.view;
    out += '\n';
    const std::string title = v.title ? std::format(" \"{}\"", snippet(text(*v.title, e.bytes), width)) : std::string{};
    const std::string slides = !v.slides        ? "slides not known"
                               : *v.slides == 1 ? "1 slide"
                                                : std::format("{} slides", *v.slides);
    line(0, std::format("Frame {}{}  ({})  {}", number, title, slides, where));
    if (v.subtitle)
      line(2, std::format("subtitle {}", snippet(text(*v.subtitle, e.bytes), width)));
    if (v.options_span)
      line(2, std::format("options  {}", text(*v.options_span, e.bytes)));
    if (v.transition)
      line(2, std::format("transition {}", text(*v.transition, e.bytes)));
    for (std::size_t k = 0; k < v.blocks.size(); ++k)
      block(v.blocks[k], e.bytes, 2, std::format("{}", k + 1));
    for (const Span note : v.notes)
      line(2, std::format("note     {}", snippet(text(note, e.bytes), width)));
  }

  /// A section's line. With `paths` it is numbered among sections and
  /// subsections from 1, as `beambu edit --section` takes it.
  std::string section_text(const OutlineEntry& e)
  {
    ++sections;
    const std::string name = paths ? std::format("{} {}", e.command, sections) : std::string{e.command};
    return e.title ? std::format("{}: {}", name, snippet(text(*e.title, e.bytes), width)) : name;
  }

  /// One entry; `number` counts the frames so far.
  void entry(const OutlineEntry& e, const std::filesystem::path& base, std::size_t& number)
  {
    const std::string where = std::format("{}:{}", e.file->lexically_relative(base).generic_string(), e.line);
    switch (e.kind)
    {
      case OutlineKind::section:
        out += '\n';
        line(std::max(0, e.level - 1), section_text(e));
        break;
      case OutlineKind::opaque:
        out += '\n';
        line(0, std::format("Not interpreted ({} bytes)  {}", e.span.size(), where));
        break;
      case OutlineKind::generated:
        out += '\n';
        line(0, e.title
                  ? std::format("Made by \\{} \"{}\"  {}", e.command, snippet(text(*e.title, e.bytes), width), where)
                  : std::format("Made by \\{}  {}", e.command, where));
        break;
      case OutlineKind::frame:
        frame(e, ++number, where);
        break;
    }
  }
};

} // namespace deck::beamer

export namespace deck::beamer
{

/// The outline as indented text, for the command line and for tests.
/// File names are shown relative to `base`. With `paths`, each block is
/// preceded by its path (`2.1`), the address `beambu edit` takes, and each
/// section by its number, which `beambu edit --section` takes.
[[nodiscard]] std::string render(const Outline& o, const std::filesystem::path& base, bool paths = false)
{
  OutlineText t{paths};
  t.heading(o);
  std::size_t number = 0;
  for (const OutlineEntry& e : o.entries)
    t.entry(e, base, number);
  return std::move(t.out);
}

} // namespace deck::beamer
