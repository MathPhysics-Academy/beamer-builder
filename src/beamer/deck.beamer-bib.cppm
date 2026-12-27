// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:bib
//
// A deck's bibliography: the .bib files it names, their entries and where
// each is written, and which entry each line of the `.bbl` file typesets.
// Nothing here opens a file.
export module deck.beamer:bib;

import std;
import deck.core;
import :tokens;

export namespace deck::beamer
{

namespace detail
{

/// The text of the first `{…}` after a command at `p`, skipping a star and
/// `[…]`. Moves `p` past it; nothing if no brace group follows.
[[nodiscard]] inline std::optional<std::string_view> brace_after(std::string_view b, std::size_t& p)
{
  auto spaces = [&] {
    while (p < b.size() && (b[p] == ' ' || b[p] == '\t' || b[p] == '\n' || b[p] == '\r'))
      ++p;
  };
  spaces();
  if (p < b.size() && b[p] == '*')
    ++p;
  spaces();
  while (p < b.size() && b[p] == '[')
  {
    const std::size_t close = b.find(']', p);
    if (close == std::string_view::npos)
      return std::nullopt;
    p = close + 1;
    spaces();
  }
  if (p >= b.size() || b[p] != '{')
    return std::nullopt;
  const std::size_t close = b.find('}', p);
  if (close == std::string_view::npos)
    return std::nullopt;
  const std::string_view inside = b.substr(p + 1, close - p - 1);
  p = close + 1;
  return inside;
}

/// The names in a comma-separated list, trimmed, the empty ones left out.
inline void each_name(std::string_view list, const std::function<void(std::string_view)>& f)
{
  for (const auto part : std::views::split(list, ','))
  {
    std::string_view name{part.begin(), part.end()};
    while (!name.empty() && std::isspace(static_cast<unsigned char>(name.front())))
      name.remove_prefix(1);
    while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back())))
      name.remove_suffix(1);
    if (!name.empty())
      f(name);
  }
}

/// Calls `f` with the name and the position just past each `\name` of
/// `commands` in `b`, comments skipped.
inline void each_command(std::string_view b, std::span<const std::string_view> commands,
                         const std::function<void(std::string_view, std::size_t)>& f)
{
  for (std::size_t p = 0; p < b.size(); ++p)
  {
    if (b[p] == '%')
    {
      p = b.find('\n', p);
      if (p == std::string_view::npos)
        return;
      continue;
    }
    if (b[p] != '\\' || p + 1 >= b.size())
      continue;
    if (!std::isalpha(static_cast<unsigned char>(b[p + 1])))
    {
      ++p; // \% \\ and the like
      continue;
    }
    std::size_t e = p + 1;
    while (e < b.size() && std::isalpha(static_cast<unsigned char>(b[e])))
      ++e;
    const std::string_view name = b.substr(p + 1, e - p - 1);
    if (std::ranges::contains(commands, name))
      f(name, e);
    p = e - 1;
  }
}

[[nodiscard]] inline bool same_letters(std::string_view a, std::string_view b)
{
  return std::ranges::equal(a, b, [](char x, char y) {
    return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
  });
}

} // namespace detail

/// The .bib files a TeX file names, in order. `\addbibresource` and its kin
/// give the extension; `\bibliography{a, b}` does not, so `.bib` is added.
[[nodiscard]] std::vector<std::string> bib_resources(std::string_view tex)
{
  static constexpr std::array<std::string_view, 4> commands{"addbibresource", "addglobalbib", "addsectionbib",
                                                            "bibliography"};
  std::vector<std::string> out;
  detail::each_command(tex, commands, [&](std::string_view command, std::size_t p) {
    const auto names = detail::brace_after(tex, p);
    if (!names)
      return;
    detail::each_name(*names, [&](std::string_view n) {
      std::string name{n};
      if (command == "bibliography" && !name.ends_with(".bib"))
        name += ".bib";
      if (!std::ranges::contains(out, name))
        out.push_back(std::move(name));
    });
  });
  return out;
}

