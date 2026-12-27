// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Round trips of the Format sidebar's settings (deck.beamer:format). Every
// value of every setting in the samples is set, read back, and undone to the
// original bytes exactly.
//
// At the end, the catalog's Edit entries no setting reaches are listed as a
// coverage report.

import std;
import deck.core;
import deck.beamer;
import deck.test;

namespace fs = std::filesystem;
using deck::beamer::Setting;
using deck::beamer::Target;
using deck::test::check;

namespace
{

const fs::path root = "/decks/talk.tex";

/// A one-file deck read from `bytes`, with frame 1 selected and the block at
/// `path` in it, if any.
struct Sample
{
  deck::beamer::Deck deck;
  deck::beamer::Outline outline;
  const deck::beamer::OutlineEntry* frame{nullptr};
  deck::beamer::Selected at;

  Sample(const std::string& bytes, const deck::beamer::BlockPath& path)
    : deck{deck::beamer::load(root,
                              [&](const fs::path& p) -> std::optional<std::string> {
                                if (p == root)
                                  return bytes;
                                return std::nullopt;
                              })},
      outline{deck::beamer::outline(deck)}
  {
    for (const auto& e : outline.entries)
      if (e.kind == deck::beamer::OutlineKind::frame && frame == nullptr)
        frame = &e;
    const auto& file = deck.files.at(root);
    at.root_bytes = file.bytes;
    at.root_tree = &file.tree;
    if (frame == nullptr)
      return;
    at.frame_bytes = frame->bytes;
    at.frame = &frame->view;
    std::span<const deck::Block> level = frame->view.blocks;
    for (const std::size_t i : path)
    {
      if (i >= level.size())
        return;
      at.siblings = level;
      at.block = &level[i];
      level = at.block->children;
    }
  }
  Sample(const Sample&) = delete;
  Sample& operator=(const Sample&) = delete;
};

[[nodiscard]] std::string with_frame(std::string_view frame, std::string_view class_options = "")
{
  return std::format("\\documentclass{}{{beamer}}\n\\begin{{document}}\n{}\n\\end{{document}}\n", class_options, frame);
}

/// The same setting in another reading.
[[nodiscard]] const Setting* same(std::span<const Setting> in, const Setting& s)
{
  for (const Setting& t : in)
    if (t.entry == s.entry && t.key == s.key && t.target == s.target)
      return &t;
  return nullptr;
}

/// The values to try on a setting.
[[nodiscard]] std::vector<std::string> values_for(const Setting& s)
{
  switch (s.control)
  {
    case deck::beamer::Control::toggle:
      return {""};
    case deck::beamer::Control::choice:
    {
      std::vector<std::string> out;
      for (const std::string& c : s.choices)
        if (!s.required || c != s.value)
          out.push_back(c);
      if (s.flag_ok)
        out.emplace_back();
      return out;
    }
    case deck::beamer::Control::number:
      return s.flag_ok ? std::vector<std::string>{"", "3"} : std::vector<std::string>{"3"};
    case deck::beamer::Control::length:
      return {"2cm", "0.5\\textwidth"};
    case deck::beamer::Control::text:
      return {"Hello, world", "x=y"};
    case deck::beamer::Control::slides:
      return {"2-", "1,3"};
    default:
      return {};
  }
}

/// `bytes` with an edit's splices applied.
[[nodiscard]] std::optional<std::string> applied(std::string_view bytes, const deck::beamer::EditResult& edit)
{
  if (!edit)
    return std::nullopt;
  auto out = deck::apply(bytes, *edit);
  if (!out)
    return std::nullopt;
  return std::move(*out);
}

std::set<std::string_view> reached;

/// Every setting of a sample, every value: set, read back, undo exactly.
void round_trip(const std::string& bytes, const deck::beamer::BlockPath& path, std::string_view label)
{
  const Sample before{bytes, path};
  check(before.frame != nullptr, std::format("{}: read", label));
  for (const Setting& s : deck::beamer::settings(before.at))
  {
    if (s.source_only)
      continue;
    reached.insert(s.entry->id);
    const std::string name = std::format("{}: {} {}", label, s.entry->id, s.key);
    for (const std::string& v : values_for(s))
    {
      const auto set = applied(bytes, deck::beamer::change(before.at, s, v));
      check(set.has_value(), std::format("{} = '{}': made", name, v));
      if (!set)
        continue;
      const Sample after{*set, path};
      const auto read = deck::beamer::settings(after.at);
      const Setting* t = same(read, s);
      check(
        t != nullptr && t->set && t->value == v,
        std::format("{} = '{}': read back as '{}'", name, v, t != nullptr ? (t->set ? t->value : "not set") : "gone"));
      if (t == nullptr)
        continue;
      // Back: unset what was not set, or set the original value again.
      const auto back = applied(
        *set, deck::beamer::change(after.at, *t, s.set ? std::optional<std::string_view>{s.value} : std::nullopt));
      check(back == bytes, std::format("{} = '{}': undone to the original bytes{}", name, v,
                                       back ? std::format(":\n{}", *back) : std::string{" (refused)"}));
    }
  }
}

void test_round_trips()
{
  // A frame with nothing: every option added and taken away again.
  round_trip(with_frame("\\begin{frame}\n  Text.\n\\end{frame}"), {}, "bare frame");
  // Options and a title already there: changed in place and restored.
  round_trip(with_frame("\\begin{frame}[t, shrink=5, label=intro]{A title}{Sub}\n  Text.\n"
                        "\\end{frame}",
                        "[11pt, aspectratio=169, handout]"),
             {}, "frame with options");
  round_trip(with_frame("\\begin{frame}\n  \\frametitle{Command title}\n  Text.\n\\end{frame}"), {},
             "title as a command");
  // A transition, its length (written first) and a note, already there.
  round_trip(with_frame("\\begin{frame}{T}\n  \\transduration{2}\n  \\transfade\n  Text.\n"
                        "  \\note{Say this.}\n\\end{frame}"),
             {}, "transition and note");
  // A frame on one line: added commands go inside it, and leave cleanly.
  round_trip(with_frame("\\begin{frame}{One line}x\\end{frame}"), {}, "one-line frame");
  // Title data already there, with an optional short form.
  round_trip("\\documentclass{beamer}\n\\title[Short]{Long title}\n\\author{Someone}\n"
             "\\begin{document}\n\\begin{frame}\n  Text.\n\\end{frame}\n\\end{document}\n",
             {}, "title data");
  // Blocks.
  round_trip(with_frame("\\begin{frame}\n  \\includegraphics{pic}\n\\end{frame}"), {0}, "image");
  round_trip(with_frame("\\begin{frame}\n  \\includegraphics[width=3cm,angle=90]{pic}\n"
                        "\\end{frame}"),
             {0}, "image with options");
  round_trip(with_frame("\\begin{frame}\n  \\begin{columns}\n    \\begin{column}{0.5\\textwidth}"
                        "\n      A\n    \\end{column}\n  \\end{columns}\n\\end{frame}"),
             {0}, "columns");
  round_trip(with_frame("\\begin{frame}\n  \\begin{itemize}\n    \\item One\n    \\item<2-> Two\n"
                        "  \\end{itemize}\n\\end{frame}"),
             {0, 0}, "item");
  round_trip(with_frame("\\begin{frame}\n  \\begin{itemize}\n    \\item One\n  \\end{itemize}\n"
                        "\\end{frame}"),
             {0}, "list");
  round_trip(with_frame("\\begin{frame}\n  \\begin{block}{Note}\n    Inside.\n  \\end{block}\n"
                        "\\end{frame}"),
             {0}, "block");
  round_trip(with_frame("\\begin{frame}\n  \\begin{theorem}\n    True.\n  \\end{theorem}\n"
                        "\\end{frame}"),
             {0}, "theorem");
  round_trip(with_frame("\\begin{frame}\n  \\begin{equation}\n    x = 1\n  \\end{equation}\n"
                        "\\end{frame}"),
             {0}, "equation");
  round_trip(with_frame("\\begin{frame}\n  \\begin{align}\n    x &= 1\n  \\end{align}\n"
                        "\\end{frame}"),
             {0}, "align");
}

void test_states()
{
  const Sample s{with_frame("\\begin{frame}[plain, fragile=singleslide]\n"
                            "  \\begin{itemize}[<+->]\n    \\item One\n  \\end{itemize}\n"
                            "\\end{frame}",
                            "[t]"),
                 {0, 0}};
  const auto all = deck::beamer::settings(s.at);
  auto find = [&](std::string_view id, std::string_view key) -> const Setting* {
    for (const Setting& x : all)
      if (x.entry->id == id && x.key == key)
        return &x;
    return nullptr;
  };
  check(!all.empty() && all.front().target == Target::block && all.back().target == Target::deck,
        "most specific first: block, frame, deck");
  const Setting* plain = find("frame.option.plain", "plain");
  const Setting* squeeze = find("frame.option.squeeze", "squeeze");
  check(plain && plain->set && squeeze && !squeeze->set, "a flag set, another not set");
  const Setting* fragile = find("frame.option.fragile", "fragile");
  check(fragile && fragile->set && fragile->value == "singleslide", "a key with its value");
  const Setting* title = find("frame.title", "frametitle");
  check(title && !title->set, "no title: not set, not empty");
  const Setting* align = find("deck.align", "");
  check(align && align->set && align->value == "t", "a class option among alternatives");
  const Setting* appears = find("overlay.wrapper", "");
  check(appears && appears->source_only && appears->value == "1-",
        "an item's slides from the list's default: shown, edited in the source");
  const Setting* angle = nullptr;
  const Sample image{with_frame("\\begin{frame}\n  \\includegraphics[angle=90]{pic}\n"
                                "\\end{frame}"),
                     {0}};
  const auto image_settings = deck::beamer::settings(image.at);
  for (const Setting& x : image_settings)
    if (x.entry->id == "image.angle")
      angle = &x;
  check(angle != nullptr && angle->source_only && angle->value == "90", "a Show entry is shown, not edited");
  // Refusals.
  if (title)
  {
    check(!deck::beamer::change(s.at, *title, "").has_value(), "an empty title is refused");
  }
  // \transduration is a length, not the transition, even when written first.
  {
    const Sample t{with_frame("\\begin{frame}\n  \\transduration{2}\n  \\transfade\n"
                              "  \\note{One}\n  \\note{Two}\n\\end{frame}"),
                   {}};
    const auto read = deck::beamer::settings(t.at);
    auto get = [&](std::string_view id) -> const Setting* {
      for (const Setting& x : read)
        if (x.entry->id == id)
          return &x;
      return nullptr;
    };
    const Setting* effect = get("frame.transition");
    const Setting* length = get("frame.transition.duration");
    const Setting* note = get("frame.note");
    check(effect && effect->value == "transfade" && length && length->value == "2",
          "the effect and its length read apart");
    check(note && note->source_only, "two notes: edited in the source");
  }
  // A frame option that may stand alone is written alone.
  const Setting* shrink = find("frame.option.shrink", "shrink");
  check(shrink && shrink->flag_ok, "shrink may be written alone");
  if (shrink)
  {
    const auto alone = applied(s.at.frame_bytes, deck::beamer::change(s.at, *shrink, ""));
    check(alone && alone->contains("[plain, fragile=singleslide, shrink]"), "set with no value: the bare key");
  }
  const Setting* label = find("frame.option.label", "label");
  check(label && !deck::beamer::change(s.at, *label, "").has_value(),
        "a key that needs a value is refused without one");
}

} // namespace

int main()
{
  test_round_trips();
  test_states();

  // The coverage report: Edit entries the sidebar does not reach yet.
  std::vector<std::string_view> missing;
  std::size_t edit = 0;
  for (const deck::beamer::Entry& e : deck::beamer::catalog())
  {
    if (e.level != deck::beamer::Level::edit)
      continue;
    ++edit;
    if (!reached.contains(e.id))
      missing.push_back(e.id);
  }
  std::println("Format sidebar: {} of {} Edit entries reached; not yet:", edit - missing.size(), edit);
  for (const std::string_view id : missing)
    std::println("  {}", id);
  return deck::test::finish();
}
