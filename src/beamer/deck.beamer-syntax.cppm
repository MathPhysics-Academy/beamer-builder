// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:syntax
//
// Small parsing helpers shared by the region reader and the frame reader.
//
// Positions are byte offsets into the file. Nothing here changes a tree.
export module deck.beamer:syntax;

import std;
import deck.core;
import :tokens;

namespace deck::beamer
{

constexpr bool is(const Node& n, TokenKind k) { return n.kind == std::to_underlying(k); }

constexpr bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

constexpr bool is_blank(std::string_view s) { return std::ranges::all_of(s, is_space); }

std::string_view trimmed(std::string_view s)
{
  while (!s.empty() && is_space(s.front()))
    s.remove_prefix(1);
  while (!s.empty() && is_space(s.back()))
    s.remove_suffix(1);
  return s;
}

/// `\begin{name}` or `\end{name}` starting at token `i`.
struct EnvMark
{
  bool begin{};
  std::string_view name;
  Span name_span;
  std::size_t next{}; // index of the token after the closing brace
};

std::optional<EnvMark> env_mark(std::span<const Node> toks, std::size_t i, std::string_view bytes)
{
  if (i >= toks.size() || !is(toks[i], TokenKind::control_word))
    return std::nullopt;
  const std::string_view word = text(toks[i].span, bytes);
  if (word != "\\begin" && word != "\\end")
    return std::nullopt;

  std::size_t j = i + 1;
  if (j < toks.size() && is(toks[j], TokenKind::text) && is_blank(text(toks[j].span, bytes)))
    ++j;
  if (j + 2 >= toks.size())
    return std::nullopt;
  if (!is(toks[j], TokenKind::begin_group) || !is(toks[j + 1], TokenKind::text) ||
      !is(toks[j + 2], TokenKind::end_group))
    return std::nullopt;
  return EnvMark{word == "\\begin", text(toks[j + 1].span, bytes), toks[j + 1].span, j + 3};
}

/// The tokens of one region, with lookups by byte position.
struct Scan
{
  std::string_view bytes;
  std::span<const Node> toks;

  /// Index of the token that contains byte `pos`; `toks.size()` if none.
  [[nodiscard]] std::size_t at(std::size_t pos) const
  {
    // The first token whose last byte is at or after pos.
    const auto first = std::ranges::lower_bound(toks, pos, {}, [](const Node& n) { return n.span.end - 1; });
    if (first == toks.end() || first->span.begin > pos)
      return toks.size();
    return static_cast<std::size_t>(first - toks.begin());
  }

  /// True when the byte at `pos` is ordinary text: not part of a comment,
  /// a control sequence, a brace or verbatim content.
  [[nodiscard]] bool literal(std::size_t pos) const
  {
    const std::size_t i = at(pos);
    return i < toks.size() && is(toks[i], TokenKind::text);
  }

