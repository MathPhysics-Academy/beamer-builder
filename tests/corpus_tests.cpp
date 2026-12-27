// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The sample deck, read from disk: round trip, every prefix, one edit, the
// outline, and the reader's slide counts against what TeX produced.
//
// Usage: deck_corpus_tests <tests/corpus>

import std;
import deck.core;
import deck.beamer;
import deck.test;

namespace fs = std::filesystem;
using deck::Node;
using deck::beamer::RegionKind;
using deck::test::check;
using deck::test::count;
using deck::test::is;
using deck::test::lossless;

namespace
{

std::vector<std::string> lines_of(std::string_view textual)
{
  std::vector<std::string> out;
  for (const auto part : std::views::split(textual, '\n'))
    out.emplace_back(part.begin(), part.end());
  return out;
}

void test_files(const deck::beamer::Deck& loaded)
{
  check(loaded.files.size() == 14, std::format("root + 13 frame files, got {}", loaded.files.size()));
  check(loaded.missing.empty(), "no included file is missing");

  std::size_t frames = 0;
  for (const auto& [path, file] : loaded.files)
  {
    const std::string label = path.filename().string();
    const std::string& bytes = file.bytes;
    lossless(bytes, label);

    check(count(file.tree, RegionKind::opaque) == 0, label + ": nothing opaque");
    check(count(file.tree, RegionKind::prologue) == 1, label + ": one prologue");
    check(count(file.tree, RegionKind::epilogue) == 1, label + ": one epilogue");
    const std::size_t here = count(file.tree, RegionKind::frame);
    frames += here;
    check(here == (path == loaded.root ? 0u : 1u), label + ": frame count");

    // Every prefix of every real file: a file cut off anywhere.
    for (std::size_t len = 0; len < bytes.size(); ++len)
      if (!lossless(std::string_view{bytes}.substr(0, len), std::format("{} cut at {}", label, len)))
        break;
  }
  check(frames == 13, std::format("13 frames in the deck, got {}", frames));
}

/// Change one word in one frame; nothing else moves.
void test_edit(const deck::beamer::Deck& loaded, const fs::path& sample)
{
  const fs::path f2 = (sample / "frame2" / "frame-2.tex").lexically_normal();
  const auto it = loaded.files.find(f2);
  check(it != loaded.files.end(), "frame-2.tex was reached from the root");
  if (it == loaded.files.end())
    return;

  const std::string& before = it->second.bytes;
  const Node& tree = it->second.tree;
  const std::size_t at = before.find("monumental");
  check(at != std::string::npos, "frame 2 has the word to edit");
  if (at == std::string::npos)
    return;

  const deck::Span range{at, at + 10};
  const std::array edit{deck::Splice{range, "large"}};
  const auto after = deck::apply(before, edit);
  check(after.has_value(), "splice applies");
  if (!after)
    return;

  check(std::string_view{*after}.substr(0, range.begin) == std::string_view{before}.substr(0, range.begin),
        "bytes before the edit unchanged");
  check(std::string_view{*after}.substr(range.begin + 5) == std::string_view{before}.substr(range.end),
        "bytes after the edit unchanged");

  const Node again = deck::beamer::read(*after);
  lossless(*after, "frame-2 edited");
  check(again.children.size() == tree.children.size(), "same regions after the edit");
  for (std::size_t i = 0; i < std::min(again.children.size(), tree.children.size()); ++i)
  {
    const Node& a = tree.children[i];
    const Node& b = again.children[i];
    check(a.kind == b.kind, "region kinds unchanged");
    const bool edited = a.span.begin <= range.begin && range.end <= a.span.end;
    if (!edited)
    {
      check(deck::text(a.span, before) == deck::text(b.span, *after), "untouched region has identical bytes");
      continue;
    }
    check(is(a, RegionKind::frame), "the edit landed in the frame");
    // The view after the edit says the same thing with one item reworded.
    const deck::FrameView va = deck::beamer::view(a, before);
    const deck::FrameView vb = deck::beamer::view(b, *after);
    check(va.slides == vb.slides, "same slide count after the edit");
    const bool same_shape =
      vb.blocks.size() == 2 && vb.blocks[1].kind == deck::BlockKind::list && vb.blocks[1].children.size() == 2;
    check(same_shape, "same blocks after the edit");
    if (same_shape)
      check(deck::text(vb.blocks[1].children[0].content, *after).starts_with("This is a large task"),
            "the first item now reads differently");
  }
}

/// Each written frame's slide count, from TeX's `slides.txt`. In `order`,
/// 'f' marks a written frame and 'h' one a section hook made.
std::vector<int> measured_slides(const fs::path& expected, std::string* order = nullptr)
{
  std::vector<int> truth;
  for (const std::string& line : lines_of(deck::test::read_file(expected / "slides.txt")))
  {
    if (line.empty() || line.starts_with('#'))
      continue;
    if (line.starts_with("hook "))
    {
      if (order != nullptr)
        *order += 'h';
      continue;
    }
    if (order != nullptr)
      *order += 'f';
    int n = 0;
    std::from_chars(line.data(), line.data() + line.size(), n);
    truth.push_back(n);
  }
  return truth;
}

/// The reader's slide count for every frame against TeX's, and the frames
/// section hooks make where TeX made them.
void test_slides(const deck::beamer::Outline& o, const fs::path& expected, std::string_view label)
{
  std::string tex_order;
  const std::vector<int> truth = measured_slides(expected, &tex_order);
  std::vector<int> counted;
  std::string read_order;
  for (const deck::beamer::OutlineEntry& e : o.entries)
  {
    if (e.kind == deck::beamer::OutlineKind::frame)
    {
      counted.push_back(e.view.slides.value_or(-1));
      read_order += 'f';
    }
    if (e.kind == deck::beamer::OutlineKind::generated)
      read_order += 'h';
  }
  check(read_order == tex_order, std::format("{}: frames written and made by hooks, in TeX's order: read {}, TeX {}",
                                             label, read_order, tex_order));
  check(counted == truth, std::format("{}: the reader counts the slides TeX produced", label));
  if (counted == truth)
    return;
  if (counted.size() != truth.size())
    std::println(std::cerr, "  {} frames read, {} measured", counted.size(), truth.size());
  for (std::size_t i = 0; i < std::min(counted.size(), truth.size()); ++i)
    if (counted[i] != truth[i])
      std::println(std::cerr, "  frame {}: counted {}, TeX made {}", i + 1, counted[i], truth[i]);
}

/// The rendered outline against `outline.txt`, line for line.
void test_rendered(const deck::beamer::Outline& o, const fs::path& base, const fs::path& expected,
                   std::string_view label)
{
  const std::string rendered = deck::beamer::render(o, base);
  const std::string wanted = deck::test::read_file(expected / "outline.txt");
  check(rendered == wanted, std::format("{}: outline text matches outline.txt", label));
  if (rendered == wanted)
    return;
  const auto got = lines_of(rendered);
  const auto want = lines_of(wanted);
  for (std::size_t i = 0; i < std::max(got.size(), want.size()); ++i)
  {
    const std::string_view g = i < got.size() ? std::string_view{got[i]} : "(missing)";
    const std::string_view w = i < want.size() ? std::string_view{want[i]} : "(missing)";
    if (g == w)
      continue;
    std::println(std::cerr, "  line {}:\n    got  {}\n    want {}", i + 1, g, w);
    break;
  }
}

void test_outline(const deck::beamer::Deck& loaded, const fs::path& expected)
{
  const deck::beamer::Outline o = deck::beamer::outline(loaded);

  check(o.title == "Introduction to Math/Physics Academy", "deck title");
  check(o.author == "Colin Ford", "deck author");
  check(o.document_class == "beamer", "document class");
  check(o.themes.size() == 1 && o.themes[0].name == "Copenhagen", "theme");
  check(o.frames == 13, "13 frames in the outline");

  check(measured_slides(expected).size() == 13, "13 measured slide counts");
  test_slides(o, expected, "sample deck");

  std::vector<std::string_view> titles;
  for (const deck::beamer::OutlineEntry& e : o.entries)
  {
    if (e.kind != deck::beamer::OutlineKind::frame)
      continue;
    titles.push_back(e.view.title ? deck::text(*e.view.title, e.bytes) : std::string_view{});
  }
  check(o.slides == 51, "51 slides in all");
  check(titles.size() == 13 && titles[0].empty() && titles[1] == "Call for a new curriculum" &&
          titles[12] == "Thank you",
        "frame titles in presentation order");

  std::size_t sections = 0;
  std::size_t subsections = 0;
  for (const deck::beamer::OutlineEntry& e : o.entries)
  {
    if (e.kind != deck::beamer::OutlineKind::section)
      continue;
    if (e.level == 1)
      ++sections;
    if (e.level == 2)
      ++subsections;
  }
  check(sections == 3 && subsections == 5, "3 sections and 5 subsections");

  test_rendered(o, loaded.root.parent_path(), expected, "sample deck");
}

} // namespace

