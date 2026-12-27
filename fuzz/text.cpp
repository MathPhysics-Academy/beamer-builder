// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Fuzzing text from files the user chooses or the app keeps, from settings
// to the in-place editor's runs. The first byte picks the reader; the rest
// is its input.

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.session;
import deck.test;

namespace
{

void require(bool ok, std::string_view what, std::string_view input)
{
  if (ok)
    return;
  std::println(std::cerr, "fuzz text: {}\n  input: {}", what, deck::test::printable(input));
  std::abort();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
  if (size == 0)
    return 0;
  const std::string_view s{reinterpret_cast<const char*>(data) + 1, size - 1};
  switch (data[0] % 7)
  {
    case 0:
      // Settings read are in range and survive a round trip.
      if (const auto read = deck::engine::read_settings(s))
      {
        const std::string text = deck::engine::write_settings(*read);
        const auto again = deck::engine::read_settings(text);
        require(again.has_value(), "written settings do not read back", s);
        require(deck::engine::write_settings(*again) == text, "settings change when written and read again", s);
      }
      break;
    case 1:
      (void)deck::engine::read_preset(s);
      break;
    case 2:
      (void)deck::beamer::declared_options(s);
      break;
    case 3:
    {
      std::vector<std::string> lines;
      for (const auto part : std::views::split(s, '\n'))
        lines.emplace_back(part.begin(), part.end());
      (void)deck::beamer::look_from_lines(lines);
      break;
    }
    case 4:
      (void)deck::beamer::parse_overlay_spec(s);
      break;
    case 5:
      (void)deck::beamer::parse_path(s);
      break;
    case 6:
      // Text in the slide's editor comes back byte for byte when not touched.
      require(deck::session::write_runs(deck::session::read_runs(s)) == s, "runs do not give the text back", s);
      break;
  }
  return 0;
}
