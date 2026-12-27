// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:edits
//
// Every change the app makes to a deck, as splices.
//
// The contract for every edit:
//   1. It returns splices and nothing else; it never writes a file.
//   2. Bytes outside the spliced ranges are untouched.
//   3. The result is read again and checked against what the edit meant.
//      If the check fails the edit is refused and nothing is returned.
//   4. New text copies its surroundings: line ending, indentation, and the
//      way neighboring items and overlays are written.
//   5. Undoing it restores the exact previous bytes (deck::invert).
module;
// The text an edit writes into a deck ("New frame", a block's "Title") is
// marked for translation with this, which lupdate finds; the deck's own
// language chooses the words (`Say`).
#define QT_TRANSLATE_NOOP(context, text) text
#define QT_TRANSLATE_N_NOOP(context, text) text

export module deck.beamer:edits;

import std;
import deck.core;
import :tokens;
import :syntax;
import :catalog;
import :regions;
import :views;
import :outline;

export namespace deck::beamer
{

/// The splices for one file, or why the edit was refused.
using EditResult = std::expected<std::vector<Splice>, std::string>;
/// The splices for every file an edit touches, or why it was refused.
using DeckEdit = std::expected<Change, std::string>;

} // namespace deck::beamer

namespace deck::beamer
{

// --- Lines and spacing ------------------------------------------------------

std::string_view line_ending(std::string_view b)
{
  const std::size_t nl = b.find('\n');
  if (nl != std::string_view::npos && nl > 0 && b[nl - 1] == '\r')
    return "\r\n";
  return "\n";
}

std::string_view indent_of(std::string_view b, std::size_t pos)
{
  const std::size_t start = line_begin(b, pos);
  std::size_t e = start;
  while (e < b.size() && (b[e] == ' ' || b[e] == '\t'))
    ++e;
  return b.substr(start, e - start);
}

/// Only spacing between the start of the line and `pos`.
bool starts_line(std::string_view b, std::size_t pos)
{
  const std::size_t start = line_begin(b, pos);
  return is_blank(b.substr(start, pos - start));
}

/// Only spacing between `pos` and the end of its line.
bool ends_line(std::string_view b, std::size_t pos)
{
  const std::size_t nl = b.find('\n', pos);
  const std::size_t e = nl == std::string_view::npos ? b.size() : nl;
  return is_blank(b.substr(pos, e - pos));
}

/// `s` widened to whole lines when nothing else shares its lines.
Span whole_lines(std::string_view b, Span s)
{
  if (!starts_line(b, s.begin) || !ends_line(b, s.end))
    return s;
  return {line_begin(b, s.begin), line_after(b, s.end)};
}

/// The line before the one holding `pos` is blank.
bool blank_line_before(std::string_view b, std::size_t pos)
{
  const std::size_t start = line_begin(b, pos);
  if (start == 0)
    return false;
  const std::size_t prev = line_begin(b, start - 1);
  return is_blank(b.substr(prev, start - prev));
}

/// What to delete to remove `s`: its whole lines when it has them to
/// itself, and then one of two blank lines that would end up together.
Span removal(std::string_view b, Span s)
{
  Span r = whole_lines(b, s);
  if (r == s)
    return s;
  if (r.begin > 0 && r.end < b.size())
  {
    const std::size_t prev = line_begin(b, r.begin - 1);
    const std::size_t next_end = line_after(b, r.end);
    if (is_blank(b.substr(prev, r.begin - prev)) && is_blank(b.substr(r.end, next_end - r.end)))
      r.end = next_end;
  }
  return r;
}

/// The file's unit of indentation: a tab if any line starts with one.
std::string_view indent_unit(std::string_view b)
{
  for (std::size_t p = 0; p < b.size(); p = line_after(b, p))
    if (b[p] == '\t')
      return "\t";
  return "  ";
}

/// Lines of `bytes[s]`, ending with a line end even at the end of a file.
std::string lines_text(std::string_view b, Span s)
{
  std::string out{text(s, b)};
  if (!out.empty() && out.back() != '\n')
    out += line_ending(b);
  return out;
}

// --- Reading the result back ------------------------------------------------

struct Census
{
  std::size_t frames{0};
  std::size_t opaque{0};
};

Census census(std::string_view bytes)
{
  Census c;
  for (const Node& r : read(bytes).children)
  {
    if (r.kind == std::to_underlying(RegionKind::frame))
      ++c.frames;
    if (r.kind == std::to_underlying(RegionKind::opaque))
      ++c.opaque;
  }
  return c;
}

/// The frames of a file, in order.
std::vector<FrameView> frames_of(std::string_view bytes)
{
  std::vector<FrameView> out;
  for (const Node& r : read(bytes).children)
    if (r.kind == std::to_underlying(RegionKind::frame))
      out.push_back(view(r, bytes));
  return out;
}

/// The view of the frame whose `\begin{frame}` is at `begin`.
std::optional<FrameView> frame_at(std::string_view bytes, std::size_t begin, std::span<const std::string> theorems = {})
{
  for (const Node& r : read(bytes).children)
    if (r.kind == std::to_underlying(RegionKind::frame) && r.span.begin == begin)
      return view(r, bytes, theorems);
  return std::nullopt;
}

/// The kinds of `blocks` and how they nest, as text added to `out`, with
/// the group at `group_begin` replaced by its children as after unwrapping.
void shape_dissolving(std::span<const Block> blocks, std::optional<std::size_t> group_begin, std::string& out)
{
  for (const Block& b : blocks)
  {
    if (b.kind == BlockKind::group && b.span.begin == group_begin)
    {
      shape_dissolving(b.children, group_begin, out);
      continue;
    }
    out += name_of(b.kind);
    if (!b.children.empty())
    {
      out += '(';
      shape_dissolving(b.children, group_begin, out);
      out += ')';
    }
    out += ' ';
  }
}

/// The kinds of a frame's blocks and how they nest, as text.
std::string shape(const FrameView& v)
{
  std::string out;
  shape_dissolving(v.blocks, std::nullopt, out);
  return out;
}

/// A shape with runs of paragraphs counted as one, as they are when the
/// wrapper that separated them is removed.
std::string joined_paragraphs(std::string s)
{
  for (std::size_t at = s.find("text text "); at != std::string::npos; at = s.find("text text "))
    s.erase(at, 5);
  return s;
}

/// The first block, depth first, for which `pred` holds.
template<std::predicate<const Block&> Pred>
const Block* find_in(std::span<const Block> blocks, const Pred& pred)
{
  for (const Block& b : blocks)
  {
    if (pred(b))
      return &b;
    if (const Block* inner_block = find_in(b.children, pred))
      return inner_block;
  }
  return nullptr;
}

const Block* block_with_content_at(const FrameView& v, BlockKind kind, std::size_t content_begin)
{
  return find_in(v.blocks, [&](const Block& b) { return b.kind == kind && b.content.begin == content_begin; });
}

const Block* environment_named_at(const FrameView& v, std::size_t name_begin)
{
  return find_in(v.blocks, [&](const Block& b) { return !b.end_name.empty() && b.name.begin == name_begin; });
}

using Check = std::function<std::optional<std::string>(std::string_view after, std::span<const Splice> splices)>;
using FrameCheck = std::function<std::optional<std::string>(const FrameView& now, std::string_view after,
                                                            std::span<const Splice> splices)>;

/// Order the splices, apply them to a copy, and run `check` on the result.
EditResult finish(std::string_view before, std::vector<Splice> splices, const Check& check)
{
  std::ranges::stable_sort(splices, {}, [](const Splice& s) { return std::pair{s.range.begin, s.range.end}; });
  const auto after = deck::apply(before, splices);
  if (!after)
    return std::unexpected(after.error());
  if (auto bad = check(*after, splices))
    return std::unexpected(*bad);
  return splices;
}

/// The frame an edit is given was read from these bytes, not from an
/// earlier version of the file: its splices are made by its offsets.
void require_frame_of(std::string_view bytes, const FrameView& frame)
{
  const std::string_view head = frame.span.begin < bytes.size() ? bytes.substr(frame.span.begin) : std::string_view{};
  require(frame.span.begin < frame.span.end && frame.span.end <= bytes.size() &&
            (head.starts_with("\\begin") || head.starts_with("\\frame")) && bytes[frame.span.end - 1] == '}',
          "the frame being edited is a frame of the bytes it is edited in");
}

/// An outline entry was made from this very deck's bytes, not an earlier
/// reading: a change made by its offsets is applied to the deck's files.
void require_read_from(const Deck& deck, const OutlineEntry& e)
{
  const auto f = e.file != nullptr ? deck.files.find(*e.file) : deck.files.end();
  require(f != deck.files.end() && f->second.bytes.data() == e.bytes.data() && f->second.bytes.size() == e.bytes.size(),
          "an outline entry was read from the deck it edits");
}

/// An option list's inside sits just within its [ and ]: removing its last
/// option removes the byte on each side.
void require_brackets(std::string_view bytes, Span inner)
{
  require(inner.begin > 0 && inner.end < bytes.size() && bytes[inner.begin - 1] == '[' && bytes[inner.end] == ']',
          "an option list's inside is enclosed by [ and ]");
}

/// The block an edit is given belongs to the frame it is edited in.
void require_block_of(const FrameView& frame, const Block& block)
{
  require(frame.span.begin <= block.span.begin && block.span.end <= frame.span.end,
          "the block being edited lies inside the frame being edited");
}

/// The checks every edit inside one frame shares, then `check`.
EditResult finish_in_frame(std::string_view before, const FrameView& frame, std::vector<Splice> splices,
                           bool same_shape, const FrameCheck& check)
{
  require_frame_of(before, frame);
  return finish(
    before, std::move(splices), [&](std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
      const Census was = census(before);
      const Census is_now = census(after);
      if (is_now.frames != was.frames)
        return QT_TRANSLATE_NOOP("Messages", "the edit would change how many frames the file has");
      if (is_now.opaque > was.opaque)
        return QT_TRANSLATE_NOOP("Messages", "the edit would leave part of the file unreadable");
      const auto now = frame_at(after, map_position(frame.span.begin, sp, Bias::before), frame.theorems);
      if (!now)
        return QT_TRANSLATE_NOOP("Messages", "the frame would no longer be read as a frame");
      if (same_shape && shape(*now) != shape(frame))
        return std::format(QT_TRANSLATE_NOOP("Messages", "the frame's blocks would change from [{}] to [{}]"),
                           trimmed(shape(frame)), trimmed(shape(*now)));
      return check(*now, after, sp);
    });
}

std::optional<std::string> file_check(std::string_view before, std::string_view after, std::ptrdiff_t frame_change)
{
  const Census was = census(before);
  const Census is_now = census(after);
  if (static_cast<std::ptrdiff_t>(is_now.frames) != static_cast<std::ptrdiff_t>(was.frames) + frame_change)
    return counted(
      std::format(QT_TRANSLATE_N_NOOP("Messages", "expected %n frame(s) after the edit, read {}"), is_now.frames),
      static_cast<std::size_t>(static_cast<std::ptrdiff_t>(was.frames) + frame_change));
  if (is_now.opaque > was.opaque)
    return QT_TRANSLATE_NOOP("Messages", "the edit would leave part of the file unreadable");
  return std::nullopt;
}

// --- Option lists -----------------------------------------------------------

std::vector<Option> options_of(std::string_view bytes, Span list)
{
  const std::vector<Node> toks = tokenize(bytes);
  const Scan s{bytes, toks};
  return options_in(s, list);
}

/// The inside of the `[…]` opening at `bracket`, if there is one.
std::optional<Span> list_at(std::string_view bytes, std::size_t bracket)
{
  const std::vector<Node> toks = tokenize(bytes);
  const Scan s{bytes, toks};
  const auto whole = bracket_at(s, bracket, bytes.size());
  if (!whole)
    return std::nullopt;
  return inner(*whole);
}

const Option* find_option_named(std::string_view bytes, std::span<const Option> options, std::string_view key)
{
  for (const Option& o : options)
    if (text(o.key, bytes) == key)
      return &o;
  return nullptr;
}

/// A value as it must be written inside an option list.
std::string braced(std::string_view value)
{
  const bool plain = !value.empty() && value.find_first_of(",=]") == std::string_view::npos &&
                     !is_space(value.front()) && !is_space(value.back());
  if (plain || (value.starts_with('{') && value.ends_with('}')))
    return std::string{value};
  return std::format("{{{}}}", value);
}

std::string written_option(std::string_view key, std::optional<std::string_view> value)
{ return value ? std::format("{}={}", key, braced(*value)) : std::string{key}; }

/// The separator the list already uses between options.
std::string separator(std::string_view bytes, std::span<const Option> options)
{
  if (options.size() >= 2)
  {
    const std::string_view gap = bytes.substr(options[0].span.end, options[1].span.begin - options[0].span.end);
    if (trimmed(gap) == "," && !gap.contains('\n'))
      return std::string{gap};
  }
  return ", ";
}

// --- Items ------------------------------------------------------------------

/// The spacing between two items when it is only spacing with a line end.
std::optional<std::string> gap_between(std::string_view b, const Block& first, const Block& second)
{
  const std::string_view g = b.substr(first.span.end, second.span.begin - first.span.end);
  if (is_blank(g) && g.contains('\n'))
    return std::string{g};
  return std::nullopt;
}

/// What goes between a new item and its neighbor, copied from the list.
std::string item_separator(std::string_view b, std::span<const Block> items, std::size_t index)
{
  const std::size_t n = items.size();
  if (index > 0 && index < n)
    if (auto g = gap_between(b, items[index - 1], items[index]))
      return *g;
  if (index >= 2)
    if (auto g = gap_between(b, items[index - 2], items[index - 1]))
      return *g;
  if (index + 1 < n)
    if (auto g = gap_between(b, items[index], items[index + 1]))
      return *g;
  if (n >= 2)
    if (auto g = gap_between(b, items[0], items[1]))
      return *g;
  const Block& ref = items[index > 0 ? index - 1 : 0];
  if (starts_line(b, ref.span.begin))
    return std::format("{}{}", line_ending(b), indent_of(b, ref.span.begin));
  return " ";
}

/// The splice that puts `source` into `list` as its item number `index`.
Splice place_item(std::string_view b, const Block& list, std::size_t index, std::string_view source)
{
  const std::span<const Block> items = list.children;
  if (items.empty())
  {
    const std::size_t at = list.content.begin;
    if (starts_line(b, at))
      return {{at, at}, std::format("{}{}{}{}", indent_unit(b), source, line_ending(b), indent_of(b, at))};
    return {{at, at}, std::format("{} ", source)};
  }
  const std::string sep = item_separator(b, items, index);
  if (index > 0)
  {
    const std::size_t at = items[index - 1].span.end;
    return {{at, at}, sep + std::string{source}};
  }
  const std::size_t at = items[0].span.begin;
  return {{at, at}, std::string{source} + sep};
}

/// What to delete to take item `index` out of its list. The first and last
/// items also take the blank lines that separated them from the rest.
Span item_removal(std::string_view b, std::span<const Block> items, std::size_t index)
{
  const Span span = items[index].span;
  Span r = removal(b, span);
  if (r != span)
  {
    const std::size_t n = items.size();
    if (index == 0 && n > 1 && starts_line(b, items[1].span.begin))
    {
      const std::size_t next = line_begin(b, items[1].span.begin);
      if (next > r.end && is_blank(b.substr(r.end, next - r.end)))
        r.end = next;
    }
    else if (index + 1 == n && n > 1)
    {
      const std::size_t prev = line_after(b, items[n - 2].span.end);
      if (prev < r.begin && is_blank(b.substr(prev, r.begin - prev)))
        r.begin = prev;
    }
    return r;
  }
  if (index + 1 < items.size())
    return {span.begin, items[index + 1].span.begin};
  if (index > 0)
    return {items[index - 1].span.end, span.end};
  return span;
}

std::vector<std::string> item_texts(std::string_view b, const Block& list)
{
  std::vector<std::string> out;
  for (const Block& item : list.children)
    out.emplace_back(trimmed(text(item.content, b)));
  return out;
}

/// After an edit to a list: find it again and compare its items' texts.
std::optional<std::string> list_check(const FrameView& now, std::string_view after, std::span<const Splice> sp,
                                      const Block& list, const std::vector<std::string>& expected)
{
  const Block* found = environment_named_at(now, map_position(list.name.begin, sp, Bias::before));
  if (!found || found->kind != BlockKind::list)
    return QT_TRANSLATE_NOOP("Messages", "the list would no longer be read as a list");
  const std::vector<std::string> got = item_texts(after, *found);
  if (got != expected)
    return counted(std::format(QT_TRANSLATE_N_NOOP("Messages", "the list would hold %n item(s), not the {} intended"),
                               expected.size()),
                   got.size());
  return std::nullopt;
}

// --- Blocks among their siblings ----------------------------------------------

/// Whether the gap between two blocks has a blank line in it: a paragraph
/// either side of it is a paragraph of its own.
bool parts_paragraphs(std::string_view gap)
{
  bool blank = false;
  for (const char c : gap)
  {
    if (c == '\n')
    {
      if (blank)
        return true;
      blank = true;
    }
    else if (c != ' ' && c != '\t' && c != '\r')
    {
      blank = false;
    }
  }
  return false;
}

/// Whether `s` ends in a control word (`\\pause`): a letter written right
/// after it would be read as part of its name.
bool ends_in_control_word(std::string_view s)
{
  std::size_t letters = 0;
  while (letters < s.size() && std::isalpha(static_cast<unsigned char>(s[s.size() - 1 - letters])) != 0)
    ++letters;
  if (letters == 0 || letters == s.size() || s[s.size() - 1 - letters] != '\\')
    return false;
  std::size_t slashes = 0;
  while (slashes < s.size() - letters && s[s.size() - 1 - letters - slashes] == '\\')
    ++slashes;
  return slashes % 2 == 1;
}

/// What goes into the gap between places `p - 1` and `p` under `order`: a
/// blank line between paragraphs that would otherwise merge, or a space
/// after a control word that would run into the next block.
std::optional<Splice> gap_kept(std::string_view bytes, std::span<const Block> siblings,
                               std::span<const std::size_t> order, std::size_t p)
{
  const Block& before = siblings[order[p - 1]];
  const Span gap{siblings[p - 1].span.end, siblings[p].span.begin};
  if (before.kind == BlockKind::text && siblings[order[p]].kind == BlockKind::text &&
      !parts_paragraphs(text(gap, bytes)))
    return Splice{{gap.begin, gap.begin}, gap.empty() || bytes[gap.begin] != '\n' ? "\n\n" : "\n"};
  if (gap.empty() && ends_in_control_word(text(before.span, bytes)))
    return Splice{{gap.begin, gap.begin}, " "};
  return std::nullopt;
}

/// Where each sibling's text goes when place `p` takes sibling `order[p]`,
/// with the gaps between them kept apart.
std::vector<Splice> reordered(std::string_view bytes, std::span<const Block> siblings,
                              std::span<const std::size_t> order)
{
  std::vector<Splice> out;
  for (std::size_t p = 0; p < siblings.size(); ++p)
  {
    if (p > 0)
      if (auto kept = gap_kept(bytes, siblings, order, p))
        out.push_back(std::move(*kept));
    if (order[p] != p)
      out.push_back({siblings[p].span, std::string{text(siblings[order[p]].span, bytes)}});
  }
  return out;
}

/// The kind and text of each of `blocks`, to compare before and after.
std::vector<std::pair<BlockKind, std::string>> kinds_and_texts(std::string_view b, std::span<const Block> blocks)
{
  std::vector<std::pair<BlockKind, std::string>> out;
  for (const Block& block : blocks)
    out.emplace_back(block.kind, std::string{trimmed(text(block.span, b))});
  return out;
}

// --- Includes ---------------------------------------------------------------

/// An include's lines together with comment lines directly above it.
std::optional<Span> include_block(std::string_view b, Span include)
{
  Span lines = whole_lines(b, include);
  if (lines == include)
    return std::nullopt;
  while (lines.begin > 0)
  {
    const std::size_t prev = line_begin(b, lines.begin - 1);
    const std::string_view line = trimmed(b.substr(prev, lines.begin - prev));
    if (!line.starts_with('%'))
      break;
    lines.begin = prev;
  }
  return lines;
}

struct Parent
{
  std::filesystem::path file;
  Span include;
};

/// For every included file, the file and command that include it first.
std::map<std::filesystem::path, Parent> parents_of(const Deck& deck)
{
  std::map<std::filesystem::path, Parent> out;
  const std::filesystem::path root_dir = deck.root.parent_path();
  for (const auto& [path, file] : deck.files)
    for (const Include& inc : includes(file.tree, file.bytes))
      out.try_emplace(resolve(inc, root_dir, path.parent_path()), Parent{path, inc.span});
  return out;
}

std::vector<std::string> include_texts(std::string_view b)
{
  std::vector<std::string> out;
  for (const Include& inc : includes(read(b), b))
    out.emplace_back(text(inc.span, b));
  return out;
}

/// The commands of a file's preamble, in order.
[[nodiscard]] std::vector<Command> prologue_commands(std::string_view bytes, const Node& file)
{
  std::vector<Command> out;
  for (const Node& region : file.children)
    if (region.kind == std::to_underlying(RegionKind::prologue))
      std::ranges::move(commands(region, bytes), std::back_inserter(out));
  return out;
}

} // namespace deck::beamer

