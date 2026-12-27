// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Fuzzing what we read back from TeX and its tools. The first byte picks
// the reader; the rest is its input. Nothing may crash or hang, and what is
// read must be consistent with the input.

import std;
import deck.beamer;
import deck.engine;
import deck.test;

namespace
{

void require(bool ok, std::string_view what, std::string_view input)
{
  if (ok)
    return;
  std::println(std::cerr, "fuzz results: {}\n  input: {}", what, deck::test::printable(input));
  std::abort();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
  if (size == 0)
    return 0;
  const std::string_view s{reinterpret_cast<const char*>(data) + 1, size - 1};
  switch (data[0] % 12)
  {
    case 0:
    {
      const deck::beamer::Log log = deck::beamer::read_log(s);
      for (const std::string& c : log.refused)
        require(s.contains(c), "a refused command that is not in the log", s);
      require(!log.refused_off_list || !log.refused.empty(), "off the list with nothing refused", s);
      require(log.pages >= 0, "a negative page count", s);
      break;
    }
    case 1:
      for (const deck::beamer::FramePages& f : deck::beamer::read_nav(s))
        require(f.first >= 0 && f.last >= 0, "negative pages", s);
      break;
    case 2:
      (void)deck::beamer::read_synctex(s);
      break;
    case 3:
      (void)deck::beamer::bibliography_messages("biber", s);
      (void)deck::beamer::bibliography_messages("bibtex", s);
      break;
    case 4:
      for (const std::string& f : deck::engine::detail::bcf_sources(s))
        require(s.contains(f), "a .bcf source not in the file", s);
      break;
    case 5:
    {
      // \bibdata{a,b} names two files.
      for (const std::string& f : deck::engine::detail::aux_bib(s).sources)
        require(!f.contains(','), "a .bib name holding a comma", s);
      break;
    }
    case 6:
      (void)deck::beamer::read_colour_probe(s);
      break;
    case 7:
      (void)deck::beamer::read_theme_probe(s);
      break;
    case 8:
      if (const auto e = deck::beamer::latexmkrc_engine(s))
        require(*e == "pdflatex" || *e == "xelatex" || *e == "lualatex", "latexmkrc: not an engine", s);
      break;
    case 9:
      (void)deck::beamer::program_comment(s);
      break;
    case 10:
      // The window offers to install this name, so it must never be a path
      // or anything a shell would read.
      if (const auto f = deck::engine::missing_file(s))
        require(!f->empty() && std::ranges::all_of(*f,
                                                   [](char c) {
                                                     return std::isalnum(static_cast<unsigned char>(c)) != 0 ||
                                                            c == '.' || c == '-' || c == '_' || c == '+';
                                                   }),
                "missing_file gave a name with other characters", s);
      break;
    case 11:
      (void)deck::beamer::read_log(s);
      (void)deck::beamer::read_nav(s);
      break;
  }
  return 0;
}