/// One entry of a .bib file: `@type{key, field = value, …}`.
struct BibEntry
{
  Span span; // from `@` through the closing brace
  Span type; // "article"
  Span key;  // "knuth1984"
  /// Each field's value as written, braces or quotes included.
  std::optional<Span> author;
  std::optional<Span> editor;
  std::optional<Span> title;
  std::optional<Span> year;
  std::optional<Span> date; // biblatex's, when there is no year
};

} // namespace deck::beamer

namespace deck::beamer
{

/// A .bib file being read; `p` is the next byte.
struct BibReader
{
  std::string_view b;
  std::size_t p{0};

  static bool is_name(char c)
  {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ':' || c == '.' || c == '+' ||
           c == '/';
  }

  void spaces()
  {
    while (p < b.size() && std::isspace(static_cast<unsigned char>(b[p])))
      ++p;
  }

  void skip_name()
  {
    while (p < b.size() && is_name(b[p]))
      ++p;
  }

  /// A quoted value from `p` (at its `"`) to just past its closing `"`,
  /// which is outside braces.
  bool skip_quoted()
  {
    int depth = 0;
    ++p;
    for (; p < b.size(); ++p)
    {
      if (b[p] == '{')
        ++depth;
      if (b[p] == '}')
        --depth;
      if (b[p] == '"' && depth == 0)
        break;
    }
    const bool ok = p < b.size();
    ++p;
    return ok;
  }

  /// A field's value, parts joined by #, each {…}, "…" or a word. False if a
  /// part does not close.
  bool value()
  {
    while (p < b.size())
    {
      bool ok = true;
      if (b[p] == '{')
        ok = nested_group_at(b, p, b.size(), '{', '}').has_value();
      else if (b[p] == '"')
        ok = skip_quoted();
      else
        skip_name();
      if (!ok)
        return false;
      std::size_t q = p;
      while (q < b.size() && std::isspace(static_cast<unsigned char>(b[q])))
        ++q;
      if (q >= b.size() || b[q] != '#')
        break;
      p = q + 1;
      spaces();
    }
    return true;
  }

  /// One `name = value` field, kept in `e` if it is one shown. False when
  /// it is not a field, or its value does not close.
  bool field(BibEntry& e)
  {
    const std::size_t name_begin = p;
    skip_name();
    const std::string_view name = b.substr(name_begin, p - name_begin);
    spaces();
    if (name.empty() || p >= b.size() || b[p] != '=')
      return false;
    ++p;
    spaces();
    const std::size_t value_begin = p;
    if (!value())
      return false;
    const Span v{value_begin, p};
    if (detail::same_letters(name, "author"))
      e.author = v;
    if (detail::same_letters(name, "editor"))
      e.editor = v;
    if (detail::same_letters(name, "title"))
      e.title = v;
    if (detail::same_letters(name, "year"))
      e.year = v;
    if (detail::same_letters(name, "date"))
      e.date = v;
    return true;
  }

  /// An entry's fields through its `close`. False when they are unreadable
  /// or the entry does not close.
  bool fields(BibEntry& e, char close)
  {
    while (p < b.size())
    {
      spaces();
      if (p < b.size() && b[p] == close)
      {
        ++p;
        return true;
      }
      if (!field(e))
        return false;
      spaces();
      if (p < b.size() && b[p] == ',')
        ++p;
    }
    return false;
  }
};

} // namespace deck::beamer

