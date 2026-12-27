// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Fuzzing the reader. Whatever the bytes, the tree must print the file back
// exactly, and an accepted edit must keep it readable and undo exactly.

import std;
import deck.core;
import deck.beamer;
import deck.test;

namespace
{

void require(bool ok, std::string_view what, std::string_view input)
{
  if (ok)
    return;
  std::println(std::cerr, "fuzz reader: {}\n  input: {}", what, deck::test::printable(input));
  std::abort();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
  const std::string s{reinterpret_cast<const char*>(data), size};
  require(deck::test::lossless(s, "fuzz"), "the tree or a view is not lossless", s);

  auto attempt = [&](const deck::beamer::EditResult& r, std::string_view what) {
    if (!r)
      return;
    const auto after = deck::apply(s, *r);
    require(after.has_value(), std::format("{}: the edit does not apply", what), s);
    require(deck::test::lossless(*after, what), std::format("{}: the edited file is not lossless", what), s);
    const auto back = deck::apply(*after, deck::invert(s, *r));
    require(back && *back == s, std::format("{}: undone, the file differs", what), s);
  };
  const deck::Node tree = deck::beamer::read(s);
  for (const deck::Node& region : tree.children)
  {
    if (region.kind != std::to_underlying(deck::beamer::RegionKind::frame))
      continue;
    const deck::FrameView f = deck::beamer::view(region, s);
    using deck::beamer::TitlePart;
    attempt(deck::beamer::set_title(s, f, TitlePart::title, "T"), "title");
    attempt(deck::beamer::set_option(s, deck::beamer::frame_options(f), "t", std::nullopt), "option");
    attempt(deck::beamer::duplicate_frame(s, f), "duplicate");
    for (const deck::Block& b : f.blocks)
    {
      if (b.kind == deck::BlockKind::list)
      {
        attempt(deck::beamer::insert_item(s, f, b, b.children.size(), "x"), "insert item");
        if (b.children.size() >= 2)
          attempt(deck::beamer::move_item(s, f, b, 0, b.children.size()), "move item");
      }
      if (b.overlay.present() && b.kind != deck::BlockKind::pause)
        attempt(deck::beamer::set_overlay(s, f, b, std::nullopt), "remove overlay");
    }
  }

  // A whole deck with these bytes as its root. Each file it includes is a
  // small frame, not these bytes again, which would make each run take
  // seconds.
  const deck::beamer::Reader read = [&](const std::filesystem::path& p) -> std::optional<std::string> {
    if (p == "/deck/talk.tex")
      return s;
    if (p.native().size() > 200)
      return std::nullopt;
    return std::string{"\\begin{frame}{Included}\n  \\begin{itemize}\\item<2-> x\\end{itemize}\n\\end{frame}\n"};
  };
  const deck::beamer::Deck d = deck::beamer::load("/deck/talk.tex", read);
  const deck::beamer::Outline o = deck::beamer::outline(d);
  (void)o;
  (void)deck::beamer::engine_needed(d, read);
  (void)deck::beamer::program_comment(s);
  return 0;
}
