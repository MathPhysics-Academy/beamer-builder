// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:sections
//
// Sections and subsections made, renamed and removed from the window.
//
// A new section's line goes directly before the frame, in the frame's file.
// When the frame comes first in its file, the line moves up to the including
// file, before the include and the comments above it, and keeps moving up
// while the same holds, as far as the root. A \subsection moves up past blank
// lines and comments only; a \section also past sectioning commands.
//
// Removing a section removes only its line; its frames join the section
// before. Every edit keeps to the contract in deck.beamer:edits.
module;
#define QT_TRANSLATE_NOOP(context, text) text
#define QT_TRANSLATE_N_NOOP(context, text) text

export module deck.beamer:sections;

import std;
import deck.core;
import :tokens;
import :catalog;
import :regions;
import :views;
import :outline;
import :edits;

export namespace deck::beamer
{

/// A new section or subsection: the edit, and the new section among the
/// outline's sections (from 0) once it is read back.
struct SectionEdit
{
  Change change;
  std::size_t section{0};
};

} // namespace deck::beamer

namespace deck::beamer::sections_detail
{

/// Every sectioning command of a file, in order: what the outline reads
/// as its sections.
[[nodiscard]] std::vector<Command> section_spans(std::string_view b)
{
  std::vector<Command> out;
  const Node tree = read(b);
  for (const Node& region : tree.children)
    if (region.kind == std::to_underlying(RegionKind::interlude))
      for (const Command& c : commands(region, b))
        if (c.entry->role == Role::section)
          out.push_back(c);
  return out;
}

/// The file's sectioning commands as written.
[[nodiscard]] std::vector<std::string> section_commands(std::string_view b)
{
  std::vector<std::string> out;
  for (const Command& c : section_spans(b))
    out.emplace_back(text(c.span, b));
  return out;
}

/// How many of a file's sectioning commands begin before `pos`.
[[nodiscard]] std::size_t sections_before(std::string_view b, std::size_t pos)
{
  return static_cast<std::size_t>(
    std::ranges::count_if(section_spans(b), [&](const Command& c) { return c.span.begin < pos; }));
}

/// Whether the frame or include at `pos` comes first in its file, after
/// only blank lines and comments, or sectioning commands too when `headings`.
[[nodiscard]] bool first_in_file(std::string_view b, std::size_t pos, bool headings)
{
  const std::vector<Command> skipped = headings ? section_spans(b) : std::vector<Command>{};
  std::size_t i = 0;
  while (i < pos)
  {
    const char c = b[i];
    if (c == '%')
      i = line_after(b, i);
    else if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
      ++i;
    else if (const auto it = std::ranges::find(skipped, i, [](const Command& s) { return s.span.begin; });
             it != skipped.end())
      i = it->span.end;
    else
      return false;
  }
  return true;
}

/// The outline's entries of `kind`, in order.
[[nodiscard]] std::vector<const OutlineEntry*> entries_of(const Outline& outline, OutlineKind kind)
{
  std::vector<const OutlineEntry*> out;
  for (const OutlineEntry& e : outline.entries)
    if (e.kind == kind)
      out.push_back(&e);
  return out;
}

/// How many of the outline's entries before `end` (an index into its
/// entries) are of `kind`, counting only those in `file` when given.
[[nodiscard]] std::size_t count_before(const Outline& outline, std::size_t end, OutlineKind kind,
                                       const std::filesystem::path* file = nullptr)
{
  std::size_t n = 0;
  for (std::size_t i = 0; i < end && i < outline.entries.size(); ++i)
  {
    const OutlineEntry& e = outline.entries[i];
    if (e.kind == kind && (file == nullptr || (e.file != nullptr && *e.file == *file)))
      ++n;
  }
  return n;
}

[[nodiscard]] std::size_t index_of(const Outline& outline, const OutlineEntry& e)
{ return static_cast<std::size_t>(&e - outline.entries.data()); }

/// `texts` with `added` put at `at` (or at the end).
[[nodiscard]] std::vector<std::string> with_added(std::vector<std::string> texts, std::size_t at, std::string added)
{
  texts.insert(texts.begin() + static_cast<std::ptrdiff_t>(std::min(at, texts.size())), std::move(added));
  return texts;
}

/// A line `\<command>{title}` before the line holding `pos`, indented like
/// it. `spaced` adds a blank line after it, as a new deck has.
[[nodiscard]] EditResult line_before(std::string_view bytes, std::size_t pos, std::string_view command,
                                     std::string_view title, bool spaced)
{
  if (!starts_line(bytes, pos))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the frame shares its first line with other text"));
  const std::string_view eol = line_ending(bytes);
  const std::string written = std::format("\\{}{{{}}}", command, title);
  const std::string line = std::format("{}{}{}{}", indent_of(bytes, pos), written, eol, spaced ? eol : "");
  const std::size_t at = line_begin(bytes, pos);
  const std::vector<std::string> expected =
    with_added(section_commands(bytes), sections_before(bytes, pos), std::string{written});
  return finish(bytes, {{{at, at}, line}},
                [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                  if (auto bad = file_check(bytes, after, 0))
                    return bad;
                  if (section_commands(after) != expected)
                    return QT_TRANSLATE_NOOP("Messages", "the new section would not be read where it was put");
                  return std::nullopt;
                });
}

/// Where a new section's line goes for frame `e`, entry `at` of the
/// outline, and how many sections it moves up past in the files it leaves.
struct Place
{
  std::filesystem::path file;
  std::size_t pos{0};
  bool climbed{false};
  std::size_t passed{0};
};

[[nodiscard]] std::expected<Place, std::string> place_for(const Deck& deck, const Outline& outline,
                                                          const OutlineEntry& e, std::size_t at, int level)
{
  const auto parents = parents_of(deck);
  Place p{*e.file, e.view.span.begin, false, 0};
  // At most once per file: includes do not go round in a circle.
  for (std::size_t up = 0; up < deck.files.size() && p.file != deck.root; ++up)
  {
    const auto parent = parents.find(p.file);
    if (parent == parents.end() || !first_in_file(deck.files.at(p.file).bytes, p.pos, level == 1))
      break;
    const std::string_view b = deck.files.at(parent->second.file).bytes;
    const auto block = include_block(b, parent->second.include);
    if (!block)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "an include shares a line with other text"));
    p = {parent->second.file, block->begin, true, p.passed + count_before(outline, at, OutlineKind::section, &p.file)};
  }
  return p;
}

