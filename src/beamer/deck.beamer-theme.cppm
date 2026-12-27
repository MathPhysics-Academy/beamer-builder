// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:theme
//
// A deck's look as its root file's preamble writes it: the theme lines and
// the `\setbeamercolor` overrides, read and changed one line at a time for
// the Format sidebar's Theme group.
module;
// The Theme tab's labels are marked for translation with this, which
// lupdate finds; the window translates them where it shows them.
// The module takes no Qt.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.beamer:theme;

import std;
import deck.core;
import :tokens;
import :syntax;
import :regions;
import :catalog;
import :views;
import :edits;
import :results;

export namespace deck::beamer
{

/// Beamer's own color, font, inner and outer themes, as in TeX Live 2025.
inline constexpr std::array<std::string_view, 19> beamer_colour_themes{
  "albatross", "beaver", "beetle",  "crane",    "default",    "dolphin", "dove",      "fly",   "lily",     "monarca",
  "orchid",    "rose",   "seagull", "seahorse", "sidebartab", "spruce",  "structure", "whale", "wolverine"};
inline constexpr std::array<std::string_view, 6> beamer_font_themes{
  "default", "professionalfonts", "serif", "structurebold", "structureitalicserif", "structuresmallcapsserif"};
inline constexpr std::array<std::string_view, 5> beamer_inner_themes{"circles", "default", "inmargin", "rectangles",
                                                                     "rounded"};
inline constexpr std::array<std::string_view, 9> beamer_outer_themes{
  "default", "infolines", "miniframes", "shadow", "sidebar", "smoothbars", "smoothtree", "split", "tree"};

/// One theme line.
struct ThemeUse
{
  std::string_view command;    // "usetheme"
  Span source;                 // the whole command
  std::optional<Span> options; // inside […]
  Span name;                   // inside {…}
};

/// One color override.
struct ColourUse
{
  std::string name; // "structure", "frametitle"
  Span source;
  Span spec; // inside the second {…}: fg=…, bg=…
  std::optional<std::string> fg;
  std::optional<std::string> bg;
};

/// The colors the Theme group offers, with which of foreground and
/// background each takes.
struct ColourSlot
{
  std::string_view name;
  std::string_view label;
  bool fg;
  bool bg;
};
inline constexpr std::array<ColourSlot, 10> colour_slots{{
  {"structure", QT_TRANSLATE_NOOP("Theme", "Accent"), true, false},
  {"normal text", QT_TRANSLATE_NOOP("Theme", "Text"), true, false},
  {"background canvas", QT_TRANSLATE_NOOP("Theme", "Background"), false, true},
  {"frametitle", QT_TRANSLATE_NOOP("Theme", "Frame title"), true, true},
  {"title", QT_TRANSLATE_NOOP("Theme", "Title page title"), true, true},
  //: A color of the theme: text emphasized with the alert command (red by default).
  {"alerted text", QT_TRANSLATE_NOOP("Theme", "Alerted text"), true, false},
  // The bars of the head and foot, darkest first, as the outer themes
  // (infolines, the Madrid family's) paint them.
  {"palette primary", QT_TRANSLATE_NOOP("Theme", "Bars: first"), true, true},
  {"palette secondary", QT_TRANSLATE_NOOP("Theme", "Bars: second"), true, true},
  {"palette tertiary", QT_TRANSLATE_NOOP("Theme", "Bars: third"), true, true},
  {"palette quaternary", QT_TRANSLATE_NOOP("Theme", "Bars: fourth"), true, true},
}};

} // namespace deck::beamer

