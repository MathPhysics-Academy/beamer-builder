// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The build as a task, for deck.engine:build, declared in
// deck.engine-build.cppm.
//
// This is an implementation unit, like :process's, because GCC 16 writes
// the module file of an interface holding this coroutine and then cannot
// read it back ("failed to read compiled module: Bad file data").
module deck.engine;

import std;

namespace deck::engine
{

namespace
{

namespace fs = std::filesystem;

/// Output files whose change calls for another run.
constexpr std::array<std::string_view, 5> settle{".aux", ".toc", ".nav", ".snm", ".out"};
/// Removed after a failed run, with the settle files, because a damaged
/// one breaks the next run.
constexpr std::array<std::string_view, 1> discard_on_failure{".vrb"};

/// The build's output file with extension `ext`, named after the root file.
fs::path output(const BuildJob& job, std::string_view ext)
{ return job.out / std::format("{}{}", job.root.stem().string(), ext); }

/// The `settle` files as they are now. A run that leaves them unchanged
/// needs no follow-up.
std::vector<std::optional<std::string>> snapshot(const BuildJob& job)
{
  std::vector<std::optional<std::string>> s;
  for (const std::string_view ext : settle)
  {
    auto bytes = read_file(output(job, ext));
    s.push_back(bytes ? std::optional{std::move(*bytes)} : std::nullopt);
  }
  return s;
}

/// Remove the files a failed build leaves that the next must not read.
void discard_outputs(const BuildJob& job)
{
  std::error_code ec;
  for (const std::string_view ext : settle)
    fs::remove(output(job, ext), ec);
  for (const std::string_view ext : discard_on_failure)
    fs::remove(output(job, ext), ec);
}

/// The PATH TeX runs with. TeX's programs call each other by name; without
/// `rungs`, xdvipdfmx fails on EPS pictures and XeTeX dies of SIGPIPE. An
/// app opened from the Finder lacks TeX's folder on its PATH, so it goes
/// first. Ghostscript, which `rungs` runs, lives in /usr/local/bin (MacTeX)
/// or /opt/homebrew/bin, so those are appended when missing.
std::string tex_search_path(const fs::path& program)
{
  std::string tex_path = program.parent_path().string();
  if (const std::string inherited = os::env("PATH").value_or(""); !inherited.empty())
    tex_path += std::format("{}{}", os::path_separator, inherited);
#if !defined(_WIN32)
  for (const std::string_view usual : {"/opt/homebrew/bin", "/usr/local/bin"})
  {
    const bool there = std::ranges::any_of(std::views::split(tex_path, os::path_separator), [&](const auto part) {
      return std::string_view{part.begin(), part.end()} == usual;
    });
    if (!there)
      tex_path += std::format("{}{}", os::path_separator, usual);
  }
#endif
  return tex_path;
}

/// The command that runs TeX on the deck.
Command tex_command(const BuildJob& job, const std::string& tex_path)
{
  Command cmd;
  cmd.program = job.program;
  cmd.args = tex_arguments(job);
  cmd.cwd = job.root.parent_path();
  // TeX otherwise wraps the log at 79 columns, file names included.
  cmd.env = {{"max_print_line", "100000"}};
  // For a font name that is not installed, kpathsea would try Metafont for
  // every name and size fontspec tries, four minutes for the Auriga theme.
  // pdfLaTeX still needs Metafont for fonts only it can make.
  if (const std::string stem = job.program.stem().string(); stem == "xelatex" || stem == "lualatex")
    cmd.env.emplace_back("MKTEXTFM", "0");
  cmd.env.emplace_back("PATH", tex_path);
  cmd.limit = job.limit;
  cmd.idle_limit = job.idle_limit;
  cmd.waiting_on_person = job.waiting_on_person;
  return cmd;
}

/// The bibliography program the first run asks for: biber for a `.bcf`,
/// BibTeX for an `.aux` that names sources. Fills `key` and `sources` with
/// what it will read.
std::optional<Command> bib_program(const BuildJob& job, BuildRun& out, std::string& key,
                                   std::vector<std::string>& sources)
{
  const std::string name = job.root.stem().string();
  const fs::path folder = job.root.parent_path();
  Command bib;
  if (const auto bcf = read_file(output(job, ".bcf")))
  {
    out.bib_program = "biber";
    key = *bcf;
    sources = detail::bcf_sources(*bcf);
    bib.program = job.biber;
    bib.args = {std::format("--output-directory={}", job.out.string()), name};
    bib.cwd = folder;
  }
  else if (const auto aux = read_file(output(job, ".aux")))
  {
    detail::AuxBib a = detail::aux_bib(*aux);
    if (a.sources.empty())
      return std::nullopt;
    out.bib_program = "bibtex";
    key = std::move(a.lines);
    sources = std::move(a.sources);
    bib.program = job.bibtex;
    bib.args = {name};
    // BibTeX runs beside the `.aux` but finds `.bib` and `.bst` files in the
    // deck's folder. The trailing separator keeps the default search paths.
    const std::string here = folder.string() + os::path_separator;
    bib.cwd = job.out;
    bib.env = {{"BIBINPUTS", here}, {"BSTINPUTS", here}};
  }
  else
  {
    return std::nullopt;
  }
  return bib;
}

/// The bibliography program to run after the first run, if its input
/// changed. `key` records that input, to compare with the next build's.
std::optional<Command> bibliography(const BuildJob& job, const std::string& tex_path, BuildRun& out, std::string& key)
{
  std::vector<std::string> sources;
  std::optional<Command> bib = bib_program(job, out, key, sources);
  if (!bib)
    return std::nullopt;
  if (bib->program.empty())
  {
    out.bib_missing = true;
    return std::nullopt;
  }
  // The key covers the source files' contents as well as their names.
  const fs::path folder = job.root.parent_path();
  for (const std::string& s : sources)
  {
    key += '\0';
    key += s;
    key += '\0';
    key += read_file(folder / s).value_or("");
  }
  std::error_code ec;
  if (fs::exists(output(job, ".bbl"), ec) && read_file(output(job, ".deck-bib")).value_or("") == key)
    return std::nullopt;
  bib->limit = job.limit;
  bib->env.emplace_back("PATH", tex_path);
  return bib;
}

/// The build so far, and whether the bibliography program changed the `.bbl`.
struct AfterBibliography
{
  BuildRun out;
  bool changed{false};
};

/// Run the bibliography program after run `run`, if it has to run, and keep
/// its log and stamp. `out` is taken by value and handed back because a
/// coroutine owns its arguments.
Task<AfterBibliography> run_bibliography(BuildJob job, std::string tex_path, int run, BuildRun out)
{
  std::string key;
  std::optional<Command> bib = bibliography(job, tex_path, out, key);
  if (!bib)
    co_return AfterBibliography{std::move(out), false};
  const std::string bbl_before = read_file(output(job, ".bbl")).value_or("");
  if (job.progress)
    job.progress({run, 0, out.bib_program});
  out.bib_run = co_await run_task(std::move(*bib));
  out.bib_log = read_file(output(job, ".blg")).value_or("");
  const fs::path stamp = output(job, ".deck-bib");
  std::error_code ec;
  if (out.bib_run->succeeded())
    (void)write_file(stamp, key);
  else
    fs::remove(stamp, ec);
  const bool changed = read_file(output(job, ".bbl")).value_or("") != bbl_before;
  co_return AfterBibliography{std::move(out), changed};
}

/// Run TeX until its output settles, at most `job.max_runs` times unless
/// the bibliography needs more. The bibliography runs after the first run.
Task<BuildRun> run_tex(BuildJob job, Command cmd, std::string tex_path, BuildRun out, std::stop_token stop)
{
  int runs = job.max_runs;
  bool bib_checked = false;
  for (int i = 0; i < runs; ++i)
  {
    const auto before = snapshot(job);
    if (job.progress)
    {
      job.progress({i + 1, 0, {}});
      cmd.on_output = [&job, run = i + 1, marks = detail::PageMarks{}](std::string_view piece) mutable {
        if (marks.feed(piece))
          job.progress({run, marks.pages(), {}});
      };
    }
    out.runs.push_back(co_await run_task(cmd));
    // A signal nobody sent may be transient, perhaps a font downloading as
    // TeX reads it, so retry once with fresh outputs. The one case seen,
    // SIGPIPE from a failed xdvipdfmx, repeated and reached the problems
    // list.
    if (out.runs.back().signal && out.restarts == 0 && !stop.stop_requested())
    {
      ++out.restarts;
      discard_outputs(job);
      --i;
      continue;
    }
    if (!out.runs.back().succeeded())
      break;
    bool again = snapshot(job) != before;
    if (!bib_checked && !stop.stop_requested())
    {
      bib_checked = true;
      // A new `.bbl` takes one run to read and another for what it moved.
      AfterBibliography bib = co_await run_bibliography(job, tex_path, i + 1, std::move(out));
      out = std::move(bib.out);
      if (bib.changed)
      {
        again = true;
        runs = std::max(runs, i + 3);
      }
    }
    if (!again)
      break;
  }
  co_return out;
}

/// The dvipdfmx command that turns upLaTeX's DVI into PDF. It runs in the
/// deck's folder so pictures are found, with TeX's PATH for Ghostscript.
Command dvi_to_pdf(const BuildJob& job, const std::string& tex_path)
{
  ToolSearch beside;
  beside.chosen = {job.program.parent_path()};
  beside.install_folders = false;
  Command pdf;
  if (const auto found = find_program("dvipdfmx", beside))
  {
    pdf.program = found->program;
    pdf.args = {"-o", output(job, ".pdf").string(), output(job, ".dvi").string()};
  }
  else
  {
    // Missing beside upLaTeX. The run's error will say so.
    pdf.program = job.program.parent_path() / "dvipdfmx";
  }
  pdf.cwd = job.root.parent_path();
  pdf.env = {{"PATH", tex_path}};
  pdf.limit = job.limit;
  pdf.idle_limit = job.idle_limit;
  return pdf;
}

} // namespace

Task<BuildRun> build_task(BuildJob job)
{
  const std::stop_token stop = co_await stop_token();
  BuildRun out;
  std::error_code ec;
  fs::create_directories(job.out, ec);
  if (ec)
  {
    out.error = std::format("{}: {}", job.out.string(), ec.message());
    co_return out;
  }

  // A PDF left from an earlier build is not this build's.
  fs::remove(output(job, ".pdf"), ec);

  const std::string tex_path = tex_search_path(job.program);
  Command cmd = tex_command(job, tex_path);
  out = co_await run_tex(job, std::move(cmd), tex_path, std::move(out), stop);

  // upLaTeX writes DVI. dvipdfmx is the last run, so its failure is the
  // build's.
  if (job.program.stem() == "uplatex" && !out.runs.empty() && out.runs.back().succeeded() && !stop.stop_requested())
  {
    Command pdf = dvi_to_pdf(job, tex_path);
    if (job.progress)
      job.progress({static_cast<int>(out.runs.size()), 0, "dvipdfmx"});
    out.runs.push_back(co_await run_task(std::move(pdf)));
    // A failed dvipdfmx can leave a 15-byte stub, which is no PDF.
    if (!out.runs.back().succeeded())
      fs::remove(output(job, ".pdf"), ec);
  }

  out.log = read_file(output(job, ".log")).value_or("");
  out.nav = read_file(output(job, ".nav")).value_or("");
  if (fs::is_regular_file(output(job, ".pdf"), ec))
    out.pdf = output(job, ".pdf");

  if (!out.succeeded())
    discard_outputs(job);
  co_return out;
}

BuildRun build(const BuildJob& job, std::stop_token stop) { return run_blocking(build_task(job), std::move(stop)); }

} // namespace deck::engine
