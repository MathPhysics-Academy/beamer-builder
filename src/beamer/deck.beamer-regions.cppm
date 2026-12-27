// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:regions
//
// Second reading layer: group a file's tokens into regions.
//
//   file
//   ├─ prologue    start of file through \begin{document}
//   ├─ interlude   anything between frames (\section, comments, \import…)
//   ├─ frame       \begin{frame} … \end{frame}, or \frame[…]{…}
//   ├─ opaque      something we will not interpret; kept verbatim
//   └─ epilogue    \end{document} to the end of the file
//
// Recognition is conservative: when in doubt a stretch of the file becomes
// `opaque`, never a guessed `frame`.
export module deck.beamer:regions;

import std;
import deck.core;
import :tokens;
import :syntax;

export namespace deck::beamer
{

enum class RegionKind : std::uint16_t
{
  file = 100,
  prologue,
  interlude,
  frame,
  opaque,
  epilogue,
};

} // namespace deck::beamer

namespace deck::beamer
{

/// A file's tokens being grouped into regions, front to back. `i` is the
/// next token to look at.
struct RegionReader
{
  enum class Step : std::uint8_t
  {
    more,
    done, // the regions reach the end of the file
  };

  std::string_view bytes;
  std::vector<Node> toks{};
  Node file{};
  std::size_t i{0};
  std::size_t body{0};    // the first token after the prologue
  std::size_t pending{0}; // start of the interlude being collected
  int depth{0};
  // Of the groups open, whether each is one of the deck's own (`own_group`):
  // frames are read inside those, not inside a command's argument.
  std::vector<bool> own{};
  // Where the last frame ended, or own group began or ended (one past its
  // token).
  std::size_t after{0};

  /// Move tokens [b, e) into a new region.
  void region(RegionKind kind, std::size_t b, std::size_t e)
  {
    if (b >= e)
      return;
    require(e <= toks.size() && toks[b].span.begin == (file.children.empty() ? 0 : file.children.back().span.end),
            "each region starts where the one before ended");
    Node r{std::to_underlying(kind), {toks[b].span.begin, toks[e - 1].span.end}, {}};
    const auto first = toks.begin() + static_cast<std::ptrdiff_t>(b);
    const auto last = toks.begin() + static_cast<std::ptrdiff_t>(e);
    r.children.assign(std::make_move_iterator(first), std::make_move_iterator(last));
    file.children.push_back(std::move(r));
  }

  /// The file, its regions covering it to the end.
  Node tiled()
  {
    require(file.children.empty() ? bytes.empty() : file.children.back().span.end == bytes.size(),
            "the regions reach the end of the file");
    return std::move(file);
  }

  /// The rest of the file from token `from`, after the interlude before
  /// it, as one region of `kind`.
  Step finish(RegionKind kind, std::size_t from)
  {
    region(RegionKind::interlude, pending, from);
    region(kind, from, toks.size());
    return Step::done;
  }

  /// Net brace depth over tokens [b, e), and whether it ever went negative.
  [[nodiscard]] std::pair<int, bool> braces(std::size_t b, std::size_t e) const
  {
    int net = 0;
    bool negative = false;
    for (std::size_t k = b; k < e; ++k)
    {
      if (is(toks[k], TokenKind::begin_group))
        ++net;
      if (is(toks[k], TokenKind::end_group) && --net < 0)
        negative = true;
    }
    return std::pair{net, negative};
  }

  /// Tokens [i, close) as a frame, if their braces balance, else opaque,
  /// after the interlude before them.
  void frame(std::size_t close)
  {
    region(RegionKind::interlude, pending, i);
    const auto [net, negative] = braces(i, close);
    region(net == 0 && !negative ? RegionKind::frame : RegionKind::opaque, i, close);
    i = pending = after = close;
  }

  /// Whether token k is only spaces, tabs and line endings.
  [[nodiscard]] bool blank(std::size_t k) const
  { return is(toks[k], TokenKind::text) && is_blank(text(toks[k].span, bytes)); }

  // Whether the '{' at token k opens a group of the deck's own, such as
  // `{ \setbeamercolor… \begin{frame}… \end{frame} }`, not an argument. It
  // starts its line, after a blank line, which TeX never reads an argument
  // past, or after only the body's start, a frame or another such group.
  // `after` is where the last of those ends.
  [[nodiscard]] bool own_group(std::size_t k) const
  {
    bool line_start = k == body;
    bool blank_line = false;
    std::size_t j = k;
    while (j > body)
    {
      const std::size_t p = j - 1;
      if (is(toks[p], TokenKind::comment))
      {
        if (j == k)
          line_start = true;
        j = p;
        continue;
      }
      if (!blank(p))
        break;
      const std::string_view s = text(toks[p].span, bytes);
      const auto newlines = std::ranges::count(s, '\n');
      if (j == k)
      {
        const std::size_t last = s.rfind('\n');
        line_start = last != std::string_view::npos || (p == body); // spaces at the start of the body
      }
      if (newlines >= 2 || (newlines >= 1 && p > 0 && is(toks[p - 1], TokenKind::comment)))
        blank_line = true;
      j = p;
    }
    if (!line_start)
      return false;
    return blank_line || j == body || j == after;
  }

  [[nodiscard]] bool in_own() const
  {
    return std::ranges::all_of(own, [](bool b) { return b; });
  }

  /// Prologue: through the first \begin{document}, if the file has one.
  /// A file without one is a fragment meant to be \input; it is all body.
  void prologue()
  {
    for (std::size_t k = 0; k < toks.size(); ++k)
    {
      if (auto m = env_mark(toks, k, bytes); m && m->begin && m->name == "document")
      {
        region(RegionKind::prologue, 0, m->next);
        i = m->next;
        break;
      }
    }
    body = pending = after = i;
  }