namespace deck::beamer
{

namespace theme_detail
{

/// Whether a `%` before `at` on its line comments it out.
[[nodiscard]] bool commented_out(std::string_view s, std::size_t at)
{
  const std::size_t from = line_begin(s, at);
  return s.substr(from, at - from).contains('%');
}

/// `fg=a, bg={b,c}`: each key's value, commas inside braces kept.
[[nodiscard]] std::map<std::string, std::string> keys_of(std::string_view spec)
{
  std::map<std::string, std::string> out;
  int depth = 0;
  std::size_t start = 0;
  auto take = [&](std::size_t end) {
    const std::string_view part = spec.substr(start, end - start);
    const std::size_t eq = part.find('=');
    if (eq == std::string_view::npos)
      return;
    out[std::string{trimmed(part.substr(0, eq))}] = std::string{trimmed(part.substr(eq + 1))};
  };
  for (std::size_t i = 0; i < spec.size(); ++i)
  {
    if (spec[i] == '{')
      ++depth;
    if (spec[i] == '}')
      --depth;
    if (spec[i] == ',' && depth == 0)
    {
      take(i);
      start = i + 1;
    }
  }
  take(spec.size());
  return out;
}

/// Where a new preamble line goes: after the last of `after` that ends
/// its line, else after `\documentclass`, else before `\begin{document}`.
[[nodiscard]] std::optional<std::size_t> new_line_at(std::string_view bytes, const Node& file,
                                                     std::span<const Span> after)
{
  for (auto it = after.rbegin(); it != after.rend(); ++it)
    if (ends_line(bytes, it->end))
      return line_after(bytes, it->end);
  for (const Command& c : prologue_commands(bytes, file))
    if (text(c.name, bytes) == "documentclass" && ends_line(bytes, c.span.end))
      return line_after(bytes, c.span.end);
  const std::size_t doc = bytes.find("\\begin{document}");
  if (doc == std::string_view::npos || !starts_line(bytes, doc))
    return std::nullopt;
  return line_begin(bytes, doc);
}

/// A package line of the preamble, from the backslash to the closing brace,
/// and the packages it names.
struct PackageLine
{
  Span span;
  std::vector<std::string_view> names;
};

/// The root file's package lines, in order, outside comments. They are not
/// in the catalog, so `commands` does not list them.
[[nodiscard]] std::vector<PackageLine> package_lines(std::string_view bytes, const Node& file)
{
  std::vector<PackageLine> out;
  for (const Node& region : file.children)
  {
    if (region.kind != std::to_underlying(RegionKind::prologue))
      continue;
    const std::string_view s = text(region.span, bytes);
    for (std::size_t at = s.find('\\'); at != std::string_view::npos; at = s.find('\\', at + 1))
    {
      if (commented_out(s, at))
        continue;
      std::size_t end = control_word_end(s, at);
      const std::string_view word = s.substr(at + 1, end - at - 1);
      if (word != "usepackage" && word != "RequirePackage")
        continue;
      while (end < s.size() && (s[end] == ' ' || s[end] == '\t'))
        ++end;
      if (end < s.size() && s[end] == '[')
      {
        const std::size_t close = s.find(']', end);
        if (close == std::string_view::npos)
          continue;
        end = close + 1;
      }
      while (end < s.size() && (s[end] == ' ' || s[end] == '\t'))
        ++end;
      if (end >= s.size() || s[end] != '{')
        continue;
      const std::size_t close = s.find('}', end);
      if (close == std::string_view::npos)
        continue;
      PackageLine p;
      p.span = {region.span.begin + at, region.span.begin + close + 1};
      for (const auto part : std::views::split(s.substr(end + 1, close - end - 1), ','))
        if (const std::string_view name = trimmed(std::string_view{part.begin(), part.end()}); !name.empty())
          p.names.push_back(name);
      out.push_back(std::move(p));
    }
  }
  return out;
}

} // namespace theme_detail

export {

  /// A splice adding `lines` to the root file's preamble after
  /// `\documentclass`, else before `\begin{document}`. Used for builds of a
  /// copy, such as a handout.
  [[nodiscard]] EditResult add_preamble_lines(std::string_view bytes, const Node& file,
                                              std::span<const std::string> lines)
  {
    const auto at = theme_detail::new_line_at(bytes, file, {});
    if (!at)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
    std::string written;
    for (const std::string& line : lines)
      written += std::format("{}{}", line, line_ending(bytes));
    return std::vector<Splice>{{{*at, *at}, std::move(written)}};
  }

  /// Whether the root file's preamble loads `package`, alone or in a list,
  /// or for ctex, through a ctex document class.
  [[nodiscard]] bool loads_package(std::string_view bytes, const Node& file, std::string_view package)
  {
    for (const theme_detail::PackageLine& p : theme_detail::package_lines(bytes, file))
      if (std::ranges::contains(p.names, package))
        return true;
    if (package != "ctex")
      return false;
    for (const Command& c : prologue_commands(bytes, file))
    {
      const std::optional<Span>& cls = c.args[1];
      if (text(c.name, bytes) == "documentclass" && cls && trimmed(text(*cls, bytes)).starts_with("ctex"))
        return true;
    }
    return false;
  }

  /// A splice naming the deck's engine in its `% !TEX program = …` line,
  /// changing the one at the top of the file or adding a new first line.
  [[nodiscard]] EditResult set_program_line(std::string_view bytes, std::string_view engine)
  {
    const std::string line = std::format("% !TEX program = {}", engine);
    std::size_t at = 0;
    while (at < bytes.size())
    {
      std::size_t end = bytes.find('\n', at);
      if (end == std::string_view::npos)
        end = bytes.size();
      std::string_view l = bytes.substr(at, end - at);
      if (l.ends_with('\r'))
        l.remove_suffix(1);
      const std::string_view bare = trimmed(l);
      if (!bare.empty() && !bare.starts_with('%'))
        break;
      if (!bare.empty() && program_comment(bytes.substr(at, end - at)))
      {
        const std::size_t from = at + static_cast<std::size_t>(bare.data() - l.data());
        return std::vector<Splice>{{{from, from + bare.size()}, line}};
      }
      at = end + 1;
    }
    return std::vector<Splice>{{{0, 0}, line + std::string{line_ending(bytes)}}};
  }

  /// A splice adding `\usepackage[<encoding>]{fontenc}` after the preamble's
  /// last fontenc line, so the new encoding wins, else after `\documentclass`.
  [[nodiscard]] EditResult add_font_encoding(std::string_view bytes, const Node& file, std::string_view encoding)
  {
    std::vector<Span> fontenc;
    for (const theme_detail::PackageLine& p : theme_detail::package_lines(bytes, file))
      if (std::ranges::contains(p.names, "fontenc"))
        fontenc.push_back(p.span);
    const auto at = theme_detail::new_line_at(bytes, file, fontenc);
    if (!at)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
    return std::vector<Splice>{
      {{*at, *at}, std::format("\\usepackage[{}]{{fontenc}}{}", encoding, line_ending(bytes))}};
  }

  /// A splice adding `\usepackage{<package>}` to the root file's
  /// preamble, after its last package line, else after `\documentclass`;
  /// none when a line of the preamble loads it already.
  [[nodiscard]] EditResult add_package(std::string_view bytes, const Node& file, std::string_view package)
  {
    std::vector<Span> lines;
    for (const theme_detail::PackageLine& p : theme_detail::package_lines(bytes, file))
    {
      if (std::ranges::contains(p.names, package))
        return std::vector<Splice>{};
      lines.push_back(p.span);
    }
    const auto at = theme_detail::new_line_at(bytes, file, lines);
    if (!at)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
    return std::vector<Splice>{{{*at, *at}, std::format("\\usepackage{{{}}}{}", package, line_ending(bytes))}};
  }

  /// A splice giving `package` the options `options` with a
  /// `\PassOptionsToPackage` line just before `\documentclass`, so it also
  /// reaches a package the class loads.
  [[nodiscard]] EditResult pass_package_options(std::string_view bytes, const Node& file, std::string_view package,
                                                std::string_view options)
  {
    for (const Command& c : prologue_commands(bytes, file))
      if (text(c.name, bytes) == "documentclass" && starts_line(bytes, c.span.begin))
      {
        const std::size_t at = line_begin(bytes, c.span.begin);
        return std::vector<Splice>{
          {{at, at}, std::format("\\PassOptionsToPackage{{{}}}{{{}}}{}", options, package, line_ending(bytes))}};
      }
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
  }

  /// The theme lines of the root file's preamble, in order.
  [[nodiscard]] std::vector<ThemeUse> theme_uses(std::string_view bytes, const Node& file)
  {
    std::vector<ThemeUse> out;
    for (const Command& c : prologue_commands(bytes, file))
    {
      const std::string_view name = text(c.name, bytes);
      const std::optional<Span>& theme = c.args[1];
      if (!std::ranges::contains(theme_commands, name) || !theme)
        continue;
      out.push_back({name, c.span, c.args[0], *theme});
    }
    return out;
  }

  /// The theme a command chooses: the last such line's name.
  [[nodiscard]] std::optional<std::string> theme_of(std::string_view bytes, const Node& file, std::string_view command)
  {
    std::optional<std::string> out;
    for (const ThemeUse& u : theme_uses(bytes, file))
      if (u.command == command)
        out = std::string{text(u.name, bytes)};
    return out;
  }

  /// The `\setbeamercolor` lines of the root file's preamble, in order.
  [[nodiscard]] std::vector<ColourUse> colour_uses(std::string_view bytes, const Node& file)
  {
    std::vector<ColourUse> out;
    for (const Command& c : prologue_commands(bytes, file))
    {
      const std::optional<Span>& key = c.args[0];
      const std::optional<Span>& spec = c.args[1];
      if (text(c.name, bytes) != "setbeamercolor" || !key || !spec)
        continue;
      ColourUse u;
      u.name = std::string{trimmed(text(*key, bytes))};
      u.source = c.span;
      u.spec = *spec;
      const auto keys = theme_detail::keys_of(text(*spec, bytes));
      if (const auto it = keys.find("fg"); it != keys.end())
        u.fg = it->second;
      if (const auto it = keys.find("bg"); it != keys.end())
        u.bg = it->second;
      out.push_back(std::move(u));
    }
    return out;
  }

  /// Choose `name` with `command`, or remove every such line with `nullopt`.
  /// The last such line changes in place and drops the old theme's options;
  /// a new one goes after the other theme lines, else after `\documentclass`.
  [[nodiscard]] EditResult set_theme(std::string_view bytes, const Node& file, std::string_view command,
                                     std::optional<std::string_view> name)
  {
    using namespace commands_detail;
    if (!std::ranges::contains(theme_commands, command))
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` does not choose a theme"), command));
    if (name)
    {
      if (name->empty())
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no theme named"));
      if (auto bad = argument_problem(*name))
        return std::unexpected(*bad);
    }
    const std::vector<ThemeUse> all = theme_uses(bytes, file);
    std::vector<const ThemeUse*> same;
    for (const ThemeUse& u : all)
      if (u.command == command)
        same.push_back(&u);
    std::vector<Splice> splices;
    if (name && !same.empty())
    {
      const ThemeUse& last = *same.back();
      if (text(last.name, bytes) == *name)
        return std::vector<Splice>{};
      splices.push_back({last.name, std::string{*name}});
      if (last.options)
        splices.push_back({{last.options->begin - 1, last.options->end + 1}, {}});
    }
    else if (name)
    {
      std::vector<Span> after;
      for (const ThemeUse& u : all)
        after.push_back(u.source);
      const auto at = theme_detail::new_line_at(bytes, file, after);
      if (!at)
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
      splices.push_back({{*at, *at}, std::format("\\{}{{{}}}{}", command, *name, line_ending(bytes))});
    }
    else
    {
      if (same.empty())
        return std::vector<Splice>{};
      for (const ThemeUse* u : same)
        splices.push_back({command_removal(bytes, u->source), {}});
    }
    return finish(bytes, std::move(splices),
                  [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                    if (auto bad = file_check(bytes, after, 0))
                      return bad;
                    const Node tree = read(after);
                    if (theme_of(after, tree, command) != (name ? std::optional<std::string>{*name} : std::nullopt))
                      return std::format(QT_TRANSLATE_NOOP("Messages", "\\{} would be read differently"), command);
                    return std::nullopt;
                  });
  }

  // --- Theme options ----------------------------------------------------------------

  /// One option a theme file declares, for `\usetheme[…]{…}`.
  struct ThemeOption
  {
    std::string name; // "compress", "progressbar", "titleformat plain"
    /// The values a choice key takes (pgfkeys' `.is choice`); empty for others.
    std::vector<std::string> choices;
    /// Whether it is written `name=value`: its code uses the value, or it is
    /// a choice.
    bool takes_value{false};
    /// The value it takes written bare (`\DeclareOptionBeamer{shadow}[true]`).
    std::optional<std::string> fallback;
    /// "true"/"false" options: written bare or `=false`.
    [[nodiscard]] bool is_switch() const
    { return takes_value && choices.empty() && (fallback == "true" || fallback == "false"); }
    friend bool operator==(const ThemeOption& a, const ThemeOption& b)
    { return a.name == b.name && a.choices == b.choices && a.takes_value == b.takes_value && a.fallback == b.fallback; }
  };

} // export

namespace theme_detail
{

/// The balanced `{…}` (or `[…]`) group starting at `p`, its inside, and
/// where it ends; nothing when `p` does not start one.
[[nodiscard]] std::optional<std::pair<std::string_view, std::size_t>> group_at(std::string_view s, std::size_t p)
{
  while (p < s.size() && is_space(s[p]))
    ++p;
  if (p >= s.size() || (s[p] != '{' && s[p] != '['))
    return std::nullopt;
  const char open = s[p];
  const char close = open == '{' ? '}' : ']';
  int depth = 0;
  for (std::size_t q = p; q < s.size(); ++q)
  {
    if (s[q] == '\\')
    {
      ++q;
      continue;
    }
    if (s[q] == '%')
    { // a comment runs to the line's end
      const std::size_t nl = s.find('\n', q);
      if (nl == std::string_view::npos)
        return std::nullopt;
      q = nl;
      continue;
    }
    if (s[q] == open)
      ++depth;
    if (s[q] == close && --depth == 0)
      return std::pair{s.substr(p + 1, q - p - 1), q + 1};
    if (open == '[' && s[q] == '{')
    { // braces inside brackets
      const auto inner = group_at(s, q);
      if (!inner)
        return std::nullopt;
      q = inner->second - 1;
    }
  }
  return std::nullopt;
}

/// `s` cut at commas outside braces, each part trimmed, empty parts left out.
[[nodiscard]] std::vector<std::string_view> comma_parts(std::string_view s)
{
  std::vector<std::string_view> out;
  int depth = 0;
  std::size_t start = 0;
  auto take = [&](std::size_t end) {
    const std::string_view part = trimmed(s.substr(start, end - start));
    if (!part.empty())
      out.push_back(part);
  };
  for (std::size_t i = 0; i < s.size(); ++i)
  {
    if (s[i] == '\\')
    {
      ++i;
      continue;
    }
    if (s[i] == '{')
      ++depth;
    if (s[i] == '}')
      --depth;
    if (s[i] == ',' && depth == 0)
    {
      take(i);
      start = i + 1;
    }
  }
  take(s.size());
  return out;
}

/// The text without its `%` comments.
[[nodiscard]] std::string without_comments(std::string_view s)
{
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i)
  {
    if (s[i] == '\\' && i + 1 < s.size())
    {
      out += s[i];
      out += s[++i];
      continue;
    }
    if (s[i] == '%')
    {
      while (i < s.size() && s[i] != '\n')
        ++i;
      if (i < s.size())
        out += '\n';
      continue;
    }
    out += s[i];
  }
  return out;
}

} // namespace theme_detail

export {

  /// The options a theme file declares with `\DeclareOptionBeamer`, in
  /// order. Beamer passes a theme line's options to that file alone.
  [[nodiscard]] std::vector<ThemeOption> declared_options(std::string_view sty)
  {
    const std::string s = theme_detail::without_comments(sty);
    std::vector<ThemeOption> out;
    constexpr std::string_view cmd = "\\DeclareOptionBeamer";
    for (std::size_t at = s.find(cmd); at != std::string::npos; at = s.find(cmd, at + 1))
    {
      std::size_t p = at + cmd.size();
      if (p < s.size() && (s[p] == '*' || std::isalpha(static_cast<unsigned char>(s[p]))))
        continue;
      const auto name = theme_detail::group_at(s, p);
      if (!name || s[p] == '[')
        continue;
      ThemeOption o;
      o.name = std::string{trimmed(name->first)};
      p = name->second;
      while (p < s.size() && is_space(s[p]))
        ++p;
      if (p < s.size() && s[p] == '[')
      {
        const auto fallback = theme_detail::group_at(s, p);
        if (!fallback)
          continue;
        o.fallback = std::string{trimmed(fallback->first)};
        p = fallback->second;
      }
      const auto code = theme_detail::group_at(s, p);
      if (!code)
        continue;
      o.takes_value = code->first.find("#1") != std::string_view::npos;
      if (o.takes_value && o.fallback && o.fallback->empty())
        o.takes_value = false;
      if (o.name.empty() || std::ranges::any_of(out, [&](const auto& k) { return k.name == o.name; }))
        continue;
      out.push_back(std::move(o));
    }
    return out;
  }

  /// The pgfkeys family a theme takes its options through, such as
  /// "metropolis" from `\ProcessPgfOptions{/metropolis}`.
  [[nodiscard]] std::optional<std::string> pgf_options_family(std::string_view sty)
  {
    const std::string s = theme_detail::without_comments(sty);
    for (const std::string_view cmd : {"\\ProcessPgfOptions", "\\ProcessPgfPackageOptions"})
    {
      const std::size_t at = s.find(cmd);
      if (at == std::string::npos)
        continue;
      const auto g = theme_detail::group_at(s, at + cmd.size());
      if (!g)
        continue;
      std::string_view f = trimmed(g->first);
      while (f.starts_with('/'))
        f.remove_prefix(1);
      while (f.ends_with('/'))
        f.remove_suffix(1);
      if (!f.empty())
        return std::string{f};
    }
    return std::nullopt;
  }

} // export

namespace theme_detail
{

/// A pgfkeys key as a theme's `\pgfkeys` defines it.
struct PgfKey
{
  bool choice{false};
  bool value{false};
  std::vector<std::string> values;
};

/// The keys a file defines, by full path, and the paths in the order first
/// met.
struct PgfKeys
{
  std::map<std::string, PgfKey> keys;
  std::vector<std::string> order;

  PgfKey& key(const std::string& path)
  {
    if (!keys.contains(path))
      order.push_back(path);
    return keys[path];
  }
};

/// `rel` as a full path, from the path `.cd` last went to.
[[nodiscard]] std::string pgf_path(const std::string& current, std::string_view rel)
{
  if (rel.starts_with('/'))
    return std::string{rel};
  return current.empty() ? std::string{rel} : std::format("{}/{}", current, rel);
}

/// The keys one `\pgfkeys{…}` defines, following `.cd`.
void pgf_group_keys(std::string_view body, PgfKeys& keys)
{
  std::string current;
  for (const std::string_view entry : comma_parts(body))
  {
    const std::size_t eq = entry.find('=');
    const std::string_view lhs = trimmed(entry.substr(0, eq));
    const std::string_view rhs = eq == std::string_view::npos ? std::string_view{} : trimmed(entry.substr(eq + 1));
    if (lhs == ".is choice")
    {
      keys.key(current).choice = true;
      continue;
    }
    const std::size_t slash = lhs.rfind("/.");
    if (slash == std::string_view::npos)
      continue;
    const std::string_view handler = lhs.substr(slash + 1);
    const std::string path = pgf_path(current, lhs.substr(0, slash));
    if (handler == ".cd")
    {
      current = path;
    }
    else if (handler == ".is choice")
    {
      keys.key(path).choice = true;
    }
    else if (handler.starts_with(".code") || handler.starts_with(".style"))
    {
      PgfKey& k = keys.key(path);
      if (rhs.find("#1") != std::string_view::npos)
        k.value = true;
    }
  }
}

/// Every key the `\pgfkeys` of `s` (without comments) define, a choice's
/// values its children with code.
[[nodiscard]] PgfKeys pgf_keys(std::string_view s)
{
  PgfKeys keys;
  constexpr std::string_view cmd = "\\pgfkeys";
  for (std::size_t at = s.find(cmd); at != std::string::npos; at = s.find(cmd, at + 1))
  {
    const std::size_t p = at + cmd.size();
    if (p < s.size() && std::isalpha(static_cast<unsigned char>(s[p])))
      continue;
    const auto body = group_at(s, p);
    if (!body || s[p] == '[')
      continue;
    pgf_group_keys(body->first, keys);
  }
  // A choice's values are its children with code.
  for (const std::string& path : keys.order)
  {
    const std::size_t cut = path.rfind('/');
    if (cut == std::string::npos || cut == 0)
      continue;
    const auto parent = keys.keys.find(path.substr(0, cut));
    if (parent != keys.keys.end() && parent->second.choice)
      parent->second.values.push_back(path.substr(cut + 1));
  }
  return keys;
}

/// `n` without its spaces.
[[nodiscard]] std::string squeezed(std::string_view n)
{
  std::string t;
  for (const char c : n)
    if (c != ' ')
      t += c;
  return t;
}

} // namespace theme_detail

export {

  /// The options a file's `\pgfkeys{…}` defines under `/<family>/` and one
  /// level below, as `.search also` reaches. A key whose code takes no `#1`
  /// is a switch written bare.
  [[nodiscard]] std::vector<ThemeOption> pgf_options(std::string_view sty, std::string_view family)
  {
    using namespace theme_detail;
    const std::string s = without_comments(sty);
    const std::string root = std::format("/{}", family);
    const PgfKeys keys = pgf_keys(s);
    std::vector<ThemeOption> out;
    for (const std::string& path : keys.order)
    {
      if (!path.starts_with(root + "/"))
        continue;
      std::string_view rest = std::string_view{path}.substr(root.size() + 1);
      for (const std::string_view sub : {"inner/", "outer/", "color/", "font/"})
        if (rest.starts_with(sub))
          rest.remove_prefix(sub.size());
      if (rest.empty() || rest.find('/') != std::string_view::npos)
        continue; // a choice's value
      const PgfKey& k = keys.keys.at(path);
      ThemeOption o;
      o.name = std::string{rest};
      o.choices = k.values;
      o.takes_value = k.choice || k.value;
      if (k.choice && k.values.empty())
        continue;
      // An alias without its spaces (`titleformattitle`) of one listed already.
      if (std::ranges::any_of(out, [&](const auto& x) { return squeezed(x.name) == squeezed(o.name); }))
        continue;
      out.push_back(std::move(o));
    }
    return out;
  }

  /// The other theme files a theme file loads, as (command, name):
  /// `\useoutertheme{metropolis}` gives ("useoutertheme", "metropolis").
  [[nodiscard]] std::vector<std::pair<std::string, std::string>> loaded_themes(std::string_view sty)
  {
    const std::string s = theme_detail::without_comments(sty);
    std::vector<std::pair<std::string, std::string>> out;
    for (const std::string_view command : theme_commands)
    {
      const std::string cmd = std::format("\\{}", command);
      for (std::size_t at = s.find(cmd); at != std::string::npos; at = s.find(cmd, at + 1))
      {
        std::size_t p = at + cmd.size();
        if (p < s.size() && std::isalpha(static_cast<unsigned char>(s[p])))
          continue;
        while (p < s.size() && is_space(s[p]))
          ++p;
        if (p < s.size() && s[p] == '[')
        {
          const auto opt = theme_detail::group_at(s, p);
          if (!opt)
            continue;
          p = opt->second;
        }
        const auto name = theme_detail::group_at(s, p);
        if (!name)
          continue;
        for (const std::string_view n : theme_detail::comma_parts(name->first))
          out.emplace_back(std::string{command}, std::string{n});
      }
    }
    return out;
  }

  /// What a theme file names that may sit beside it: the packages it loads
  /// and the pictures it draws, as written.
  struct NamedFiles
  {
    std::vector<std::string> packages;
    std::vector<std::string> pictures;
  };

  [[nodiscard]] NamedFiles named_files(std::string_view sty)
  {
    const std::string s = theme_detail::without_comments(sty);
    NamedFiles out;
    // The braced argument after `cmd`, past any […] (and `skip` braced ones).
    auto each = [&](std::string_view cmd, int skip, auto&& take) {
      for (std::size_t at = s.find(cmd); at != std::string::npos; at = s.find(cmd, at + 1))
      {
        std::size_t p = at + cmd.size();
        if (p < s.size() && std::isalpha(static_cast<unsigned char>(s[p])))
          continue;
        bool ok = true;
        int braced = 0;
        while (ok)
        {
          while (p < s.size() && is_space(s[p]))
            ++p;
          if (p >= s.size())
          {
            ok = false;
            break;
          }
          const auto g = theme_detail::group_at(s, p);
          if (!g)
          {
            ok = false;
            break;
          }
          const bool is_brace = s[p] == '{';
          p = g->second;
          if (!is_brace)
            continue;
          if (braced++ == skip)
          {
            take(g->first);
            break;
          }
        }
      }
    };
    for (const std::string_view cmd : {"\\RequirePackage", "\\usepackage"})
      each(cmd, 0, [&](std::string_view arg) {
        for (const std::string_view p : theme_detail::comma_parts(arg))
          out.packages.emplace_back(p);
      });
    each("\\includegraphics", 0, [&](std::string_view arg) { out.pictures.emplace_back(trimmed(arg)); });
    each("\\pgfdeclareimage", 1, [&](std::string_view arg) { out.pictures.emplace_back(trimmed(arg)); });
    return out;
  }

  /// An options list (`compress, footline=empty`) as (key, value) pairs, a
  /// key written bare without a value.
  [[nodiscard]] std::vector<std::pair<std::string, std::optional<std::string>>> option_pairs(std::string_view written)
  {
    std::vector<std::pair<std::string, std::optional<std::string>>> out;
    for (const std::string_view part : theme_detail::comma_parts(written))
    {
      const std::size_t eq = part.find('=');
      if (eq == std::string_view::npos)
      {
        out.emplace_back(std::string{part}, std::nullopt);
      }
      else
      {
        out.emplace_back(std::string{trimmed(part.substr(0, eq))}, std::string{trimmed(part.substr(eq + 1))});
      }
    }
    return out;
  }

  /// An options list with `name` set to `value` or taken out with `nullopt`,
  /// the others kept in order. An empty inner optional writes `name` bare.
  [[nodiscard]] std::string with_option(std::string_view written, std::string_view name,
                                        std::optional<std::optional<std::string>> value)
  {
    auto pairs = option_pairs(written);
    bool found = false;
    std::erase_if(pairs, [&](auto& p) {
      if (p.first != name)
        return false;
      if (!value || found)
        return true;
      p.second = *value;
      found = true;
      return false;
    });
    if (value && !found)
      pairs.emplace_back(std::string{name}, *value);
    std::string out;
    for (const auto& [k, v] : pairs)
    {
      if (!out.empty())
        out += ", ";
      out += k;
      if (v)
        out += std::format("={}", *v);
    }
    return out;
  }

  /// A template and the predefined choices it can be set to with no
  /// arguments (`\setbeamertemplate{name}[choice]`).
  struct TemplateDefinition
  {
    std::string name;
    std::vector<std::string> choices;
    friend bool operator==(const TemplateDefinition& a, const TemplateDefinition& b)
    { return a.name == b.name && a.choices == b.choices; }
  };

} // export

namespace theme_detail
{

/// The choices the files define for each template, the templates in the
/// order first met, and the parents with their children.
struct DefinedChoices
{
  std::map<std::string, std::vector<std::string>> choices;
  std::vector<std::string> order;
  std::vector<std::pair<std::string, std::vector<std::string>>> parents;

  void add(const std::string& name, const std::string& choice)
  {
    if (name.empty() || choice.empty())
      return;
    // Named through a macro (`sidebar \beamer@sidebarside`): no name to offer.
    for (const std::string_view part : {std::string_view{name}, std::string_view{choice}})
      if (part.find('\\') != std::string_view::npos || part.find('#') != std::string_view::npos)
        return;
    if (!choices.contains(name))
      order.push_back(name);
    auto& list = choices[name];
    if (!std::ranges::contains(list, choice))
      list.push_back(choice);
  }
};

/// `\defbeamertemplatealias{name}{made}`, from `p` after the command.
void template_alias(std::string_view s, std::size_t p, DefinedChoices& defs)
{
  const auto name = group_at(s, p);
  if (!name)
    return;
  const auto made = group_at(s, name->second);
  if (!made)
    return;
  defs.add(std::string{trimmed(name->first)}, std::string{trimmed(made->first)});
}

/// `\defbeamertemplateparent{name}[choice]{children}`, from `p` after the
/// command.
void template_parent(std::string_view s, std::size_t p, DefinedChoices& defs)
{
  const auto name = group_at(s, p);
  if (!name)
    return;
  p = name->second;
  while (p < s.size() && is_space(s[p]))
    ++p;
  if (p < s.size() && s[p] == '[')
  {
    const auto choice = group_at(s, p);
    if (!choice)
      return;
    p = choice->second;
  }
  const auto children = group_at(s, p);
  if (!children)
    return;
  std::vector<std::string> kids;
  for (const std::string_view k : comma_parts(children->first))
    kids.emplace_back(trimmed(k));
  defs.parents.emplace_back(std::string{trimmed(name->first)}, std::move(kids));
}

/// `\defbeamertemplate<mode>{name}{choice}[arguments][default]`, from `p`
/// after the command: added when it can be chosen bare.
void template_choice(std::string_view s, std::size_t p, DefinedChoices& defs)
{
  if (p < s.size() && s[p] == '*')
    ++p;
  if (p < s.size() && std::isalpha(static_cast<unsigned char>(s[p])))
    return;
  while (p < s.size() && is_space(s[p]))
    ++p;
  if (p < s.size() && s[p] == '<')
  { // a mode: <presentation>
    const std::size_t close = s.find('>', p);
    if (close == std::string::npos)
      return;
    p = close + 1;
  }
  const auto name = group_at(s, p);
  if (!name || s[p] == '[')
    return;
  const auto choice = group_at(s, name->second);
  if (!choice || s[std::min(s.find_first_not_of(" \t\r\n", name->second), s.size() - 1)] != '{')
    return;
  // [arguments][default for the first]: chosen bare only with a default
  // or no arguments.
  p = choice->second;
  while (p < s.size() && is_space(s[p]))
    ++p;
  bool bare = true;
  if (p < s.size() && s[p] == '[')
  {
    const auto count = group_at(s, p);
    if (!count)
      return;
    const std::string_view n = trimmed(count->first);
    std::size_t q = count->second;
    while (q < s.size() && (s[q] == ' ' || s[q] == '\t'))
      ++q;
    const bool has_default = q < s.size() && s[q] == '[';
    bare = n == "0" || n.empty() || has_default;
  }
  if (bare)
    defs.add(std::string{trimmed(name->first)}, std::string{trimmed(choice->first)});
}

/// Give each parent the choices all its children have, working out the
/// children first.
void parent_choices(DefinedChoices& defs)
{
  for (std::size_t round = 0; round < 3; ++round)
    for (const auto& [parent, kids] : defs.parents)
    {
      std::optional<std::vector<std::string>> common;
      for (const std::string& k : kids)
      {
        const auto it = defs.choices.find(k);
        if (it == defs.choices.end())
        {
          common = std::vector<std::string>{};
          break;
        }
        if (!common)
        {
          common = it->second;
        }
        else
        {
          std::erase_if(*common, [&](const std::string& c) { return !std::ranges::contains(it->second, c); });
        }
      }
      if (!common || common->empty())
        continue;
      for (const std::string& c : *common)
        defs.add(parent, c);
    }
}

} // namespace theme_detail

export {

  /// Every template the files define a choice for, by name. Only choices
  /// that can be chosen bare count, and a parent has the choices all its
  /// children have.
  [[nodiscard]] std::vector<TemplateDefinition> defined_templates(std::span<const std::string> files)
  {
    using namespace theme_detail;
    DefinedChoices defs;
    for (const std::string& file : files)
    {
      const std::string s = without_comments(file);
      constexpr std::string_view def = "\\defbeamertemplate";
      for (std::size_t at = s.find(def); at != std::string::npos; at = s.find(def, at + 1))
      {
        const std::size_t p = at + def.size();
        const std::string_view rest = std::string_view{s}.substr(p);
        if (rest.starts_with("alias"))
          template_alias(s, p + 5, defs);
        else if (rest.starts_with("parent"))
          template_parent(s, p + 6, defs);
        else
          template_choice(s, p, defs);
      }
    }
    parent_choices(defs);
    std::vector<TemplateDefinition> out;
    for (const std::string& name : defs.order)
      out.push_back({name, defs.choices.at(name)});
    std::ranges::sort(out, {}, &TemplateDefinition::name);
    return out;
  }

  /// Every font the files name with `\setbeamerfont{name}` (or `*`), sorted.
  [[nodiscard]] std::vector<std::string> defined_fonts(std::span<const std::string> files)
  {
    std::set<std::string> names;
    for (const std::string& file : files)
    {
      const std::string s = theme_detail::without_comments(file);
      constexpr std::string_view cmd = "\\setbeamerfont";
      for (std::size_t at = s.find(cmd); at != std::string::npos; at = s.find(cmd, at + 1))
      {
        std::size_t p = at + cmd.size();
        if (p < s.size() && s[p] == '*')
          ++p;
        if (p < s.size() && std::isalpha(static_cast<unsigned char>(s[p])))
          continue;
        const auto name = theme_detail::group_at(s, p);
        if (!name || s[std::min(s.find_first_not_of(" \t\r\n", p), s.size() - 1)] != '{')
          continue;
        const std::string_view n = trimmed(name->first);
        if (!n.empty() && n.find('#') == std::string_view::npos && n.find('\\') == std::string_view::npos)
          names.emplace(n);
      }
    }
    return {names.begin(), names.end()};
  }

  /// The options written on the last line of `command`.
  [[nodiscard]] std::string theme_options_of(std::string_view bytes, const Node& file, std::string_view command)
  {
    std::string out;
    for (const ThemeUse& u : theme_uses(bytes, file))
      if (u.command == command)
        out = u.options ? std::string{trimmed(text(*u.options, bytes))} : "";
    return out;
  }

  /// Write `options` on the last line of `command` (`\usetheme[options]{…}`);
  /// empty takes the brackets away.
  [[nodiscard]] EditResult set_theme_options(std::string_view bytes, const Node& file, std::string_view command,
                                             std::string_view options)
  {
    using namespace commands_detail;
    const std::string_view written = trimmed(options);
    if (auto bad = argument_problem(written))
      return std::unexpected(*bad);
    {
      int depth = 0;
      for (const char c : written)
      {
        if (c == '{')
          ++depth;
        if (c == '}')
          --depth;
        if (c == ']' && depth == 0)
          return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a ] would end the options here; put it in braces"));
      }
    }
    const ThemeUse* last = nullptr;
    const std::vector<ThemeUse> all = theme_uses(bytes, file);
    for (const ThemeUse& u : all)
      if (u.command == command)
        last = &u;
    if (last == nullptr)
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "the preamble has no \\{}"), command));
    std::vector<Splice> splices;
    if (last->options)
    {
      if (trimmed(text(*last->options, bytes)) == written)
        return std::vector<Splice>{};
      if (written.empty())
        splices.push_back({{last->options->begin - 1, last->options->end + 1}, {}});
      else
        splices.push_back({*last->options, std::string{written}});
    }
    else
    {
      if (written.empty())
        return std::vector<Splice>{};
      const std::size_t at = last->source.begin + 1 + command.size();
      splices.push_back({{at, at}, std::format("[{}]", written)});
    }
    return finish(
      bytes, std::move(splices), [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
        if (auto bad = file_check(bytes, after, 0))
          return bad;
        const Node tree = read(after);
        if (theme_options_of(after, tree, command) != written)
          return std::format(QT_TRANSLATE_NOOP("Messages", "\\{}'s options would be read differently"), command);
        return std::nullopt;
      });
  }

  /// A color as the Theme group writes it: `{rgb,255:red,R;green,G;blue,B}`,
  /// an xcolor expression `\setbeamercolor` takes as it is.
  [[nodiscard]] std::string rgb_colour(int r, int g, int b)
  {
    return std::format("{{rgb,255:red,{};green,{};blue,{}}}", std::clamp(r, 0, 255), std::clamp(g, 0, 255),
                       std::clamp(b, 0, 255));
  }

  /// The red, green and blue of a color written by `rgb_colour`; nothing
  /// for a named color or a mix, which TeX alone resolves.
  [[nodiscard]] std::optional<std::array<int, 3>> rgb_of(std::string_view written)
  {
    std::string_view v = trimmed(written);
    if (v.size() >= 2 && v.front() == '{' && v.back() == '}')
      v = v.substr(1, v.size() - 2);
    constexpr std::string_view head = "rgb,255:";
    if (!v.starts_with(head))
      return std::nullopt;
    v.remove_prefix(head.size());
    std::array<int, 3> out{};
    constexpr std::array<std::string_view, 3> names{"red,", "green,", "blue,"};
    for (std::size_t k = 0; k < 3; ++k)
    {
      if (!v.starts_with(names[k]))
        return std::nullopt;
      v.remove_prefix(names[k].size());
      const std::size_t end = std::min(v.find(';'), v.size());
      const std::string_view number = v.substr(0, end);
      const auto [ptr, ec] = std::from_chars(number.data(), number.data() + number.size(), out[k]);
      if (ec != std::errc{} || ptr != number.data() + number.size())
        return std::nullopt;
      v.remove_prefix(std::min(end + 1, v.size()));
    }
    return out;
  }

  /// What TeX would draw for a color as written in the preamble: an
  /// `rgb_colour` value, a defined or base name, or a mix such as `red!50`.
  /// Nothing for what only TeX can resolve.
  [[nodiscard]] std::optional<std::array<int, 3>>
  resolve_colour(std::string_view written, const std::map<std::string, std::array<int, 3>, std::less<>>& defined)
  {
    if (auto rgb = rgb_of(written))
      return rgb;
    std::string_view v = trimmed(written);
    if (v.size() >= 2 && v.front() == '{' && v.back() == '}')
      v = trimmed(v.substr(1, v.size() - 2));
    static constexpr std::array<std::pair<std::string_view, std::array<int, 3>>, 19> base{{
      {"white", {255, 255, 255}}, {"black", {0, 0, 0}},       {"red", {255, 0, 0}},           {"green", {0, 255, 0}},
      {"blue", {0, 0, 255}},      {"cyan", {0, 255, 255}},    {"magenta", {255, 0, 255}},     {"yellow", {255, 255, 0}},
      {"gray", {128, 128, 128}},  {"darkgray", {64, 64, 64}}, {"lightgray", {191, 191, 191}}, {"brown", {191, 128, 64}},
      {"lime", {191, 255, 0}},    {"olive", {128, 128, 0}},   {"orange", {255, 128, 0}},      {"pink", {255, 191, 191}},
      {"purple", {191, 0, 64}},   {"teal", {0, 128, 128}},    {"violet", {128, 0, 128}},
    }};
    auto named = [&](std::string_view n) -> std::optional<std::array<int, 3>> {
      n = trimmed(n);
      if (const auto it = defined.find(n); it != defined.end())
        return it->second;
      for (const auto& [k, c] : base)
        if (k == n)
          return c;
      return std::nullopt;
    };
    // name!p!name!p!…: each step mixes p percent of what came before with
    // the next color (white when there is none).
    std::vector<std::string_view> parts;
    for (const auto part : std::views::split(v, '!'))
      parts.emplace_back(part.begin(), part.end());
    auto colour = named(parts.empty() ? v : parts[0]);
    if (!colour)
      return std::nullopt;
    for (std::size_t k = 1; k < parts.size(); k += 2)
    {
      double percent = 0;
      const std::string_view p = trimmed(parts[k]);
      int whole = 0;
      const auto [ptr, ec] = std::from_chars(p.data(), p.data() + p.size(), whole);
      if (ec != std::errc{} || ptr != p.data() + p.size() || whole < 0 || whole > 100)
        return std::nullopt;
      percent = whole / 100.0;
      std::array<int, 3> other{255, 255, 255};
      if (k + 1 < parts.size())
      {
        const auto next = named(parts[k + 1]);
        if (!next)
          return std::nullopt;
        other = *next;
      }
      for (std::size_t c = 0; c < 3; ++c)
        (*colour)[c] = static_cast<int>(std::lround(percent * (*colour)[c] + (1 - percent) * other[c]));
    }
    return colour;
  }

} // export