export namespace deck::beamer
{

/// Where a block is: indices from the frame's top-level blocks down.
using BlockPath = std::vector<std::size_t>;

[[nodiscard]] const Block* find_block(const FrameView& v, std::span<const std::size_t> path)
{
  std::span<const Block> level = v.blocks;
  const Block* found = nullptr;
  for (const std::size_t i : path)
  {
    if (i >= level.size())
      return nullptr;
    found = &level[i];
    level = found->children;
  }
  return found;
}

/// "2.1" (counted from 1, as `beambu outline --paths` shows them) as a path.
[[nodiscard]] std::optional<BlockPath> parse_path(std::string_view written)
{
  BlockPath out;
  for (const auto part : std::views::split(written, '.'))
  {
    const std::string_view piece{part.begin(), part.end()};
    std::size_t n = 0;
    const auto [end, ec] = std::from_chars(piece.data(), piece.data() + piece.size(), n);
    if (ec != std::errc{} || end != piece.data() + piece.size() || n == 0)
      return std::nullopt;
    out.push_back(n - 1);
  }
  if (out.empty())
    return std::nullopt;
  return out;
}

// --- 1. Content ---------------------------------------------------------------

/// The block whose `content` `set_content` replaces: an item's first
/// paragraph, else the block itself. Null when it has no text of its own.
[[nodiscard]] const Block* content_block(const Block& block)
{
  const Block* target = &block;
  if (block.kind == BlockKind::item && !block.children.empty() && block.children[0].kind == BlockKind::text &&
      block.children[0].content.begin == block.content.begin)
    target = &block.children[0];
  const BlockKind kind = target->kind;
  if (kind != BlockKind::text && kind != BlockKind::item && kind != BlockKind::math && kind != BlockKind::image)
    return nullptr;
  return target;
}

/// Replace the text of a paragraph, an item, an equation or an image's
/// file name. An item's text is its first paragraph; lists inside it stay.
[[nodiscard]] EditResult set_content(std::string_view bytes, const FrameView& frame, const Block& block,
                                     std::string_view replacement)
{
  require_block_of(frame, block);
  const Block* target = content_block(block);
  if (target == nullptr)
    // Not naming its kind: the kind's name is the code's English word,
    // which a translated sentence would keep; the window shows what it is.
    return std::unexpected(
      std::string{QT_TRANSLATE_NOOP("Messages", "this has no text of its own; edit the blocks inside it")});
  const BlockKind kind = target->kind;

  const std::string_view value = trimmed(replacement);
  if (value.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "empty text: delete the block instead"));
  std::vector<Splice> splices{{target->content, std::string{value}}};
  return finish_in_frame(
    bytes, frame, std::move(splices), true,
    [&](const FrameView& now, std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
      const Block* found = block_with_content_at(now, kind, map_position(target->content.begin, sp, Bias::before));
      if (!found)
        return QT_TRANSLATE_NOOP("Messages", "the block would no longer be read the same way");
      if (text(found->content, after) != value)
        return QT_TRANSLATE_NOOP("Messages", "the new text would be read differently from what was written");
      return std::nullopt;
    });
}