  [[nodiscard]] std::string_view word(std::size_t i) const { return text(toks[i].span, bytes); }
};

constexpr Span inner(Span whole) { return whole.size() >= 2 ? Span{whole.begin + 1, whole.end - 1} : whole; }

constexpr Span trim(Span s, std::string_view bytes)
{
  while (s.begin < s.end && is_space(bytes[s.begin]))
    ++s.begin;
  while (s.end > s.begin && is_space(bytes[s.end - 1]))
    --s.end;
  return s;
}

/// Skip what TeX skips while looking for an optional argument: spaces,
/// tabs, comments and single line ends. A blank line ends the search.
/// Returns the position of the next significant byte.
std::optional<std::size_t> skip_space(const Scan& s, std::size_t p, std::size_t limit)
{
  bool line_start = false;
  while (p < limit)
  {
    const std::size_t i = s.at(p);
    if (i >= s.toks.size())
      return std::nullopt;
    const Node& tok = s.toks[i];
    if (is(tok, TokenKind::comment))
    {
      p = tok.span.end;
      line_start = true;
      continue;
    }
    if (!is(tok, TokenKind::text))
      return p;
    const std::size_t stop = std::min(tok.span.end, limit);
    for (; p < stop; ++p)
    {
      const char c = s.bytes[p];
      if (c == '\n')
      {
        if (line_start)
          return std::nullopt;
        line_start = true;
      }
      else if (c != ' ' && c != '\t' && c != '\r')
      {
        return p;
      }
    }
  }
  return std::nullopt;
}

/// `<…>` at `p`, as an overlay specification could be written. The whole
/// thing must sit in one run of ordinary text.
std::optional<Span> overlay_at(const Scan& s, std::size_t p, std::size_t limit)
{
  if (p >= limit || s.bytes[p] != '<')
    return std::nullopt;
  const std::size_t i = s.at(p);
  if (i >= s.toks.size() || !is(s.toks[i], TokenKind::text))
    return std::nullopt;
  const std::size_t stop = std::min(s.toks[i].span.end, limit);
  for (std::size_t q = p + 1; q < stop; ++q)
  {
    const char c = s.bytes[q];
    if (c == '>')
    {
      if (q == p + 1)
        return std::nullopt;
      return Span{p, q + 1};
    }
    const bool allowed = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == ' ' ||
                         c == '-' || c == '+' || c == ',' || c == '.' || c == '(' || c == ')' || c == '|' || c == '@' ||
                         c == ':' || c == '*' || c == '!';
    if (!allowed)
      return std::nullopt;
  }
  return std::nullopt;
}

/// `{…}` at `p`: the group opening exactly there, through its match.
std::optional<Span> group_at(const Scan& s, std::size_t p, std::size_t limit)
{
  std::size_t i = s.at(p);
  if (i >= s.toks.size() || !is(s.toks[i], TokenKind::begin_group) || s.toks[i].span.begin != p)
    return std::nullopt;
  int depth = 0;
  for (; i < s.toks.size() && s.toks[i].span.begin < limit; ++i)
  {
    if (is(s.toks[i], TokenKind::begin_group))
      ++depth;
    if (is(s.toks[i], TokenKind::end_group) && --depth == 0)
      return Span{p, s.toks[i].span.end};
  }
  return std::nullopt;
}

/// `[…]` at `p`. The closing bracket is the first one outside braces.
std::optional<Span> bracket_at(const Scan& s, std::size_t p, std::size_t limit)
{
  if (p >= limit || s.bytes[p] != '[' || !s.literal(p))
    return std::nullopt;
  int depth = 0;
  std::size_t q = p + 1;
  while (q < limit)
  {
    const std::size_t i = s.at(q);
    if (i >= s.toks.size())
      return std::nullopt;
    const Node& tok = s.toks[i];
    if (is(tok, TokenKind::begin_group))
    {
      ++depth;
    }
    else if (is(tok, TokenKind::end_group))
    {
      if (--depth < 0)
        return std::nullopt;
    }
    else if (is(tok, TokenKind::text) && depth == 0)
    {
      const std::size_t stop = std::min(tok.span.end, limit);
      for (; q < stop; ++q)
        if (s.bytes[q] == ']')
          return Span{p, q + 1};
    }
    q = tok.span.end;
  }
  return std::nullopt;
}

/// The arguments of a frame written as a command, `\frame<…>[<…>][…]{…}`,
/// each with its delimiters. Nothing when the body is not where TeX looks
/// for it.
struct FrameCommand
{
  std::size_t options_insert{};
  std::optional<Span> overlay;
  std::optional<Span> first_bracket;
  std::optional<Span> second_bracket;
  Span body;
};

std::optional<FrameCommand> frame_command_at(const Scan& s, std::size_t limit)
{
  if (s.toks.empty() || !is(s.toks[0], TokenKind::control_word) || s.word(0) != "\\frame")
    return std::nullopt;
  FrameCommand out;
  std::size_t p = s.toks[0].span.end;
  auto next = [&](auto reader) -> std::optional<Span> {
    const auto q = skip_space(s, p, limit);
    if (!q)
      return std::nullopt;
    const std::optional<Span> found = reader(s, *q, limit);
    if (found)
      p = found->end;
    return found;
  };
  out.options_insert = p;
  out.overlay = next(overlay_at);
  if (out.overlay)
    out.options_insert = p;
  out.first_bracket = next(bracket_at);
  if (out.first_bracket)
    out.second_bracket = next(bracket_at);
  const auto body = next(group_at);
  if (!body)
    return std::nullopt;
  out.body = *body;
  return out;
}

/// The arguments of a command or environment, read by its signature
/// (see Entry::signature). Spans include their delimiters.
struct Args
{
  static constexpr std::size_t max = 6;
  std::array<std::optional<Span>, max> at;
  bool star{false};
  /// False when a required argument was missing.
  bool ok{true};
  /// Where the arguments end.
  std::size_t end{};
};

Args arguments(const Scan& s, std::size_t p, std::size_t limit, std::string_view signature)
{
  Args out;
  out.end = p;
  std::size_t slot = 0;
  for (const char kind : signature)
  {
    if (kind == '*')
    {
      if (out.end < limit && s.bytes[out.end] == '*' && s.literal(out.end))
      {
        out.star = true;
        ++out.end;
      }
      continue;
    }
    if (slot >= Args::max)
      break;
    const std::optional<std::size_t> q = skip_space(s, out.end, limit);
    std::optional<Span> found;
    if (q)
    {
      if (kind == '<')
        found = overlay_at(s, *q, limit);
      if (kind == '[')
        found = bracket_at(s, *q, limit);
      if (kind == '{')
        found = group_at(s, *q, limit);
    }
    if (found)
    {
      out.at[slot] = found;
      out.end = found->end;
    }
    else if (kind == '{')
    {
      out.ok = false;
      return out;
    }
    ++slot;
  }
  return out;
}

/// The `\end{…}` that closes the environment begun at token `i`.
struct EnvClose
{
  std::size_t end_token{}; // the \end control word
  std::size_t next{};      // the token after its closing brace
};

std::optional<EnvClose> match_end(const Scan& s, const EnvMark& open, std::size_t limit)
{
  int depth = 1;
  std::size_t k = open.next;
  while (k < s.toks.size() && s.toks[k].span.begin < limit)
  {
    const auto m = env_mark(s.toks, k, s.bytes);
    if (!m)
    {
      ++k;
      continue;
    }
    if (s.toks[m->next - 1].span.end > limit)
      return std::nullopt;
    if (m->begin)
    {
      ++depth;
    }
    else if (--depth == 0)
    {
      if (m->name != open.name)
        return std::nullopt;
      return EnvClose{k, m->next};
    }
    k = m->next;
  }
  return std::nullopt;
}

/// Split the inside of a bracketed option list at commas outside braces.
std::vector<Option> options_in(const Scan& s, Span list)
{
  std::vector<Option> out;
  auto add = [&](Span piece, std::optional<std::size_t> equals) {
    const Span whole = trim(piece, s.bytes);
    if (whole.empty())
      return;
    Option o;
    o.span = whole;
    if (equals)
    {
      o.key = trim({whole.begin, *equals}, s.bytes);
      o.value = trim({*equals + 1, whole.end}, s.bytes);
    }
    else
    {
      o.key = whole;
    }
    if (!o.key.empty())
      out.push_back(o);
  };

  int depth = 0;
  std::size_t start = list.begin;
  std::optional<std::size_t> equals;
  std::size_t q = list.begin;
  while (q < list.end)
  {
    const std::size_t i = s.at(q);
    if (i >= s.toks.size())
      break;
    const Node& tok = s.toks[i];
    if (is(tok, TokenKind::begin_group))
      ++depth;
    if (is(tok, TokenKind::end_group))
      --depth;
    if (is(tok, TokenKind::text) && depth == 0)
    {
      const std::size_t stop = std::min(tok.span.end, list.end);
      for (; q < stop; ++q)
      {
        if (s.bytes[q] == ',')
        {
          add({start, q}, equals);
          start = q + 1;
          equals.reset();
        }
        else if (s.bytes[q] == '=' && !equals)
        {
          equals = q;
        }
      }
    }
    q = tok.span.end;
  }
  add({start, list.end}, equals);
  return out;
}

} // namespace deck::beamer

