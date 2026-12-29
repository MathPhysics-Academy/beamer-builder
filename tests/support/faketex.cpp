// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck_faketex: a stand-in for TeX on Windows, which cannot run the shell
// script the tests use elsewhere. It is built as pdflatex.exe in its own
// folder, which the tests name as TeX's.
//
//   pdflatex [options] -output-directory=<out> <name>.tex
//
// The last argument is the root file, read from the current folder.
//   SLOW in it       sleep 30 s first (a build to stop)
//   BROKEN in it     <out>/<name>.log with an error of TeX's, exit 1
//   PAGES in it      "(talk.tex [1] ", "[2] " and "[3]" printed 200 ms
//                    apart, as TeX prints its pages; nothing written
//   otherwise        <out>/<name>.pdf, "%PDF-fake " and every REV<digits>
//                    of the file, and a log of one page
// If a file `faketex-count` is in <out> or a folder above it, it names a file
// that gets a line "run" each time the program runs on a file with a REV.

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>

namespace
{

std::string read(const std::filesystem::path& p)
{
  std::ifstream in{p, std::ios::binary};
  return std::string{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

/// Every `REV<digits>` in `text`, one to a line, as `grep -o` prints them.
std::string revisions(std::string_view text)
{
  std::string out;
  constexpr std::string_view word = "REV";
  for (std::size_t at = text.find(word); at != std::string_view::npos; at = text.find(word, at))
  {
    std::size_t end = at + word.size();
    while (end < text.size() && text[end] >= '0' && text[end] <= '9')
      ++end;
    if (!out.empty())
      out += '\n';
    out += text.substr(at, end - at);
    at = end;
  }
  return out;
}

} // namespace

int main(int argc, char** argv)
{
  namespace fs = std::filesystem;
  if (argc < 2)
    return 2;
  constexpr std::string_view option = "-output-directory=";
  fs::path out;
  for (int k = 1; k < argc; ++k)
  {
    const std::string_view a = argv[k];
    if (a.starts_with(option))
      out = fs::path{a.substr(option.size())};
  }
  const fs::path root = argv[argc - 1];
  const std::string name = root.stem().string();

  const std::string text = read(root);
  // A deck's runs only: the run for a theme's colors names no REV.
  fs::path above = text.contains("REV") ? fs::absolute(out) : fs::path{};
  for (int k = 0; k < 6 && !above.empty(); ++k)
  {
    if (const std::string to = read(above / "faketex-count"); !to.empty())
    {
      std::ofstream runs{fs::path{to}, std::ios::binary | std::ios::app};
      runs << "run\n";
      break;
    }
    if (above == above.parent_path())
      break;
    above = above.parent_path();
  }

  if (text.contains("SLOW"))
    std::this_thread::sleep_for(std::chrono::seconds{30});
  if (text.contains("PAGES"))
  {
    std::cout << "(talk.tex [1] " << std::flush;
    std::this_thread::sleep_for(std::chrono::milliseconds{200});
    std::cout << "[2] " << std::flush;
    std::this_thread::sleep_for(std::chrono::milliseconds{200});
    std::cout << "[3]\n" << std::flush;
    return 0;
  }
  if (text.contains("BROKEN"))
  {
    std::ofstream log{out / (name + ".log"), std::ios::binary};
    log << "./" << root.string() << ":4: Undefined control sequence.\n";
    return 1;
  }
  {
    std::ofstream pdf{out / (name + ".pdf"), std::ios::binary};
    pdf << "%PDF-fake " << revisions(text) << '\n';
  }
  std::ofstream log{out / (name + ".log"), std::ios::binary};
  log << "[1] Output written on " << name << ".pdf (1 page)\n";
  return 0;
}