namespace theme_detail
{

/// The braced groups after a command, and where they end.
struct CommandGroups
{
  std::vector<std::string_view> groups;
  std::size_t end{0};
};

/// Up to `count` braced groups after a command, from `p` to `end`, read
/// off the bytes; an optional `[…]` skipped.
[[nodiscard]] CommandGroups command_groups(std::string_view bytes, std::size_t p, std::size_t end, std::size_t count)
{
  std::vector<std::string_view> found;
  while (found.size() < count && p < end)
  {
    while (p < end && is_space(bytes[p]))
      ++p;
    if (p < end && bytes[p] == '[')
    { // \definecolor[named]{…}
      const std::size_t close = bytes.find(']', p);
      if (close == std::string_view::npos || close >= end)
        break;
      p = close + 1;
      continue;
    }
    if (p >= end || bytes[p] != '{')
      break;
    int depth = 0;
    std::size_t q = p;
    for (; q < end; ++q)
    {
      if (bytes[q] == '{')
        ++depth;
      if (bytes[q] == '}' && --depth == 0)
        break;
    }
    if (q >= end)
      break;
    found.push_back(bytes.substr(p + 1, q - p - 1));
    p = q + 1;
  }
  return {std::move(found), p};
}

/// A whole number or a decimal, read by hand because from_chars for double
/// needs macOS 26 in the library we build with.
[[nodiscard]] std::optional<double> decimal_of(std::string_view s)
{
  if (s.empty())
    return std::nullopt;
  double d = 0;
  double scale = 0;
  for (const char c : s)
  {
    if (c == '.' && scale == 0)
    {
      scale = 1;
    }
    else if (c >= '0' && c <= '9')
    {
      if (scale > 0)
      {
        scale /= 10;
        d += (c - '0') * scale;
      }
      else
      {
        d = d * 10 + (c - '0');
      }
    }
    else
    {
      return std::nullopt;
    }
  }
  return d;
}

/// The red, green and blue `\definecolor{…}{model}{written}` gives, for
/// the models RGB, rgb, gray and HTML.
[[nodiscard]] std::optional<std::array<int, 3>> definecolor_rgb(std::string_view model, std::string_view written)
{
  // The values as numbers, up to the first that is not one.
  std::vector<double> values;
  for (const auto part : std::views::split(written, ','))
  {
    const std::optional<double> d = decimal_of(trimmed(std::string_view{part.begin(), part.end()}));
    if (!d)
      break;
    values.push_back(*d);
  }
  if (model == "RGB" && values.size() == 3)
    return std::array<int, 3>{static_cast<int>(values[0]), static_cast<int>(values[1]), static_cast<int>(values[2])};
  if (model == "rgb" && values.size() == 3)
    return std::array<int, 3>{static_cast<int>(std::lround(values[0] * 255)),
                              static_cast<int>(std::lround(values[1] * 255)),
                              static_cast<int>(std::lround(values[2] * 255))};
  if (model == "gray" && values.size() == 1)
  {
    const int g1 = static_cast<int>(std::lround(values[0] * 255));
    return std::array<int, 3>{g1, g1, g1};
  }
  if (model == "HTML")
  {
    const std::string_view hex = trimmed(written);
    unsigned value = 0;
    const auto [ptr, ec] = std::from_chars(hex.data(), hex.data() + hex.size(), value, 16);
    if (hex.size() == 6 && ec == std::errc{} && ptr == hex.data() + hex.size())
      return std::array<int, 3>{static_cast<int>((value >> 16u) & 0xFFu), static_cast<int>((value >> 8u) & 0xFFu),
                                static_cast<int>(value & 0xFFu)};
  }
  return std::nullopt;
}

} // namespace theme_detail

