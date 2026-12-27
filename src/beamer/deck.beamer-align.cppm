// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:align
//
// A block's alignment, set from the window and written as LaTeX's own
// `flushleft`, `center` or `flushright` environment around it.
//
//   setting it      wraps the block's lines in the environment, indented
//                   one step further;
//   changing it     renames the environment, never nests a second;
//   unsetting it    takes the environment's two lines away again.
//
// A block shows the alignment of the environment it is in, or of the
// environment it is. An environment holding several blocks aligns them
// all, and changing it changes them all. `\centering` is a switch, not an
// environment, and is left alone: a block after it shows no alignment.
// Every edit keeps to the contract in deck.beamer:edits.
module;
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.beamer:align;

import std;
import deck.core;
import :tokens;
import :catalog;
import :views;
import :edits;

export namespace deck::beamer
{

/// The environment that aligns a block, if any, and how many blocks it
/// holds. Changing it changes them all.
struct Alignment
{
  const Block* wrapper{nullptr};
  std::size_t blocks{0};
};

/// Whether `name` is one of the alignment environments.
[[nodiscard]] bool is_alignment_name(std::string_view name)
{
  const Entry* e = find_environment(name);
  return e != nullptr && e->id == "block.align";
}

/// Whether `b` is an alignment environment.
[[nodiscard]] bool is_alignment(std::string_view bytes, const Block& b)
{ return !b.end_name.empty() && is_alignment_name(text(b.name, bytes)); }

/// The environment `block` is, if it aligns, else the one directly holding
/// it. `parent` is null at the top of the frame.
[[nodiscard]] Alignment alignment_of(std::string_view bytes, const Block& block, const Block* parent)
{
  if (is_alignment(bytes, block))
    return {&block, block.children.size()};
  if (parent != nullptr && is_alignment(bytes, *parent))
    return {parent, parent->children.size()};
  return {};
}

/// Whether `block` can be aligned on its own. Items, columns and pauses
/// cannot; their list or contents can.
[[nodiscard]] bool can_align(const Block& block)
{ return block.kind != BlockKind::item && block.kind != BlockKind::column && block.kind != BlockKind::pause; }

} // namespace deck::beamer

