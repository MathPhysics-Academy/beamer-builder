// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The catalog against the Beamer that is installed on this machine.
//
//  - Exists: every Beamer name in the catalog appears in Beamer's own
//    sources. Catches typos, and names a Beamer release has dropped.
//  - Coverage: how many of the commands, environments and class options
//    documented in the Beamer user guide the catalog has an entry for.
//    Printed, not enforced: it is a number to watch. Skipped where the
//    guide's sources are not installed.
//
// Usage: deck_installed_beamer_tests <dir of beamer.cls> [<dir of beameruserguide sources>]

import std;
import deck.core;
import deck.beamer;
import deck.test;

namespace fs = std::filesystem;
using namespace deck::beamer;
using deck::test::check;

namespace
{

std::string read_all(const fs::path& dir, std::string_view extension_a, std::string_view extension_b)
{
  std::string all;
  for (const auto& entry : fs::recursive_directory_iterator(dir))
  {
    if (!entry.is_regular_file())
      continue;
    const std::string ext = entry.path().extension().string();
    if (ext != extension_a && ext != extension_b)
      continue;
    all += deck::test::read_file(entry.path());
    all += '\n';
  }
  return all;
}

bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '@'; }

/// Whether `word` occurs in `haystack` with no letter on either side.
bool has_word(std::string_view haystack, std::string_view word)
{
  for (std::size_t at = haystack.find(word); at != std::string_view::npos; at = haystack.find(word, at + 1))
  {
    // A control sequence starts at its backslash whatever comes before.
    const bool left = word.starts_with('\\') || at == 0 || !is_letter(haystack[at - 1]);
    const std::size_t end = at + word.size();
    const bool right = end == haystack.size() || !is_letter(haystack[end]);
    if (left && right)
      return true;
  }
  return false;
}

/// The names the user guide documents with \begin{<kind>}{…}.
std::set<std::string> documented(std::string_view guide, std::string_view kind)
{
  std::set<std::string> out;
  const std::string marker = std::format("\\begin{{{}}}{{", kind);
  for (std::size_t at = guide.find(marker); at != std::string_view::npos; at = guide.find(marker, at + 1))
  {
    std::size_t p = at + marker.size();
    while (p < guide.size() && (guide[p] == '{' || guide[p] == '\\'))
      ++p;
    std::size_t e = p;
    while (e < guide.size() && (is_letter(guide[e]) || (guide[e] >= '0' && guide[e] <= '9') || guide[e] == '*'))
      ++e;
    if (e > p)
      out.emplace(guide.substr(p, e - p));
  }
  return out;
}

} // namespace

int main(int argc, char** argv)
{
  if (argc != 2 && argc != 3)
  {
    std::println(std::cerr, "usage: {} <beamer tex dir> [<beamer doc dir>]", argv[0]);
    return 2;
  }
  const std::string sources = read_all(argv[1], ".sty", ".cls");
  // The guide is optional. CI leaves out its 51.8 MB package, since coverage
  // is only printed.
  std::error_code ec;
  const fs::path guide_dir = argc == 3 ? fs::path{argv[2]} : fs::path{};
  const std::string guide =
    !guide_dir.empty() && fs::is_directory(guide_dir, ec) ? read_all(guide_dir, ".tex", ".tex") : std::string{};
  check(sources.size() > 100000, "Beamer's sources were found");

  // Exists.
  std::size_t looked = 0;
  for (const Entry& e : catalog())
  {
    if (e.origin != Origin::beamer)
      continue;
    for (const std::string_view name : names_of(e))
    {
      ++looked;
      const bool found =
        e.shape == Shape::command ? has_word(sources, std::format("\\{}", name)) : has_word(sources, name);
      check(found, std::format("{}: `{}` is in the installed Beamer", e.id, name));
    }
  }
  std::println("exists: {} Beamer names looked up", looked);

  // Some TeX distributions ship the user guide as a PDF only. Coverage is a
  // report, so without the sources it is skipped, not failed.
  if (guide.size() < 100000)
  {
    std::println("coverage: skipped, the user guide's .tex sources are not "
                 "installed{}",
                 guide_dir.empty() ? std::string{} : " in " + guide_dir.string());
    return deck::test::finish();
  }

  // Coverage.
  struct Row
  {
    std::string_view kind;
    std::string_view label;
  };
  for (const Row& row :
       {Row{"command", "commands"}, Row{"environment", "environments"}, Row{"classoption", "class options"}})
  {
    const std::set<std::string> names = documented(guide, row.kind);
    std::size_t covered = 0;
    std::string uncovered;
    for (const std::string& name : names)
    {
      const bool known = row.kind == "command"       ? find_command(name) != nullptr
                         : row.kind == "environment" ? find_environment(name) != nullptr
                                                     : find_option("documentclass", name) != nullptr;
      if (known)
      {
        ++covered;
      }
      else
      {
        if (!uncovered.empty())
          uncovered += ' ';
        uncovered += name;
      }
    }
    check(!names.empty(), std::format("the user guide documents some {}", row.label));
    std::println("coverage: {} of {} documented {}", covered, names.size(), row.label);
    std::println("  not in the catalog: {}", uncovered);
  }
  return deck::test::finish();
}