export {

  /// The colors the preamble defines with `\definecolor` or `\colorlet`, as
  /// red, green and blue; later definitions win. Models other than RGB, rgb,
  /// HTML and gray are left out.
  [[nodiscard]] std::map<std::string, std::array<int, 3>, std::less<>> defined_colours(std::string_view bytes,
                                                                                       const Node& file)
  {
    using namespace theme_detail;
    std::map<std::string, std::array<int, 3>, std::less<>> out;
    for (const Node& region : file.children)
    {
      if (region.kind != std::to_underlying(RegionKind::prologue))
        continue;
      const std::size_t end = region.span.end;
      for (std::size_t p = region.span.begin; p < end; ++p)
      {
        if (bytes[p] == '%')
        {
          while (p < end && bytes[p] != '\n')
            ++p;
          continue;
        }
        if (bytes[p] != '\\')
          continue;
        const std::string_view rest = bytes.substr(p, end - p);
        if (rest.starts_with("\\definecolor"))
        {
          const auto g = command_groups(bytes, p + 12, end, 3).groups;
          if (g.size() < 3)
            continue;
          if (const auto rgb = definecolor_rgb(trimmed(g[1]), g[2]))
            out[std::string{trimmed(g[0])}] = *rgb;
        }
        else if (rest.starts_with("\\colorlet"))
        {
          const auto g = command_groups(bytes, p + 9, end, 2).groups;
          if (g.size() < 2)
            continue;
          if (auto rgb = resolve_colour(g[1], out))
            out[std::string{trimmed(g[0])}] = *rgb;
        }
      }
    }
    return out;
  }

} // export