/// The outline's `n`th section, or why there is none.
[[nodiscard]] std::expected<const OutlineEntry*, std::string> section_entry(const Deck& deck, const Outline& outline,
                                                                            std::size_t n)
{
  const std::vector<const OutlineEntry*> sections = entries_of(outline, OutlineKind::section);
  if (n >= sections.size() || sections[n]->file == nullptr)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such section"));
  require_read_from(deck, *sections[n]);
  return sections[n];
}

} // namespace deck::beamer::sections_detail

export namespace deck::beamer
{

/// A new section (`level` 1) or subsection (2) titled `title` before frame
/// `frame` (from 0, in presentation order), where the top of this file
/// says.
[[nodiscard]] std::expected<SectionEdit, std::string>
insert_section(const Deck& deck, const Outline& outline, std::size_t frame, int level, std::string_view title)
{
  using namespace sections_detail;
  if (level != 1 && level != 2)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a section or a subsection only"));
  if (title.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a section needs a title"));
  if (auto bad = commands_detail::argument_problem(title))
    return std::unexpected(*bad);
  const std::vector<const OutlineEntry*> frames = entries_of(outline, OutlineKind::frame);
  if (frame >= frames.size() || frames[frame]->file == nullptr)
    return std::unexpected(counted(QT_TRANSLATE_N_NOOP("Messages", "the deck has %n frame(s)"), frames.size()));
  const OutlineEntry& e = *frames[frame];
  require_read_from(deck, e);
  const std::size_t at = index_of(outline, e);
  const auto place = place_for(deck, outline, e, at, level);
  if (!place)
    return std::unexpected(place.error());
  auto r = line_before(deck.files.at(place->file).bytes, place->pos, level == 1 ? "section" : "subsection", title,
                       !place->climbed);
  if (!r)
    return std::unexpected(r.error());
  return SectionEdit{Change{{place->file, std::move(*r)}},
                     count_before(outline, at, OutlineKind::section) - place->passed};
}

/// Give section `section` (from 0, among the outline's sections) the
/// title `title`.
[[nodiscard]] DeckEdit rename_section(const Deck& deck, const Outline& outline, std::size_t section,
                                      std::string_view title)
{
  using namespace sections_detail;
  const auto found = section_entry(deck, outline, section);
  if (!found)
    return std::unexpected(found.error());
  const OutlineEntry& e = **found;
  if (!e.title)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "\\{} has no title"), e.command));
  if (title.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a section needs a title"));
  if (auto bad = commands_detail::argument_problem(title))
    return std::unexpected(*bad);
  const std::string_view b = e.bytes;
  const std::size_t index = sections_before(b, e.span.begin);
  std::vector<std::string> expected = section_commands(b);
  if (index >= expected.size())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such section"));
  expected[index] = std::format("{}{}{}", b.substr(e.span.begin, e.title->begin - e.span.begin), title,
                                b.substr(e.title->end, e.span.end - e.title->end));
  auto done = finish(b, {{*e.title, std::string{title}}},
                     [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                       if (auto bad = file_check(b, after, 0))
                         return bad;
                       if (section_commands(after) != expected)
                         return QT_TRANSLATE_NOOP("Messages", "the section would not be read with its new title");
                       return std::nullopt;
                     });
  return edits_detail::in_file(*e.file, std::move(done));
}

/// Take section `section` (from 0) out of the deck: its line alone, its
/// frames joining the section before.
[[nodiscard]] DeckEdit remove_section(const Deck& deck, const Outline& outline, std::size_t section)
{
  using namespace sections_detail;
  const auto found = section_entry(deck, outline, section);
  if (!found)
    return std::unexpected(found.error());
  const OutlineEntry& e = **found;
  const std::string_view b = e.bytes;
  const std::size_t index = sections_before(b, e.span.begin);
  std::vector<std::string> expected = section_commands(b);
  if (index >= expected.size())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no such section"));
  expected.erase(expected.begin() + static_cast<std::ptrdiff_t>(index));
  auto done = finish(b, {{removal(b, e.span), {}}},
                     [&](std::string_view after, std::span<const Splice>) -> std::optional<std::string> {
                       if (auto bad = file_check(b, after, 0))
                         return bad;
                       if (section_commands(after) != expected)
                         return QT_TRANSLATE_NOOP("Messages", "the section would not be removed cleanly");
                       return std::nullopt;
                     });
  return edits_detail::in_file(*e.file, std::move(done));
}

} // namespace deck::beamer
