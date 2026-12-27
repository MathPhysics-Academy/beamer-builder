// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Locating things on the page, checked against what PDFium reads from the
// truth build's PDF. Each word of the deck's own text, located at its center,
// must land on a source line holding it, and each block is drawn around its words.
//
// Usage: deck_locate_tests <tests/corpus>

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.test;

namespace fs = std::filesystem;
using namespace deck::beamer;
using deck::test::check;

namespace
{

struct Scratch
{
  fs::path dir;
  Scratch()
  {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    dir = fs::temp_directory_path() / std::format("deck-locate-tests-{}", stamp);
    fs::create_directories(dir);
  }
  ~Scratch()
  {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  Scratch(const Scratch&) = delete;
  Scratch& operator=(const Scratch&) = delete;
};

Deck load_deck(const fs::path& root)
{
  return load(root, [](const fs::path& p) -> std::optional<std::string> {
    if (!fs::is_regular_file(p))
      return std::nullopt;
    return deck::test::read_file(p);
  });
}

/// The word without punctuation around it; empty unless it is plain ASCII
/// letters, at least four of them.
std::string plain(std::string_view w)
{
  auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
  while (!w.empty() && !letter(w.front()))
    w.remove_prefix(1);
  while (!w.empty() && !letter(w.back()))
    w.remove_suffix(1);
  if (w.size() < 4 || !std::ranges::all_of(w, letter))
    return {};
  return std::string{w};
}

/// Lines (1-based) of the frame's source that hold `word`.
std::set<std::size_t> lines_with(const OutlineEntry& e, std::string_view word)
{
  std::set<std::size_t> out;
  const std::string_view frame = deck::text(e.span, e.bytes);
  std::size_t line = e.line;
  for (const auto part : std::views::split(frame, '\n'))
  {
    const std::string_view l{part.begin(), part.end()};
    if (l.find(word) != std::string_view::npos)
      out.insert(line);
    ++line;
  }
  return out;
}

struct Tally
{
  std::size_t tried{0};
  std::size_t right{0};
  std::size_t wrong{0};
  std::size_t none{0};
  std::size_t theme{0};
};


/// What a deck is expected to do beyond "every word on its line".
struct Expect
{
  /// Words known to be located elsewhere, by file name and word, with why.
  std::vector<std::tuple<std::string, std::string, std::string>> misses;
  /// The theme draws only above `body_top` and below `body_bottom` (points
  /// from the top); none when the deck's theme draws no bars.
  std::optional<std::pair<double, double>> body;
  /// Also check the degrade rule (costs a build).
  bool check_degrade{false};
};

using Areas = std::vector<deck::compile::Area>;

void test_words(const deck::compile::Locator& l, const Outline& o, const deck::pdf::Document& pdf, const Expect& expect,
                std::string_view label)
{
  std::vector<const OutlineEntry*> frames;
  for (const OutlineEntry& e : o.entries)
    if (e.kind == OutlineKind::frame)
      frames.push_back(&e);
  Tally t;
  std::size_t in_block = 0;
  std::size_t out_of_block = 0;
  std::map<std::pair<std::size_t, BlockPath>, Areas> drawn;
  for (std::size_t f = 0; f < l.built.nav.size() && f < frames.size(); ++f)
  {
    const OutlineEntry& e = *frames[f];
    for (int page = l.built.nav[f].first; page <= l.built.nav[f].last; ++page)
    {
      const deck::pdf::Size size = pdf.size(page - 1);
      for (const deck::pdf::Word& w : deck::pdf::words(pdf.chars(page - 1)))
      {
        const std::string word = plain(w.text);
        if (word.empty())
          continue;
        // Characters PDFium places off the page are hidden by an overlay.
        if (w.box.left < 0 || w.box.top < 0 || w.box.right > size.width || w.box.bottom > size.height)
          continue;
        auto expected = lines_with(e, word);
        if (expected.empty())
          continue; // the theme's text, not the frame's
        // A frame the locator cannot make fragile is located to its
        // \end{frame} line, as TeX reports it.
        const bool fragile =
          e.view.options_span && deck::text(*e.view.options_span, e.bytes).find("fragile") != std::string_view::npos;
        if (!fragile && !deck::compile::can_be_fragile(e.view, e.bytes))
          expected = {e.line + static_cast<std::size_t>(std::ranges::count(deck::text(e.span, e.bytes), '\n'))};
        ++t.tried;
        const double x = (w.box.left + w.box.right) / 2;
        const double y = (w.box.top + w.box.bottom) / 2;
        const auto at = deck::compile::locate(l, o, page, x, y, w.text);
        if (!at)
        {
          ++t.none;
          std::println(std::cerr, "  {} page {}: `{}` at ({:.1f}, {:.1f}): nothing", label, page, word, x, y);
          continue;
        }
        if (at->theme)
        {
          ++t.theme;
          check(at->frame == f + 1, std::format("{} page {}: theme text `{}` in its frame", label, page, word));
          if (expect.body)
            check(y < expect.body->first || y > expect.body->second,
                  std::format("{} page {}: `{}` at ({:.1f}, {:.1f}) is in the body, "
                              "not the theme's",
                              label, page, word, x, y));
          continue;
        }
        const bool known = std::ranges::any_of(expect.misses, [&](const auto& m) {
          return std::get<0>(m) == e.file->filename().string() && std::get<1>(m) == word;
        });
        if (at->file == *e.file && expected.contains(at->line))
        {
          ++t.right;
        }
        else if (known)
        {
          ++t.wrong;
        }
        else
        {
          ++t.wrong;
          check(false, std::format("{} page {}: `{}` located at {}:{}, expected {}", label, page, word,
                                   at->file.filename().string(), at->line, *expected.begin()));
        }
        // The block it was located to is drawn around it.
        if (at->block.empty() || !at->frame)
          continue;
        auto& areas = drawn[{*at->frame, at->block}];
        if (areas.empty())
          if (const deck::Block* b = find_block(e.view, at->block))
            areas = deck::compile::drawn(l, o, *at->frame, *b);
        const bool inside = std::ranges::any_of(areas, [&](const deck::compile::Area& a) {
          return a.page == page && a.left - 0.5 <= x && x <= a.right + 0.5 && a.top - 0.5 <= y && y <= a.bottom + 0.5;
        });
        if (inside)
        {
          ++in_block;
        }
        else
        {
          ++out_of_block;
          std::string where;
          for (const deck::compile::Area& a : areas)
            where += std::format(" [p{} {:.0f},{:.0f}-{:.0f},{:.0f}]", a.page, a.left, a.top, a.right, a.bottom);
          std::println(std::cerr, "  {} page {}: `{}` at ({:.1f}, {:.1f}) outside its block's area:{}", label, page,
                       word, x, y, where.empty() ? " none" : where);
        }
      }
    }
  }
  std::println("{}: {} words; {} on their line, {} elsewhere, {} the theme's, {} not found; "
               "{} inside their block's drawn area, {} outside",
               label, t.tried, t.right, t.wrong, t.theme, t.none, in_block, out_of_block);
  check(t.tried > 0, std::format("{}: words to locate", label));
  check(t.none == 0, std::format("{}: every word found", label));
  check(out_of_block == 0, std::format("{}: every word inside its block's area", label));
}

/// The locator build must look exactly like the truth build: it is only
/// for locating, and its answers are only right if nothing moved.
void test_pixels(const deck::pdf::Document& truth, const deck::pdf::Document& locator, std::string_view label)
{
  check(truth.pages() == locator.pages(), std::format("{}: same pages", label));
  std::size_t differing_pages = 0;
  for (int i = 0; i < std::min(truth.pages(), locator.pages()); ++i)
  {
    const deck::pdf::Image a = truth.render(i, 600);
    const deck::pdf::Image b = locator.render(i, 600);
    if (a.width == b.width && a.height == b.height && a.pixels == b.pixels)
      continue;
    ++differing_pages;
    std::println(std::cerr, "  {}: page {} differs", label, i + 1);
  }
  check(differing_pages == 0, std::format("{}: the locator build is pixel for pixel the truth build ({} "
                                          "pages differ)",
                                          label, differing_pages));
}

void test_deck(const fs::path& root, const fs::path& folder, const Expect& expect, std::string_view label)
{
  const Deck d = load_deck(root);
  const Outline o = outline(d);
  deck::compile::Options opt;
  opt.folder = folder;
  const auto truth = deck::compile::build(d, o, {}, opt);
  check(truth.has_value() && truth->run.pdf.has_value(), std::format("{}: truth build", label));
  if (!truth || !truth->run.pdf)
    return;
  const auto l = deck::compile::build_locator(d, o, *truth, opt);
  check(l.has_value() && l->unusable.empty(),
        std::format("{}: locator build usable: {}", label, l ? l->unusable : l.error()));
  if (!l || !l->unusable.empty())
    return;
  const auto pdf = deck::pdf::Document::open(*truth->run.pdf);
  const auto locator_pdf = deck::pdf::Document::open(*l->built.run.pdf);
  check(pdf.has_value() && locator_pdf.has_value(), std::format("{}: PDFium opens both PDFs", label));
  if (!pdf || !locator_pdf)
    return;
  check(pdf->pages() == truth->log.pages, std::format("{}: page counts agree", label));
  test_pixels(*pdf, *locator_pdf, label);
  test_words(*l, o, *pdf, expect, label);

  // The degrade rule: a locator build whose pages differ from the
  // truth build's is not used. Pretend the truth build made one more.
  if (expect.check_degrade)
  {
    deck::compile::Built other = *truth;
    other.log.pages += 1;
    const auto stale = deck::compile::build_locator(d, o, other, opt);
    check(stale.has_value() && !stale->unusable.empty() && !deck::compile::locate(*stale, o, 1, 30, 100),
          std::format("{}: a locator whose pages differ answers nothing", label));
  }
}

/// A deck whose theme adds a title page and section pages, with one frame in
/// a group and one split by `allowframebreaks`. TeX typesets 8 frames from the
/// deck's 4, and SyncTeX still matches each written frame to its pages.
void test_theme_frames(const fs::path& corpus, const fs::path& folder)
{
  using deck::beamer::FramePages;
  const Deck d = load_deck(corpus / "theme-frames" / "theme-frames.tex");
  const Outline o = outline(d);
  check(o.frames == 4, std::format("the reader finds the 4 written frames: {}", o.frames));
  deck::compile::Options opt;
  opt.folder = folder;
  const auto truth = deck::compile::build(d, o, {}, opt);
  check(truth.has_value() && truth->run.pdf.has_value() && truth->log.pages == 8,
        std::format("theme frames: 8 pages: {}", truth ? truth->log.pages : -1));
  if (!truth)
    return;
  check(truth->tex_nav.size() == 8, std::format("TeX typesets 8 frames: {}", truth->tex_nav.size()));
  check(truth->nav == std::vector<FramePages>{{2, 2}, {4, 4}, {5, 6}, {8, 8}},
        "each written frame has its pages; the one in parts, both");
  check(truth->other_nav == std::vector<FramePages>{{1, 1}, {3, 3}, {7, 7}},
        "the title page and the section pages are the theme's");
  const auto l = deck::compile::build_locator(d, o, *truth, opt);
  check(l && l->unusable.empty() && l->built.nav == truth->nav,
        std::format("the locator build is usable, with the same frames: {}", l ? l->unusable : l.error()));
  if (!l || !l->unusable.empty())
    return;
  // A word of the grouped frame, on page 4, belongs to that frame.
  bool found = false;
  for (const deck::beamer::SyncRecord& r : std::ranges::find(l->sync.pages, 4, &SyncPage::number)->records)
  {
    const auto p = deck::compile::source_line(*l, o, 4, r);
    if (p && p->line == 19)
      found = p->frame == std::optional<std::size_t>{2};
  }
  check(found, "a line of the grouped frame is located in it");
}

/// A frame of two columns, each drawn where it is. TeX reads the row holding
/// both mostly at the glue where the second column starts, which could stretch
/// the second across the whole row.
void test_columns(const fs::path& corpus, const fs::path& folder)
{
  const Deck d = load_deck(corpus / "columns" / "columns.tex");
  const Outline o = outline(d);
  deck::compile::Options opt;
  opt.folder = folder;
  const auto truth = deck::compile::build(d, o, {}, opt);
  check(truth.has_value() && truth->run.pdf.has_value(), "columns: truth build");
  if (!truth || !truth->run.pdf)
    return;
  const auto l = deck::compile::build_locator(d, o, *truth, opt);
  check(l && l->unusable.empty(), std::format("columns: the locator build is usable: {}", l ? l->unusable : l.error()));
  if (!l || !l->unusable.empty())
    return;
  const OutlineEntry* frame = nullptr;
  for (const OutlineEntry& e : o.entries)
    if (e.kind == OutlineKind::frame)
      frame = &e;
  check(frame != nullptr && frame->view.blocks.size() == 1 && frame->view.blocks[0].children.size() == 2,
        "columns: one block of two columns");
  if (frame == nullptr || frame->view.blocks.size() != 1 || frame->view.blocks[0].children.size() != 2)
    return;
  const deck::Block& row = frame->view.blocks[0];
  const Areas all = deck::compile::drawn(*l, o, 1, row);
  const Areas left = deck::compile::drawn(*l, o, 1, row.children[0]);
  const Areas right = deck::compile::drawn(*l, o, 1, row.children[1]);
  check(all.size() == 1 && left.size() == 1 && right.size() == 1,
        std::format("columns: the row and each column drawn once: {} {} {}", all.size(), left.size(), right.size()));
  if (all.size() != 1 || left.size() != 1 || right.size() != 1)
    return;
  check(right[0].left >= left[0].right,
        std::format("columns: the second column is right of the first: it starts at {:.1f}, the first "
                    "ends at {:.1f}",
                    right[0].left, left[0].right));
  check(all[0].left <= left[0].left + 0.5 && all[0].right >= right[0].right - 0.5,
        std::format("columns: the row takes in both: {:.1f}–{:.1f}", all[0].left, all[0].right));
}

} // namespace

int main(int argc, char** argv)
{
  if (argc != 2)
  {
    std::println(std::cerr, "usage: {} <tests/corpus>", argv[0]);
    return 2;
  }
  const fs::path corpus = fs::absolute(argv[1]).lexically_normal();
  const Scratch scratch;

  Expect sample;
  // "…two operations:" ends line 46 and its paragraph runs on into the
  // \uncover of line 47; the space after it is read with that line.
  sample.misses.emplace_back("frame-4.tex", "operations", "last word of a line whose paragraph runs into a wrapper");
  sample.body = {70.0, 255.0}; // Copenhagen: navigation and title above, footer below
  test_deck(corpus / "sample-deck" / "all" / "all.tex", scratch.dir / "sample", sample, "sample deck");
  Expect overlays;
  overlays.check_degrade = true;
  test_deck(corpus / "overlay-cases" / "overlay-cases.tex", scratch.dir / "overlays", overlays, "overlay cases");
  test_theme_frames(corpus, scratch.dir / "theme-frames");
  test_columns(corpus, scratch.dir / "columns");
  return deck::test::finish();
}