namespace theme_detail
{

/// Where a new look line goes: after the last line of its own kind in
/// `after`, else the color lines, else the theme lines.
[[nodiscard]] std::optional<std::size_t> look_line_at(std::string_view bytes, const Node& file, std::vector<Span> after)
{
  for (const ThemeUse& u : theme_uses(bytes, file))
    after.push_back(u.source);
  for (const ColourUse& u : colour_uses(bytes, file))
    after.push_back(u.source);
  std::ranges::sort(after, {}, &Span::begin);
  return new_line_at(bytes, file, after);
}

/// Why the file after a color edit would not read color `wanted` as
/// given: a line where none was wanted, none where one was, or other
/// values.
[[nodiscard]] std::optional<std::string> colour_problem(std::string_view bytes, std::string_view after,
                                                        std::string_view wanted, std::optional<std::string_view> fg,
                                                        std::optional<std::string_view> bg)
{
  if (auto bad = file_check(bytes, after, 0))
    return bad;
  const Node tree = read(after);
  const ColourUse* now = nullptr;
  const std::vector<ColourUse> uses = colour_uses(after, tree);
  for (const ColourUse& u : uses)
    if (u.name == wanted)
      now = &u;
  const bool want_line = fg.has_value() || bg.has_value();
  if ((now != nullptr) != want_line ||
      (now != nullptr && (now->fg != (fg ? std::optional<std::string>{*fg} : std::nullopt) ||
                          now->bg != (bg ? std::optional<std::string>{*bg} : std::nullopt))))
    return std::format(QT_TRANSLATE_NOOP("Messages", "the color {} would be read differently"), wanted);
  return std::nullopt;
}

/// How `colour_probe`'s document ends; `theme_probe` adds its own probes
/// before it.
inline constexpr std::string_view probe_tail = "\\makeatother\n\\end{document}\n";

} // namespace theme_detail