export namespace deck::beamer
{

/// An overlay specification we can work out: a list of ranges whose ends
/// are numbers or `+`.
struct OverlaySpec
{
  struct Point
  {
    bool plus{false}; // `+`: the frame's running step counter
    int number{0};
  };
  struct Term
  {
    std::optional<Point> from; // missing in `-3`
    std::optional<Point> to;   // missing in `2-` and in a single `2`
    bool range{false};         // false for a single slide
  };
  std::vector<Term> terms;

  [[nodiscard]] bool uses_plus() const
  {
    return std::ranges::any_of(terms, [](const Term& t) { return (t.from && t.from->plus) || (t.to && t.to->plus); });
  }
};

} // namespace deck::beamer

namespace deck::beamer
{

/// Reads an overlay specification left to right; `p` is the next byte.
struct OverlaySpecReader
{
  std::string_view spec;
  std::size_t p{0};

  void skip()
  {
    while (p < spec.size() && spec[p] == ' ')
      ++p;
  }

  [[nodiscard]] bool at(char c) const { return p < spec.size() && spec[p] == c; }

  /// A number of at least 1, or `+`.
  std::optional<OverlaySpec::Point> point()
  {
    skip();
    if (at('+'))
    {
      ++p;
      return OverlaySpec::Point{true, 0};
    }
    const std::size_t start = p;
    int value = 0;
    while (p < spec.size() && spec[p] >= '0' && spec[p] <= '9')
    {
      if (value > 100000)
        return std::nullopt;
      value = value * 10 + (spec[p] - '0');
      ++p;
    }
    if (p == start || value < 1)
      return std::nullopt;
    return OverlaySpec::Point{false, value};
  }

