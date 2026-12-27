// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.core:source
//
// The lossless source tree and the only way to change a file.
//
// A tree is a partition of a file's bytes, not an interpretation of them:
// every byte belongs to exactly one leaf, and printing the leaves in order
// gives the file back. That holds for any input, valid or not.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.core:source;

import std;
import :diagnose;

export namespace deck
{

/// A half-open byte range [begin, end) in one file.
struct Span
{
  std::size_t begin{};
  std::size_t end{};

  [[nodiscard]] constexpr std::size_t size() const { return end - begin; }
  [[nodiscard]] constexpr bool empty() const { return begin == end; }
  friend constexpr bool operator==(Span, Span) = default;
};

/// One node of a source tree. `kind` is defined by the backend that built
/// the tree; core only relies on the spans.
///
/// Invariant (see `check_tiling`): a node's children, in order, cover its
/// span exactly, with no gap and no overlap. A node without children is a
/// leaf and stands for its bytes verbatim.
struct Node
{
  std::uint16_t kind{};
  Span span;
  std::vector<Node> children;
};

[[nodiscard]] constexpr std::string_view text(Span s, std::string_view bytes)
{
  if !consteval
  {
    require(s.begin <= s.end && s.end <= bytes.size(), "a span lies inside the bytes it is read from");
  }
  return bytes.substr(s.begin, s.size());
}

/// Where the line holding byte `pos` of `b` begins.
[[nodiscard]] constexpr std::size_t line_begin(std::string_view b, std::size_t pos)
{
  if (pos == 0)
    return 0;
  const std::size_t nl = b.rfind('\n', pos - 1);
  return nl == std::string_view::npos ? 0 : nl + 1;
}

/// Just past the line end of the line holding `pos`, or the end of `b`.
[[nodiscard]] constexpr std::size_t line_after(std::string_view b, std::size_t pos)
{
  const std::size_t nl = b.find('\n', pos);
  return nl == std::string_view::npos ? b.size() : nl + 1;
}

/// The line, from 1, that byte `pos` of `b` is on.
[[nodiscard]] constexpr std::size_t line_of(std::string_view b, std::size_t pos)
{ return 1 + static_cast<std::size_t>(std::ranges::count(b.substr(0, pos), '\n')); }

/// Concatenate the leaves of `root` in order. For a tree that passes
/// `check_tiling` this equals the bytes it was read from.
[[nodiscard]] std::string print(const Node& root, std::string_view bytes)
{
  std::string out;
  out.reserve(root.span.size());
  auto walk = [&](this auto&& self, const Node& n) -> void {
    if (n.children.empty())
    {
      out.append(text(n.span, bytes));
      return;
    }
    for (const Node& c : n.children)
      self(c);
  };
  walk(root);
  return out;
}

/// Check the partition invariant for a tree read from a file of `size`
/// bytes. Returns a description of the first violation, or nothing.
[[nodiscard]] std::optional<std::string> check_tiling(const Node& root, std::size_t size)
{
  if (root.span != Span{0, size})
    return std::format("root covers [{}, {}), file is [0, {})", root.span.begin, root.span.end, size);

  auto walk = [](this auto&& self, const Node& n) -> std::optional<std::string> {
    if (n.span.begin > n.span.end)
      return std::format("node kind {} has begin {} after end {}", n.kind, n.span.begin, n.span.end);
    if (n.children.empty())
      return std::nullopt;

    std::size_t at = n.span.begin;
    for (const Node& c : n.children)
    {
      if (c.span.begin != at)
        return std::format("child kind {} starts at {}, expected {} (parent kind {})", c.kind, c.span.begin, at,
                           n.kind);
      if (c.span.empty())
        return std::format("empty child kind {} at {}", c.kind, at);
      if (auto bad = self(c))
        return bad;
      at = c.span.end;
    }
    if (at != n.span.end)
      return std::format("children of kind {} end at {}, node ends at {}", n.kind, at, n.span.end);
    return std::nullopt;
  };
  return walk(root);
}

/// Replace one byte range with new text. Nothing outside `range` changes.
struct Splice
{
  Span range;
  std::string text;
};

/// Apply splices to `bytes`. They must be in order and must not overlap;
/// otherwise nothing is applied and the reason is returned.
[[nodiscard]] std::expected<std::string, std::string> apply(std::string_view bytes, std::span<const Splice> splices)
{
  std::size_t at = 0;
  std::size_t grown = 0;
  for (const Splice& s : splices)
  {
    if (s.range.begin > s.range.end || s.range.end > bytes.size())
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "splice [{}, {}) is outside [0, {})"),
                                         s.range.begin, s.range.end, bytes.size()));
    if (s.range.begin < at)
      return std::unexpected(std::format(
        QT_TRANSLATE_NOOP("Messages", "splice at {} overlaps or precedes the one ending at {}"), s.range.begin, at));
    at = s.range.end;
    grown += s.text.size();
  }

  std::string out;
  out.reserve(bytes.size() + grown);
  at = 0;
  for (const Splice& s : splices)
  {
    out.append(bytes.substr(at, s.range.begin - at));
    out.append(s.text);
    at = s.range.end;
  }
  out.append(bytes.substr(at));
  return out;
}

/// The English of a counted message: `%n` becomes the count, and "(s)"
/// becomes "s" unless the count is one. The window translates the same
/// QT_TRANSLATE_N_NOOP text with each language's own plural forms.
[[nodiscard]] inline std::string counted(std::string text, std::size_t count)
{
  for (std::size_t at = text.find("%n"); at != std::string::npos; at = text.find("%n", at))
    text.replace(at, 2, std::to_string(count));
  for (std::size_t at = text.find("(s)"); at != std::string::npos; at = text.find("(s)", at))
    text.replace(at, 3, count == 1 ? "" : "s");
  return text;
}

} // namespace deck
