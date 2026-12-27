// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Random input built from the pieces most likely to confuse the reader.
// Whatever the bytes, the tree must tile the file, print back exactly, and
// every frame's view must be well formed.
//
// Usage: deck_random_tests [rounds]

import std;
import deck.core;
import deck.beamer;
import deck.test;

using deck::test::check;
using deck::test::lossless;

int main(int argc, char** argv)
{
  int rounds = 20000;
  if (argc == 2)
    std::from_chars(argv[1], argv[1] + std::strlen(argv[1]), rounds);

  constexpr std::array<std::string_view, 58> pieces{
    "\\begin{frame}", "\\end{frame}", "\\begin{document}", "\\end{document}", "\\begin{verbatim}", "\\end{verbatim}",
    "\\begin{lstlisting}", "\\end{lstlisting}", "\\verb|", "\\verb*", "\\begin", "\\end", "{", "}", "%", "\\%", "\\",
    "\n", "\r\n", " ", "frame", "\\input{x}", "\\import{a/}{b}", "|",
    // the third layer's vocabulary
    "\\item", "\\item<2->", "\\item[", "]", "[", "<", ">", "<2->", "<+->", "<3", "[<+->]", "\\uncover<2->{",
    "\\only<3>{", "\\onslide<2->", "\\pause", "\\pause[2]", "\\begin{itemize}", "\\end{itemize}", "\\begin{block}",
    "\\end{block}", "\\begin{columns}", "\\end{columns}", "\\begin{column}", "\\end{column}", "\\column{",
    "\\includegraphics", "\\frametitle{", "\\framesubtitle", "\\[", "\\]", "$", "\n\n", ",", "="};
  std::mt19937 rng{20261119};
  std::uniform_int_distribution<std::size_t> pick{0, pieces.size() + 3};
  std::uniform_int_distribution<int> byte{0, 255};
  std::uniform_int_distribution<int> length{0, 80};
  std::uniform_int_distribution<int> coin{0, 3};
  std::size_t accepted = 0;

  for (int round = 0; round < rounds; ++round)
  {
    std::string s;
    // Three rounds in four start inside a frame, so the third layer gets
    // something to read; the rest are free-form.
    const bool framed = coin(rng) != 0;
    if (framed)
      s += "\\begin{frame}";
    for (int k = length(rng); k > 0; --k)
    {
      const std::size_t p = pick(rng);
      if (p < pieces.size())
        s += pieces[p];
      else
        s += static_cast<char>(byte(rng)); // any byte, including NUL
    }
    if (framed)
      s += "\\end{frame}";
    if (!lossless(s, std::format("random round {}", round)))
    {
      std::println(std::cerr, "  input: {}", deck::test::printable(s));
      break;
    }

    // Edits on whatever frames were read. An edit may be refused; one that
    // is accepted must keep the file readable and undo exactly.
    bool ok = true;
    auto attempt = [&](const deck::beamer::EditResult& r, std::string_view what) {
      if (!r)
        return;
      ++accepted;
      const auto after = deck::apply(s, *r);
      const auto back = after ? deck::apply(*after, deck::invert(s, *r)) : std::expected<std::string, std::string>{};
      if (!after || !lossless(*after, what) || !back || *back != s)
      {
        check(false, std::format("random round {}: {}", round, what));
        std::println(std::cerr, "  input: {}", deck::test::printable(s));
        ok = false;
      }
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
      for (std::size_t k = 0; k < f.blocks.size(); ++k)
        if (!deck::beamer::keeps_its_place(f.blocks[k]))
        {
          attempt(deck::beamer::move_block(s, f, nullptr, k, f.blocks.size()), "move block");
          attempt(deck::beamer::move_block(s, f, nullptr, k, 0), "move block up");
          break;
        }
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
    if (!ok)
      break;
  }
  std::println("{} edits accepted on random input", accepted);
  return deck::test::finish();
}