/// Replace a listing's lines with `replacement` exactly, indents and blank
/// lines included, since a listing shows what is written. Lines that ended
/// with a newline still do. Refused where its options let TeX in.
[[nodiscard]] EditResult set_listing(std::string_view bytes, const FrameView& frame, const Block& block,
                                     std::string_view replacement)
{
  require_block_of(frame, block);
  if (block.kind != BlockKind::listing)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not a listing"));
  if (block.options && listing_lets_tex_in(text(*block.options, bytes)))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "this listing lets TeX into its code; edit it in the source"));
  std::string value{replacement};
  // Whole lines (\end on its own line): ending with a newline. A
  // verbatim written on one line stays so.
  const Span was = block.content;
  const bool lines = was.empty() ? was.begin == 0 || bytes[was.begin - 1] == '\n' : bytes[was.end - 1] == '\n';
  if (lines && !value.empty() && !value.ends_with('\n'))
    value += '\n';
  std::vector<Splice> splices{{block.content, value}};
  return finish_in_frame(
    bytes, frame, std::move(splices), true,
    [&](const FrameView& now, std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
      const Block* found =
        block_with_content_at(now, BlockKind::listing, map_position(block.content.begin, sp, Bias::before));
      if (!found || text(found->content, after) != value)
        // Its \end typed into it, say, which would end the listing there.
        return QT_TRANSLATE_NOOP("Messages", "the listing would no longer be read the same way");
      return std::nullopt;
    });
}

/// Replace the text of cell `cell` of row `row`, both from 0, a
/// `\multicolumn` counting once. Empty text empties the cell; the rules and
/// the other cells stay as written.
[[nodiscard]] EditResult set_cell(std::string_view bytes, const FrameView& frame, const Block& grid, std::size_t row,
                                  std::size_t cell, std::string_view replacement)
{
  require_block_of(frame, grid);
  if (grid.kind != BlockKind::table)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not a table"));
  if (row >= grid.rows.size() || cell >= grid.rows[row].size())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such cell"));
  const Span at = grid.rows[row][cell].content;
  const std::string value{trimmed(replacement)};
  if (value.contains("\n\n") || value.contains("\r\n\r\n"))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a cell cannot hold a blank line"));
  if (text(at, bytes) == value)
    return std::vector<Splice>{};
  // Into an empty cell, with a space each side as a person would type it.
  // `a &  & b` becomes `a & x & b`: one of the two spaces is taken.
  std::string written = value;
  Span replaced = at;
  if (at.empty() && !value.empty())
  {
    if (at.begin > 0 && !is_space(bytes[at.begin - 1]))
      written.insert(0, " ");
    if (at.end < bytes.size() && !is_space(bytes[at.end]))
      written += ' ';
    if (at.begin > 1 && bytes[at.begin - 1] == ' ' && bytes[at.begin - 2] == ' ')
      replaced.begin = at.begin - 1;
  }
  const std::size_t row_count = grid.rows.size();
  const std::size_t cells = grid.rows[row].size();
  std::vector<Splice> splices{{replaced, std::move(written)}};
  return finish_in_frame(
    bytes, frame, std::move(splices), true,
    [&](const FrameView& now, std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
      const Block* found =
        block_with_content_at(now, BlockKind::table, map_position(grid.content.begin, sp, Bias::before));
      if (!found)
        return QT_TRANSLATE_NOOP("Messages", "the table would no longer be read the same way");
      if (found->rows.size() != row_count || found->rows[row].size() != cells)
        return QT_TRANSLATE_NOOP("Messages", "the text would change the table's rows or columns (an & or \\\\ in it?)");
      if (text(found->rows[row][cell].content, after) != value)
        return QT_TRANSLATE_NOOP("Messages", "the new text would be read differently from what was written");
      return std::nullopt;
    });
}

/// Replace the label a block already has, a block's title or an item's
/// `[…]`. An empty label is refused, as is text that would read as another.
[[nodiscard]] EditResult set_label(std::string_view bytes, const FrameView& frame, const Block& block,
                                   std::string_view replacement)
{
  require_block_of(frame, block);
  if (!block.label)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "this has no title to change"));
  const std::string value{trimmed(replacement)};
  if (value.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "empty title: edit it in the source to remove it"));
  if (value.contains("\n\n") || value.contains("\r\n\r\n"))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a title cannot hold a blank line"));
  if (text(*block.label, bytes) == value)
    return std::vector<Splice>{};
  const BlockKind kind = block.kind;
  const std::size_t begin = block.span.begin;
  std::vector<Splice> splices{{*block.label, value}};
  return finish_in_frame(
    bytes, frame, std::move(splices), true,
    [&](const FrameView& now, std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
      const std::size_t at = map_position(begin, sp, Bias::before);
      const Block* found = find_in(now.blocks, [&](const Block& b) { return b.kind == kind && b.span.begin == at; });
      if (found == nullptr || !found->label || text(*found->label, after) != value)
        return QT_TRANSLATE_NOOP("Messages", "the new title would be read differently from what was written");
      return std::nullopt;
    });
}

// --- 2. Titles ----------------------------------------------------------------

enum class TitlePart : std::uint8_t
{
  title,
  subtitle
};

} // namespace deck::beamer

namespace deck::beamer
{

namespace edits_detail
{

/// The splice that removes a frame's title or subtitle, written in `form`
/// at `source`. A title given as an argument cannot go while a subtitle
/// is given as one after it.
[[nodiscard]] std::expected<Splice, std::string> removed_title(std::string_view bytes, const FrameView& frame,
                                                               bool is_title, TitleForm form, Span source)
{
  if (form == TitleForm::command)
    return Splice{removal(bytes, source), {}};
  if (is_title && frame.subtitle_form == TitleForm::argument)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages",
                                             "the subtitle is written as an argument after the title; remove "
                                             "the subtitle first"));
  return Splice{source, {}};
}

/// The splice that gives a frame without one a title or subtitle, and
/// the form it is written in: `form_if_new` for a title, the title's form
/// for a subtitle.
[[nodiscard]] std::pair<Splice, TitleForm> added_title(std::string_view bytes, const FrameView& frame, bool is_title,
                                                       std::string_view value, TitleForm form_if_new)
{
  const std::string_view command = is_title ? "frametitle" : "framesubtitle";
  const std::string_view eol = line_ending(bytes);
  TitleForm use = form_if_new == TitleForm::none ? TitleForm::command : form_if_new;
  if (!is_title)
    use = frame.title_form == TitleForm::none ? TitleForm::command : frame.title_form;
  // \frame{…}'s braces are its body: a title there is \frametitle.
  if (frame.command_form)
    use = TitleForm::command;
  // A subtitle follows the title; a frame with a title form has a title.
  const std::optional<Span> title_at = is_title ? std::nullopt : frame.title_source;
  if (use == TitleForm::argument)
  {
    const std::size_t at = title_at ? title_at->end : frame.body.begin;
    return {{{at, at}, std::format("{{{}}}", value)}, use};
  }
  if (title_at && frame.title_form == TitleForm::command)
  {
    const std::size_t at = title_at->end;
    return {{{at, at}, std::format("{}{}\\{}{{{}}}", eol, indent_of(bytes, title_at->begin), command, value)}, use};
  }
  // First line of the body, indented like the body.
  std::size_t q = frame.body.begin;
  while (q < frame.body.end && is_space(bytes[q]))
    ++q;
  const bool on_new_line = bytes.substr(frame.body.begin, q - frame.body.begin).contains('\n');
  const std::string indent = q < frame.body.end && on_new_line
                               ? std::string{indent_of(bytes, q)}
                               : std::format("{}{}", indent_of(bytes, frame.span.begin), indent_unit(bytes));
  const std::size_t at = frame.body.begin;
  return {{{at, at}, std::format("{}{}\\{}{{{}}}", eol, indent, command, value)}, use};
}

/// Why the frame as read after a title edit is not what was asked: the
/// title still there, read differently, or in another form.
[[nodiscard]] std::optional<std::string> title_problem(const FrameView& now, std::string_view after, bool is_title,
                                                       std::optional<std::string_view> value, TitleForm expected)
{
  const std::optional<Span>& got = is_title ? now.title : now.subtitle;
  const TitleForm got_form = is_title ? now.title_form : now.subtitle_form;
  if (!value)
  {
    if (got)
      return QT_TRANSLATE_NOOP("Messages", "a title would still be read after removing it");
    return std::nullopt;
  }
  if (!got || text(*got, after) != *value)
    return QT_TRANSLATE_NOOP("Messages", "the new title would be read differently from what was written");
  if (got_form != expected)
    return QT_TRANSLATE_NOOP("Messages", "the title would change its form");
  return std::nullopt;
}

} // namespace edits_detail

} // namespace deck::beamer