export {

  /// Set color `name`'s foreground and background in one `\setbeamercolor`
  /// line; nullopt keeps the theme's. The last line for `name` is rewritten,
  /// or removed when neither is given; a new one goes after the other color
  /// lines, else after the theme lines.
  [[nodiscard]] EditResult set_colour(std::string_view bytes, const Node& file, std::string_view name,
                                      std::optional<std::string_view> fg, std::optional<std::string_view> bg)
  {
    using namespace commands_detail;
    if (name.empty())
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no color named"));
    for (const auto& v : {fg, bg})
      if (v)
        if (auto bad = argument_problem(*v))
          return std::unexpected(*bad);
    const std::vector<ColourUse> all = colour_uses(bytes, file);
    const ColourUse* last = nullptr;
    for (const ColourUse& u : all)
      if (u.name == name)
        last = &u;
    std::string spec;
    if (fg)
      spec = std::format("fg={}", *fg);
    if (bg)
      spec += std::format("{}bg={}", spec.empty() ? "" : ", ", *bg);
    std::vector<Splice> splices;
    if (last != nullptr && !spec.empty())
    {
      if (text(last->spec, bytes) == spec)
        return std::vector<Splice>{};
      splices.push_back({last->spec, spec});
    }
    else if (last != nullptr)
    {
      splices.push_back({command_removal(bytes, last->source), {}});
    }
    else if (!spec.empty())
    {
      const auto at = theme_detail::look_line_at(bytes, file, {});
      if (!at)
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
      splices.push_back({{*at, *at}, std::format("\\setbeamercolor{{{}}}{{{}}}{}", name, spec, line_ending(bytes))});
    }
    else
    {
      return std::vector<Splice>{};
    }
    return finish(bytes, std::move(splices),
                  [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                    return theme_detail::colour_problem(bytes, after, name, fg, bg);
                  });
  }

  namespace theme_detail
  {

  /// Each `\setbeamertemplate{navigation symbols}{}` line: the whole of it,
  /// the empty group included.
  [[nodiscard]] std::vector<Span> navigation_hiders(std::string_view bytes, const Node& file)
  {
    std::vector<Span> out;
    for (const Node& region : file.children)
    {
      if (region.kind != std::to_underlying(RegionKind::prologue))
        continue;
      for (const Command& c : commands(region, bytes))
      {
        if (text(c.name, bytes) != "setbeamertemplate" || !c.args[0])
          continue;
        if (trimmed(text(*c.args[0], bytes)) != "navigation symbols")
          continue;
        std::size_t p = c.span.end;
        while (p < region.span.end && is_space(bytes[p]))
          ++p;
        if (p >= region.span.end || bytes[p] != '{')
          continue;
        std::size_t q = p + 1;
        while (q < region.span.end && is_space(bytes[q]))
          ++q;
        if (q < region.span.end && bytes[q] == '}')
          out.push_back({c.span.begin, q + 1});
      }
    }
    return out;
  }

  } // namespace theme_detail

  /// Whether the preamble hides the navigation symbols, as
  /// `\setbeamertemplate{navigation symbols}{}` does.
  [[nodiscard]] bool navigation_symbols_hidden(std::string_view bytes, const Node& file)
  { return !theme_detail::navigation_hiders(bytes, file).empty(); }

  /// Show the navigation symbols by removing every line hiding them, or hide
  /// them with one line after the theme and color lines.
  [[nodiscard]] EditResult set_navigation_symbols(std::string_view bytes, const Node& file, bool shown)
  {
    const std::vector<Span> hiders = theme_detail::navigation_hiders(bytes, file);
    std::vector<Splice> splices;
    if (shown)
    {
      for (const Span s : hiders)
        splices.push_back({commands_detail::command_removal(bytes, s), {}});
    }
    else if (hiders.empty())
    {
      const auto at = theme_detail::look_line_at(bytes, file, {});
      if (!at)
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
      splices.push_back(
        {{*at, *at}, std::format("\\setbeamertemplate{{navigation symbols}}{{}}{}", line_ending(bytes))});
    }
    if (splices.empty())
      return std::vector<Splice>{};
    return finish(bytes, std::move(splices),
                  [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                    if (auto bad = file_check(bytes, after, 0))
                      return bad;
                    if (navigation_symbols_hidden(after, read(after)) == shown)
                      return QT_TRANSLATE_NOOP("Messages", "the navigation symbols would be read differently");
                    return std::nullopt;
                  });
  }

  // --- What TeX resolves -----------------------------------------------------------

  /// A Beamer color as TeX resolves it. A side the theme leaves empty takes
  /// what is around it.
  struct ResolvedColour
  {
    std::optional<std::array<int, 3>> fg;
    std::optional<std::array<int, 3>> bg;
    friend bool operator==(const ResolvedColour& a, const ResolvedColour& b) { return a.fg == b.fg && a.bg == b.bg; }
  };
  using ResolvedColours = std::map<std::string, ResolvedColour, std::less<>>;

  /// A document that loads the root file's preamble and writes each named
  /// Beamer color to the log as `BBCOLOR|name|fg|R,G,B` lines. Nothing when
  /// the file has no `\begin{document}` or a name TeX would misread.
  [[nodiscard]] std::optional<std::string> colour_probe(std::string_view root_bytes, std::span<const std::string> names)
  {
    std::size_t doc = std::string_view::npos;
    for (std::size_t at = root_bytes.find("\\begin{document}"); at != std::string_view::npos;
         at = root_bytes.find("\\begin{document}", at + 1))
    {
      if (!theme_detail::commented_out(root_bytes, at))
      {
        doc = at;
        break;
      }
    }
    if (doc == std::string_view::npos)
      return std::nullopt;
    std::string out{root_bytes.substr(0, doc)};
    out += "\\begin{document}\n"
           "\\makeatletter\n"
           "\\def\\bbprobeone#1#2{%\n"
           "  \\ifbeamercolorempty[#2]{#1}{\\typeout{BBCOLOR|#1|#2|}}{%\n"
           "    \\extractcolorspecs{#2}{\\bb@model}{\\bb@spec}%\n"
           "    \\convertcolorspec{\\bb@model}{\\bb@spec}{RGB}\\bb@rgb\n"
           "    \\typeout{BBCOLOR|#1|#2|\\bb@rgb}}}\n"
           "\\def\\bbprobe#1{\\begingroup\\usebeamercolor{#1}\\bbprobeone{#1}{fg}"
           "\\bbprobeone{#1}{bg}\\endgroup}\n";
    for (const std::string& n : names)
    {
      if (n.empty() || std::ranges::any_of(n, [](char c) {
            return c == '{' || c == '}' || c == '\\' || c == '%' || c == '|' || c == '\n';
          }))
        return std::nullopt;
      out += std::format("\\bbprobe{{{}}}\n", n);
    }
    out += theme_detail::probe_tail;
    return out;
  }

  /// The colors a probe's log reports.
  [[nodiscard]] ResolvedColours read_colour_probe(std::string_view log)
  {
    ResolvedColours out;
    for (const auto part : std::views::split(log, '\n'))
    {
      std::string_view line{part.begin(), part.end()};
      if (line.ends_with('\r'))
        line.remove_suffix(1);
      if (!line.starts_with("BBCOLOR|"))
        continue;
      line.remove_prefix(8);
      const std::size_t a = line.find('|');
      const std::size_t b = a == std::string_view::npos ? a : line.find('|', a + 1);
      if (b == std::string_view::npos)
        continue;
      const std::string name{line.substr(0, a)};
      const std::string_view half = line.substr(a + 1, b - a - 1);
      const std::string_view value = line.substr(b + 1);
      std::optional<std::array<int, 3>> rgb;
      if (!value.empty())
      {
        std::array<int, 3> c{};
        std::size_t k = 0;
        bool ok = true;
        for (const auto piece : std::views::split(value, ','))
        {
          const std::string_view s = trimmed(std::string_view{piece.begin(), piece.end()});
          if (k >= 3)
          {
            ok = false;
            break;
          }
          const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), c[k]);
          if (ec != std::errc{} || ptr != s.data() + s.size())
            ok = false;
          ++k;
        }
        if (ok && k == 3)
          rgb = c;
      }
      ResolvedColour& r = out[name];
      if (half == "fg")
        r.fg = rgb;
      if (half == "bg")
        r.bg = rgb;
    }
    return out;
  }

  /// The names the Theme group shows: `colour_slots`, then every other the
  /// preamble sets.
  [[nodiscard]] std::vector<std::string> shown_colour_names(std::string_view bytes, const Node& file)
  {
    std::vector<std::string> out;
    for (const ColourSlot& s : colour_slots)
      out.emplace_back(s.name);
    for (const ColourUse& u : colour_uses(bytes, file))
      if (!std::ranges::contains(out, u.name))
        out.push_back(u.name);
    return out;
  }

  // --- Templates and fonts ----------------------------------------------------

  /// A choice of a template, as Beamer names it and as the Theme tab says it.
  struct TemplateChoice
  {
    std::string_view name;  // "frame number"
    std::string_view label; // "Frame number"
  };

  /// A template the Theme tab offers, with Beamer's predefined choices for it.
  struct TemplateSlot
  {
    std::string_view name;  // "footline"
    std::string_view label; // "Foot"
    std::span<const TemplateChoice> choices;
  };

  namespace template_choices
  {
  // Only the choices Beamer always has. Those named "… theme" exist only once
  // that outer theme is loaded and silently draw nothing otherwise; the outer
  // theme itself is the Theme tab's Outer choice.
  inline constexpr std::array<TemplateChoice, 3> footline{{
    {"default", QT_TRANSLATE_NOOP("Theme", "Nothing")},
    {"page number", QT_TRANSLATE_NOOP("Theme", "Page number")},
    {"frame number", QT_TRANSLATE_NOOP("Theme", "Frame number")},
  }};
  inline constexpr std::array<TemplateChoice, 1> headline{{
    {"default", QT_TRANSLATE_NOOP("Theme", "Nothing")},
  }};
  inline constexpr std::array<TemplateChoice, 4> items{{
    {"default", QT_TRANSLATE_NOOP("Theme", "Triangle")},
    {"ball", QT_TRANSLATE_NOOP("Theme", "Ball")},
    {"circle", QT_TRANSLATE_NOOP("Theme", "Circle")},
    {"square", QT_TRANSLATE_NOOP("Theme", "Square")},
  }};
  inline constexpr std::array<TemplateChoice, 6> toc{{
    //: How the table of contents marks its entries: no mark, plain text.
    {"default", QT_TRANSLATE_NOOP("Theme", "Plain")},
    {"ball", QT_TRANSLATE_NOOP("Theme", "Ball")},
    {"circle", QT_TRANSLATE_NOOP("Theme", "Circle")},
    {"square", QT_TRANSLATE_NOOP("Theme", "Square")},
    {"sections numbered", QT_TRANSLATE_NOOP("Theme", "Numbered")},
    {"inmargin", QT_TRANSLATE_NOOP("Theme", "In the margin")},
  }};
  inline constexpr std::array<TemplateChoice, 2> title_page{{
    {"default", QT_TRANSLATE_NOOP("Theme", "Centered")},
    {"inmargin", QT_TRANSLATE_NOOP("Theme", "In the margin")},
  }};
  } // namespace template_choices

  inline constexpr std::array<TemplateSlot, 6> template_slots{{
    {"headline", QT_TRANSLATE_NOOP("Theme", "Head"), template_choices::headline},
    {"footline", QT_TRANSLATE_NOOP("Theme", "Foot"), template_choices::footline},
    {"itemize items", QT_TRANSLATE_NOOP("Theme", "List bullets"), template_choices::items},
    {"enumerate items", QT_TRANSLATE_NOOP("Theme", "Numbered lists"), template_choices::items},
    {"section in toc", QT_TRANSLATE_NOOP("Theme", "Contents entries"), template_choices::toc},
    {"title page", QT_TRANSLATE_NOOP("Theme", "Title page"), template_choices::title_page},
  }};

  /// One `\setbeamertemplate` line.
  struct TemplateUse
  {
    std::string name;
    Span source;
    /// The predefined choice in `[…]`, when one is named.
    std::optional<std::string> choice;
    /// Followed by `{…}`: its own TeX code, which only the source edits.
    bool code{false};
  };

  /// The `\setbeamertemplate` lines of the root file's preamble, in order.
  [[nodiscard]] std::vector<TemplateUse> template_uses(std::string_view bytes, const Node& file)
  {
    std::vector<TemplateUse> out;
    for (const Node& region : file.children)
    {
      if (region.kind != std::to_underlying(RegionKind::prologue))
        continue;
      for (const Command& c : commands(region, bytes))
      {
        if (text(c.name, bytes) != "setbeamertemplate" || !c.args[0])
          continue;
        TemplateUse u;
        u.name = std::string{trimmed(text(*c.args[0], bytes))};
        u.source = c.span;
        if (c.args[1])
          u.choice = std::string{trimmed(text(*c.args[1], bytes))};
        std::size_t p = c.span.end;
        while (p < region.span.end && (bytes[p] == ' ' || bytes[p] == '\t'))
          ++p;
        if (p < region.span.end && bytes[p] == '{')
        {
          u.code = true;
          int depth = 0;
          for (; p < region.span.end; ++p)
          {
            if (bytes[p] == '{')
              ++depth;
            if (bytes[p] == '}' && --depth == 0)
              break;
          }
          if (p < region.span.end)
            u.source.end = p + 1;
        }
        out.push_back(std::move(u));
      }
    }
    return out;
  }

} // export

namespace theme_detail
{

/// Why the file after a template edit would not read template `wanted`
/// as set to `choice`.
[[nodiscard]] std::optional<std::string> template_problem(std::string_view bytes, std::string_view after,
                                                          std::string_view wanted,
                                                          std::optional<std::string_view> choice)
{
  if (auto bad = file_check(bytes, after, 0))
    return bad;
  std::optional<std::string> now;
  for (const TemplateUse& u : template_uses(after, read(after)))
    if (u.name == wanted)
      now = u.choice;
  if (now != (choice ? std::optional<std::string>{*choice} : std::nullopt))
    return std::format(QT_TRANSLATE_NOOP("Messages", "the template {} would be read differently"), wanted);
  return std::nullopt;
}

} // namespace theme_detail

