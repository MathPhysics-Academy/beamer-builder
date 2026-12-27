// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:tokens
//
// First reading layer: cut a file's bytes into tokens. This is deliberately
// much less than TeX's own tokenizer. It knows only comments, control
// sequences, braces, and verbatim spans whose content must not be read.
//
// Every byte lands in exactly one token, whatever the input.
export module deck.beamer:tokens;

import std;
import deck.core;

export namespace deck::beamer
{

enum class TokenKind : std::uint16_t
{
  text = 1,       // anything not listed below
  comment,        // '%' to the end of the line, line ending included
  control_word,   // '\' followed by ASCII letters
  control_symbol, // '\' followed by one other byte, e.g. \% \\ \{
  begin_group,    // '{'
  end_group,      // '}'
  verbatim,       // body of a verbatim-like environment, or a \verb argument
};

/// Environments whose body is raw text ended only by a literal
/// `\end{name}`. Inside them `%`, `\begin{frame}` and braces mean nothing.
[[nodiscard]] constexpr bool is_verbatim_environment(std::string_view name)
{
  constexpr std::array names{
    std::string_view{"verbatim"},  std::string_view{"verbatim*"},  std::string_view{"Verbatim"},
    std::string_view{"Verbatim*"}, std::string_view{"lstlisting"}, std::string_view{"minted"},
    std::string_view{"comment"},
  };
  return std::ranges::contains(names, name);
}

} // namespace deck::beamer

namespace deck::beamer
{

constexpr bool is_control_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

/// Just past the letters of the control word whose backslash is at `backslash`.
constexpr std::size_t control_word_end(std::string_view s, std::size_t backslash)
{
  std::size_t e = backslash + 1;
  while (e < s.size() && is_control_letter(s[e]))
    ++e;
  return e;
}

/// The inside of the group at `p` from `open` to its matching `close`,
/// before `end`. Moves `p` past it.
[[nodiscard]] std::optional<Span> nested_group_at(std::string_view bytes, std::size_t& p, std::size_t end, char open,
                                                  char close)
{
  if (p >= end || bytes[p] != open)
    return std::nullopt;
  int depth = 0;
  for (std::size_t q = p; q < end; ++q)
  {
    if (bytes[q] == '{' || bytes[q] == open)
      ++depth;
    if (bytes[q] == '}' || bytes[q] == close)
      --depth;
    if (depth == 0)
    {
      const Span inside{p + 1, q};
      p = q + 1;
      return inside;
    }
  }
  return std::nullopt;
}

/// Skip spaces and tabs at `q`, then a group from `open` to its matching
/// `shut` before `limit`. True, with `q` after the group, if there is one.
bool skip_listing_group(std::string_view bytes, std::size_t& q, std::size_t limit, char open, char shut)
{
  while (q < limit && (bytes[q] == ' ' || bytes[q] == '\t'))
    ++q;
  return nested_group_at(bytes, q, limit, open, shut).has_value();
}

/// Verbatim-like environments that take `[…]` options, or minted's
/// `{language}`, before their code.
constexpr bool takes_listing_options(std::string_view name)
{ return name == "lstlisting" || name == "Verbatim" || name == "Verbatim*" || name == "minted"; }

/// Where the code of verbatim-like environment `name` begins, its name
/// ending just before `body`. Its options are not code, so that they can be
/// edited as a listing's settings.
std::size_t verbatim_body(std::string_view bytes, std::string_view name, std::size_t body, std::size_t limit)
{
  if (!takes_listing_options(name))
    return body;
  std::size_t q = body;
  if (skip_listing_group(bytes, q, limit, '[', ']'))
    body = q;
  if (name == "minted" && skip_listing_group(bytes, q, limit, '{', '}'))
    body = q;
  return body;
}

/// One file being cut into tokens. Each step reads the token at a
/// position and returns the position after it.
struct Tokenizer
{
  static constexpr std::size_t npos = std::string_view::npos;

  std::string_view bytes;
  std::vector<Node> out{};
  // A raw span scheduled by `\begin{verbatim}`: when the scan reaches
  // `raw_begin` it emits one verbatim token up to `raw_end`.
  std::size_t raw_begin{npos};
  std::size_t raw_end{npos};

  void emit(TokenKind k, std::size_t b, std::size_t e)
  {
    if (b == e)
      return;
    require(b < e && e <= bytes.size() && b == (out.empty() ? 0 : out.back().span.end),
            "each token starts where the one before ended");
    out.push_back({std::to_underlying(k), {b, e}, {}});
  }