export namespace deck::beamer
{

/// Set a frame's title or subtitle, or remove it with `nullopt`. A changed
/// title keeps its form, a new one uses `form_if_new`, and a new subtitle
/// follows the title's form.
[[nodiscard]] EditResult set_title(std::string_view bytes, const FrameView& frame, TitlePart part,
                                   std::optional<std::string_view> value, TitleForm form_if_new = TitleForm::command)
{
  using namespace edits_detail;
  const bool is_title = part == TitlePart::title;
  const std::optional<Span>& current = is_title ? frame.title : frame.subtitle;
  const std::optional<Span>& source = is_title ? frame.title_source : frame.subtitle_source;
  const TitleForm form = is_title ? frame.title_form : frame.subtitle_form;
  require(current.has_value() == source.has_value(), "a frame's title and where it is written are known together");

  std::vector<Splice> splices;
  TitleForm expected = form;
  if (current && value)
  {
    splices.push_back({*current, std::string{*value}});
  }
  else if (current && source)
  {
    auto removed = removed_title(bytes, frame, is_title, form, *source);
    if (!removed)
      return std::unexpected(std::move(removed.error()));
    splices.push_back(std::move(*removed));
    expected = TitleForm::none;
  }
  else if (value)
  {
    auto [added, use] = added_title(bytes, frame, is_title, *value, form_if_new);
    splices.push_back(std::move(added));
    expected = use;
  }
  else
  {
    // Whole sentences: "title" in a translated sentence would stay English.
    return std::unexpected(is_title
                             ? std::string{QT_TRANSLATE_NOOP("Messages", "the frame has no title to remove")}
                             : std::string{QT_TRANSLATE_NOOP("Messages", "the frame has no subtitle to remove")});
  }

  return finish_in_frame(
    bytes, frame, std::move(splices), true,
    [&](const FrameView& now, std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
      return title_problem(now, after, is_title, value, expected);
    });
}

/// The way most of a deck's titled frames write their title.
[[nodiscard]] TitleForm preferred_title_form(const Outline& outline)
{
  std::size_t commands = 0;
  std::size_t arguments = 0;
  for (const OutlineEntry& e : outline.entries)
  {
    if (e.kind != OutlineKind::frame)
      continue;
    if (e.view.title_form == TitleForm::command)
      ++commands;
    if (e.view.title_form == TitleForm::argument)
      ++arguments;
  }
  return arguments > commands ? TitleForm::argument : TitleForm::command;
}

// --- 3. Options ---------------------------------------------------------------

/// A `[…]` option list, or the place one would go.
struct OptionList
{
  std::optional<Span> inner; // inside the brackets, when there are any
  std::size_t insert_at{};   // where `[…]` goes when there are none
};

[[nodiscard]] OptionList frame_options(const FrameView& frame) { return {frame.options_span, frame.options_insert}; }

/// The options of an image, a `columns` environment or an `lstlisting`.
[[nodiscard]] std::optional<OptionList> block_options(std::string_view bytes, const Block& block)
{
  if (block.kind == BlockKind::image)
  {
    const bool own = block.overlay.form == OverlayForm::on_command;
    return OptionList{block.options, own ? block.overlay.spec.end + 1 : block.name.end};
  }
  if (block.kind == BlockKind::columns && !block.end_name.empty() && block.name.end < bytes.size() &&
      bytes[block.name.end] == '}')
    return OptionList{block.options, block.name.end + 1};
  if (block.kind == BlockKind::listing && text(block.name, bytes) == "lstlisting" && block.name.end < bytes.size() &&
      bytes[block.name.end] == '}')
    return OptionList{block.options, block.name.end + 1};
  return std::nullopt;
}

/// The options of `\documentclass` in a file's preamble.
[[nodiscard]] std::optional<OptionList> class_options(std::string_view bytes, const Node& file)
{
  for (const Command& c : prologue_commands(bytes, file))
    if (c.entry->role == Role::document_class)
      return OptionList{c.args[0], c.name.end};
  return std::nullopt;
}

/// Set `key` (a flag) or `key=value`. A key already there is changed in
/// place; a new one is added at the end; a missing list is created.
[[nodiscard]] EditResult set_option(std::string_view bytes, const OptionList& list, std::string_view key,
                                    std::optional<std::string_view> value)
{
  if (key.empty() || key.find_first_of(",=[]{}% \t\n") != std::string_view::npos)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not an option name"), key));
  const std::string written = written_option(key, value);
  std::vector<Splice> splices;
  std::size_t bracket = list.insert_at;
  if (!list.inner)
  {
    splices.push_back({{list.insert_at, list.insert_at}, "[" + written + "]"});
  }
  else
  {
    require_brackets(bytes, *list.inner);
    bracket = list.inner->begin - 1;
    const std::vector<Option> options = options_of(bytes, *list.inner);
    if (const Option* o = find_option_named(bytes, options, key))
      splices.push_back({o->span, written});
    else if (options.empty())
      splices.push_back({*list.inner, written});
    else
      splices.push_back({{options.back().span.end, options.back().span.end}, separator(bytes, options) + written});
  }
  return finish(bytes, std::move(splices),
                [&](std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
                  if (auto bad = file_check(bytes, after, 0))
                    return bad;
                  const auto now = list_at(after, map_position(bracket, sp, Bias::before));
                  if (!now)
                    return QT_TRANSLATE_NOOP("Messages", "the option list would not be read back");
                  const auto options = options_of(after, *now);
                  const Option* o = find_option_named(after, options, key);
                  if (!o)
                    return QT_TRANSLATE_NOOP("Messages", "the option would not be read back");
                  const std::string want = value ? braced(*value) : std::string{};
                  const std::string_view got = o->value ? text(*o->value, after) : std::string_view{};
                  if (got != want)
                    return QT_TRANSLATE_NOOP("Messages", "the option's value would be read differently");
                  return std::nullopt;
                });
}

/// Remove `key`. Removing the last option removes the brackets too, so
/// unsetting undoes exactly what `set_option` added to an empty place.
[[nodiscard]] EditResult unset_option(std::string_view bytes, const OptionList& list, std::string_view key)
{
  if (!list.inner)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not set"), key));
  require_brackets(bytes, *list.inner);
  const std::vector<Option> options = options_of(bytes, *list.inner);
  const auto it = std::ranges::find_if(options, [&](const Option& o) { return text(o.key, bytes) == key; });
  if (it == options.end())
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not set"), key));
  const std::size_t i = static_cast<std::size_t>(it - options.begin());

  Span gone;
  if (options.size() == 1)
    gone = {list.inner->begin - 1, list.inner->end + 1};
  else if (i == 0)
    gone = {options[0].span.begin, options[1].span.begin};
  else
    gone = {options[i - 1].span.end, options[i].span.end};
  const std::size_t bracket = list.inner->begin - 1;
  const bool whole = options.size() == 1;

  return finish(bytes, {{gone, {}}},
                [&](std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
                  if (auto bad = file_check(bytes, after, 0))
                    return bad;
                  if (whole)
                    return std::nullopt;
                  const auto now = list_at(after, map_position(bracket, sp, Bias::before));
                  if (!now)
                    return QT_TRANSLATE_NOOP("Messages", "the option list would not be read back");
                  if (find_option_named(after, options_of(after, *now), key))
                    return QT_TRANSLATE_NOOP("Messages", "the option would still be read after removing it");
                  return std::nullopt;
                });
}

/// Remove every one of `keys` that is set in one edit, such as an image's
/// size. The other options keep their text and order; with none left, the
/// brackets go too.
[[nodiscard]] EditResult unset_options(std::string_view bytes, const OptionList& list,
                                       std::span<const std::string_view> keys)
{
  auto going = [&](const Option& o) { return std::ranges::contains(keys, text(o.key, bytes)); };
  if (!list.inner)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "none of them is set"));
  require_brackets(bytes, *list.inner);
  const std::vector<Option> options = options_of(bytes, *list.inner);
  if (std::ranges::none_of(options, going))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "none of them is set"));
  // What stays, joined as the list joined its first two (", " or ",").
  std::string separator = ",";
  if (options.size() > 1)
    separator = std::string{text(Span{options[0].span.end, options[1].span.begin}, bytes)};
  std::string kept;
  for (const Option& o : options)
  {
    if (going(o))
      continue;
    if (!kept.empty())
      kept += separator;
    kept += text(o.span, bytes);
  }
  const bool whole = kept.empty();
  const std::size_t bracket = list.inner->begin - 1;
  const Span gone = whole ? Span{bracket, list.inner->end + 1} : *list.inner;
  return finish(bytes, {{gone, kept}},
                [&](std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
                  if (auto bad = file_check(bytes, after, 0))
                    return bad;
                  if (whole)
                    return std::nullopt;
                  const auto now = list_at(after, map_position(bracket, sp, Bias::before));
                  if (!now)
                    return QT_TRANSLATE_NOOP("Messages", "the option list would not be read back");
                  for (const std::string_view key : keys)
                    if (find_option_named(after, options_of(after, *now), key))
                      return QT_TRANSLATE_NOOP("Messages", "the option would still be read after removing it");
                  return std::nullopt;
                });
}

/// Set one of several mutually exclusive flags (`t c b s` on a frame):
/// whichever of `keys` is set is replaced, otherwise `key` is added.
[[nodiscard]] EditResult set_choice_option(std::string_view bytes, const OptionList& list,
                                           std::span<const std::string_view> keys, std::string_view key)
{
  if (!std::ranges::contains(keys, key))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not one of the choices"), key));
  if (!list.inner)
    return set_option(bytes, list, key, std::nullopt);
  const std::vector<Option> options = options_of(bytes, *list.inner);
  const auto it =
    std::ranges::find_if(options, [&](const Option& o) { return std::ranges::contains(keys, text(o.key, bytes)); });
  if (it == options.end())
    return set_option(bytes, list, key, std::nullopt);
  const std::size_t bracket = list.inner->begin - 1;
  return finish(bytes, {{it->span, std::string{key}}},
                [&](std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
                  if (auto bad = file_check(bytes, after, 0))
                    return bad;
                  const auto now = list_at(after, map_position(bracket, sp, Bias::before));
                  if (!now)
                    return QT_TRANSLATE_NOOP("Messages", "the option list would not be read back");
                  std::size_t chosen = 0;
                  for (const Option& o : options_of(after, *now))
                    if (std::ranges::contains(keys, text(o.key, after)))
                      ++chosen;
                  if (chosen != 1 || !find_option_named(after, options_of(after, *now), key))
                    return QT_TRANSLATE_NOOP("Messages", "the choice would not be read back");
                  return std::nullopt;
                });
}

// --- 4. List items ------------------------------------------------------------

/// Add an item with `text` to `list` at `index`, from 0 to the item count.
/// It copies its neighbor's overlay form and, unless `spec` is given, its
/// specification.
[[nodiscard]] EditResult insert_item(std::string_view bytes, const FrameView& frame, const Block& list,
                                     std::size_t index, std::string_view item,
                                     std::optional<std::string_view> spec = {})
{
  require_block_of(frame, list);
  if (list.kind != BlockKind::list)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not a list"));
  const std::span<const Block> items = list.children;
  if (index > items.size())
    return std::unexpected(counted(QT_TRANSLATE_N_NOOP("Messages", "the list has %n item(s)"), items.size()));
  const std::string_view value = trimmed(item);
  if (value.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "empty item"));

  const Block* ref = items.empty() ? nullptr : &items[index > 0 ? index - 1 : 0];
  const OverlayForm form = ref ? ref->overlay.form : OverlayForm::none;
  const bool own = form == OverlayForm::wrapper || form == OverlayForm::on_command;
  const std::string use_spec =
    spec ? std::string{*spec} : (ref && own ? std::string{text(ref->overlay.spec, bytes)} : std::string{});
  std::string source;
  if (form == OverlayForm::wrapper && !use_spec.empty())
    source = std::format("\\{}<{}>{{\\item {}}}", text(ref->overlay.command, bytes), use_spec, value);
  else if (!use_spec.empty())
    source = std::format("\\item<{}> {}", use_spec, value);
  else
    source = std::format("\\item {}", value);

  std::vector<std::string> expected = item_texts(bytes, list);
  expected.insert(expected.begin() + static_cast<std::ptrdiff_t>(index), std::string{value});
  return finish_in_frame(bytes, frame, {place_item(bytes, list, index, source)}, false,
                         [&, expected](const FrameView& now, std::string_view after,
                                       std::span<const Splice> sp) -> std::optional<std::string> {
                           if (auto bad = list_check(now, after, sp, list, expected))
                             return bad;
                           if (use_spec.empty())
                             return std::nullopt;
                           const Block* found =
                             environment_named_at(now, map_position(list.name.begin, sp, Bias::before));
                           const Block& added = found->children[index];
                           if (!added.overlay.present() || text(added.overlay.spec, after) != use_spec)
                             return QT_TRANSLATE_NOOP("Messages", "the new item's overlay would be read differently");
                           return std::nullopt;
                         });
}

[[nodiscard]] EditResult delete_item(std::string_view bytes, const FrameView& frame, const Block& list,
                                     std::size_t index)
{
  require_block_of(frame, list);
  if (list.kind != BlockKind::list)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not a list"));
  if (index >= list.children.size())
    return std::unexpected(counted(QT_TRANSLATE_N_NOOP("Messages", "the list has %n item(s)"), list.children.size()));
  std::vector<std::string> expected = item_texts(bytes, list);
  expected.erase(expected.begin() + static_cast<std::ptrdiff_t>(index));
  return finish_in_frame(bytes, frame, {{item_removal(bytes, list.children, index), {}}}, false,
                         [&, expected](const FrameView& now, std::string_view after, std::span<const Splice> sp) {
                           return list_check(now, after, sp, list, expected);
                         });
}

/// Move item `from` to before item `to`, or to the end when `to` is the
/// item count. The item moves as written; its slides are not renumbered.
[[nodiscard]] EditResult move_item(std::string_view bytes, const FrameView& frame, const Block& list, std::size_t from,
                                   std::size_t to)
{
  require_block_of(frame, list);
  if (list.kind != BlockKind::list)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not a list"));
  const std::span<const Block> items = list.children;
  if (from >= items.size() || to > items.size())
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "the list has {} items"), items.size()));
  if (to == from || to == from + 1)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the item is already there"));

  const std::string source{text(items[from].span, bytes)};
  std::vector<Splice> splices{{item_removal(bytes, items, from), {}}, place_item(bytes, list, to, source)};
  std::vector<std::string> expected = item_texts(bytes, list);
  std::string moved = std::move(expected[from]);
  expected.erase(expected.begin() + static_cast<std::ptrdiff_t>(from));
  const std::size_t land = to > from ? to - 1 : to;
  expected.insert(expected.begin() + static_cast<std::ptrdiff_t>(land), std::move(moved));
  return finish_in_frame(bytes, frame, std::move(splices), false,
                         [&, expected](const FrameView& now, std::string_view after, std::span<const Splice> sp) {
                           return list_check(now, after, sp, list, expected);
                         });
}

/// Whether a block keeps its place when its siblings move: something TeX
/// makes, such as a title page, or an environment whose end is not known.
[[nodiscard]] bool keeps_its_place(const Block& b)
{ return b.kind == BlockKind::generated || (b.kind == BlockKind::raw && b.end_name.empty()); }

