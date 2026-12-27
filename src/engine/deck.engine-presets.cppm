// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:presets
//
// Theme presets: a deck's look saved under a name, to give another deck.
// A preset is a TOML file holding its name and the look's preamble lines as
// written. Nothing else is stored, so the file cannot disagree with the
// lines.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

#include <glaze/toml.hpp>

export module deck.engine:presets;

import std;
import :files;

export namespace deck::engine
{

struct ThemePreset
{
  std::string name;
  std::vector<std::string> lines;
};

[[nodiscard]] std::filesystem::path theme_presets_folder(const std::filesystem::path& presets)
{ return presets / "themes"; }

/// A file name for a preset: its name in lower case, with hyphens for runs
/// of anything but letters and digits.
[[nodiscard]] std::string preset_file_name(std::string_view name)
{
  std::string out;
  for (const char c : name)
  {
    const auto u = static_cast<unsigned char>(c);
    if (std::isalnum(u) != 0 && u < 128)
      out += static_cast<char>(std::tolower(u));
    else if (!out.empty() && !out.ends_with('-'))
      out += '-';
  }
  while (out.ends_with('-'))
    out.pop_back();
  return (out.empty() ? std::string{"theme"} : out) + ".toml";
}

/// The text of a preset's file.
[[nodiscard]] std::string write_preset(const ThemePreset& p)
{
  auto out = glz::write_toml(p);
  if (!out)
    return {};
  return "# A theme preset of Beamer Builder: a deck's look, its preamble lines as written.\n" + *out;
}

/// A preset from its file's text, or why it does not read.
[[nodiscard]] std::expected<ThemePreset, std::string> read_preset(std::string_view text)
{
  ThemePreset p;
  if (text.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the file is empty"));
  glz::context ctx{};
  const std::string buffer{text};
  const glz::error_ctx ec = glz::read<glz::opts{.format = glz::TOML, .error_on_unknown_keys = false}>(p, buffer, ctx);
  if (ec)
    return std::unexpected(glz::format_error(ec, buffer));
  if (p.name.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the preset has no name"));
  return p;
}

/// Save `p` in the themes folder `folder`. An existing file of that name
/// is written over only with `replace`.
[[nodiscard]] std::expected<std::filesystem::path, std::string> save_preset(const std::filesystem::path& folder,
                                                                            const ThemePreset& p, bool replace)
{
  namespace fs = std::filesystem;
  if (p.name.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a preset needs a name"));
  if (p.lines.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the deck has no look of its own to save"));
  std::error_code ec;
  fs::create_directories(folder, ec);
  if (ec)
    return std::unexpected(std::format("{}: {}", folder.string(), ec.message()));
  const fs::path file = folder / preset_file_name(p.name);
  if (!replace && fs::exists(file, ec))
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "a preset named like \"{}\" is already there"), p.name));
  const std::string text = write_preset(p);
  if (text.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the preset could not be written"));
  if (auto written = write_file(file, text); !written)
    return std::unexpected(written.error());
  return file;
}

/// Every preset in `folder`, by name; files that do not read are left out.
[[nodiscard]] std::vector<std::pair<std::filesystem::path, ThemePreset>>
theme_presets(const std::filesystem::path& folder)
{
  namespace fs = std::filesystem;
  std::vector<std::pair<fs::path, ThemePreset>> out;
  std::error_code ec;
  for (const fs::directory_entry& e : fs::directory_iterator(folder, ec))
  {
    if (e.path().extension() != ".toml")
      continue;
    auto bytes = read_file(e.path());
    if (!bytes)
      continue;
    if (auto p = read_preset(*bytes))
      out.emplace_back(e.path(), std::move(*p));
  }
  std::ranges::sort(out, {}, [](const auto& entry) { return entry.second.name; });
  return out;
}

} // namespace deck::engine