  std::size_t raw()
  {
    const std::size_t e = raw_end;
    emit(TokenKind::verbatim, raw_begin, raw_end);
    raw_begin = raw_end = npos;
    return e;
  }

  std::size_t comment(std::size_t i)
  {
    const std::size_t nl = bytes.find('\n', i);
    const std::size_t e = nl == npos ? bytes.size() : nl + 1;
    emit(TokenKind::comment, i, e);
    return e;
  }

  /// `\verb<d>...<d>` or `\verb*<d>...<d>`, on one line, its control word
  /// ending at `i`.
  std::size_t verb(std::size_t i)
  {
    const std::size_t n = bytes.size();
    std::size_t d = i;
    if (d < n && bytes[d] == '*')
      ++d;
    if (d >= n || bytes[d] == '\n' || bytes[d] == '\r' || bytes[d] == ' ')
      return i;
    const std::size_t close = bytes.find(bytes[d], d + 1);
    const std::size_t nl = bytes.find('\n', d + 1);
    if (close == npos || (nl != npos && close >= nl))
      return i;
    emit(TokenKind::verbatim, i, close + 1);
    return close + 1;
  }

  /// `\begin{name}`, its control word ending at `i`, where name is
  /// verbatim-like: schedule a raw span from just after the `}` to the
  /// literal `\end{name}`.
  void schedule_verbatim(std::size_t i)
  {
    const std::size_t n = bytes.size();
    std::size_t p = i;
    while (p < n && (bytes[p] == ' ' || bytes[p] == '\t'))
      ++p;
    if (p >= n || bytes[p] != '{')
      return;
    const std::size_t close = bytes.find_first_of("{}\\%\n", p + 1);
    if (close == npos || bytes[close] != '}')
      return;
    const std::string_view name = bytes.substr(p + 1, close - p - 1);
    if (!is_verbatim_environment(name))
      return;
    const std::string terminator = std::format("\\end{{{}}}", name);
    const std::size_t stop = bytes.find(terminator, close + 1);
    const std::size_t limit = stop == npos ? n : stop;
    raw_begin = verbatim_body(bytes, name, close + 1, limit);
    raw_end = limit;
    if (raw_begin == raw_end)
      raw_begin = raw_end = npos;
  }

  std::size_t control(std::size_t i)
  {
    const std::size_t n = bytes.size();
    if (i + 1 == n)
    { // a lone backslash at the end of the file
      emit(TokenKind::text, i, n);
      return n;
    }
    if (!is_control_letter(bytes[i + 1]))
    {
      emit(TokenKind::control_symbol, i, i + 2);
      return i + 2;
    }
    const std::size_t e = control_word_end(bytes, i);
    emit(TokenKind::control_word, i, e);
    const std::string_view word = bytes.substr(i + 1, e - i - 1);
    if (word == "verb")
      return verb(e);
    if (word == "begin")
      schedule_verbatim(e);
    return e;
  }

  /// A run of ordinary text. It may not run past a scheduled raw span.
  std::size_t text(std::size_t i)
  {
    std::size_t e = bytes.find_first_of("%\\{}", i);
    if (e == npos)
      e = bytes.size();
    if (raw_begin != npos && raw_begin > i)
      e = std::min(e, raw_begin);
    emit(TokenKind::text, i, e);
    return e;
  }

  std::size_t next(std::size_t i)
  {
    if (i == raw_begin)
      return raw();
    const char c = bytes[i];
    if (c == '%')
      return comment(i);
    if (c == '{' || c == '}')
    {
      emit(c == '{' ? TokenKind::begin_group : TokenKind::end_group, i, i + 1);
      return i + 1;
    }
    if (c == '\\')
      return control(i);
    return text(i);
  }
};

} // namespace deck::beamer

export namespace deck::beamer
{

/// Tokens of `bytes` in order. Their spans cover [0, bytes.size()) exactly.
[[nodiscard]] std::vector<Node> tokenize(std::string_view bytes)
{
  Tokenizer t{bytes};
  std::size_t i = 0;
  while (i < bytes.size())
    i = t.next(i);
  require(t.out.empty() ? bytes.empty() : t.out.back().span.end == bytes.size(),
          "the tokens reach the end of the file");
  return std::move(t.out);
}

} // namespace deck::beamer
