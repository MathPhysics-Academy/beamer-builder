// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.core:view
//
// What a backend reports about one frame: its title, its blocks, and when
// each block appears. A view is a set of pointers into the file's bytes,
// not a second copy of the content. It never replaces the lossless tree;
// it is derived from it and thrown away after any edit.
//
// Every Span here is a byte range in the same file as the frame.
export module deck.core:view;

import std;
import :source;

export namespace deck
{

enum class BlockKind : std::uint16_t
{
  text,      // a paragraph
  list,      // itemize, enumerate, description
  item,      // one entry of a list
  block,     // a titled box: block, theorem, …
  columns,   // a row of columns
  column,    // one column
  image,     // an included graphic
  math,      // display math
  table,     // tabular and relatives: rows of cells
  generated, // content TeX makes: title page, table of contents
  pause,     // a step marker between blocks
  group,     // several blocks that share one overlay
  container, // an environment we look inside without interpreting it
  listing,   // code shown as written (lstlisting, verbatim, minted): its lines are its text
  raw,       // kept as it is; not interpreted
};

[[nodiscard]] constexpr std::string_view name_of(BlockKind kind)
{
  switch (kind)
  {
    case BlockKind::text:
      return "text";
    case BlockKind::list:
      return "list";
    case BlockKind::item:
      return "item";
    case BlockKind::block:
      return "block";
    case BlockKind::columns:
      return "columns";
    case BlockKind::column:
      return "column";
    case BlockKind::image:
      return "image";
    case BlockKind::math:
      return "math";
    case BlockKind::table:
      return "table";
    case BlockKind::generated:
      return "generated";
    case BlockKind::pause:
      return "pause";
    case BlockKind::group:
      return "group";
    case BlockKind::container:
      return "container";
    case BlockKind::listing:
      return "listing";
    case BlockKind::raw:
      return "raw";
  }
  return "?";
}

/// Slides `from` through `to` of a frame, counted from 1. No `to` means
/// "through the last slide".
struct SlideRange
{
  int from{1};
  std::optional<int> to;

  // Written out, not defaulted: GCC 16.2 stops with an internal compiler
  // error on the defaulted form of this operator.
  friend constexpr bool operator==(const SlideRange& a, const SlideRange& b)
  { return a.from == b.from && a.to == b.to; }
};

/// How the source says when a block appears. The form is remembered so an
/// edit can keep it.
enum class OverlayForm : std::uint8_t
{
  none,           // always shown
  on_command,     // \item<2->, \includegraphics<2>{…}
  on_environment, // \begin{block}<2->{…}
  wrapper,        // \uncover<2->{…} around the block
  inherited,      // from a default such as \begin{itemize}[<+->]
};

struct Overlay
{
  OverlayForm form{OverlayForm::none};
  Span spec;    // the text between < and >; empty when inherited
  Span command; // for `wrapper`: the control word, e.g. \uncover
  Span group;   // for `wrapper`: the whole {…} it encloses
  /// The slides this stands for. Empty when `evaluated` is false: the
  /// specification is one we do not work out (modes, actions, `.`).
  std::vector<SlideRange> ranges;
  bool evaluated{false};

  [[nodiscard]] constexpr bool present() const { return form != OverlayForm::none; }
};

/// One `key` or `key=value` in a bracketed option list.
struct Option
{
  Span span; // key through value, without surrounding spaces
  Span key;
  std::optional<Span> value;
};

/// One cell of a table.
struct Cell
{
  /// The text without the spaces around it, or `\multicolumn`'s last
  /// argument. An empty cell has an empty span where text would go.
  Span content;
  /// How many columns it spans: more than one under `\multicolumn`.
  int columns{1};
};

struct Block
{
  BlockKind kind{BlockKind::raw};
  /// Everything that belongs to the block, an overlay wrapper included.
  Span span;
  /// The part a person edits: an item's text, a paragraph, an equation's
  /// body, an image's file name. Lies inside `span`.
  Span content;
  /// The environment or command name, without backslash or braces. Empty
  /// for paragraphs.
  Span name;
  /// Environments: the name in `\end{…}`. Empty otherwise.
  Span end_name;
  /// A block's title, an item's label, a column's width.
  std::optional<Span> label;
  /// The inside of the block's own `[…]`, when it has one.
  std::optional<Span> options;
  Overlay overlay;
  std::vector<Block> children;
  /// A table's cells, row by row, the rules between rows left out. Empty
  /// for every other kind.
  std::vector<std::vector<Cell>> rows;
};

/// How a frame's title or subtitle is written.
enum class TitleForm : std::uint8_t
{
  none,
  command,  // \frametitle{…} in the body
  argument, // \begin{frame}{…}
};

struct FrameView
{
  Span span; // \begin{frame} through \end{frame}, or all of \frame…{…}
  Span body; // after the frame's arguments, before \end{frame} (inside the braces)
  /// Written as the command \frame[…]{…}: its title can only be
  /// \frametitle, and there is no \end{frame}.
  bool command_form{false};

  std::optional<Span> overlay;         // inside <…> on \begin{frame}
  std::optional<Span> default_overlay; // inside [<…>]
  std::optional<Span> options_span;    // inside […]
  std::vector<Option> options;
  /// Where a new `[…]` of options goes when the frame has none: after the
  /// overlay and the default overlay, before the title.
  std::size_t options_insert{};

  TitleForm title_form{TitleForm::none};
  std::optional<Span> title;        // the text
  std::optional<Span> title_source; // all of `\frametitle…{…}`, or `{…}`
  TitleForm subtitle_form{TitleForm::none};
  std::optional<Span> subtitle;
  std::optional<Span> subtitle_source;