/// The siblings' order once sibling `from` moves to before sibling `to`, or
/// to the end: place `p` takes sibling `order[p]`. Blocks that keep their
/// place stay; a block moved past a pause shows on the other step.
[[nodiscard]] std::vector<std::size_t> moved_order(std::span<const Block> siblings, std::size_t from, std::size_t to)
{
  require(from < siblings.size() && to <= siblings.size() && !keeps_its_place(siblings[from]),
          "a block moved is one of its siblings that can move");
  std::vector<std::size_t> free;
  for (std::size_t i = 0; i < siblings.size(); ++i)
    if (!keeps_its_place(siblings[i]))
      free.push_back(i);
  std::vector<std::size_t> moved = free;
  std::erase(moved, from);
  std::size_t land = static_cast<std::size_t>(std::ranges::count_if(free, [&](std::size_t i) { return i < to; }));
  if (to > from)
    --land;
  moved.insert(moved.begin() + static_cast<std::ptrdiff_t>(land), from);
  std::vector<std::size_t> order(siblings.size());
  std::iota(order.begin(), order.end(), std::size_t{0});
  for (std::size_t k = 0; k < free.size(); ++k)
    order[free[k]] = moved[k];
  return order;
}

/// Move block `from` among `parent`'s children, or the frame's own when
/// null, to before child `to`, or to the end. The blocks' texts change
/// places and the spacing stays; list items move with `move_item`.
[[nodiscard]] EditResult move_block(std::string_view bytes, const FrameView& frame, const Block* parent,
                                    std::size_t from, std::size_t to)
{
  if (parent != nullptr)
    require_block_of(frame, *parent);
  if (parent != nullptr && (parent->kind == BlockKind::list || parent->kind == BlockKind::item))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a list's items move with the list's own edit"));
  const std::span<const Block> siblings = parent != nullptr ? std::span{parent->children} : std::span{frame.blocks};
  if (from >= siblings.size() || to > siblings.size() || keeps_its_place(siblings[from]))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "this block stays where it is"));
  const std::vector<std::size_t> order = moved_order(siblings, from, to);
  if (std::ranges::is_sorted(order))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the block is already there"));
  const auto was = kinds_and_texts(bytes, siblings);
  std::vector<std::pair<BlockKind, std::string>> expected;
  for (const std::size_t i : order)
    expected.push_back(was[i]);
  const Block* const held = parent;
  return finish_in_frame(
    bytes, frame, reordered(bytes, siblings, order), false,
    [held, expected](const FrameView& now, std::string_view after,
                     std::span<const Splice> sp) -> std::optional<std::string> {
      const Block* found = nullptr;
      if (held != nullptr)
      {
        const std::size_t at = map_position(held->span.begin, sp, Bias::before);
        found = find_in(now.blocks, [&](const Block& b) { return b.kind == held->kind && b.span.begin == at; });
        if (found == nullptr)
          return QT_TRANSLATE_NOOP("Messages", "the blocks would no longer be read in the same place");
      }
      if (kinds_and_texts(after, found != nullptr ? std::span{found->children} : std::span{now.blocks}) != expected)
        return QT_TRANSLATE_NOOP("Messages", "the blocks would not be read as the same blocks in the new order");
      return std::nullopt;
    });
}

// --- 5. "Appears on" ----------------------------------------------------------

/// How to write an overlay on a block that has none.
struct OverlayStyle
{
  OverlayForm form{OverlayForm::wrapper};
  std::string command{"uncover"};
};

/// The style the first sibling with its own overlay uses.
[[nodiscard]] OverlayStyle sibling_style(std::string_view bytes, std::span<const Block> siblings)
{
  for (const Block& b : siblings)
  {
    if (b.overlay.form == OverlayForm::wrapper)
      return {OverlayForm::wrapper, std::string{text(b.overlay.command, bytes)}};
    if (b.overlay.form == OverlayForm::on_command || b.overlay.form == OverlayForm::on_environment)
      return {OverlayForm::on_command, "uncover"};
  }
  return {};
}

} // namespace deck::beamer

namespace deck::beamer
{

namespace edits_detail
{

/// The splices that give a block an overlay of its own, on its name where
/// `style` allows, else in a wrapper.
[[nodiscard]] std::vector<Splice> added_overlay(const Block& block, std::string_view spec, const OverlayStyle& style)
{
  const Overlay& o = block.overlay;
  const bool item = block.kind == BlockKind::item;
  const bool environment = !block.end_name.empty();
  const bool on_name = item || block.kind == BlockKind::image;
  const bool inherited = o.form == OverlayForm::inherited;
  if (on_name && (inherited || style.form != OverlayForm::wrapper))
  {
    const std::size_t at = block.name.end;
    return {{{at, at}, std::format("<{}>", spec)}};
  }
  if (environment && block.kind == BlockKind::block && style.form != OverlayForm::wrapper)
  {
    const std::size_t at = block.name.end + 1;
    return {{{at, at}, std::format("<{}>", spec)}};
  }
  return {{{block.span.begin, block.span.begin}, std::format("\\{}<{}>{{", style.command, spec)},
          {{block.span.end, block.span.end}, "}"}};
}

/// The splices that remove a block's own overlay, a wrapper or one on
/// its name; refused where it has none of its own.
[[nodiscard]] EditResult removed_overlay(const Block& block, bool own)
{
  const Overlay& o = block.overlay;
  if (o.form == OverlayForm::wrapper)
    return std::vector<Splice>{{{o.command.begin - 1, o.group.begin + 1}, {}}, {{o.group.end - 1, o.group.end}, {}}};
  if (own)
    return std::vector<Splice>{{{o.spec.begin - 1, o.spec.end + 1}, {}}};
  if (o.form == OverlayForm::inherited)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages",
                                             "the item takes its slides from the list's default; give it its own "
                                             "instead"));
  return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the block has no overlay to remove"));
}

/// Why the block as read after an overlay edit is not what was asked: not
/// found, an overlay still there, or one read differently.
[[nodiscard]] std::optional<std::string> overlay_problem(const FrameView& now, std::string_view after,
                                                         std::span<const Splice> sp, const Block& block,
                                                         std::optional<std::string_view> spec)
{
  const Block* found = block_with_content_at(now, block.kind, map_position(block.content.begin, sp, Bias::after));
  if (!found)
    return QT_TRANSLATE_NOOP("Messages", "the block would no longer be read the same way");
  const OverlayForm got = found->overlay.form;
  if (!spec)
  {
    if (got != OverlayForm::none && got != OverlayForm::inherited)
      return QT_TRANSLATE_NOOP("Messages", "an overlay would still be read after removing it");
    return std::nullopt;
  }
  if (got == OverlayForm::none || got == OverlayForm::inherited || text(found->overlay.spec, after) != *spec)
    return QT_TRANSLATE_NOOP("Messages", "the overlay would be read differently from what was written");
  return std::nullopt;
}

/// The splice that puts `copy`, a frame's whole lines, before or after the
/// anchor's lines `target`, with a blank line between them if the anchor
/// has one before it.
[[nodiscard]] Splice frame_insert(std::string_view z, std::size_t anchor_begin, Span target, const std::string& copy,
                                  bool before)
{
  const std::string eol{line_ending(z)};
  const bool spaced = blank_line_before(z, anchor_begin);
  if (before)
    return {{target.begin, target.begin}, spaced ? copy + eol : copy};
  std::string lead = spaced ? eol : std::string{};
  if (target.end == z.size() && !z.ends_with('\n'))
    lead = eol + lead;
  return {{target.end, target.end}, lead + copy};
}

} // namespace edits_detail

} // namespace deck::beamer

export namespace deck::beamer
{

/// Set the slides a block appears on, or remove them with `nullopt`. A
/// written specification changes in place; a block without one gets one in
/// `style`.
[[nodiscard]] EditResult set_overlay(std::string_view bytes, const FrameView& frame, const Block& block,
                                     std::optional<std::string_view> spec, const OverlayStyle& style = {})
{
  using namespace edits_detail;
  require_block_of(frame, block);
  if (block.kind == BlockKind::pause || block.kind == BlockKind::raw || block.kind == BlockKind::listing)
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "a {} block's overlay is edited as source"), name_of(block.kind)));
  if (spec && (spec->empty() || spec->find_first_of("<>{}%\n") != std::string_view::npos))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not an overlay specification"), *spec));

  const Overlay& o = block.overlay;
  const bool own =
    o.form == OverlayForm::on_command || o.form == OverlayForm::on_environment || o.form == OverlayForm::wrapper;
  std::vector<Splice> splices;
  if (spec && own)
  {
    splices.push_back({o.spec, std::string{*spec}});
  }
  else if (spec)
  {
    splices = added_overlay(block, *spec, style);
  }
  else
  {
    auto removed = removed_overlay(block, own);
    if (!removed)
      return removed;
    splices = std::move(*removed);
  }

  // Removing a wrapper may join paragraphs it kept apart, and a group
  // wrapper leaves its blocks behind; anything more is refused.
  const bool unwrap = !spec && o.form == OverlayForm::wrapper;
  std::string expected_shape;
  if (unwrap)
  {
    shape_dissolving(frame.blocks, block.span.begin, expected_shape);
    expected_shape = joined_paragraphs(std::move(expected_shape));
  }
  return finish_in_frame(
    bytes, frame, std::move(splices), !unwrap,
    [&](const FrameView& now, std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
      if (unwrap)
      {
        if (joined_paragraphs(shape(now)) != expected_shape)
          return std::format(QT_TRANSLATE_NOOP("Messages", "removing the wrapper would change the frame's blocks from "
                                                           "[{}] to [{}]"),
                             trimmed(shape(frame)), trimmed(shape(now)));
        return std::nullopt;
      }
      return overlay_problem(now, after, sp, block, spec);
    });
}

// --- 6. Frames ----------------------------------------------------------------

/// Delete a frame from its file.
[[nodiscard]] EditResult delete_frame(std::string_view bytes, const FrameView& frame)
{
  require_frame_of(bytes, frame);
  return finish(bytes, {{removal(bytes, frame.span), {}}},
                [&](std::string_view after, std::span<const Splice>) { return file_check(bytes, after, -1); });
}

/// Put a copy of a frame right after it.
[[nodiscard]] EditResult duplicate_frame(std::string_view bytes, const FrameView& frame)
{
  require_frame_of(bytes, frame);
  const Span lines = whole_lines(bytes, frame.span);
  if (lines == frame.span)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame shares a line with other text"));
  const std::string original{text(frame.span, bytes)};
  return finish(bytes, {edits_detail::frame_insert(bytes, frame.span.begin, lines, lines_text(bytes, lines), false)},
                [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                  if (auto bad = file_check(bytes, after, 1))
                    return bad;
                  const std::vector<FrameView> frames = frames_of(after);
                  const auto it =
                    std::ranges::find_if(frames, [&](const auto& f) { return f.span.begin == frame.span.begin; });
                  if (it == frames.end() || it + 1 == frames.end() || text((it + 1)->span, after) != original)
                    return QT_TRANSLATE_NOOP("Messages", "the copy would not be read as the same frame");
                  return std::nullopt;
                });
}

/// A frame's source, its whole lines: what Copy Frame puts on the clipboard.
[[nodiscard]] std::string frame_source(std::string_view bytes, const FrameView& frame)
{ return std::string{text(whole_lines(bytes, frame.span), bytes)}; }

