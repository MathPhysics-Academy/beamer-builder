// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:tools
//
// Finding TeX's programs. The search path alone is not enough: an app
// started from the Finder gets only /usr/bin:/bin:/usr/sbin:/sbin, while
// MacTeX lives in /Library/TeX/texbin. So the folders the user chose come
// first, then the search path, then each platform's usual install folders.
module;
// Its words for the window are marked for translation with this, which
// lupdate finds.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.engine:tools;

import std;
import :os;
import :process;

export namespace deck::engine
{

/// Where a program was found.
enum class FoundIn : std::uint8_t
{
  chosen,
  search_path,
  install_folder
};

struct Found
{
  std::filesystem::path program;
  FoundIn where{FoundIn::chosen};
};

struct ToolSearch
{
  std::vector<std::filesystem::path> chosen;
  /// Unset means the process's own `PATH`.
  std::optional<std::string> search_path;
  bool install_folders{true};
};

namespace detail
{

[[nodiscard]] bool runnable(const std::filesystem::path& p)
{
  namespace fs = std::filesystem;
  std::error_code ec;
  const fs::file_status s = fs::status(p, ec);
  if (ec || !fs::is_regular_file(s))
    return false;
#if defined(_WIN32)
  return true;
#else
  return (s.permissions() & (fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec)) !=
         fs::perms::none;
#endif
}

[[nodiscard]] std::filesystem::path program_file(const std::filesystem::path& dir, std::string_view name)
{
#if defined(_WIN32)
  return dir / std::format("{}.exe", name);
#else
  return dir / name;
#endif
}

/// The usual install folders on this platform, best first, with the newest
/// TeX Live year before older ones.
[[nodiscard]] std::vector<std::filesystem::path> install_folders()
{
  namespace fs = std::filesystem;
  std::vector<fs::path> out;
#if defined(__APPLE__)
  out.emplace_back("/Library/TeX/texbin");
#endif
#if !defined(_WIN32)
  // /usr/local/texlive/<year>/bin/<platform>
  std::vector<fs::path> years;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator("/usr/local/texlive", ec))
    if (e.is_directory(ec))
      years.push_back(e.path());
  std::ranges::sort(years, std::greater{});
  for (const fs::path& year : years)
    for (const auto& e : fs::directory_iterator(year / "bin", ec))
      if (e.is_directory(ec))
        out.push_back(e.path());
  out.emplace_back("/opt/homebrew/bin");
  out.emplace_back("/usr/local/bin");
  out.emplace_back("/usr/bin");
#else
  // TeX Live: C:\texlive\<year>\bin\windows
  const fs::path drive = fs::path{os::env("SystemDrive").value_or("C:")} / "\\";
  std::vector<fs::path> years;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(drive / "texlive", ec))
    if (e.is_directory(ec))
      years.push_back(e.path());
  std::ranges::sort(years, std::greater{});
  for (const fs::path& year : years)
    out.push_back(year / "bin" / "windows");
  // MiKTeX: the user's own install, then everyone's.
  if (const auto local = os::env("LOCALAPPDATA"))
    out.push_back(fs::path{*local} / "Programs" / "MiKTeX" / "miktex" / "bin" / "x64");
  if (const auto programs = os::env("ProgramFiles"))
    out.push_back(fs::path{*programs} / "MiKTeX" / "miktex" / "bin" / "x64");
#endif
  return out;
}

} // namespace detail

/// Find `name` (e.g. "pdflatex").
[[nodiscard]] std::optional<Found> find_program(std::string_view name, const ToolSearch& search = {})
{
  for (const auto& dir : search.chosen)
    if (auto p = detail::program_file(dir, name); detail::runnable(p))
      return Found{p, FoundIn::chosen};

  const std::string path = search.search_path.value_or(os::env("PATH").value_or(""));
  for (const auto part : std::views::split(path, os::path_separator))
  {
    const std::string_view dir{part.begin(), part.end()};
    if (dir.empty())
      continue;
    if (auto p = detail::program_file(dir, name); detail::runnable(p))
      return Found{p, FoundIn::search_path};
  }

  if (search.install_folders)
    for (const auto& dir : detail::install_folders())
      if (auto p = detail::program_file(dir, name); detail::runnable(p))
        return Found{p, FoundIn::install_folder};
  return std::nullopt;
}