export namespace deck::beamer
{

/// The entries of a .bib file, in order. `@string`, `@preamble` and
/// `@comment` are not entries; text outside entries is a comment, as BibTeX
/// reads it. An entry that does not close ends the reading there.
[[nodiscard]] std::vector<BibEntry> bib_entries(std::string_view b)
{
  std::vector<BibEntry> out;
  BibReader r{b};
  while ((r.p = b.find('@', r.p)) != std::string_view::npos)
  {
    const std::size_t at = r.p++;
    const std::size_t type_begin = r.p;
    while (r.p < b.size() && std::isalpha(static_cast<unsigned char>(b[r.p])))
      ++r.p;
    const std::string_view type = b.substr(type_begin, r.p - type_begin);
    r.spaces();
    if (type.empty() || r.p >= b.size() || (b[r.p] != '{' && b[r.p] != '('))
      continue;
    const char open = b[r.p];
    const char close = open == '{' ? '}' : ')';
    if (detail::same_letters(type, "comment") || detail::same_letters(type, "string") ||
        detail::same_letters(type, "preamble"))
    {
      if (!nested_group_at(b, r.p, b.size(), open, close))
        break;
      continue;
    }
    ++r.p;
    r.spaces();
    BibEntry e;
    e.type = {type_begin, type_begin + type.size()};
    const std::size_t key_begin = r.p;
    while (r.p < b.size() && b[r.p] != ',' && b[r.p] != close && !std::isspace(static_cast<unsigned char>(b[r.p])))
      ++r.p;
    e.key = {key_begin, r.p};
    r.spaces();
    if (r.p < b.size() && b[r.p] == ',')
      ++r.p;
    if (!r.fields(e, close))
      break;
    e.span = {at, r.p};
    out.push_back(e);
  }
  return out;
}

/// The entry whose key is `key`, matching case first, then ignoring it as
/// BibTeX does.
[[nodiscard]] const BibEntry* find_bib_entry(std::span<const BibEntry> entries, std::string_view bytes,
                                             std::string_view key)
{
  for (const BibEntry& e : entries)
    if (text(e.key, bytes) == key)
      return &e;
  for (const BibEntry& e : entries)
    if (detail::same_letters(text(e.key, bytes), key))
      return &e;
  return nullptr;
}

/// A field's value as plain text to show, without braces or outer quotes,
/// with runs of spaces made one.
[[nodiscard]] std::string bib_text(std::string_view value)
{
  std::string out;
  bool space = false;
  for (const char c : value)
  {
    if (c == '{' || c == '}' || c == '"')
      continue;
    if (std::isspace(static_cast<unsigned char>(c)))
    {
      space = !out.empty();
      continue;
    }
    if (space)
      out += ' ';
    space = false;
    out += c;
  }
  return out;
}

/// How an entry is named in a list, such as "Knuth 1984 · Literate
/// Programming". The first author's or editor's family name gets "et al."
/// when there are more; missing parts are left out.
[[nodiscard]] std::string bib_summary(const BibEntry& e, std::string_view bytes)
{
  std::string who;
  if (const auto names = e.author ? e.author : e.editor)
  {
    const std::string all = bib_text(text(*names, bytes));
    const std::size_t and_at = all.find(" and ");
    std::string first = all.substr(0, and_at);
    if (const std::size_t comma = first.find(','); comma != std::string::npos)
      first = first.substr(0, comma); // "Knuth, Donald E."
    else if (const std::size_t last = first.rfind(' '); last != std::string::npos)
      first = first.substr(last + 1); // "Donald E. Knuth"
    who = and_at == std::string::npos ? first : first + " et al.";
  }
  std::string when;
  if (e.year)
    when = bib_text(text(*e.year, bytes));
  else if (e.date)
    when = bib_text(text(*e.date, bytes)).substr(0, 4);
  std::string out = who;
  if (!when.empty())
    out += (out.empty() ? "" : " ") + when;
  if (e.title)
    out += (out.empty() ? "" : " · ") + bib_text(text(*e.title, bytes));
  return out;
}

/// The key of the entry the `.bbl` file typesets at line `line`, from 1:
/// the last BibTeX `\bibitem{key}` or biber `\entry{key}` at or before it.
[[nodiscard]] std::optional<std::string> bbl_key_at(std::string_view bbl, std::size_t line)
{
  std::optional<std::string> key;
  std::size_t n = 1;
  std::size_t start = 0;
  while (start <= bbl.size() && n <= line)
  {
    const std::size_t end = std::min(bbl.find('\n', start), bbl.size());
    const std::string_view l = bbl.substr(start, end - start);
    for (const std::string_view command : {std::string_view{"\\bibitem"}, std::string_view{"\\entry"}})
    {
      const std::size_t at = l.find(command);
      if (at == std::string_view::npos)
        continue;
      std::size_t p = at + command.size();
      if (p < l.size() && std::isalpha(static_cast<unsigned char>(l[p])))
        continue; // \bibitemsep
      if (const auto k = detail::brace_after(l, p))
        key = std::string{*k};
    }
    start = end + 1;
    ++n;
  }
  return key;
}

} // namespace deck::beamer