  /// Follow the groups a brace at token `i` opens or closes. False at a
  /// '}' with no '{' before it.
  bool track_groups()
  {
    if (is(toks[i], TokenKind::begin_group))
    {
      ++depth;
      own.push_back(own_group(i));
      if (own.back())
        after = i + 1;
    }
    if (is(toks[i], TokenKind::end_group) && !own.empty())
    {
      if (own.back())
        after = i + 1;
      own.pop_back();
    }
    return !(is(toks[i], TokenKind::end_group) && --depth < 0);
  }

  /// A frame written as a command at `i`, \frame[…]{…}: the region runs to
  /// the brace that closes its body. False when there is none.
  bool frame_command()
  {
    if (!in_own() || !is(toks[i], TokenKind::control_word) || text(toks[i].span, bytes) != "\\frame")
      return false;
    const Scan from_here{bytes, std::span<const Node>{toks}.subspan(i)};
    const auto f = frame_command_at(from_here, bytes.size());
    if (!f)
      return false;
    frame(i + from_here.at(f->body.end - 1) + 1);
    return true;
  }

  /// A frame environment begun at `i`: through the matching \end{frame}. A
  /// second \begin{frame} first means this one was never closed.
  Step frame_environment(const EnvMark& m)
  {
    std::optional<std::size_t> close;
    for (std::size_t k = m.next; k < toks.size(); ++k)
    {
      const auto e = env_mark(toks, k, bytes);
      if (!e || e->name != "frame")
        continue;
      if (!e->begin)
        close = e->next;
      break;
    }
    if (!close)
      return finish(RegionKind::opaque, i);
    frame(*close);
    return Step::more;
  }

  /// Read on from token `i`.
  Step step()
  {
    if (!track_groups())
      return finish(RegionKind::opaque, i); // stop interpreting from here on
    if (frame_command())
      return Step::more;
    const auto m = in_own() ? env_mark(toks, i, bytes) : std::nullopt;
    if (!m)
    {
      ++i;
      return Step::more;
    }
    if (!m->begin && m->name == "document" && depth == 0)
      return finish(RegionKind::epilogue, i);
    if (m->begin && m->name == "frame")
      return frame_environment(*m);
    i = m->next;
    return Step::more;
  }
};

} // namespace deck::beamer

export namespace deck::beamer
{

/// Read one file. The result always satisfies `deck::check_tiling`, so
/// `deck::print(read(bytes), bytes) == bytes` for any input.
[[nodiscard]] Node read(std::string_view bytes)
{
  RegionReader r{bytes, tokenize(bytes), Node{std::to_underlying(RegionKind::file), {0, bytes.size()}, {}}};
  r.prologue();
  while (r.i < r.toks.size())
    if (r.step() == RegionReader::Step::done)
      return r.tiled();
  r.region(RegionKind::interlude, r.pending, r.toks.size());
  return r.tiled();
}

/// A reference from one file to another: \input, \include, and the
/// `import` package's commands.
struct Include
{
  std::string_view command; // without the backslash
  std::string_view dir;     // first argument of the \import family, else empty
  std::string_view file;
  Span span; // the whole command with its arguments
};

/// Includes in a file, in order. Commented-out and verbatim ones are not
/// reported, because those are separate tokens. Views point into `bytes`.
[[nodiscard]] std::vector<Include> includes(const Node& file, std::string_view bytes)
{
  constexpr std::array one_arg{std::string_view{"input"}, std::string_view{"include"}};
  constexpr std::array two_arg{std::string_view{"import"},      std::string_view{"subimport"},
                               std::string_view{"inputfrom"},   std::string_view{"subinputfrom"},
                               std::string_view{"includefrom"}, std::string_view{"subincludefrom"}};

  std::vector<Include> out;
  for (const Node& r : file.children)
  {
    const std::span<const Node> toks = r.children;

    // A braced argument holding plain text, starting at token j.
    auto argument = [&](std::size_t& j) -> std::optional<std::string_view> {
      if (j + 2 < toks.size() && is(toks[j], TokenKind::begin_group) && is(toks[j + 1], TokenKind::text) &&
          is(toks[j + 2], TokenKind::end_group))
      {
        j += 3;
        return text(toks[j - 2].span, bytes);
      }
      return std::nullopt;
    };

    for (std::size_t i = 0; i < toks.size(); ++i)
    {
      if (!is(toks[i], TokenKind::control_word))
        continue;
      const std::string_view word = text(toks[i].span, bytes).substr(1);
      const bool one = std::ranges::contains(one_arg, word);
      const bool two = std::ranges::contains(two_arg, word);
      if (!one && !two)
        continue;

      std::size_t j = i + 1;
      Include inc{word, {}, {}, {}};
      if (two)
      {
        const auto dir = argument(j);
        if (!dir)
          continue;
        inc.dir = *dir;
      }
      const auto name = argument(j);
      if (!name)
        continue;
      inc.file = *name;
      inc.span = {toks[i].span.begin, toks[j - 1].span.end};
      out.push_back(inc);
      i = j - 1;
    }
  }
  return out;
}

/// Where an include points. `root_dir` is the folder of the file TeX was
/// started on; `current_dir` is the folder of the file containing the
/// include. Pure path arithmetic; nothing is opened.
[[nodiscard]] std::filesystem::path resolve(const Include& inc, const std::filesystem::path& root_dir,
                                            const std::filesystem::path& current_dir)
{
  const bool relative_to_current = inc.command.starts_with("sub");
  std::filesystem::path p = relative_to_current ? current_dir : root_dir;
  if (!inc.dir.empty())
    p /= inc.dir;
  p /= inc.file;
  if (!p.has_extension())
    p += ".tex";
  return p.lexically_normal();
}

} // namespace deck::beamer