int main(int argc, char** argv)
{
  if (argc != 2)
  {
    std::println(std::cerr, "usage: {} <tests/corpus>", argv[0]);
    return 2;
  }
  const fs::path corpus = argv[1];
  const fs::path sample = corpus / "sample-deck";
  const fs::path root = (sample / "all" / "all.tex").lexically_normal();
  check(fs::exists(root), "sample deck root exists");

  const deck::beamer::Reader reader = [](const fs::path& p) -> std::optional<std::string> {
    if (!fs::is_regular_file(p))
      return std::nullopt;
    return deck::test::read_file(p);
  };
  const deck::beamer::Deck loaded = deck::beamer::load(root, reader);

  test_files(loaded);
  test_edit(loaded, sample);
  test_outline(loaded, corpus / "sample-deck.expected");

  // One frame per way of writing an overlay, each count taken from TeX.
  const fs::path cases = (corpus / "overlay-cases" / "overlay-cases.tex").lexically_normal();
  const deck::beamer::Deck overlay_cases = deck::beamer::load(cases, reader);
  check(overlay_cases.files.size() == 1, "overlay cases: one file");
  for (const auto& [path, file] : overlay_cases.files)
    lossless(file.bytes, path.filename().string());
  const deck::beamer::Outline cases_outline = deck::beamer::outline(overlay_cases);
  test_slides(cases_outline, corpus / "overlay-cases.expected", "overlay cases");
  test_rendered(cases_outline, cases.parent_path(), corpus / "overlay-cases.expected", "overlay cases");

  // Frames made by \AtBeginSection and relatives, between the written ones.
  const fs::path hooked = (corpus / "section-hooks" / "section-hooks.tex").lexically_normal();
  const deck::beamer::Deck hooks_deck = deck::beamer::load(hooked, reader);
  for (const auto& [path, file] : hooks_deck.files)
    lossless(file.bytes, path.filename().string());
  const deck::beamer::Outline hooks_outline = deck::beamer::outline(hooks_deck);
  check(hooks_outline.frames == 5 && hooks_outline.generated == 5,
        std::format("section hooks: 5 written, 5 made; read {}, {}", hooks_outline.frames, hooks_outline.generated));
  test_slides(hooks_outline, corpus / "section-hooks.expected", "section hooks");
  test_rendered(hooks_outline, hooked.parent_path(), corpus / "section-hooks.expected", "section hooks");
  return deck::test::finish();
}