  std::vector<Span> notes;               // the text of each \note
  std::vector<Span> note_sources;        // all of each \note…{…}
  std::optional<Span> transition;        // the \trans… control word's name
  std::optional<Span> transition_source; // all of it, arguments included
  std::optional<Span> duration;          // inside \transduration{…}
  std::optional<Span> duration_source;   // all of \transduration…{…}

  /// The deck's `\newtheorem` environments, read as blocks like Beamer's own
  /// `theorem`. Kept so the frame reads the same way after an edit.
  std::vector<std::string> theorems;

  std::vector<Block> blocks;

  /// How many slides (PDF pages) the frame makes. Empty when that cannot
  /// be told without compiling; the compiler's answer always wins.
  std::optional<int> slides;
};

} // namespace deck

namespace deck
{

[[nodiscard]] bool span_inside(Span inner, Span outer)
{ return inner.begin <= inner.end && outer.begin <= inner.begin && inner.end <= outer.end; }

[[nodiscard]] bool optional_inside(const std::optional<Span>& s, Span outer) { return !s || span_inside(*s, outer); }

/// The frame's own spans: its body, attributes, options and notes.
[[nodiscard]] std::optional<std::string> check_frame_head(const FrameView& view, std::size_t file_size)
{
  if (!span_inside(view.span, {0, file_size}))
    return "frame span outside the file";
  if (!span_inside(view.body, view.span))
    return "frame body outside the frame";

  if (!optional_inside(view.overlay, view.span) || !optional_inside(view.default_overlay, view.span) ||
      !optional_inside(view.options_span, view.span) || !optional_inside(view.title, view.span) ||
      !optional_inside(view.subtitle, view.span) || !optional_inside(view.title_source, view.span) ||
      !optional_inside(view.subtitle_source, view.span) || !optional_inside(view.transition, view.span))
    return "a frame attribute lies outside the frame";
  for (const Option& o : view.options)
    if (!span_inside(o.span, view.span) || !span_inside(o.key, o.span) || !optional_inside(o.value, o.span))
      return "a frame option is malformed";
  for (const Span note : view.notes)
    if (!span_inside(note, view.span))
      return "a note lies outside the frame";
  if (view.slides && *view.slides < 1)
    return "slide count below one";
  if (view.options_insert < view.span.begin || view.options_insert > view.body.begin)
    return "options insertion point outside the frame's head";
  return std::nullopt;
}

/// One block's own spans, its overlay and its cells; not its children.
/// `at` is where the previous sibling ended.
[[nodiscard]] std::optional<std::string> check_block(const Block& b, Span parent, std::size_t at)
{
  const std::string_view kind = name_of(b.kind);
  if (!span_inside(b.span, parent))
    return std::format("{} block [{}, {}) outside its parent [{}, {})", kind, b.span.begin, b.span.end, parent.begin,
                       parent.end);
  if (b.span.empty())
    return std::format("empty {} block", kind);
  if (b.span.begin < at)
    return std::format("{} block at {} overlaps the one ending at {}", kind, b.span.begin, at);
  if (!span_inside(b.content, b.span))
    return std::format("{} content outside its block", kind);
  if (!b.name.empty() && !span_inside(b.name, b.span))
    return std::format("{} name outside its block", kind);
  if (!b.end_name.empty() && !span_inside(b.end_name, b.span))
    return std::format("{} end name outside its block", kind);
  if (!b.overlay.group.empty() && !span_inside(b.overlay.group, b.span))
    return std::format("{} wrapper group outside its block", kind);
  if (!optional_inside(b.label, b.span) || !optional_inside(b.options, b.span))
    return std::format("{} label or options outside its block", kind);
  if (b.overlay.present() && !b.overlay.spec.empty() && !span_inside(b.overlay.spec, b.span))
    return std::format("{} overlay outside its block", kind);
  if (b.overlay.evaluated == b.overlay.ranges.empty() && b.overlay.present())
    return std::format("{} overlay: evaluated flag and ranges disagree", kind);
  for (const SlideRange& r : b.overlay.ranges)
    if (r.from < 1 || (r.to && *r.to < r.from))
      return std::format("{} overlay has a bad range", kind);
  std::size_t cell_at = b.content.begin;
  for (const std::vector<Cell>& row : b.rows)
    for (const Cell& c : row)
    {
      if (!span_inside(c.content, b.content) || c.content.begin < cell_at || c.columns < 1)
        return std::format("{} cell out of place", kind);
      cell_at = c.content.end;
    }
  return std::nullopt;
}

/// Siblings in order inside their parent, each checked with its children.
[[nodiscard]] std::optional<std::string> check_blocks(std::span<const Block> blocks, Span parent)
{
  std::size_t at = parent.begin;
  for (const Block& b : blocks)
  {
    if (auto bad = check_block(b, parent, at))
      return bad;
    if (auto bad = check_blocks(b.children, b.span))
      return bad;
    at = b.span.end;
  }
  return std::nullopt;
}

} // namespace deck

export namespace deck
{

/// Check that a view is well formed: every span lies inside the frame,
/// content inside its block, children inside their parent, siblings in
/// order without overlap. Returns the first problem found, or nothing.
[[nodiscard]] std::optional<std::string> check_view(const FrameView& view, std::size_t file_size)
{
  if (auto bad = check_frame_head(view, file_size))
    return bad;
  return check_blocks(view.blocks, view.span);
}

} // namespace deck