/// Put `copied`, whole frames as Copy Frame puts them on the clipboard,
/// right after a frame.
[[nodiscard]] EditResult paste_frames(std::string_view bytes, const FrameView& frame, std::string_view copied)
{
  require_frame_of(bytes, frame);
  const std::vector<FrameView> pasted = frames_of(copied);
  // Nothing but frames, white space and comments between them.
  std::size_t at = 0;
  bool only_frames = !pasted.empty();
  const auto bare = [&](std::size_t from, std::size_t to) {
    for (std::string_view l : std::views::split(copied.substr(from, to - from), '\n') |
                                std::views::transform([](auto r) { return std::string_view{r.begin(), r.end()}; }))
    {
      const std::string_view t = trimmed(l);
      if (!t.empty() && !t.starts_with('%'))
        return false;
    }
    return true;
  };
  for (const FrameView& f : pasted)
  {
    only_frames = only_frames && bare(at, f.span.begin);
    at = f.span.end;
  }
  if (!only_frames || !bare(at, copied.size()))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "what was copied is not a whole frame"));
  // The frame needs its lines to itself. Checked here, since whole_lines
  // gives the span back unchanged both for a shared line and at a file's end.
  if (!starts_line(bytes, frame.span.begin) || !ends_line(bytes, frame.span.end))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame shares a line with other text"));
  const Span lines = whole_lines(bytes, frame.span);
  // In the file's line endings, ending its last line.
  std::string text;
  for (const char c : copied)
  {
    if (c == '\r')
      continue;
    if (c == '\n')
      text += line_ending(bytes);
    else
      text += c;
  }
  if (!text.ends_with('\n'))
    text += line_ending(bytes);
  const auto added = static_cast<std::ptrdiff_t>(pasted.size());
  return finish(bytes, {edits_detail::frame_insert(bytes, frame.span.begin, lines, text, false)},
                [&](std::string_view after, std::span<const Splice>) { return file_check(bytes, after, added); });
}

} // namespace deck::beamer

namespace deck::beamer
{

namespace edits_detail
{

/// An edit of one file as a deck edit, or its refusal.
[[nodiscard]] DeckEdit in_file(const std::filesystem::path& file, EditResult r)
{
  if (!r)
    return std::unexpected(r.error());
  return Change{{file, std::move(*r)}};
}

/// The include of a frame that is the only frame in an included file;
/// nothing for the root file or a file with other frames.
[[nodiscard]] std::optional<Parent>
sole_include(const Deck& deck, const std::map<std::filesystem::path, Parent>& parents, const OutlineEntry& e)
{
  if (*e.file == deck.root)
    return std::nullopt;
  if (census(e.bytes).frames != 1)
    return std::nullopt;
  const auto it = parents.find(*e.file);
  if (it == parents.end())
    return std::nullopt;
  return it->second;
}

/// `texts` read in their new order: `moved` taken out and put back before
/// `anchor`, or after it when not `before`.
[[nodiscard]] std::vector<std::string> in_new_order(std::vector<std::string> texts, const std::string& moved,
                                                    const std::string& anchor, bool before)
{
  std::erase(texts, moved);
  auto pos = std::ranges::find(texts, anchor);
  if (!before && pos != texts.end())
    ++pos;
  texts.insert(pos, moved);
  return texts;
}

/// Move a frame that is alone in its file by moving its include line to
/// before (or after) the anchor's, both in the same file.
[[nodiscard]] DeckEdit move_include(const Deck& deck, const Parent& p_moving, const Parent& p_anchor, bool before)
{
  const std::string_view b = deck.files.at(p_moving.file).bytes;
  const auto block = include_block(b, p_moving.include);
  const auto target = include_block(b, p_anchor.include);
  if (!block || !target)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "an include shares a line with other text"));
  const std::size_t at = before ? target->begin : target->end;
  std::vector<Splice> splices{{*block, {}}, {{at, at}, lines_text(b, *block)}};

  const std::vector<std::string> expected = in_new_order(include_texts(b), std::string{text(p_moving.include, b)},
                                                         std::string{text(p_anchor.include, b)}, before);

  auto done =
    finish(b, std::move(splices), [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
      if (auto bad = file_check(b, after, 0))
        return bad;
      if (include_texts(after) != expected)
        return QT_TRANSLATE_NOOP("Messages", "the includes would not be read in the "
                                             "intended order");
      return std::nullopt;
    });
  return in_file(p_moving.file, std::move(done));
}

/// Move a frame's text to the anchor's place in the same file.
[[nodiscard]] DeckEdit reorder_frames(const OutlineEntry& moving, const OutlineEntry& anchor, const Splice& remove,
                                      const Splice& insert, bool before)
{
  const std::string_view a = moving.bytes;
  const std::string moved_text{text(moving.view.span, a)};
  std::vector<std::string> was;
  for (const FrameView& f : frames_of(a))
    was.emplace_back(text(f.span, a));
  const std::vector<std::string> expected =
    in_new_order(std::move(was), moved_text, std::string{text(anchor.view.span, a)}, before);
  auto done =
    finish(a, {remove, insert}, [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
      if (auto bad = file_check(a, after, 0))
        return bad;
      std::vector<std::string> got;
      for (const FrameView& f : frames_of(after))
        got.emplace_back(text(f.span, after));
      if (got != expected)
        return QT_TRANSLATE_NOOP("Messages", "the frames would not be read in the intended order");
      return std::nullopt;
    });
  return in_file(*moving.file, std::move(done));
}

/// Move a frame's text to before (or after) the anchor, within its file or
/// from its file to the anchor's.
[[nodiscard]] DeckEdit move_frame_text(const OutlineEntry& moving, const OutlineEntry& anchor, bool before)
{
  const std::string_view a = moving.bytes;
  const Span lines = whole_lines(a, moving.view.span);
  const std::string_view z = anchor.bytes;
  const Span target = whole_lines(z, anchor.view.span);
  if (lines == moving.view.span || target == anchor.view.span)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a frame shares a line with other text"));
  const Splice insert = frame_insert(z, anchor.view.span.begin, target, lines_text(a, lines), before);
  const Splice remove{removal(a, moving.view.span), {}};

  if (*moving.file == *anchor.file)
    return reorder_frames(moving, anchor, remove, insert, before);

  auto out = finish(a, {remove}, [&](std::string_view after, auto) { return file_check(a, after, -1); });
  if (!out)
    return std::unexpected(out.error());
  auto in = finish(z, {insert}, [&](std::string_view after, auto) { return file_check(z, after, 1); });
  if (!in)
    return std::unexpected(in.error());
  return Change{{*moving.file, std::move(*out)}, {*anchor.file, std::move(*in)}};
}

} // namespace edits_detail

} // namespace deck::beamer

export namespace deck::beamer
{

/// Move frame `from` to before frame `to`, in presentation order, or to the
/// end. When both are alone in files included from the same file, the
/// include lines are reordered instead; otherwise the frame's text moves.
[[nodiscard]] DeckEdit move_frame(const Deck& deck, const Outline& outline, std::size_t from, std::size_t to)
{
  using namespace edits_detail;
  std::vector<const OutlineEntry*> frames;
  for (const OutlineEntry& e : outline.entries)
    if (e.kind == OutlineKind::frame)
      frames.push_back(&e);
  const std::size_t n = frames.size();
  if (from >= n || to > n)
    return std::unexpected(counted(QT_TRANSLATE_N_NOOP("Messages", "the deck has %n frame(s)"), n));
  if (to == from || to == from + 1)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame is already there"));

  const OutlineEntry& moving = *frames[from];
  const bool before = to < n;
  const OutlineEntry& anchor = *frames[before ? to : n - 1];
  require_read_from(deck, moving);
  require_read_from(deck, anchor);
  const auto parents = parents_of(deck);
  const auto p_moving = sole_include(deck, parents, moving);
  const auto p_anchor = sole_include(deck, parents, anchor);
  if (p_moving && p_anchor && p_moving->file == p_anchor->file)
    return move_include(deck, *p_moving, *p_anchor, before);
  return move_frame_text(moving, anchor, before);
}

/// Take frame `index` out of the deck. If it is the only frame in a file
/// that is included, the include is removed and the file is left alone;
/// otherwise the frame is deleted from its file.
[[nodiscard]] DeckEdit remove_frame(const Deck& deck, const Outline& outline, std::size_t index)
{
  std::vector<const OutlineEntry*> frames;
  for (const OutlineEntry& e : outline.entries)
    if (e.kind == OutlineKind::frame)
      frames.push_back(&e);
  if (index >= frames.size())
    return std::unexpected(counted(QT_TRANSLATE_N_NOOP("Messages", "the deck has %n frame(s)"), frames.size()));
  const OutlineEntry& e = *frames[index];
  require_read_from(deck, e);

  if (const auto parent = edits_detail::sole_include(deck, parents_of(deck), e))
  {
    const std::string_view b = deck.files.at(parent->file).bytes;
    const Span inc = parent->include;
    const Span gone = include_block(b, inc).value_or(inc);
    const std::size_t count = include_texts(b).size();
    auto done =
      finish(b, {{gone, {}}}, [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
        if (auto bad = file_check(b, after, 0))
          return bad;
        if (include_texts(after).size() + 1 != count)
          return QT_TRANSLATE_NOOP("Messages", "the include would not be removed cleanly");
        return std::nullopt;
      });
    return edits_detail::in_file(parent->file, std::move(done));
  }
  return edits_detail::in_file(*e.file, delete_frame(e.bytes, e.view));
}

// --- 7. Spellings -------------------------------------------------------------

/// Rename an environment to another spelling of the same catalog entry:
/// `block` to `alertblock`, `itemize` to `enumerate`. Both `\begin` and
/// `\end` change.
[[nodiscard]] EditResult rename_environment(std::string_view bytes, const FrameView& frame, const Block& block,
                                            std::string_view name)
{
  require_block_of(frame, block);
  if (block.end_name.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not an environment"));
  const std::string_view old = text(block.name, bytes);
  const Entry* entry = find_environment(old);
  if (!entry)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not in the catalog"), old));
  if (!std::ranges::contains(names_of(*entry), name))
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not another spelling of `{}` ({})"), name, old, entry->names));
  std::vector<Splice> splices{{block.name, std::string{name}}, {block.end_name, std::string{name}}};
  return finish_in_frame(
    bytes, frame, std::move(splices), true,
    [&](const FrameView& now, std::string_view after, std::span<const Splice> sp) -> std::optional<std::string> {
      const Block* found = environment_named_at(now, map_position(block.name.begin, sp, Bias::before));
      if (!found || text(found->name, after) != name)
        return QT_TRANSLATE_NOOP("Messages", "the environment would not be read under its new name");
      return std::nullopt;
    });
}

// --- 8. Transitions, notes, title data ----------------------------------------

namespace commands_detail
{

/// Where a new command goes in a frame: on its own line before
/// `\end{frame}`, indented one step in, or after a space in a one-line frame.
[[nodiscard]] Splice at_body_end(std::string_view bytes, const FrameView& frame, std::string_view command)
{
  const std::size_t end = frame.body.end;
  if (starts_line(bytes, end) && line_begin(bytes, end) > frame.body.begin)
  {
    const std::size_t at = line_begin(bytes, end);
    return {{at, at}, std::format("{}{}{}{}", indent_of(bytes, end), indent_unit(bytes), command, line_ending(bytes))};
  }
  return {{end, end}, std::format(" {}", command)};
}

/// What to delete to remove a command: its lines when it has them to
/// itself, else it and the space `at_body_end` put before it.
[[nodiscard]] Span command_removal(std::string_view bytes, Span s)
{
  Span r = removal(bytes, s);
  if (r == s && s.begin > 0 && bytes[s.begin - 1] == ' ')
    --r.begin;
  return r;
}

[[nodiscard]] bool is_number(std::string_view v)
{
  return !v.empty() && v.find_first_not_of("0123456789.") == std::string_view::npos && std::ranges::count(v, '.') <= 1;
}

/// Text that may go inside `{…}`: braces balanced, no comment sign.
[[nodiscard]] std::optional<std::string> argument_problem(std::string_view v)
{
  int depth = 0;
  for (std::size_t i = 0; i < v.size(); ++i)
  {
    if (v[i] == '\\')
    {
      ++i;
    }
    else if (v[i] == '%')
    {
      return QT_TRANSLATE_NOOP("Messages", "a % would end the line here; write \\% for a percent sign");
    }
    else if (v[i] == '{')
    {
      ++depth;
    }
    else if (v[i] == '}' && --depth < 0)
    {
      return "the braces are not balanced";
    }
  }
  if (depth != 0)
    return "the braces are not balanced";
  return std::nullopt;
}

} // namespace commands_detail

/// Set a frame's `\trans…` transition effect, or remove it with `nullopt`.
/// A changed effect keeps its arguments.
[[nodiscard]] EditResult set_transition(std::string_view bytes, const FrameView& frame,
                                        std::optional<std::string_view> name)
{
  using namespace commands_detail;
  const Entry* entry = find_command("transfade");
  if (name && (entry == nullptr || !std::ranges::contains(names_of(*entry), *name)))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not a transition"), *name));
  require(frame.transition.has_value() == frame.transition_source.has_value(),
          "a frame's transition and where it is written are known together");
  std::vector<Splice> splices;
  if (frame.transition && name)
    splices.push_back({*frame.transition, std::string{*name}});
  else if (frame.transition && frame.transition_source)
    splices.push_back({command_removal(bytes, *frame.transition_source), {}});
  else if (name)
    splices.push_back(at_body_end(bytes, frame, std::format("\\{}", *name)));
  else
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame has no transition to remove"));
  return finish_in_frame(
    bytes, frame, std::move(splices), true,
    [&](const FrameView& now, std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
      const bool has = now.transition.has_value();
      if (has != name.has_value() || (has && text(*now.transition, after) != *name))
        return QT_TRANSLATE_NOOP("Messages", "the transition would be read differently");
      return std::nullopt;
    });
}

/// Set or remove the transition's length in seconds, `\transduration{…}`.
[[nodiscard]] EditResult set_transition_duration(std::string_view bytes, const FrameView& frame,
                                                 std::optional<std::string_view> seconds)
{
  using namespace commands_detail;
  if (seconds && !is_number(*seconds))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not a number of seconds"), *seconds));
  require(frame.duration.has_value() == frame.duration_source.has_value(),
          "a transition's length and where it is written are known together");
  std::vector<Splice> splices;
  if (frame.duration && seconds)
    splices.push_back({*frame.duration, std::string{*seconds}});
  else if (frame.duration && frame.duration_source)
    splices.push_back({command_removal(bytes, *frame.duration_source), {}});
  else if (seconds)
    splices.push_back(at_body_end(bytes, frame, std::format("\\transduration{{{}}}", *seconds)));
  else
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame has no transition length to remove"));
  return finish_in_frame(
    bytes, frame, std::move(splices), true,
    [&](const FrameView& now, std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
      const bool has = now.duration.has_value();
      if (has != seconds.has_value() || (has && text(*now.duration, after) != *seconds))
        return QT_TRANSLATE_NOOP("Messages", "the transition's length would be read differently");
      return std::nullopt;
    });
}

/// Set or remove a frame's `\note{…}`. A frame with more than one note is
/// edited in the source.
[[nodiscard]] EditResult set_note(std::string_view bytes, const FrameView& frame, std::optional<std::string_view> value)
{
  using namespace commands_detail;
  if (frame.notes.size() > 1)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame has several notes; edit them in the source"));
  if (value)
  {
    if (value->empty())
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "an empty note: remove it instead"));
    if (auto bad = argument_problem(*value))
      return std::unexpected(*bad);
  }
  require(frame.note_sources.size() == frame.notes.size(), "every note of a frame has where it is written");
  const bool has = !frame.notes.empty();
  std::vector<Splice> splices;
  if (has && value)
    splices.push_back({frame.notes[0], std::string{*value}});
  else if (has)
    splices.push_back({command_removal(bytes, frame.note_sources[0]), {}});
  else if (value)
    splices.push_back(at_body_end(bytes, frame, std::format("\\note{{{}}}", *value)));
  else
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame has no note to remove"));
  return finish_in_frame(
    bytes, frame, std::move(splices), true,
    [&](const FrameView& now, std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
      if (now.notes.size() != (value ? 1u : 0u) || (value && text(now.notes[0], after) != *value))
        return QT_TRANSLATE_NOOP("Messages", "the note would be read differently");
      return std::nullopt;
    });
}