  /// One term: `-b`, `a`, `a-` or `a-b`.
  std::optional<OverlaySpec::Term> term()
  {
    OverlaySpec::Term out;
    skip();
    if (at('-'))
    {
      ++p;
      out.range = true;
      out.to = point();
      if (!out.to)
        return std::nullopt;
      return out;
    }
    out.from = point();
    if (!out.from)
      return std::nullopt;
    skip();
    if (!at('-'))
      return out;
    ++p;
    out.range = true;
    skip();
    if (p < spec.size() && spec[p] != ',')
    {
      out.to = point();
      if (!out.to)
        return std::nullopt;
    }
    return out;
  }
};

} // namespace deck::beamer

export namespace deck::beamer
{

/// Read the text between `<` and `>`. Anything but numbers, `+`, `-` and
/// `,` gives nothing, so the specification stays text and is never guessed.
[[nodiscard]] std::optional<OverlaySpec> parse_overlay_spec(std::string_view spec)
{
  OverlaySpec out;
  OverlaySpecReader read{spec};
  while (true)
  {
    const std::optional<OverlaySpec::Term> term = read.term();
    if (!term)
      return std::nullopt;
    out.terms.push_back(*term);
    read.skip();
    if (read.p == spec.size())
      return out;
    if (!read.at(','))
      return std::nullopt;
    ++read.p;
  }
}

/// Turn a parsed specification into slide ranges, with `+` standing for
/// `step`. Gives nothing if a range runs backwards.
[[nodiscard]] std::optional<std::vector<SlideRange>> resolve(const OverlaySpec& spec, int step)
{
  std::vector<SlideRange> out;
  auto value = [step](const OverlaySpec::Point& pt) { return pt.plus ? step : pt.number; };
  for (const OverlaySpec::Term& term : spec.terms)
  {
    SlideRange r;
    r.from = term.from ? value(*term.from) : 1;
    if (!term.range)
      r.to = r.from;
    else if (term.to)
      r.to = value(*term.to);
    if (r.from < 1 || (r.to && *r.to < r.from))
      return std::nullopt;
    out.push_back(r);
  }
  return out;
}

/// The highest slide number a set of ranges mentions.
[[nodiscard]] int last_mentioned(std::span<const SlideRange> ranges)
{
  int last = 1;
  for (const SlideRange& r : ranges)
    last = std::max(last, r.to.value_or(r.from));
  return last;
}

} // namespace deck::beamer