export {

  /// Choose `choice` for template `name`, or go back to the theme's with
  /// `nullopt`. Refused where the template is written as TeX code, which only
  /// the source edits.
  [[nodiscard]] EditResult set_template(std::string_view bytes, const Node& file, std::string_view name,
                                        std::optional<std::string_view> choice)
  {
    using namespace commands_detail;
    if (name.empty() || (choice && choice->empty()))
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no template named"));
    for (const auto& v : {std::optional<std::string_view>{name}, choice})
      if (v && (v->contains('{') || v->contains('}') || v->contains('[') || v->contains(']') || v->contains('%') ||
                v->contains('\\')))
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a name TeX would misread"));
    const std::vector<TemplateUse> all = template_uses(bytes, file);
    std::vector<const TemplateUse*> same;
    for (const TemplateUse& u : all)
      if (u.name == name)
        same.push_back(&u);
    if (std::ranges::any_of(same, [](const TemplateUse* u) { return u->code; }))
      return std::unexpected(
        std::format(QT_TRANSLATE_NOOP("Messages", "\"{}\" is written as TeX code: edit it in the source"), name));
    std::vector<Splice> splices;
    if (choice && !same.empty())
    {
      const TemplateUse& last = *same.back();
      if (last.choice == *choice)
        return std::vector<Splice>{};
      splices.push_back({last.source, std::format("\\setbeamertemplate{{{}}}[{}]", name, *choice)});
    }
    else if (choice)
    {
      const auto at = theme_detail::look_line_at(
        bytes, file, all | std::views::transform(&TemplateUse::source) | std::ranges::to<std::vector>());
      if (!at)
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
      splices.push_back(
        {{*at, *at}, std::format("\\setbeamertemplate{{{}}}[{}]{}", name, *choice, line_ending(bytes))});
    }
    else
    {
      if (same.empty())
        return std::vector<Splice>{};
      for (const TemplateUse* u : same)
        splices.push_back({command_removal(bytes, u->source), {}});
    }
    return finish(bytes, std::move(splices),
                  [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                    return theme_detail::template_problem(bytes, after, name, choice);
                  });
  }

  /// The fonts the Theme tab offers.
  struct FontSlot
  {
    std::string_view name;
    std::string_view label;
  };
  inline constexpr std::array<FontSlot, 5> font_slots{{
    {"title", QT_TRANSLATE_NOOP("Theme", "Title")},
    {"frametitle", QT_TRANSLATE_NOOP("Theme", "Frame title")},
    {"block title", QT_TRANSLATE_NOOP("Theme", "Block titles")},
    {"structure", QT_TRANSLATE_NOOP("Theme", "Accent text")},
    {"footline", QT_TRANSLATE_NOOP("Theme", "Foot")},
  }};

  /// Sizes and styles as `\setbeamerfont` takes them.
  inline constexpr std::array<std::string_view, 10> font_sizes{
    "\\tiny",  "\\scriptsize", "\\footnotesize", "\\small", "\\normalsize",
    "\\large", "\\Large",      "\\LARGE",        "\\huge",  "\\Huge"};
  inline constexpr std::array<std::string_view, 2> font_series{"\\bfseries", "\\mdseries"};
  inline constexpr std::array<std::string_view, 4> font_shapes{"\\itshape", "\\upshape", "\\scshape", "\\slshape"};

  /// One `\setbeamerfont` line: its element and its keys.
  struct FontUse
  {
    std::string name;
    Span source;
    Span spec;
    std::optional<std::string> size;
    std::optional<std::string> series;
    std::optional<std::string> shape;
  };

  [[nodiscard]] std::vector<FontUse> font_uses(std::string_view bytes, const Node& file)
  {
    std::vector<FontUse> out;
    for (const Command& c : prologue_commands(bytes, file))
    {
      const std::optional<Span>& key = c.args[0];
      const std::optional<Span>& spec = c.args[1];
      if (text(c.name, bytes) != "setbeamerfont" || !key || !spec)
        continue;
      FontUse u;
      u.name = std::string{trimmed(text(*key, bytes))};
      u.source = c.span;
      u.spec = *spec;
      const auto keys = theme_detail::keys_of(text(*spec, bytes));
      if (const auto it = keys.find("size"); it != keys.end())
        u.size = it->second;
      if (const auto it = keys.find("series"); it != keys.end())
        u.series = it->second;
      if (const auto it = keys.find("shape"); it != keys.end())
        u.shape = it->second;
      out.push_back(std::move(u));
    }
    return out;
  }

} // export

namespace theme_detail
{

/// A `\setbeamerfont` line's keys: those kept from `last` as written,
/// then the size, series and shape given.
[[nodiscard]] std::string font_spec(std::string_view bytes, const FontUse* last, std::optional<std::string_view> size,
                                    std::optional<std::string_view> series, std::optional<std::string_view> shape)
{
  std::string spec;
  auto add = [&](std::string_view key, std::string_view value) {
    spec += std::format("{}{}={}", spec.empty() ? "" : ", ", key, value);
  };
  if (last != nullptr)
    for (const auto& [key, value] : keys_of(text(last->spec, bytes)))
      if (key != "size" && key != "series" && key != "shape")
        add(key, value);
  if (size)
    add("size", *size);
  if (series)
    add("series", *series);
  if (shape)
    add("shape", *shape);
  return spec;
}

/// Why the file after a font edit would not read element `wanted`'s font
/// as given.
[[nodiscard]] std::optional<std::string> font_problem(std::string_view bytes, std::string_view after,
                                                      std::string_view wanted, const std::string& spec,
                                                      std::optional<std::string_view> size,
                                                      std::optional<std::string_view> series,
                                                      std::optional<std::string_view> shape)
{
  if (auto bad = file_check(bytes, after, 0))
    return bad;
  const FontUse* now = nullptr;
  const std::vector<FontUse> uses = font_uses(after, read(after));
  for (const FontUse& u : uses)
    if (u.name == wanted)
      now = &u;
  auto same = [](const std::optional<std::string>& a, std::optional<std::string_view> b) {
    return a.has_value() == b.has_value() && (!a || *a == *b);
  };
  if (spec.empty()
        ? now != nullptr
        : (now == nullptr || !same(now->size, size) || !same(now->series, series) || !same(now->shape, shape)))
    return std::format(QT_TRANSLATE_NOOP("Messages", "the font of {} would be read differently"), wanted);
  return std::nullopt;
}

} // namespace theme_detail

export {

  /// Set element `name`'s size, series and shape in one `\setbeamerfont`
  /// line; nullopt keeps the theme's, and with none the line goes. Other
  /// keys the deck wrote stay.
  [[nodiscard]] EditResult set_font(std::string_view bytes, const Node& file, std::string_view name,
                                    std::optional<std::string_view> size, std::optional<std::string_view> series,
                                    std::optional<std::string_view> shape)
  {
    if (name.empty() || name.contains('{') || name.contains('}'))
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no element named"));
    if (size && !std::ranges::contains(font_sizes, *size))
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not a size"));
    if (series && !std::ranges::contains(font_series, *series))
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not a series"));
    if (shape && !std::ranges::contains(font_shapes, *shape))
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not a shape"));
    const std::vector<FontUse> all = font_uses(bytes, file);
    const FontUse* last = nullptr;
    for (const FontUse& u : all)
      if (u.name == name)
        last = &u;
    // The keys kept from what is written, then ours.
    const std::string spec = theme_detail::font_spec(bytes, last, size, series, shape);
    std::vector<Splice> splices;
    if (last != nullptr && !spec.empty())
    {
      if (text(last->spec, bytes) == spec)
        return std::vector<Splice>{};
      splices.push_back({last->spec, spec});
    }
    else if (last != nullptr)
    {
      splices.push_back({commands_detail::command_removal(bytes, last->source), {}});
    }
    else if (!spec.empty())
    {
      const auto at = theme_detail::look_line_at(
        bytes, file, all | std::views::transform(&FontUse::source) | std::ranges::to<std::vector>());
      if (!at)
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
      splices.push_back({{*at, *at}, std::format("\\setbeamerfont{{{}}}{{{}}}{}", name, spec, line_ending(bytes))});
    }
    else
    {
      return std::vector<Splice>{};
    }
    return finish(bytes, std::move(splices),
                  [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                    return theme_detail::font_problem(bytes, after, name, spec, size, series, shape);
                  });
  }

  // --- A deck's look, to save and to bring in ---------------------------------------

  /// What a line of a look does.
  enum class LookKind : std::uint8_t
  {
    theme,             // \usetheme and its kin
    colour_definition, // \definecolor, \colorlet: a name the others use
    colour,            // \setbeamercolor
    template_choice,   // \setbeamertemplate{…}[choice]
    template_code,     // \setbeamertemplate{…}{TeX code}
    font,              // \setbeamerfont
  };

  /// One line of a look, as written.
  struct LookLine
  {
    LookKind kind{LookKind::theme};
    std::string name; // the theme, color, template or font it names
    std::string text; // the command as written
    Span source;      // where, in the file it was read from
  };

  /// The `\definecolor` and `\colorlet` lines of a preamble: each name and
  /// the command as written.
  [[nodiscard]] std::vector<std::pair<std::string, Span>> colour_definitions(std::string_view bytes, const Node& file)
  {
    std::vector<std::pair<std::string, Span>> out;
    for (const Node& region : file.children)
    {
      if (region.kind != std::to_underlying(RegionKind::prologue))
        continue;
      const std::size_t end = region.span.end;
      for (std::size_t p = region.span.begin; p < end; ++p)
      {
        if (bytes[p] == '%')
        {
          while (p < end && bytes[p] != '\n')
            ++p;
          continue;
        }
        if (bytes[p] != '\\')
          continue;
        const std::string_view rest = bytes.substr(p, end - p);
        const bool define = rest.starts_with("\\definecolor");
        const bool let = rest.starts_with("\\colorlet");
        if (!define && !let)
          continue;
        const std::size_t wanted = define ? 3 : 2;
        const auto g = theme_detail::command_groups(bytes, p + (define ? 12 : 9), end, wanted);
        if (g.groups.size() == wanted && !trimmed(g.groups[0]).empty())
          out.emplace_back(std::string{trimmed(g.groups[0])}, Span{p, g.end});
        p = g.end > p ? g.end - 1 : p;
      }
    }
    return out;
  }

  /// A deck's look: the preamble lines that make it, in order, and the color
  /// definitions they use, followed through `\colorlet`s.
  [[nodiscard]] std::vector<LookLine> look_of(std::string_view bytes, const Node& file)
  {
    std::vector<LookLine> out;
    auto add = [&](LookKind kind, std::string name, Span s) {
      out.push_back({kind, std::move(name), std::string{text(s, bytes)}, s});
    };
    for (const ThemeUse& u : theme_uses(bytes, file))
      add(LookKind::theme, std::string{u.command}, u.source);
    for (const ColourUse& u : colour_uses(bytes, file))
      add(LookKind::colour, u.name, u.source);
    for (const TemplateUse& u : template_uses(bytes, file))
      add(u.code ? LookKind::template_code : LookKind::template_choice, u.name, u.source);
    for (const FontUse& u : font_uses(bytes, file))
      add(LookKind::font, u.name, u.source);
    // The definitions the lines above name, and those those name.
    const auto definitions = colour_definitions(bytes, file);
    std::set<std::string> used;
    auto words_in = [&](std::string_view t) {
      std::string word;
      for (const char c : t)
      {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_' || c == '.')
        {
          word += c;
        }
        else
        {
          if (!word.empty())
            used.insert(word);
          word.clear();
        }
      }
      if (!word.empty())
        used.insert(word);
    };
    for (const LookLine& l : out)
      words_in(l.text);
    std::set<std::size_t> taken;
    for (bool grew = true; grew;)
    {
      grew = false;
      for (std::size_t k = 0; k < definitions.size(); ++k)
        if (!taken.contains(k) && used.contains(definitions[k].first))
        {
          taken.insert(k);
          words_in(text(definitions[k].second, bytes));
          grew = true;
        }
    }
    for (const std::size_t k : taken)
      add(LookKind::colour_definition, definitions[k].first, definitions[k].second);
    std::ranges::sort(out, {}, [](const LookLine& l) { return l.source.begin; });
    return out;
  }

  /// The look written in `lines`, from a preset or another deck, read as a
  /// preamble of its own.
  [[nodiscard]] std::vector<LookLine> look_from_lines(std::span<const std::string> lines)
  {
    std::string bytes = "\\documentclass{beamer}\n";
    for (const std::string& l : lines)
      bytes += l + "\n";
    bytes += "\\begin{document}\n\\end{document}\n";
    const Node tree = read(bytes);
    std::vector<LookLine> out = look_of(bytes, tree);
    // Lines only a preset holds (a definition nothing in it uses) still come.
    for (const auto& [name, span] : colour_definitions(bytes, tree))
      if (std::ranges::none_of(out, [&](const LookLine& l) { return l.source.begin == span.begin; }))
        out.push_back({LookKind::colour_definition, name, std::string{text(span, bytes)}, span});
    std::ranges::sort(out, {}, [](const LookLine& l) { return l.source.begin; });
    return out;
  }

} // export

