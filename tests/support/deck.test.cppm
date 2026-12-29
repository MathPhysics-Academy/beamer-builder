// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.test: the few helpers every test program shares.
export module deck.test;

import std;
import deck.core;
import deck.beamer;
import deck.engine;

namespace deck::test
{

int failures = 0;
int checks = 0;

} // namespace deck::test

// From support/system-fonts.cpp: 1 when a font by that name is installed or
// the system is not macOS, 0 when not.
extern "C" int deck_test_font_installed(const char* name);

export namespace deck::test
{

/// Count one check; report it if it failed.
void check(bool ok, std::string_view what, std::source_location at = std::source_location::current())
{
  ++checks;
  if (ok)
    return;
  ++failures;
  std::println(std::cerr, "FAIL {}:{}: {}", at.file_name(), at.line(), what);
}

/// Print the totals; the value to return from main.
[[nodiscard]] int finish()
{
  std::println("{} checks, {} failed", checks, failures);
  return failures == 0 ? 0 : 1;
}

/// The file's bytes; a failed check if it cannot be read. On Windows a read
/// fails at the instant a save swaps the new file in, so a file that is there
/// is tried again for a second.
[[nodiscard]] std::string read_file(const std::filesystem::path& path)
{
  auto bytes = deck::engine::read_file(path);
  for (int tries = 0; !bytes && tries < 50 && std::filesystem::exists(path); ++tries)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
    bytes = deck::engine::read_file(path);
  }
  check(bytes.has_value(), bytes ? "" : bytes.error());
  return bytes.value_or(std::string{});
}

/// The file's bytes, or nothing if it cannot be read just now, without failing
/// a check, for a wait that reads until the file says something. On Windows a
/// read fails at the instant a save swaps the new file in.
[[nodiscard]] std::optional<std::string> read_file_if_there(const std::filesystem::path& path)
{
  auto bytes = deck::engine::read_file(path);
  if (!bytes)
    return std::nullopt;
  return std::move(*bytes);
}

/// A fake TeX, found as pdflatex in the folder returned. It is `script`
/// written into `bin`, or on Windows, which runs no script, the faketex.cpp
/// program where it was built, since antivirus software stops a copy under
/// TeX's name. Each run adds a line to `count`; `builds` is where builds go.
[[nodiscard]] std::filesystem::path fake_tex(const std::filesystem::path& bin, std::string_view script,
                                             const std::filesystem::path& builds = {},
                                             const std::filesystem::path& count = {})
{
  namespace fs = std::filesystem;
#if defined(_WIN32)
  (void)bin;
  (void)script;
  if (!count.empty())
  {
    fs::create_directories(builds);
    check(deck::engine::write_file(builds / "faketex-count", count.string()).has_value(), "the count file named");
  }
  return fs::path{DECK_FAKETEX};
#else
  (void)builds;
  (void)count;
  fs::create_directories(bin);
  check(deck::engine::write_file(bin / "pdflatex", script).has_value(), (bin / "pdflatex").string());
  fs::permissions(bin / "pdflatex", fs::perms::owner_all);
  return bin;
#endif
}

[[nodiscard]] bool is(const Node& n, beamer::RegionKind k) { return n.kind == std::to_underlying(k); }

[[nodiscard]] bool is(const Node& n, beamer::TokenKind k) { return n.kind == std::to_underlying(k); }

[[nodiscard]] std::size_t count(const Node& file, beamer::RegionKind k)
{
  return static_cast<std::size_t>(std::ranges::count_if(file.children, [k](const Node& r) { return is(r, k); }));
}

/// The properties that must hold for any input whatsoever: the tree tiles
/// the file, printing it gives the file back, and every frame's view is
/// well formed. Counts as one check; reports once if anything fails.
bool lossless(std::string_view bytes, std::string_view label)
{
  const Node tree = beamer::read(bytes);
  if (auto bad = check_tiling(tree, bytes.size()))
  {
    check(false, std::format("{}: tiling: {}", label, *bad));
    return false;
  }
  if (print(tree, bytes) != bytes)
  {
    check(false, std::format("{}: print differs from input", label));
    return false;
  }
  for (const Node& region : tree.children)
  {
    if (!is(region, beamer::RegionKind::frame))
      continue;
    const FrameView v = beamer::view(region, bytes);
    if (auto bad = check_view(v, bytes.size()))
    {
      check(false, std::format("{}: view: {}", label, *bad));
      return false;
    }
  }
  ++checks;
  return true;
}

/// Bytes with everything unprintable written as \xNN, for failure output.
[[nodiscard]] std::string printable(std::string_view bytes)
{
  std::string shown;
  for (const char c : bytes)
    shown += c >= 32 && c < 127 ? std::string(1, c) : std::format("\\x{:02x}", static_cast<unsigned char>(c));
  return shown;
}

/// The fonts a deck names that this Mac lacks and would offer to download
/// while TeX waits, so a test can skip the deck and name them. `source` is the
/// root file's bytes and `folder` its folder. The fonts are those fontspec and
/// xeCJK name, plus ctex's Mac fonts where it loads ctex. Empty except on macOS.
[[nodiscard]] std::vector<std::string> fonts_not_installed(std::string_view source, const std::filesystem::path& folder)
{
#if defined(__APPLE__)
  std::error_code ec;
  const bool pingfang = std::filesystem::exists("/System/Library/Fonts/PingFang.ttc", ec);
  const std::vector<std::string> named =
    beamer::fonts_asked(source, folder, deck::engine::read_or_none, true, pingfang);
  std::vector<std::string> missing;
  for (const std::string& name : named)
    if (deck_test_font_installed(name.c_str()) == 0)
      missing.push_back(name);
  return missing;
#else
  (void)source;
  (void)folder;
  return {};
#endif
}

/// `names` joined with ", ", for a test's message.
[[nodiscard]] std::string font_names(const std::vector<std::string>& names)
{
  std::string out;
  for (const std::string& n : names)
    out += (out.empty() ? "" : ", ") + n;
  return out;
}

} // namespace deck::test