// --- 9. Inserting -------------------------------------------------------------

/// What the Insert menu puts in a frame. A template's `\t` is one step of
/// the file's indentation, and every line is indented like where it goes.
enum class NewBlock : std::uint8_t
{
  text,
  block,
  equation,
  columns,
  image,
  table,
  // A code listing; the deck gets \usepackage{listings}, the frame `fragile`.
  code,
  // Lists, named as word processors name them.
  bullets,
  numbers,
  // Shapes, drawn by TikZ; the deck gets \usepackage{tikz}.
  rectangle,
  rounded_rectangle,
  circle,
  arrow,
  line,
  diagram
};

/// Whether `kind` is drawn by TikZ, so that the deck must load it.
[[nodiscard]] constexpr bool needs_tikz(NewBlock kind) { return kind >= NewBlock::rectangle; }

/// The words an edit writes into a deck, in the deck's language and ready
/// for TeX, from the English marked with `QT_TRANSLATE_NOOP("DeckText", …)`.
/// Unset gives the English. The session builds one from the deck's language.
using Say = std::function<std::string(std::string_view english)>;

/// `english` as `say` gives it, or as it is.
[[nodiscard]] std::string said(const Say& say, std::string_view english)
{ return say ? say(english) : std::string{english}; }

/// `text` safe as TeX text, its special characters written as commands that
/// print them, since a translation may hold `&` or `%`.
[[nodiscard]] std::string tex_escaped(std::string_view text)
{
  std::string out;
  for (const char c : text)
  {
    switch (c)
    {
      case '\\':
        out += "\\textbackslash{}";
        break;
      case '~':
        out += "\\textasciitilde{}";
        break;
      case '^':
        out += "\\textasciicircum{}";
        break;
      case '&':
      case '%':
      case '$':
      case '#':
      case '_':
      case '{':
      case '}':
        out += '\\';
        out += c;
        break;
      default:
        out += c;
    }
  }
  return out;
}

} // namespace deck::beamer

namespace deck::beamer
{

namespace edits_detail
{

/// A new table: a heading row and two rows, each cell editable on the slide.
[[nodiscard]] std::string table_source(const Say& say)
{
  const std::string heading = said(say, QT_TRANSLATE_NOOP("DeckText", "Heading"));
  const std::string cell = said(say, QT_TRANSLATE_NOOP("DeckText", "Cell"));
  return std::format("\\begin{{tabular}}{{lll}}\n\t\\hline\n\t{0} & {0} & {0} \\\\\n\t\\hline\n"
                     "\t{1} & {1} & {1} \\\\\n\t{1} & {1} & {1} \\\\\n\t\\hline\n\\end{{tabular}}",
                     heading, cell);
}

/// A new diagram, its boxes' words in the deck's language.
[[nodiscard]] std::string diagram_source(const Say& say)
{
  // Three boxes joined by arrows; the coordinates written out, so that
  // no TikZ library is needed.
  return std::format("\\begin{{tikzpicture}}[box/.style={{draw, thick, rounded corners, fill=blue!10, "
                     "minimum width=2cm, minimum height=1cm}}]\n"
                     "\t\\node[box] (a) at (0,0) {{{}}};\n\t\\node[box] (b) at (3,0) {{{}}};\n"
                     "\t\\node[box] (c) at (6,0) {{{}}};\n"
                     "\t\\draw[->, thick] (a) -- (b);\n\t\\draw[->, thick] (b) -- (c);\n\\end{{tikzpicture}}",
                     said(say, QT_TRANSLATE_NOOP("DeckText", "First")),
                     said(say, QT_TRANSLATE_NOOP("DeckText", "Second")),
                     said(say, QT_TRANSLATE_NOOP("DeckText", "Third")));
}

} // namespace edits_detail

} // namespace deck::beamer

export namespace deck::beamer
{

[[nodiscard]] std::string new_block_source(NewBlock kind, std::string_view image_file = {}, const Say& say = {})
{
  switch (kind)
  {
    case NewBlock::text:
      return said(say, QT_TRANSLATE_NOOP("DeckText", "New text."));
    case NewBlock::block:
      return std::format("\\begin{{block}}{{{}}}\n\t{}\n\\end{{block}}",
                         said(say, QT_TRANSLATE_NOOP("DeckText", "Title")),
                         said(say, QT_TRANSLATE_NOOP("DeckText", "Text.")));
    case NewBlock::equation:
      return "\\begin{equation}\n\tx = 1\n\\end{equation}";
    case NewBlock::columns:
      return std::format("\\begin{{columns}}\n\t\\begin{{column}}{{0.5\\textwidth}}\n\t\t{}\n\t\\end{{column}}\n"
                         "\t\\begin{{column}}{{0.5\\textwidth}}\n\t\t{}\n\t\\end{{column}}\n\\end{{columns}}",
                         said(say, QT_TRANSLATE_NOOP("DeckText", "Left.")),
                         said(say, QT_TRANSLATE_NOOP("DeckText", "Right.")));
    case NewBlock::image:
      return std::format("\\includegraphics[width=0.8\\textwidth]{{{}}}", image_file);
    case NewBlock::table:
      return edits_detail::table_source(say);
    case NewBlock::code:
      // The code starts its line, since listings shows the spaces before it
      // and indented code would show shifted.
      return "\\begin{lstlisting}\fx = 1\n\\end{lstlisting}";
    case NewBlock::bullets:
    case NewBlock::numbers:
    {
      const std::string item = said(say, QT_TRANSLATE_NOOP("DeckText", "New item"));
      const std::string_view env = kind == NewBlock::bullets ? "itemize" : "enumerate";
      return std::format("\\begin{{{0}}}\n\t\\item {1}\n\t\\item {1}\n\\end{{{0}}}", env, item);
    }
    case NewBlock::rectangle:
      return "\\begin{tikzpicture}\n\t\\draw[thick, fill=blue!20] (0,0) rectangle (3,1.5);\n\\end{tikzpicture}";
    case NewBlock::rounded_rectangle:
      return "\\begin{tikzpicture}\n\t\\draw[thick, rounded corners, fill=blue!20] (0,0) rectangle (3,1.5);\n"
             "\\end{tikzpicture}";
    case NewBlock::circle:
      return "\\begin{tikzpicture}\n\t\\draw[thick, fill=blue!20] (0,0) circle (1);\n\\end{tikzpicture}";
    case NewBlock::arrow:
      return "\\begin{tikzpicture}\n\t\\draw[->, very thick] (0,0) -- (3,0);\n\\end{tikzpicture}";
    case NewBlock::line:
      return "\\begin{tikzpicture}\n\t\\draw[very thick] (0,0) -- (3,0);\n\\end{tikzpicture}";
    case NewBlock::diagram:
      return edits_detail::diagram_source(say);
  }
  return {};
}

namespace insert_detail
{

/// `source` with each `\t` one indentation step, each line after the first
/// indented by `indent`, and the file's line endings. A line begun by `\f`
/// instead of `\n` is a listing's and is not indented.
[[nodiscard]] std::string laid_out(std::string_view bytes, std::string_view source, std::string_view indent)
{
  std::string out;
  for (const char c : source)
  {
    if (c == '\t')
    {
      out += indent_unit(bytes);
    }
    else if (c == '\n')
    {
      out += line_ending(bytes);
      out += indent;
    }
    else if (c == '\f')
    {
      out += line_ending(bytes);
    }
    else
    {
      out += c;
    }
  }
  return out;
}

/// Every block, at any depth.
[[nodiscard]] std::size_t count_blocks(std::span<const Block> blocks)
{
  std::size_t n = blocks.size();
  for (const Block& b : blocks)
    n += count_blocks(b.children);
  return n;
}

} // namespace insert_detail

/// Insert a block from `new_block_source` after `after`, or at the end of
/// the frame's body when null, with a blank line before it so that it does
/// not join the paragraph above.
[[nodiscard]] EditResult insert_block(std::string_view bytes, const FrameView& frame, const Block* after,
                                      std::string_view source)
{
  using namespace insert_detail;
  if (after != nullptr)
    require_block_of(frame, *after);
  if (source.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "nothing to insert"));
  const std::string_view eol = line_ending(bytes);
  std::size_t at = 0;
  std::string indent;
  if (after != nullptr)
  {
    if (!ends_line(bytes, after->span.end))
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the block shares its last line with other text"));
    at = line_after(bytes, after->span.end);
    indent = std::string{indent_of(bytes, after->span.begin)};
  }
  else
  {
    const std::size_t end = frame.body.end;
    if (!starts_line(bytes, end) || line_begin(bytes, end) <= frame.body.begin)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame is written on one line; add it in the source"));
    at = line_begin(bytes, end);
    indent = std::format("{}{}", indent_of(bytes, end), indent_unit(bytes));
  }
  // At the end of a file without a final line end, one is needed first.
  const std::string before = at == bytes.size() && !bytes.ends_with('\n') ? std::string{eol} : std::string{};
  const std::string lines = std::format("{}{}{}{}{}", before, eol, indent, laid_out(bytes, source, indent), eol);
  const std::size_t starts = at + before.size() + eol.size() + indent.size();
  const std::size_t blocks_before = count_blocks(frame.blocks);
  return finish_in_frame(
    bytes, frame, {{{at, at}, lines}}, false,
    [&](const FrameView& now, std::string_view, std::span<const Splice>) -> std::optional<std::string> {
      if (count_blocks(now.blocks) <= blocks_before)
        return QT_TRANSLATE_NOOP("Messages", "the new block would not be read as one");
      if (find_in(now.blocks, [&](const Block& b) { return b.span.begin == starts; }) == nullptr)
        return QT_TRANSLATE_NOOP("Messages", "the new block would not be read where it was put");
      return std::nullopt;
    });
}

