// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.core:history
//
// Undo and redo for changes made of splices. A change may touch several files,
// for example moving a frame from one file to another; it is applied to all of
// them or to none.
//
// Nothing here reads or writes a file. The caller holds the files' bytes.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.core:history;

import std;
import :source;
import :diagnose;

export namespace deck
{

/// Which side of an insertion a position lands on when it is mapped.
enum class Bias : std::uint8_t
{
  before, // stays in front of text inserted at the same place
  after,  // moves past it
};

/// Where byte `pos` of the old text is in the text after `splices` (in
/// order, not overlapping) are applied. A position inside a replaced range
/// goes to the start of the replacement (`before`) or its end (`after`).
[[nodiscard]] std::size_t map_position(std::size_t pos, std::span<const Splice> splices, Bias bias)
{
  std::ptrdiff_t delta = 0;
  std::size_t previous_end = 0;
  for (const Splice& s : splices)
  {
    const std::size_t b = s.range.begin;
    const std::size_t e = s.range.end;
    require(b <= e && b >= previous_end, "splices are in order and do not overlap");
    previous_end = e;
    const bool insertion = b == e;
    if (pos < b || (pos == b && insertion && bias == Bias::before))
      break;
    if (pos < e || (pos == e && insertion))
    {
      const std::size_t start = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(b) + delta);
      return bias == Bias::before ? start : start + s.text.size();
    }
    delta += static_cast<std::ptrdiff_t>(s.text.size()) - static_cast<std::ptrdiff_t>(e - b);
  }
  return static_cast<std::size_t>(static_cast<std::ptrdiff_t>(pos) + delta);
}

/// The splices that undo `splices` once they have been applied to
/// `before`. Applying the result to the new text gives `before` back.
[[nodiscard]] std::vector<Splice> invert(std::string_view before, std::span<const Splice> splices)
{
  std::vector<Splice> out;
  out.reserve(splices.size());
  std::ptrdiff_t delta = 0;
  std::size_t previous_end = 0;
  for (const Splice& s : splices)
  {
    require(s.range.begin <= s.range.end && s.range.end <= before.size() && s.range.begin >= previous_end,
            "splices to undo are in order and inside the text they changed");
    previous_end = s.range.end;
    const std::size_t start = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(s.range.begin) + delta);
    out.push_back(Splice{{start, start + s.text.size()}, std::string{text(s.range, before)}});
    delta += static_cast<std::ptrdiff_t>(s.text.size()) - static_cast<std::ptrdiff_t>(s.range.size());
  }
  return out;
}

/// The splices for one file.
struct FileChange
{
  std::filesystem::path file;
  std::vector<Splice> splices;
};

/// One step the user can undo: splices in one or more files.
using Change = std::vector<FileChange>;

/// The files a change applies to, by path, as bytes.
using Files = std::map<std::filesystem::path, std::string>;

/// Apply a change to `files`, all of it or none of it. Returns the change
/// that undoes it.
[[nodiscard]] std::expected<Change, std::string> apply(Files& files, const Change& change)
{
  std::vector<std::pair<std::string*, std::string>> results;
  Change undo;
  for (const FileChange& fc : change)
  {
    const auto it = files.find(fc.file);
    if (it == files.end())
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "{}: not open"), fc.file.string()));
    if (std::ranges::any_of(results, [&](const auto& r) { return r.first == &it->second; }))
      return std::unexpected(
        std::format(QT_TRANSLATE_NOOP("Messages", "{}: named twice in one change"), fc.file.string()));
    auto after = deck::apply(it->second, fc.splices);
    if (!after)
      return std::unexpected(std::format("{}: {}", fc.file.string(), after.error()));
    undo.push_back({fc.file, invert(it->second, fc.splices)});
    results.emplace_back(&it->second, std::move(*after));
  }
  for (auto& [target, bytes] : results)
    *target = std::move(bytes);
  return undo;
}

/// The undo and redo stacks.
class History
{
public:
  /// Apply a new change. Anything that could be redone is dropped.
  [[nodiscard]] std::expected<void, std::string> perform(Files& files, Change change)
  {
    auto undo = deck::apply(files, change);
    if (!undo)
      return std::unexpected(undo.error());
    done_.push_back({std::move(change), std::move(*undo)});
    undone_.clear();
    return {};
  }

  [[nodiscard]] bool can_undo() const { return !done_.empty(); }
  [[nodiscard]] bool can_redo() const { return !undone_.empty(); }

  /// Undo the latest change. False if there is none or it no longer
  /// applies (the files were changed some other way); it then stays where
  /// it was.
  bool undo(Files& files) { return replay(files, done_, undone_, &Step::backward); }

  bool redo(Files& files) { return replay(files, undone_, done_, &Step::forward); }

private:
  struct Step
  {
    Change forward;
    Change backward;
  };

  /// Apply the top step of `from` one `way`, and only if that worked move
  /// it to `to`.
  static bool replay(Files& files, std::vector<Step>& from, std::vector<Step>& to, Change Step::* way)
  {
    if (from.empty() || !deck::apply(files, from.back().*way))
      return false;
    to.push_back(std::move(from.back()));
    from.pop_back();
    return true;
  }
  std::vector<Step> done_;
  std::vector<Step> undone_;
};

} // namespace deck
