// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:build
//
// One build of a deck: TeX runs on the copy of its folder until the
// auxiliary files settle. Output goes to a folder of ours, never beside the
// sources. This only runs TeX; deck.beamer:results reads what it wrote.
export module deck.engine:build;

import std;
import :files;
import :loop;
import :process;

export namespace deck::engine
{

/// What programs a deck's TeX may run. A deck is built as soon as it is
/// opened, so it runs none unless the user allows it for that deck.
enum class Programs : std::uint8_t
{
  none,
  /// Only those on TeX's own list, such as kpsewhich and makeindex.
  safe_list,
  any,
};

/// TeX's option for `p`; pdfLaTeX, XeLaTeX and LuaLaTeX take all three.
[[nodiscard]] constexpr std::string_view programs_option(Programs p)
{
  switch (p)
  {
    case Programs::safe_list:
      return "-shell-restricted";
    case Programs::any:
      return "-shell-escape";
    case Programs::none:
      break;
  }
  return "-no-shell-escape";
}

/// How far a build has gone, from the page marks TeX prints as it goes.
/// pgfpages' sheets and notes beside the slides print none.
struct BuildProgress
{
  /// From 1.
  int run{1};
  /// Pages this run has finished.
  int pages{0};
  /// "biber" or "bibtex" while it runs after run `run`; empty while TeX runs.
  std::string bibliography;
};

struct BuildJob
{
  /// The TeX program, e.g. the full path of pdflatex.
  std::filesystem::path program;
  /// The root file, as it is in the copy. TeX runs in its folder.
  std::filesystem::path root;
  /// TeX's output folder.
  std::filesystem::path out;
  /// What programs TeX may run.
  Programs programs{Programs::none};
  /// TeX's -synctex value: 1 compressed, -1 plain text, 0 none. The locator
  /// build reads plain text.
  int synctex{1};
  /// Per run of TeX.
  std::chrono::milliseconds limit{std::chrono::minutes{5}};
  /// Per run of TeX, as `Command::idle_limit`.
  std::chrono::milliseconds idle_limit{0};
  /// Per run of TeX, as `Command::waiting_on_person`.
  std::function<bool()> waiting_on_person;
  int max_runs{3};
  /// Run between TeX's runs when the deck asks for one and its inputs
  /// changed since the last time. Empty when not found.
  std::filesystem::path biber;
  std::filesystem::path bibtex;
  /// Called on the loop that awaits the build as each run starts, at each
  /// page, and as a bibliography program starts.
  std::function<void(const BuildProgress&)> progress;
};

struct BuildRun
{
  std::vector<Outcome> runs;
  /// The last run's log and `.nav` file; empty if absent.
  std::string log;
  std::string nav;
  std::optional<std::filesystem::path> pdf;
  /// The bibliography program the deck asked for, empty for none. `bib_run`
  /// is empty when it did not need to run because its input was unchanged.
  std::string bib_program;
  bool bib_missing{false};
  std::optional<Outcome> bib_run;
  std::string bib_log;
  /// Runs of TeX ended by a signal and run again; at most one.
  int restarts{0};
  /// Why the build could not be done at all.
  std::string error;

  [[nodiscard]] bool succeeded() const { return error.empty() && !runs.empty() && runs.back().succeeded(); }
  [[nodiscard]] std::chrono::milliseconds elapsed() const
  {
    std::chrono::milliseconds t{};
    for (const Outcome& r : runs)
      t += r.elapsed;
    return t;
  }
};

/// The arguments every run of TeX gets.
[[nodiscard]] std::vector<std::string> tex_arguments(const BuildJob& job)
{
  std::vector<std::string> args{
    std::string{programs_option(job.programs)},
    "-interaction=nonstopmode",
    "-file-line-error",
    std::format("-synctex={}", job.synctex),
    std::format("-output-directory={}", job.out.string()),
  };
  args.push_back(job.root.filename().string());
  return args;
}

namespace detail
{

/// Counts TeX's page marks (`[n` for the next page n) in its output as it
/// arrives, in pieces that may split a mark. It counts as
/// deck.beamer:results does in the log.
class PageMarks
{
public:
  /// Reads `piece`; whether the count grew.
  bool feed(std::string_view piece)
  {
    bool grew = false;
    for (const char c : piece)
    {
      if (open_)
      {
        if (c >= '0' && c <= '9')
        {
          if (number_ < 100000000)
            number_ = number_ * 10 + (c - '0');
          digits_ = true;
          before_ = c;
          continue;
        }
        if (digits_ && number_ == pages_ + 1)
        {
          pages_ = number_;
          grew = true;
        }
        open_ = false;
      }
      if (c == '[' && (before_ == '\n' || before_ == '\r' || before_ == ' ' || before_ == ']' || before_ == ')'))
      {
        open_ = true;
        number_ = 0;
        digits_ = false;
      }
      before_ = c;
    }
    return grew;
  }
  [[nodiscard]] int pages() const { return pages_; }

private:
  int pages_{0};
  char before_{'\n'};
  bool open_{false};
  bool digits_{false};
  int number_{0};
};

/// The `.bib` files a biblatex control file names, relative to the folder
/// TeX ran in.
[[nodiscard]] std::vector<std::string> bcf_sources(std::string_view bcf)
{
  std::vector<std::string> out;
  constexpr std::string_view open = "<bcf:datasource";
  constexpr std::string_view close = "</bcf:datasource>";
  for (std::size_t at = bcf.find(open); at != std::string_view::npos; at = bcf.find(open, at + 1))
  {
    const std::size_t gt = bcf.find('>', at);
    if (gt == std::string_view::npos)
      break;
    const std::size_t end = bcf.find(close, gt);
    if (end == std::string_view::npos)
      break;
    if (bcf.substr(at, gt - at).find("type=\"file\"") == std::string_view::npos)
      continue;
    out.emplace_back(bcf.substr(gt + 1, end - gt - 1));
  }
  return out;
}

/// What bibtex reads from an `.aux`, to tell whether it must run again.
struct AuxBib
{
  std::string lines;
  std::vector<std::string> sources;
};

[[nodiscard]] AuxBib aux_bib(std::string_view aux)
{
  AuxBib out;
  while (!aux.empty())
  {
    const std::size_t nl = aux.find('\n');
    const std::string_view line = aux.substr(0, nl);
    aux = nl == std::string_view::npos ? std::string_view{} : aux.substr(nl + 1);
    if (!line.starts_with("\\citation{") && !line.starts_with("\\bibdata{") && !line.starts_with("\\bibstyle{"))
      continue;
    out.lines += line;
    out.lines += '\n';
    if (!line.starts_with("\\bibdata{"))
      continue;
    std::string_view list = line.substr(std::string_view{"\\bibdata{"}.size());
    list = list.substr(0, list.find('}'));
    while (!list.empty())
    {
      const std::size_t comma = list.find(',');
      std::string name{list.substr(0, comma)};
      list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
      if (name.empty())
        continue;
      if (!name.ends_with(".bib"))
        name += ".bib";
      out.sources.push_back(std::move(name));
    }
  }
  return out;
}

} // namespace detail

/// The build, on the loop that awaits it. A stop request from any thread
/// ends the run in progress.
[[nodiscard]] Task<BuildRun> build_task(BuildJob job);

/// `build_task` on a loop of its own.
[[nodiscard]] BuildRun build(const BuildJob& job, std::stop_token stop = {});

} // namespace deck::engine