namespace insert_detail
{

/// A paragraph ends on the line before `at`: a block put at `at` needs a
/// blank line first, or its words would join that paragraph's.
[[nodiscard]] bool paragraph_above(std::string_view bytes, const FrameView& frame, std::size_t at)
{
  if (at == 0 || blank_line_before(bytes, at))
    return false;
  const std::size_t above = line_begin(bytes, at - 1);
  return find_in(frame.blocks, [&](const Block& b) {
           return b.kind == BlockKind::text && b.span.end > above && b.span.end <= at;
         }) != nullptr;
}

} // namespace insert_detail

/// Insert a block from `new_block_source` just before `before`, indented
/// like it, with a blank line after it, and one before it too where a
/// paragraph ends just above.
[[nodiscard]] EditResult insert_block_before(std::string_view bytes, const FrameView& frame, const Block& before,
                                             std::string_view source)
{
  using namespace insert_detail;
  require_block_of(frame, before);
  if (source.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "nothing to insert"));
  if (!starts_line(bytes, before.span.begin))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the block shares its first line with other text"));
  const std::string_view eol = line_ending(bytes);
  const std::size_t at = line_begin(bytes, before.span.begin);
  const std::string indent{indent_of(bytes, before.span.begin)};
  const std::string above = paragraph_above(bytes, frame, at) ? std::string{eol} : std::string{};
  const std::string lines = std::format("{}{}{}{}{}", above, indent, laid_out(bytes, source, indent), eol, eol);
  const std::size_t starts = at + above.size() + indent.size();
  const std::size_t blocks_before = count_blocks(frame.blocks);
  return finish_in_frame(
    bytes, frame, {{{at, at}, lines}}, false,
    [&](const FrameView& now, std::string_view, std::span<const Splice>) -> std::optional<std::string> {
      if (count_blocks(now.blocks) <= blocks_before)
        return QT_TRANSLATE_NOOP("Messages", "the new block would not be read as one");
      if (find_in(now.blocks, [&](const Block& b) { return b.span.begin == starts; }) == nullptr)
        return QT_TRANSLATE_NOOP("Messages", "the new block would not be read where it was put");
      return std::nullopt;
    });
}

/// Take block `block` out of its frame with its whole lines and a doubled
/// blank line. Refused when it shares a line, or when more would change,
/// such as paragraphs either side running together.
[[nodiscard]] EditResult delete_block(std::string_view bytes, const FrameView& frame, const Block& block)
{
  using namespace insert_detail;
  require_block_of(frame, block);
  if (!starts_line(bytes, block.span.begin) || !ends_line(bytes, block.span.end))
    return std::unexpected(
      QT_TRANSLATE_NOOP("Messages", "the block shares a line with other text; delete it in the source"));
  const std::size_t blocks_before = count_blocks(frame.blocks);
  const std::size_t going = 1 + count_blocks(block.children);
  return finish_in_frame(
    bytes, frame, {{removal(bytes, block.span), {}}}, false,
    [&](const FrameView& now, std::string_view, std::span<const Splice>) -> std::optional<std::string> {
      if (count_blocks(now.blocks) + going != blocks_before)
        return QT_TRANSLATE_NOOP("Messages", "the frame would lose more than the block");
      return std::nullopt;
    });
}

/// A copy of block `block` right after it, as written, with a blank line
/// between unless it is a list item.
[[nodiscard]] EditResult duplicate_block(std::string_view bytes, const FrameView& frame, const Block& block)
{
  using namespace insert_detail;
  require_block_of(frame, block);
  if (!starts_line(bytes, block.span.begin) || !ends_line(bytes, block.span.end))
    return std::unexpected(
      QT_TRANSLATE_NOOP("Messages", "the block shares a line with other text; copy it in the source"));
  const Span lines = whole_lines(bytes, block.span);
  std::string copy{bytes.substr(lines.begin, lines.size())};
  if (!copy.ends_with('\n'))
    copy = std::format("{}{}", line_ending(bytes), copy);
  if (block.kind != BlockKind::item)
    copy = std::format("{}{}", line_ending(bytes), copy);
  const std::size_t blocks_before = count_blocks(frame.blocks);
  const std::size_t coming = 1 + count_blocks(block.children);
  const std::string original{text(block.span, bytes)};
  return finish_in_frame(
    bytes, frame, {{{lines.end, lines.end}, std::move(copy)}}, false,
    [&](const FrameView& now, std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
      if (count_blocks(now.blocks) != blocks_before + coming || find_in(now.blocks, [&](const Block& b) {
                                                                  return b.span.begin > lines.end &&
                                                                         text(b.span, after) == original;
                                                                }) == nullptr)
        return QT_TRANSLATE_NOOP("Messages", "the copy would not be read as a block of its own");
      return std::nullopt;
    });
}

/// A new, empty frame with `title` in `form`, after frame `after` in the
/// same file, or before `\end{document}` when there is none.
[[nodiscard]] EditResult insert_frame(std::string_view bytes, const FrameView* after, std::string_view title,
                                      TitleForm form = TitleForm::argument)
{
  using namespace commands_detail;
  if (auto bad = argument_problem(title))
    return std::unexpected(*bad);
  const std::string_view eol = line_ending(bytes);
  std::size_t at = 0;
  std::string indent;
  if (after != nullptr)
  {
    if (!ends_line(bytes, after->span.end))
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame shares its last line with other text"));
    at = line_after(bytes, after->span.end);
    indent = std::string{indent_of(bytes, after->span.begin)};
  }
  else
  {
    const std::size_t doc = bytes.find("\\end{document}");
    if (doc == std::string_view::npos || !starts_line(bytes, doc))
      return std::unexpected(
        QT_TRANSLATE_NOOP("Messages", "no \\end{document} on a line of its own to put a frame before"));
    at = line_begin(bytes, doc);
  }
  const std::string unit{indent_unit(bytes)};
  const std::string head = form == TitleForm::command
                             ? std::format("\\begin{{frame}}{}{}{}\\frametitle{{{}}}", eol, indent, unit, title)
                             : std::format("\\begin{{frame}}{{{}}}", title);
  const std::string before = at == bytes.size() && !bytes.ends_with('\n') ? std::string{eol} : std::string{};
  // A blank line before; the frame's body is one empty line.
  const std::string lines =
    std::format("{}{}{}{}{}{}{}\\end{{frame}}{}", before, eol, indent, head, eol, eol, indent, eol);
  const std::size_t starts = at + before.size() + eol.size() + indent.size();
  return finish(bytes, {{{at, at}, lines}},
                [&](std::string_view after_bytes, std::span<const Splice>) -> std::optional<std::string> {
                  if (auto bad = file_check(bytes, after_bytes, 1))
                    return bad;
                  const auto made = frame_at(after_bytes, starts);
                  if (!made || !made->title || text(*made->title, after_bytes) != title)
                    return QT_TRANSLATE_NOOP("Messages", "the new frame would not be read with its title");
                  return std::nullopt;
                });
}

/// A new, empty frame with `title` just before the frame `before`, in its
/// file, followed by a blank line. The title is written in `form`.
[[nodiscard]] EditResult insert_frame_before(std::string_view bytes, const FrameView& before, std::string_view title,
                                             TitleForm form = TitleForm::argument)
{
  using namespace commands_detail;
  if (auto bad = argument_problem(title))
    return std::unexpected(*bad);
  if (!starts_line(bytes, before.span.begin))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame shares its first line with other text"));
  const std::string_view eol = line_ending(bytes);
  const std::size_t at = line_begin(bytes, before.span.begin);
  const std::string indent{indent_of(bytes, before.span.begin)};
  const std::string unit{indent_unit(bytes)};
  const std::string head = form == TitleForm::command
                             ? std::format("\\begin{{frame}}{}{}{}\\frametitle{{{}}}", eol, indent, unit, title)
                             : std::format("\\begin{{frame}}{{{}}}", title);
  const std::string lines = std::format("{}{}{}{}{}\\end{{frame}}{}{}", indent, head, eol, eol, indent, eol, eol);
  const std::size_t starts = at + indent.size();
  return finish(bytes, {{{at, at}, lines}},
                [&](std::string_view after_bytes, std::span<const Splice>) -> std::optional<std::string> {
                  if (auto bad = file_check(bytes, after_bytes, 1))
                    return bad;
                  const auto made = frame_at(after_bytes, starts);
                  if (!made || !made->title || text(*made->title, after_bytes) != title)
                    return QT_TRANSLATE_NOOP("Messages", "the new frame would not be read with its title");
                  return std::nullopt;
                });
}

/// The title data commands of a file's preamble (`\title`, `\author`…),
/// each with the span of its value.
struct TitleDatum
{
  std::string_view command;
  Span source;
  Span value;
};

[[nodiscard]] std::vector<TitleDatum> title_data(std::string_view bytes, const Node& file)
{
  std::vector<TitleDatum> out;
  for (const Command& c : prologue_commands(bytes, file))
  {
    if (c.entry->role != Role::title_data)
      continue;
    // Signatures "[{" and "{": the value is the last argument.
    const std::optional<Span>& v = c.entry->signature == "{" ? c.args[0] : c.args[1];
    if (v)
      out.push_back({text(c.name, bytes), c.span, *v});
  }
  return out;
}

/// Set one of the deck's title data in the root file's preamble, or remove
/// it with `nullopt`. A new one goes after the others, or before
/// `\begin{document}`.
[[nodiscard]] EditResult set_title_data(std::string_view bytes, const Node& file, std::string_view command,
                                        std::optional<std::string_view> value)
{
  using namespace commands_detail;
  const Entry* entry = find_command(command);
  if (entry == nullptr || entry->role != Role::title_data)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not title data"), command));
  if (value)
    if (auto bad = argument_problem(*value))
      return std::unexpected(*bad);
  const std::vector<TitleDatum> all = title_data(bytes, file);
  const auto it = std::ranges::find(all, command, &TitleDatum::command);
  std::vector<Splice> splices;
  if (it != all.end() && value)
  {
    splices.push_back({it->value, std::string{*value}});
  }
  else if (it != all.end())
  {
    splices.push_back({command_removal(bytes, it->source), {}});
  }
  else if (value)
  {
    const std::string line = std::format("\\{}{{{}}}{}", command, *value, line_ending(bytes));
    std::size_t at = 0;
    if (!all.empty() && ends_line(bytes, all.back().source.end))
    {
      at = line_after(bytes, all.back().source.end);
    }
    else
    {
      const std::size_t doc = bytes.find("\\begin{document}");
      if (doc == std::string_view::npos || !starts_line(bytes, doc))
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no place in the preamble to write it"));
      at = line_begin(bytes, doc);
    }
    splices.push_back({{at, at}, line});
  }
  else
  {
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "there is no \\{} to remove"), command));
  }
  return finish(bytes, std::move(splices),
                [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                  if (auto bad = file_check(bytes, after, 0))
                    return bad;
                  const Node tree = read(after);
                  const std::vector<TitleDatum> now = title_data(after, tree);
                  const auto found = std::ranges::find(now, command, &TitleDatum::command);
                  if ((found != now.end()) != value.has_value() || (value && text(found->value, after) != *value))
                    return std::format(QT_TRANSLATE_NOOP("Messages", "\\{} would be read differently"), command);
                  return std::nullopt;
                });
}

} // namespace deck::beamer