namespace theme_detail
{

/// A look line's removal added to `splices`, and `first` kept at the
/// earliest place one starts.
void remove_look_line(std::string_view bytes, Span source, std::vector<Splice>& splices,
                      std::optional<std::size_t>& first)
{
  const Span gone = commands_detail::command_removal(bytes, source);
  splices.push_back({gone, {}});
  if (!first || gone.begin < *first)
    first = gone.begin;
}

/// The look's lines as one block of text, each ending its line; the
/// deck's definition of a name the look defines removed.
[[nodiscard]] std::string look_block(std::string_view bytes, std::span<const LookLine> lines,
                                     std::span<const std::pair<std::string, Span>> definitions,
                                     std::vector<Splice>& splices, std::optional<std::size_t>& first)
{
  const std::string_view eol = line_ending(bytes);
  std::string block;
  for (const LookLine& l : lines)
  {
    // The look's definition replaces the deck's and comes in the block,
    // which is placed no later, or a look \\colorlet above it would use the
    // name before it is defined.
    if (l.kind == LookKind::colour_definition)
    {
      const auto same = std::ranges::find(definitions, l.name, &std::pair<std::string, Span>::first);
      if (same != definitions.end())
        remove_look_line(bytes, same->second, splices, first);
    }
    block += l.text;
    block += eol;
  }
  return block;
}

/// Why the file after a look is applied would not read as `wanted`, the
/// look's lines other than color definitions.
[[nodiscard]] std::optional<std::string> look_problem(std::string_view bytes, std::string_view after,
                                                      const std::vector<std::string>& wanted)
{
  if (auto bad = file_check(bytes, after, 0))
    return bad;
  std::vector<std::string> now;
  for (const LookLine& l : look_of(after, read(after)))
    if (l.kind != LookKind::colour_definition)
      now.push_back(l.text);
  if (now != wanted)
    return QT_TRANSLATE_NOOP("Messages", "the look would not be read as chosen");
  return std::nullopt;
}

} // namespace theme_detail

export {

  /// Give the deck the look `lines`. The deck's own look lines go, and these
  /// come where the first of them was, else after `\documentclass`. The
  /// deck's other color definitions stay, since its slides may use them.
  [[nodiscard]] EditResult apply_look(std::string_view bytes, const Node& file, std::span<const LookLine> lines)
  {
    using namespace commands_detail;
    for (const LookLine& l : lines)
      if (auto bad = argument_problem(l.text))
        return std::unexpected(std::format("{}: {}", l.text, *bad));
    const std::vector<LookLine> own = look_of(bytes, file);
    const auto definitions = colour_definitions(bytes, file);
    std::vector<Splice> splices;
    std::optional<std::size_t> first;
    for (const LookLine& l : own)
    {
      if (l.kind == LookKind::colour_definition)
        continue;
      theme_detail::remove_look_line(bytes, l.source, splices, first);
    }
    const std::string block = theme_detail::look_block(bytes, lines, definitions, splices, first);
    if (!block.empty())
    {
      const std::optional<std::size_t> at = first ? first : theme_detail::new_line_at(bytes, file, {});
      if (!at)
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
      // Before a removal that starts there, so the two do not overlap.
      splices.insert(splices.begin(), Splice{{*at, *at}, block});
    }
    if (splices.empty())
      return std::vector<Splice>{};
    std::vector<std::string> wanted;
    for (const LookLine& l : lines)
      if (l.kind != LookKind::colour_definition)
        wanted.push_back(l.text);
    return finish(bytes, std::move(splices),
                  [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                    return theme_detail::look_problem(bytes, after, wanted);
                  });
  }

  /// A theme file for the look: Beamer's own way of carrying one, loaded
  /// with `\usetheme{name}` from the deck's folder.
  [[nodiscard]] std::string theme_file_text(std::string_view name, std::span<const LookLine> lines)
  {
    std::string out = std::format("% beamertheme{0}.sty: the look of a deck, saved by Beamer Builder.\n"
                                  "% Load it with \\usetheme{{{0}}}.\n"
                                  "\\mode<presentation>\n\n",
                                  name);
    for (const LookLine& l : lines)
      out += l.text + "\n";
    out += "\n\\mode<all>\n";
    return out;
  }

  // --- Which templates and fonts the theme chose -----------------------------------

  /// A font as TeX resolves it, in `\setbeamerfont`'s terms where one fits.
  struct ResolvedFont
  {
    std::string size;   // one of `font_sizes` ("\\Large"), or the points
    std::string series; // "\\bfseries", "\\mdseries", or as TeX names it
    std::string shape;  // "\\itshape", "\\upshape", "\\scshape", "\\slshape", or as named
    // Written out, not defaulted: GCC 16.2 stops with an internal compiler
    // error on the defaulted form (as in deck.core:view).
    friend bool operator==(const ResolvedFont& a, const ResolvedFont& b)
    { return a.size == b.size && a.series == b.series && a.shape == b.shape; }
  };

  /// What the deck's preamble resolves to: each color, the predefined choice
  /// each template of `template_slots` holds, if any, and each font.
  struct ResolvedLook
  {
    ResolvedColours colours;
    std::map<std::string, std::string, std::less<>> templates;
    std::map<std::string, ResolvedFont, std::less<>> fonts;
    friend bool operator==(const ResolvedLook& a, const ResolvedLook& b)
    { return a.colours == b.colours && a.templates == b.templates && a.fonts == b.fonts; }
  };

  namespace theme_detail
  {

  /// The template a choice of `slot` is read from: a list's bullets are set
  /// for every level through `itemize items`, and read at the first.
  [[nodiscard]] constexpr std::string_view read_as(std::string_view slot)
  {
    if (slot == "itemize items")
      return "itemize item";
    if (slot == "enumerate items")
      return "enumerate item";
    return slot;
  }

  } // namespace theme_detail

  /// The probe of `colour_probe`, also asking which predefined choice each
  /// template holds and what each font is. A choice is tried by setting it,
  /// comparing the template's code, and putting it back. One the theme does
  /// not define is skipped, since Beamer's fallback would seem to match.
  [[nodiscard]] std::optional<std::string> theme_probe(std::string_view root_bytes,
                                                       std::span<const std::string> colour_names)
  {
    auto out = colour_probe(root_bytes, colour_names);
    if (!out)
      return std::nullopt;
    out->resize(out->size() - theme_detail::probe_tail.size());
    *out += "\\def\\bbtemplate#1#2#3{%\n"
            "  \\ifcsname beamer@@tmpop@#2@#3\\endcsname\n"
            "    \\expandafter\\let\\expandafter\\bb@saved\\csname beamer@@tmpl@#2\\endcsname\n"
            "    \\setbeamertemplate{#2}[#3]%\n"
            "    \\expandafter\\ifx\\csname beamer@@tmpl@#2\\endcsname\\bb@saved\n"
            "      \\typeout{BBTEMPLATE|#1|#3}\\fi\n"
            "    \\expandafter\\let\\csname beamer@@tmpl@#2\\endcsname\\bb@saved\n"
            "  \\fi}\n"
            "\\def\\bbfont#1{\\begingroup\\usebeamerfont{#1}"
            "\\typeout{BBFONT|#1|\\f@size|\\f@series|\\f@shape}\\endgroup}\n"
            "\\def\\bbsize#1{\\begingroup#1\\typeout{BBSIZE|\\string#1|\\f@size}\\endgroup}\n";
    for (const TemplateSlot& slot : template_slots)
      for (const TemplateChoice& c : slot.choices)
        *out += std::format("\\bbtemplate{{{}}}{{{}}}{{{}}}\n", slot.name, theme_detail::read_as(slot.name), c.name);
    for (const FontSlot& f : font_slots)
      *out += std::format("\\bbfont{{{}}}\n", f.name);
    for (const std::string_view size : font_sizes)
      *out += std::format("\\bbsize{}\n", size);
    *out += theme_detail::probe_tail;
    return out;
  }

  /// What a theme probe's log reports.
  [[nodiscard]] ResolvedLook read_theme_probe(std::string_view log)
  {
    ResolvedLook out;
    out.colours = read_colour_probe(log);
    std::map<std::string, std::string> size_of; // points to command
    std::vector<std::array<std::string, 4>> fonts;
    for (const auto part : std::views::split(log, '\n'))
    {
      std::string_view line{part.begin(), part.end()};
      if (line.ends_with('\r'))
        line.remove_suffix(1);
      std::vector<std::string> fields;
      for (const auto f : std::views::split(line, '|'))
        fields.emplace_back(f.begin(), f.end());
      if (fields.size() == 3 && fields[0] == "BBTEMPLATE" && !out.templates.contains(fields[1]))
        out.templates[fields[1]] = fields[2]; // the first that matches
      else if (fields.size() == 3 && fields[0] == "BBSIZE")
        size_of.try_emplace(fields[2], fields[1]);
      else if (fields.size() == 5 && fields[0] == "BBFONT")
        fonts.push_back({fields[1], fields[2], fields[3], fields[4]});
    }
    for (const auto& [name, size, series, shape] : fonts)
    {
      ResolvedFont f;
      const auto s = size_of.find(size);
      f.size = s != size_of.end() ? s->second : size + "pt";
      f.series = series == "b" || series == "bx" || series == "sb" ? "\\bfseries"
                 : series == "m"                                   ? "\\mdseries"
                                                                   : series;
      f.shape = shape == "it"   ? "\\itshape"
                : shape == "n"  ? "\\upshape"
                : shape == "sc" ? "\\scshape"
                : shape == "sl" ? "\\slshape"
                                : shape;
      out.fonts[name] = f;
    }
    return out;
  }

} // export

} // namespace deck::beamer