/// A TeX program as the settings window shows it.
struct ToolCheck
{
  std::string name;
  std::optional<Found> found;
  std::string version;
  std::string problem;
};

/// Find `name` and ask its version.
[[nodiscard]] ToolCheck check_tool(std::string_view name, const ToolSearch& search)
{
  ToolCheck c;
  c.name = std::string{name};
  c.found = find_program(name, search);
  if (!c.found)
  {
    c.problem = QT_TRANSLATE_NOOP("Messages", "not found");
    return c;
  }
  Command cmd;
  cmd.program = c.found->program;
  cmd.args = {"--version"};
  cmd.limit = std::chrono::seconds{10};
  cmd.max_output = std::size_t{1} << 16u;
  const Outcome out = run(cmd);
  if (!out.succeeded())
  {
    c.problem = !out.error.empty() ? out.error
                : out.timed_out
                  ? std::string{QT_TRANSLATE_NOOP("Messages", "did not answer within ten seconds")}
                  : std::format(QT_TRANSLATE_NOOP("Messages", "exited with {}"), out.exit_code.value_or(-1));
    return c;
  }
  c.version = std::string{os::first_line(out.output)};
  return c;
}

/// The names of the Beamer themes this TeX can load. They come from its
/// `ls-R` databases and from TEXMFHOME, which has no database. Empty when
/// kpsewhich is not found.
[[nodiscard]] std::vector<std::string> installed_themes(const ToolSearch& search)
{
  const auto kpsewhich = find_program("kpsewhich", search);
  if (!kpsewhich)
    return {};
  auto ask = [&](std::vector<std::string> args) {
    Command cmd;
    cmd.program = kpsewhich->program;
    cmd.args = std::move(args);
    cmd.limit = std::chrono::seconds{10};
    cmd.max_output = std::size_t{1} << 20u;
    const Outcome out = run(cmd);
    std::vector<std::string> lines;
    if (!out.succeeded())
      return lines;
    for (const auto part : std::views::split(std::string_view{out.output}, '\n'))
    {
      const std::string_view l = os::first_line({part.begin(), part.end()});
      if (!l.empty())
        lines.emplace_back(l);
    }
    return lines;
  };
  std::set<std::string> names;
  auto take = [&](std::string_view file) {
    constexpr std::string_view head = "beamertheme";
    constexpr std::string_view tail = ".sty";
    if (file.size() <= head.size() + tail.size() || !file.starts_with(head) || !file.ends_with(tail))
      return;
    const std::string_view name = file.substr(head.size(), file.size() - head.size() - tail.size());
    // Documentation helpers ("-rainbow-doc-settings") are not themes.
    if (name.empty() || name.front() == '-')
      return;
    names.emplace(name);
  };
  for (const std::string& db : ask({"-a", "ls-R"}))
  {
    std::ifstream in{db};
    std::string line;
    while (std::getline(in, line))
      take(line);
  }
  if (const auto home = ask({"-var-value=TEXMFHOME"}); !home.empty())
  {
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(home.front(), ec);
         !ec && it != std::filesystem::recursive_directory_iterator{}; it.increment(ec))
      take(it->path().filename().string());
  }
  // Kept by Beamer for decks of its first versions; not themes to start from.
  for (const std::string_view old :
       {"bars", "boxes", "classic", "compatibility", "lined", "plain", "shadow", "sidebar", "split", "tree"})
    names.erase(std::string{old});
  return {names.begin(), names.end()};
}

/// Where TeX finds a file by name, as kpsewhich says.
[[nodiscard]] std::optional<std::filesystem::path> find_tex_file(const ToolSearch& search, std::string_view name)
{
  const auto kpsewhich = find_program("kpsewhich", search);
  if (!kpsewhich || name.empty())
    return std::nullopt;
  Command cmd;
  cmd.program = kpsewhich->program;
  cmd.args = {std::string{name}};
  cmd.limit = std::chrono::seconds{10};
  cmd.max_output = std::size_t{1} << 16u;
  const Outcome out = run(cmd);
  if (!out.succeeded())
    return std::nullopt;
  const std::string_view line = os::first_line(out.output);
  if (line.empty())
    return std::nullopt;
  return std::filesystem::path{line};
}

} // namespace deck::engine