namespace deck::beamer::align_detail
{

/// Whether `b` or anything in it is code shown as written, whose spaces
/// show: its lines are not indented again.
[[nodiscard]] bool holds_listing(const Block& b)
{
  return b.kind == BlockKind::listing ||
         std::ranges::any_of(b.children, [](const Block& c) { return holds_listing(c); });
}

/// Why `block` cannot be aligned on its own, if it cannot.
[[nodiscard]] std::optional<std::string> not_alignable(const Block& block)
{
  if (block.kind == BlockKind::item)
    return QT_TRANSLATE_NOOP("Messages", "an item is aligned with its list: align the list");
  if (block.kind == BlockKind::column)
    return QT_TRANSLATE_NOOP("Messages", "a column is not aligned itself: align what is in it");
  if (block.kind == BlockKind::pause)
    return QT_TRANSLATE_NOOP("Messages", "a pause has nothing to align");
  return std::nullopt;
}

/// `block`'s lines wrapped in `\begin{name}` … `\end{name}`, indented one
/// step further.
[[nodiscard]] EditResult wrapped(std::string_view bytes, const FrameView& frame, const Block& block,
                                 std::string_view name)
{
  if (auto bad = not_alignable(block))
    return std::unexpected(*bad);
  if (!starts_line(bytes, block.span.begin) || !ends_line(bytes, block.span.end))
    return std::unexpected(
      QT_TRANSLATE_NOOP("Messages", "the block shares a line with other text; align it in the source"));
  const std::string_view eol = line_ending(bytes);
  const std::string indent{indent_of(bytes, block.span.begin)};
  const std::string_view unit = holds_listing(block) ? std::string_view{} : indent_unit(bytes);
  const Span lines = whole_lines(bytes, block.span);
  const std::string last_end = lines.end == bytes.size() && !bytes.ends_with('\n') ? std::string{eol} : std::string{};
  std::vector<Splice> splices{
    {{lines.begin, lines.begin}, std::format("{}\\begin{{{}}}{}{}", indent, name, eol, unit)}};
  for (std::size_t p = line_after(bytes, lines.begin); !unit.empty() && p < lines.end; p = line_after(bytes, p))
    if (!is_blank(bytes.substr(p, line_after(bytes, p) - p)))
      splices.push_back({{p, p}, std::string{unit}});
  splices.push_back({{lines.end, lines.end}, std::format("{}{}\\end{{{}}}{}", last_end, indent, name, eol)});
  const std::size_t name_at = lines.begin + indent.size() + std::string_view{"\\begin{"}.size();
  const std::size_t blocks_before = insert_detail::count_blocks(frame.blocks);
  const BlockKind kind = block.kind;
  return finish_in_frame(
    bytes, frame, std::move(splices), false,
    [&](const FrameView& now, std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
      const Block* made = environment_named_at(now, name_at);
      if (insert_detail::count_blocks(now.blocks) != blocks_before + 1 || made == nullptr ||
          text(made->name, after) != name || made->children.size() != 1 || made->children[0].kind != kind)
        return QT_TRANSLATE_NOOP("Messages", "the aligned block would not be read as it was");
      return std::nullopt;
    });
}

/// Where `\begin{…}` and `\end{…}` of environment `env` are written, when
/// written plainly; nothing otherwise.
[[nodiscard]] std::optional<std::pair<Span, Span>> commands_of(std::string_view bytes, const Block& env)
{
  constexpr std::string_view begin_word = "\\begin{";
  constexpr std::string_view end_word = "\\end{";
  if (env.name.begin < begin_word.size() || env.end_name.begin < end_word.size() || env.end_name.end >= bytes.size())
    return std::nullopt;
  const Span begin{env.name.begin - begin_word.size(), env.name.end + 1};
  const Span end{env.end_name.begin - end_word.size(), env.end_name.end + 1};
  if (bytes.substr(begin.begin, begin_word.size()) != begin_word || bytes[env.name.end] != '}' ||
      bytes.substr(end.begin, end_word.size()) != end_word || bytes[env.end_name.end] != '}')
    return std::nullopt;
  return std::pair{begin, end};
}

/// Bring the lines between `from` and `to` back to `indent` by taking off
/// the indentation they all share beyond it.
void dedented(std::string_view bytes, std::size_t from, std::size_t to, std::string_view indent,
              std::vector<Splice>& splices)
{
  std::optional<std::string_view> common;
  for (std::size_t p = from; p < to; p = line_after(bytes, p))
  {
    if (is_blank(bytes.substr(p, line_after(bytes, p) - p)))
      continue;
    const std::string_view own = indent_of(bytes, p);
    std::size_t same = 0;
    const std::string_view so_far = common.value_or(own);
    while (same < own.size() && same < so_far.size() && own[same] == so_far[same])
      ++same;
    common = own.substr(0, same);
  }
  if (!common || common->size() <= indent.size() || !common->starts_with(indent))
    return;
  const std::size_t extra = common->size() - indent.size();
  for (std::size_t p = from; p < to; p = line_after(bytes, p))
    if (!is_blank(bytes.substr(p, line_after(bytes, p) - p)))
      splices.push_back({{p + indent.size(), p + indent.size() + extra}, {}});
}

/// Take environment `env` away and keep what it holds, indented as the
/// environment was. Where `\begin` or `\end` shares a line, only the
/// command goes.
[[nodiscard]] EditResult unwrapped(std::string_view bytes, const FrameView& frame, const Block& env)
{
  if (env.overlay.present())
    return std::unexpected(
      QT_TRANSLATE_NOOP("Messages", "the alignment has slides it appears on; remove it in the source"));
  const auto commands = commands_of(bytes, env);
  if (!commands)
    return std::unexpected(
      QT_TRANSLATE_NOOP("Messages", "the alignment is written unusually; remove it in the source"));
  const Span begin_lines = whole_lines(bytes, commands->first);
  const Span end_lines = whole_lines(bytes, commands->second);
  std::vector<Splice> splices{{begin_lines, {}}, {end_lines, {}}};
  if (begin_lines != commands->first && end_lines != commands->second && !holds_listing(env))
    dedented(bytes, begin_lines.end, end_lines.begin, indent_of(bytes, commands->first.begin), splices);
  const std::size_t blocks_before = insert_detail::count_blocks(frame.blocks);
  return finish_in_frame(
    bytes, frame, std::move(splices), false,
    [&](const FrameView& now, std::string_view, std::span<const Splice>) -> std::optional<std::string> {
      if (insert_detail::count_blocks(now.blocks) + 1 != blocks_before)
        return QT_TRANSLATE_NOOP("Messages", "the frame would lose more than the alignment");
      return std::nullopt;
    });
}

} // namespace deck::beamer::align_detail

export namespace deck::beamer
{

/// Align `block` with `name`, or take its alignment away with `nullopt`.
/// An existing alignment environment is renamed or removed, never nested,
/// and other blocks in it change too. `parent` is null at the frame's top.
[[nodiscard]] EditResult set_alignment(std::string_view bytes, const FrameView& frame, const Block& block,
                                       const Block* parent, std::optional<std::string_view> name)
{
  using namespace align_detail;
  require_block_of(frame, block);
  if (parent != nullptr)
    require_block_of(frame, *parent);
  if (name && !is_alignment_name(*name))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not an alignment"), *name));
  const Alignment a = alignment_of(bytes, block, parent);
  if (a.wrapper == nullptr)
  {
    if (!name)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the block has no alignment to remove"));
    return wrapped(bytes, frame, block, *name);
  }
  if (!name)
    return unwrapped(bytes, frame, *a.wrapper);
  if (text(a.wrapper->name, bytes) == *name)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the block is aligned so already"));
  return rename_environment(bytes, frame, *a.wrapper, *name);
}

} // namespace deck::beamer
