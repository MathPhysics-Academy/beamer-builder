// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.compile builds a deck and maps the results back onto its source. It
// is where deck.beamer, which knows what the files mean, meets deck.engine,
// which runs TeX.
//
// - The truth build is the deck as written, unsaved edits included. It is
//   the only PDF ever shown.
// - The locator build is a hidden copy in which each frame the reader
//   recognizes is made `fragile` on its existing line, so SyncTeX names
//   real lines.
// - Variant builds, such as a handout or notes pages, change only the
//   root's preamble in the copy. They serve export and the presenter.
// - Locating maps a point on a page to a source line and block, and a block
//   to the rectangles it is drawn in.
module;
// lupdate finds messages marked with these; the window translates them
// where it shows them.
#define QT_TRANSLATE_NOOP(context, text) text
#define QT_TRANSLATE_N_NOOP(context, text) text
// For localtime_r and localtime_s, which the std module lacks.
#include <time.h>

export module deck.compile;

import std;
import deck.core;
import deck.beamer;
import deck.engine;

export namespace deck::compile
{

struct Options
{
  /// pdflatex, xelatex or lualatex; when empty, choose_engine picks one.
  std::string engine;
  /// The engine from the user's settings for a deck that names none;
  /// pdflatex when empty.
  std::string default_engine;
  engine::ToolSearch tools;
  /// Our folder for this deck's builds.
  std::filesystem::path folder;
  std::chrono::milliseconds limit{std::chrono::minutes{5}};
  /// A TeX run that neither prints nor works for this long is ended. It is
  /// waiting on something that will not come, such as macOS's offer to
  /// download a font.
  std::chrono::milliseconds idle_limit{std::chrono::seconds{20}};
  /// Whether a system window is waiting on the person for TeX. The app
  /// supplies it, since only the app can see such windows.
  std::function<bool()> waiting_on_person;
  /// The most TeX runs. One is enough where references need not settle, as
  /// in a theme preview.
  int max_runs{3};
  /// What programs the deck's TeX may run: none unless the user allowed
  /// it for this deck.
  engine::Programs programs{engine::Programs::none};
  /// Reports how far the build has gone; may be empty.
  std::function<void(const engine::BuildProgress&)> progress;
  /// Read back the last build in `folder` instead of running TeX, when it
  /// succeeded with the same inputs.
  bool reuse{false};
};

/// Where a deck's engine was found.
enum class EngineFrom : std::uint8_t
{
  /// `Options::engine`.
  option,
  /// The deck's `% !TEX program` line.
  comment,
  /// Its `latexmkrc`.
  latexmkrc,
  /// A guess from the packages it loads, reported as a guess.
  packages,
  /// The user's engine, or pdflatex.
  settings,
};

/// The engine a deck is built with, and why.
struct Engine
{
  std::string name;
  EngineFrom from{EngineFrom::settings};
  /// For `packages`: what it loads, e.g. "it loads fontspec".
  std::string because;
};

/// One build, read back.
struct Built
{
  std::filesystem::path program;
  /// Which engine, and why (`choose_engine`).
  Engine engine;
  engine::Shadow shadow;
  /// Where TeX ran: the root file's folder in the copy.
  std::filesystem::path cwd;
  engine::BuildRun run;
  beamer::Log log;
  /// The pages of each written frame, in order. When TeX's frame count
  /// differs from the reader's, these are all of TeX's frames instead.
  std::vector<beamer::FramePages> nav;
  /// The pages of each frame a section hook made, in outline order.
  std::vector<beamer::FramePages> generated_nav;
  /// Every frame TeX typeset, as the `.nav` file lists them.
  std::vector<beamer::FramePages> tex_nav;
  /// TeX's frames that matched no written frame, such as a title page or a
  /// theme's section pages.
  std::vector<beamer::FramePages> other_nav;
  /// Where each section, subsection and subsubsection begins (`beamer::read_nav_sections`).
  std::vector<beamer::NavSection> sections;
  std::vector<beamer::Report> reports;
  /// Whether this was read back from the last build of the same inputs
  /// instead of running TeX.
  bool reused{false};

  /// Map a file name TeX wrote back to the original file.
  [[nodiscard]] std::optional<std::filesystem::path> to_source(std::string_view name) const
  { return engine::to_source(shadow, (cwd / name).lexically_normal()); }
  [[nodiscard]] std::size_t errors() const
  {
    return static_cast<std::size_t>(std::ranges::count_if(
      reports, [](const beamer::Report& r) { return r.message.severity == beamer::Severity::error; }));
  }
};

/// The error of a build ended by its stop token.
inline constexpr std::string_view stopped = "stopped";

/// The engine for `d`, taken in order from `Options::engine`, the deck's
/// `% !TEX program` line, its `latexmkrc`, the packages it loads, and the
/// user's setting. `files` holds unsaved bytes by path, read before the disk.
[[nodiscard]] Engine choose_engine(const beamer::Deck& d, const Options& o, const Files& files = {})
{
  if (!o.engine.empty())
    return {o.engine, EngineFrom::option, {}};
  if (auto named = beamer::program_comment(d.files.at(d.root).bytes))
    return {std::move(*named), EngineFrom::comment, {}};
  const beamer::Reader read = [&](const std::filesystem::path& p) -> std::optional<std::string> {
    if (const auto it = files.find(p); it != files.end())
      return it->second;
    return engine::read_or_none(p);
  };
  const std::filesystem::path folder = d.root.parent_path();
  for (const char* rc : {"latexmkrc", ".latexmkrc"})
    if (const auto bytes = read(folder / rc))
      if (auto named = beamer::latexmkrc_engine(*bytes))
        return {std::move(*named), EngineFrom::latexmkrc, rc};
  if (auto need = beamer::engine_needed(d, read))
    return {std::move(need->engine), EngineFrom::packages, std::move(need->because)};
  return {o.default_engine.empty() ? std::string{"pdflatex"} : o.default_engine, EngineFrom::settings, {}};
}

/// The engine program a deck is built with.
[[nodiscard]] std::expected<std::filesystem::path, std::string> program(const std::string& name, const Options& o)
{
  if (name != "pdflatex" && name != "xelatex" && name != "lualatex" && name != "uplatex")
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "unknown engine `{}`"), name));
  const auto found = engine::find_program(name, o.tools);
  if (!found)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "{} not found"), name));
  return found->program;
}

namespace detail
{

/// Match TeX's frames to the written frames by the source lines SyncTeX
/// puts on each page, from the .synctex file beside `pdf`. Nothing when it
/// cannot be read or the frames do not match.
[[nodiscard]] std::optional<beamer::MatchedNav> match_frames(const Built& b, const std::filesystem::path& pdf,
                                                             const beamer::Outline& o)
{
  const auto bytes = engine::read_file(std::filesystem::path{pdf}.replace_extension(".synctex"));
  if (!bytes)
    return std::nullopt;
  const auto sync = beamer::read_synctex(*bytes);
  if (!sync)
    return std::nullopt;
  std::map<int, std::filesystem::path> files;
  for (const auto& [tag, input] : sync->inputs)
    if (!input.ends_with(".vrb"))
      if (auto file = b.to_source(input))
        files.emplace(tag, std::move(*file));
  std::map<int, std::vector<beamer::PageLine>> held;
  for (const beamer::SyncPage& page : sync->pages)
  {
    std::vector<beamer::PageLine>& lines = held[page.number];
    for (const beamer::SyncRecord& r : page.records)
    {
      const auto file = files.find(r.tag);
      if (file == files.end() || r.line == 0)
        continue;
      if (std::ranges::any_of(lines,
                              [&](const beamer::PageLine& l) { return l.line == r.line && l.file == file->second; }))
        continue;
      lines.push_back({file->second, r.line});
    }
  }
  std::vector<std::vector<beamer::PageLine>> lines(b.tex_nav.size());
  for (std::size_t i = 0; i < b.tex_nav.size(); ++i)
    for (int p = b.tex_nav[i].first; p <= b.tex_nav[i].last; ++p)
      if (const auto it = held.find(p); it != held.end())
        lines[i].insert(lines[i].end(), it->second.begin(), it->second.end());
  return beamer::match_nav(b.tex_nav, lines, o);
}

/// A build about to run: what it is read back into, and TeX's job.
struct Prepared
{
  Built built;
  engine::BuildJob job;
};

/// Set up the build of `d` with `files` in the subfolders `copy` and `out`
/// of `opt.folder`, without touching the copy yet.
[[nodiscard]] std::expected<Prepared, std::string> prepare(const beamer::Deck& d, const Files& files,
                                                           const Options& opt, std::string_view copy,
                                                           std::string_view out, int synctex)
{
  Engine chosen = choose_engine(d, opt, files);
  auto prog = program(chosen.name, opt);
  if (!prog)
    return std::unexpected(prog.error());
  std::vector<std::filesystem::path> sources;
  for (const auto& [path, file] : d.files)
    sources.push_back(path);

  Prepared p;
  Built& b = p.built;
  b.program = *prog;
  b.engine = std::move(chosen);
  require(opt.folder.is_absolute(), "builds go in an absolute folder of ours");
  b.shadow = {engine::common_folder(sources), opt.folder / copy};
  engine::BuildJob& job = p.job;
  job.program = b.program;
  job.root = engine::in_shadow(b.shadow, d.root);
  job.out = opt.folder / out;
  job.limit = opt.limit;
  job.idle_limit = opt.idle_limit;
  job.waiting_on_person = opt.waiting_on_person;
  job.max_runs = opt.max_runs;
  job.synctex = synctex;
  job.programs = opt.programs;
  job.progress = opt.progress;
  // Beside the engine, as TeX distributions install them.
  if (const auto biber = engine::find_program("biber", opt.tools))
    job.biber = biber->program;
  // upLaTeX needs upbibtex, which reads its Unicode .aux and sorts
  // Japanese; the other engines use bibtex.
  const char* bibtex_name = b.program.stem() == "uplatex" ? "upbibtex" : "bibtex";
  if (const auto bibtex = engine::find_program(bibtex_name, opt.tools))
    job.bibtex = bibtex->program;
  b.cwd = job.root.parent_path();
  return p;
}

/// Today's local date, as TeX's `\today` sees it. Homebrew's libc++ lacks
/// `std::chrono::current_zone`, and plain `localtime` shares its result
/// between threads, so this uses the `_r` and `_s` forms.
[[nodiscard]] std::string local_day()
{
  const std::time_t now = std::time(nullptr);
  std::tm t{};
#if defined(_WIN32)
  const bool ok = localtime_s(&t, &now) == 0;
#else
  const bool ok = localtime_r(&now, &t) != nullptr;
#endif
  return ok ? std::format("{}-{}-{}", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday) : std::string{};
}

/// Where a build's stamp goes, beside its PDF.
[[nodiscard]] std::filesystem::path stamp_file(const engine::BuildJob& job)
{ return job.out / (job.root.stem().string() + ".deck-built"); }

/// A build's stamp records its inputs and how TeX ran on them, so two builds
/// with the same stamp make the same files. It is empty, and never reused,
/// when the inputs cannot be listed.
///
/// Packages installed or updated since are not seen, but a build that
/// failed for a missing package has no stamp. The day is included when the
/// deck may show it, since Beamer's date is `\today` unless the deck sets one.
[[nodiscard]] std::string stamp_for(const beamer::Deck& d, const Files& files, const Prepared& p)
{
  // Fingerprint the sources by their bytes, which are at hand. A file time
  // may only be to the second, so a same-length edit within it would be
  // missed.
  Files known = files;
  bool today = false;
  bool date = false;
  for (const auto& [path, file] : d.files)
  {
    const std::string& bytes = known.try_emplace(path, file.bytes).first->second;
    today = today || bytes.contains("\\today");
    date = date || bytes.contains("\\date{") || bytes.contains("\\date[");
  }
  const auto inputs = engine::folder_fingerprint(p.built.shadow, known);
  if (!inputs)
    return {};
  std::error_code ec;
  const auto program_changed = std::filesystem::last_write_time(p.job.program, ec).time_since_epoch().count();
  const engine::BuildJob& j = p.job;
  return std::format("deck-built 1|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}", *inputs, j.program.string(), program_changed,
                     j.root.string(), engine::programs_option(j.programs), j.synctex, j.max_runs, j.biber.string(),
                     j.bibtex.string(), today || !date ? local_day() : std::string{});
}

/// Read back the run that left `job`'s files, without running TeX. It needs
/// its PDF and a stamp equal to `stamp`, or any stamp when that is empty.
[[nodiscard]] std::optional<engine::BuildRun> read_run(const engine::BuildJob& job, std::string_view stamp)
{
  const std::filesystem::path pdf = std::filesystem::path{job.out} / (job.root.stem().string() + ".pdf");
  std::error_code ec;
  if (!std::filesystem::is_regular_file(pdf, ec))
    return std::nullopt;
  const auto held = engine::read_file(stamp_file(job));
  if (!held)
    return std::nullopt;
  // The stamp, then the bibliography's program and whether it was missing.
  std::string_view rest = *held;
  auto line = [&rest] {
    const std::size_t nl = rest.find('\n');
    const std::string_view l = rest.substr(0, nl);
    rest = nl == std::string_view::npos ? std::string_view{} : rest.substr(nl + 1);
    return l;
  };
  const std::string_view was = line();
  if (was.empty() || (!stamp.empty() && was != stamp))
    return std::nullopt;
  engine::BuildRun run;
  run.bib_program = line();
  run.bib_missing = line() == "missing";
  engine::Outcome done;
  done.exit_code = 0;
  run.runs.push_back(std::move(done));
  auto output = [&](std::string_view ext) { return std::filesystem::path{pdf}.replace_extension(ext); };
  run.log = engine::read_file(output(".log")).value_or("");
  run.nav = engine::read_file(output(".nav")).value_or("");
  run.pdf = pdf;
  return run;
}

/// Record that `run` of `job` can be read back for `stamp`, unless it failed.
void write_stamp(const engine::BuildJob& job, std::string_view stamp, const engine::BuildRun& run)
{
  if (stamp.empty() || !run.succeeded() || !run.pdf)
    return;
  (void)engine::write_file(stamp_file(job),
                           std::format("{}\n{}\n{}\n", stamp, run.bib_program, run.bib_missing ? "missing" : "found"));
}

/// The TeX font the PDF writer said it has no file for, if any.
[[nodiscard]] std::optional<std::string_view> writer_lacks_font(std::string_view said)
{
  constexpr std::string_view fatal = "dvipdfmx:fatal: ";
  constexpr std::string_view no_font = "Could not locate a virtual/physical font for TFM \"";
  const std::size_t at = said.rfind(fatal);
  if (at == std::string_view::npos || !said.substr(at).contains("\"physical\" font"))
    return std::nullopt;
  const std::size_t named = said.rfind(no_font, at);
  if (named == std::string_view::npos)
    return std::nullopt;
  const std::size_t from = named + no_font.size();
  const std::size_t to = said.find('"', from);
  if (to == std::string_view::npos || to == from)
    return std::nullopt;
  return said.substr(from, to - from);
}

/// A message saying why the PDF writer stopped, from its "dvipdfmx:fatal:"
/// line on TeX's output; nothing if it did not say.
///
/// A missing font is named, because dvipdfmx's own last line names neither
/// the font nor the fix. Under upLaTeX the missing font is the Japanese one.
/// TeX Live's small scheme has uplatex and its metrics, but not Harano Aji
/// or the map that names it. Whether those two packages are all it lacks is
/// not checked.
[[nodiscard]] std::optional<std::string> writer_stopped(std::string_view said, std::string_view writer)
{
  constexpr std::string_view fatal = "dvipdfmx:fatal: ";
  const std::size_t at = said.rfind(fatal);
  if (at == std::string_view::npos)
    return std::nullopt;
  const std::size_t from = at + fatal.size();
  const std::size_t end = said.find('\n', from);
  std::string_view why = said.substr(from, end == std::string_view::npos ? std::string_view::npos : end - from);
  while (!why.empty() && (why.back() == '\r' || why.back() == ' '))
    why.remove_suffix(1);
  if (const auto font = writer_lacks_font(said))
  {
    if (writer == "dvipdfmx")
      return std::format(QT_TRANSLATE_NOOP("Messages", "The PDF writer, {}, has no font file for {}: this TeX has "
                                                       "upLaTeX without its Japanese fonts. In TeX Live they "
                                                       "are the packages haranoaji and ptex-fontmaps."),
                         writer, *font);
    return std::format(QT_TRANSLATE_NOOP("Messages", "The PDF writer, {}, has no font file for {}."), writer, *font);
  }
  return std::format(QT_TRANSLATE_NOOP("Messages", "The PDF writer, {}, stopped: {}"), writer, why);
}

} // namespace detail
} // namespace deck::compile

namespace deck::compile::detail
{

/// Add `text` as an error of `b`, ahead of its other reports.
void say_first(Built& b, std::string text)
{ b.reports.insert(b.reports.begin(), {{beamer::Severity::error, {}, 0, std::move(text), 0}, {}, 1}); }

/// Report first why the last run of `b` stopped: it sat idle, a signal
/// ended it, or the PDF writer gave up.
void report_run_stopped(Built& b, const Options& opt)
{
  if (b.run.runs.empty())
    return;
  const engine::Outcome& last = b.run.runs.back();
  // An idle run, with what it may have waited on.
  if (last.idle)
    say_first(
      b, std::format(QT_TRANSLATE_NOOP("Messages",
                                       "TeX was stopped: it did nothing for {} s, waiting on something that did not "
                                       "come (on macOS, perhaps a window offering to download a font the deck "
                                       "names)."),
                     std::chrono::duration_cast<std::chrono::seconds>(opt.idle_limit).count()));
  // A signal ended the run, and again when it was retried. Without this the
  // build ends with no word of why.
  if (last.signal)
    say_first(b, std::format(QT_TRANSLATE_NOOP("Messages", "TeX ended unexpectedly (signal {}), twice: "
                                                           "its log stops where it was."),
                             *last.signal));
  // XeTeX's PDF writer says why it stopped on TeX's output, not in the log,
  // and XeTeX then ends with SIGPIPE. dvipdfmx, run after upLaTeX, reports
  // the same way.
  const std::string writer = b.program.stem() == "uplatex" ? "dvipdfmx" : "xdvipdfmx";
  if (auto why = writer_stopped(last.output, writer))
    say_first(b, std::move(*why));
}

/// Report first why the last run of `b` failed, when its log names no
/// error.
void report_unexplained_failure(Built& b)
{
  if (b.run.runs.empty())
    return;
  const engine::Outcome& r = b.run.runs.back();
  if (r.succeeded() || r.idle || r.signal || r.stopped || b.errors() != 0)
    return;
  say_first(b,
            !r.error.empty() ? std::format(QT_TRANSLATE_NOOP("Messages", "TeX could not be run: {}"), r.error)
            : r.timed_out
              ? std::format(QT_TRANSLATE_NOOP("Messages", "TeX ran out of time, after {} s."),
                            std::chrono::duration_cast<std::chrono::seconds>(r.elapsed).count())
              : std::format(QT_TRANSLATE_NOOP("Messages", "TeX stopped with exit code {}, and its log names no error."),
                            r.exit_code.value_or(-1)));
}

/// What the bibliography program of `b` said, as reports of the build.
void report_bibliography(Built& b)
{
  auto add = [&](beamer::Message m) { b.reports.push_back({std::move(m), {}, 1}); };
  if (b.run.bib_missing)
  {
    add(
      {beamer::Severity::warning,
       {},
       0,
       std::format(QT_TRANSLATE_NOOP(
                     "Messages", "The bibliography needs {}, which was not found with {}; citations stay unresolved."),
                   b.run.bib_program, b.program.filename().string()),
       0});
  }
  else if (b.run.bib_run)
  {
    std::vector<beamer::Message> found = beamer::bibliography_messages(b.run.bib_program, b.run.bib_log);
    const engine::Outcome& r = *b.run.bib_run;
    const bool any_error =
      std::ranges::any_of(found, [](const beamer::Message& m) { return m.severity == beamer::Severity::error; });
    if (!r.succeeded() && !any_error)
      found.push_back({beamer::Severity::error,
                       {},
                       0,
                       std::format(QT_TRANSLATE_NOOP("Messages", "{} failed: {}"), b.run.bib_program,
                                   !r.error.empty() ? r.error
                                   : r.timed_out    ? std::string{QT_TRANSLATE_NOOP("Messages", "it ran out of time")}
                                                    : std::format(QT_TRANSLATE_NOOP("Messages", "exit code {}"),
                                                                  r.exit_code.value_or(-1))),
                       0});
    for (beamer::Message& m : found)
      add(std::move(m));
  }
}

} // namespace deck::compile::detail

export namespace deck::compile
{
namespace detail
{

/// Read the finished run of `b` back onto the outline: TeX's log, the
/// frames' pages and the problems.
void read_back(Built& b, const beamer::Outline& o, const Options& opt, bool match)
{
  b.log = beamer::read_log(b.run.log);
  b.tex_nav = beamer::read_nav(b.run.nav);
  b.sections = beamer::read_nav_sections(b.run.nav);
  beamer::SplitNav split = beamer::split_nav(b.tex_nav, o);
  b.nav = std::move(split.written);
  b.generated_nav = std::move(split.generated);
  if (match && b.nav.size() != o.frames && b.run.pdf)
    if (auto matched = match_frames(b, *b.run.pdf, o))
    {
      b.nav = std::move(matched->written);
      b.other_nav = std::move(matched->others);
    }
  b.reports = beamer::report(b.log, b.nav, o, [&](std::string_view name) { return b.to_source(name); });
  report_run_stopped(b, opt);
  report_unexplained_failure(b);
  report_bibliography(b);
}

// The tasks below take their arguments by value, since a task may be
// awaited after what it was made from is gone.
[[nodiscard]] engine::Task<std::expected<Built, std::string>> build_in(beamer::Deck d, beamer::Outline o, Files files,
                                                                       Options opt, std::string copy, std::string out,
                                                                       int synctex, bool match)
{
  const std::stop_token stop = co_await engine::stop_token();
  auto prepared = prepare(d, files, opt, copy, out, synctex);
  if (!prepared)
    co_return std::unexpected(prepared.error());
  // Before `built` is moved out of `prepared`.
  const std::string stamp = stamp_for(d, files, *prepared);
  Built b = std::move(prepared->built);
  if (auto synced = engine::sync_shadow(b.shadow, files); !synced)
    co_return std::unexpected(synced.error());
  const engine::BuildJob& job = prepared->job;
  if (opt.reuse && !stamp.empty())
    if (auto run = read_run(job, stamp))
    {
      b.run = std::move(*run);
      require(b.run.pdf.has_value() && b.run.succeeded(), "only a build that made a PDF is read back");
      b.reused = true;
      read_back(b, o, opt, match);
      co_return b;
    }
  // Until this build succeeds, its folder holds no reusable build.
  std::error_code ec;
  std::filesystem::remove(stamp_file(job), ec);
  b.run = co_await engine::build_task(job);
  if (stop.stop_requested())
    co_return std::unexpected(std::string{stopped});
  if (!b.run.error.empty())
    co_return std::unexpected(b.run.error);
  if (!b.run.runs.empty() && !b.run.runs.back().error.empty())
    co_return std::unexpected(b.run.runs.back().error);
  write_stamp(job, stamp, b.run);
  read_back(b, o, opt, match);
  co_return b;
}

} // namespace detail

/// Whether `b` is a build with upLaTeX that stopped at its PDF writer for
/// want of the Japanese fonts.
[[nodiscard]] bool lacks_japanese_fonts(const Built& b)
{
  return b.program.stem() == "uplatex" && !b.run.runs.empty() &&
         detail::writer_lacks_font(b.run.runs.back().output).has_value();
}

/// Build the deck as written, with `edited`, unsaved bytes by path, in
/// place of what is on disk. `d` and `o` must be read with those edits. A
/// stop request ends the task with the error `stopped`.
[[nodiscard]] engine::Task<std::expected<Built, std::string>> build_task(beamer::Deck d, beamer::Outline o,
                                                                         Files edited, Options opt)
{ return detail::build_in(std::move(d), std::move(o), std::move(edited), std::move(opt), "copy", "out", -1, true); }

/// `build_task` on a loop of its own; a stop request on `stop` ends it.
[[nodiscard]] std::expected<Built, std::string> build(const beamer::Deck& d, const beamer::Outline& o,
                                                      const Files& edited, const Options& opt,
                                                      std::stop_token stop = {})
{ return engine::run_blocking(build_task(d, o, edited, opt), std::move(stop)); }

/// A truth build read back by `last_build`, and whether it matches the
/// current inputs.
struct LastBuild
{
  /// Without its problems when not `current`, since their lines may have
  /// moved.
  Built built;
  bool current{false};
};

/// The last truth build in `opt.folder`, read back onto `o` without running
/// TeX or touching its folders. It is current when a build of these inputs
/// would reuse it. Nothing when there is none or the last one failed.
[[nodiscard]] std::optional<LastBuild> last_build(const beamer::Deck& d, const beamer::Outline& o, const Files& edited,
                                                  const Options& opt)
{
  auto prepared = detail::prepare(d, edited, opt, "copy", "out", -1);
  if (!prepared)
    return std::nullopt;
  auto run = detail::read_run(prepared->job, {});
  if (!run)
    return std::nullopt;
  const std::string stamp = detail::stamp_for(d, edited, *prepared);
  LastBuild last{std::move(prepared->built), false};
  last.current = !stamp.empty() && detail::read_run(prepared->job, stamp).has_value();
  last.built.run = std::move(*run);
  last.built.reused = true;
  detail::read_back(last.built, o, opt, true);
  if (!last.current)
    last.built.reports.clear();
  return last;
}

/// Whether the frame has the `fragile` option.
[[nodiscard]] bool has_fragile(const FrameView& v, std::string_view bytes)
{
  return std::ranges::any_of(v.options, [&](const Option& op) { return text(op.key, bytes) == "fragile"; });
}

/// Whether the locator build can make this frame fragile, so its lines are
/// located one by one. Beamer finds a fragile frame's end line by line, so
/// only spaces may come before `\end{frame}` on its line, or TeX reads on to
/// the end of the file. The body also must not be a single blank line, as a
/// new frame's is, because Beamer then misses the end too. Other frames are
/// located only to their `\end{frame}` line.
[[nodiscard]] bool can_be_fragile(const FrameView& v, std::string_view bytes)
{
  static constexpr std::string_view end = "\\end{frame}";
  const std::string_view frame = text(v.span, bytes);
  if (!frame.ends_with(end))
    return false;
  const std::size_t at = v.span.end - end.size();
  std::size_t start = at;
  while (start > 0 && bytes[start - 1] != '\n')
    --start;
  auto blank = [](std::string_view s) { return std::ranges::all_of(s, [](char c) { return c == ' ' || c == '\t'; }); };
  if (!blank(bytes.substr(start, at - start)))
    return false;
  // The body: the lines between the frame's first line and its last.
  const std::size_t first_end = bytes.find('\n', v.span.begin);
  if (first_end == std::string_view::npos || first_end + 1 >= start)
    return true;
  const std::string_view body = bytes.substr(first_end + 1, start - first_end - 1);
  return std::ranges::count(body, '\n') != 1 || !blank(body.substr(0, body.size() - 1));
}

namespace detail
{

/// Rewrite each overlay wrapper whose braces span lines, such as
/// `\uncover<2->{…}`, as its environment on the same lines. TeX reads a
/// command's argument whole before typesetting it, so SyncTeX gives every
/// line inside the line of the closing brace, while an environment's body is
/// read as it goes. The pages come out the same, pixel for pixel.
void wrapper_splices(std::span<const Block> blocks, std::string_view bytes, std::set<std::size_t>& done,
                     std::vector<Splice>& out)
{
  static constexpr std::array commands{"uncover", "only", "visible", "invisible"};
  for (const Block& b : blocks)
  {
    wrapper_splices(b.children, bytes, done, out);
    const Overlay& ov = b.overlay;
    if (ov.form != OverlayForm::wrapper || ov.group.size() < 2)
      continue;
    if (!done.insert(ov.group.begin).second)
      continue;
    const std::string_view group = text(ov.group, bytes);
    if (group.find('\n') == std::string_view::npos)
      continue;
    std::string_view name = text(ov.command, bytes);
    if (name.starts_with('\\'))
      name.remove_prefix(1);
    if (std::ranges::find(commands, name) == commands.end())
      continue;
    // The command's span may leave out its backslash.
    const std::size_t start =
      ov.command.begin > 0 && bytes[ov.command.begin - 1] == '\\' ? ov.command.begin - 1 : ov.command.begin;
    const Span head{start, ov.group.begin + 1};
    const std::string_view written = text(head, bytes);
    const std::string_view spec = text(ov.spec, bytes);
    // Only the plain shape: command, <spec>, opening brace, on one line.
    if (written != std::format("\\{}<{}>{{", name, spec))
      continue;
    out.push_back({head, std::format("\\begin{{{}env}}<{}>", name, spec)});
    out.push_back({{ov.group.end - 1, ov.group.end}, std::format("\\end{{{}env}}", name)});
  }
}

} // namespace detail

/// Every file of the deck as the locator build compiles it. Frames get
/// `fragile` on their existing line and multi-line overlay wrappers become
/// environments, so SyncTeX names real lines. No line moves.
[[nodiscard]] std::expected<Files, std::string> locator_files(const beamer::Deck& d, const beamer::Outline& o)
{
  std::map<std::filesystem::path, std::vector<Splice>> splices;
  for (const beamer::OutlineEntry& e : o.entries)
  {
    if (e.kind != beamer::OutlineKind::frame || e.file == nullptr)
      continue;
    auto& list = splices[*e.file];
    std::set<std::size_t> done;
    detail::wrapper_splices(e.view.blocks, e.bytes, done, list);
    if (has_fragile(e.view, e.bytes) || !can_be_fragile(e.view, e.bytes))
      continue;
    auto edit = beamer::set_option(e.bytes, beamer::frame_options(e.view), "fragile", std::nullopt);
    if (!edit)
      return std::unexpected(std::format("{}:{}: {}", e.file->string(), e.line, edit.error()));
    list.insert(list.end(), edit->begin(), edit->end());
  }
  Files out;
  for (const auto& [path, file] : d.files)
  {
    auto& list = splices[path];
    std::ranges::sort(list, {}, [](const Splice& s) { return s.range.begin; });
    auto bytes = deck::apply(file.bytes, list);
    if (!bytes)
      return std::unexpected(std::format("{}: {}", path.string(), bytes.error()));
    out[path] = std::move(*bytes);
  }
  return out;
}

/// The locator build, and whether its answers can be used.
struct Locator
{
  Built built;
  beamer::SyncTex sync;
  /// Why the locator cannot be used, such as no PDF or pages that differ
  /// from the truth build's; empty when usable.
  std::string unusable;
  /// Each SyncTeX input as the original file, when it is one; resolved once.
  std::map<int, std::optional<std::filesystem::path>> sources;
  /// The `.bbl` file BibTeX wrote, if any, which a bibliography's lines are
  /// typeset from.
  std::string bbl;
};

/// Build the locator copy and read its SyncTeX data. `truth` is the truth
/// build of the same bytes, whose pages the locator's must match. A stop
/// request ends the task with the error `stopped`.
[[nodiscard]] engine::Task<std::expected<Locator, std::string>> build_locator_task(beamer::Deck d, beamer::Outline o,
                                                                                   Built truth, Options opt)
{
  auto files = locator_files(d, o);
  if (!files)
    co_return std::unexpected(files.error());
  auto built = co_await detail::build_in(std::move(d), std::move(o), std::move(*files), std::move(opt), "locator-copy",
                                         "locator-out", -1, false);
  if (!built)
    co_return std::unexpected(built.error());
  Locator l{std::move(*built), {}, {}, {}, {}};
  const auto name =
    l.built.run.pdf ? std::filesystem::path{*l.built.run.pdf}.replace_extension(".synctex") : std::filesystem::path{};
  if (!l.built.run.pdf)
  {
    l.unusable = QT_TRANSLATE_NOOP("Messages", "the locator build made no PDF");
  }
  else if (l.built.log.pages != truth.log.pages || l.built.tex_nav != truth.tex_nav)
  {
    l.unusable = std::format(QT_TRANSLATE_NOOP("Messages", "the locator build made {} pages, the truth build {}"),
                             l.built.log.pages, truth.log.pages);
  }
  else if (auto bytes = engine::read_file(name); !bytes)
  {
    l.unusable = bytes.error();
  }
  else if (auto sync = beamer::read_synctex(*bytes); !sync)
  {
    l.unusable = sync.error();
  }
  else
  {
    l.sync = std::move(*sync);
    // Use the truth build's assignment of pages to frames.
    l.built.nav = truth.nav;
    l.built.generated_nav = truth.generated_nav;
    l.built.other_nav = truth.other_nav;
    l.built.sections = truth.sections;
    for (const auto& [tag, input] : l.sync.inputs)
      if (!input.ends_with(".vrb"))
        l.sources[tag] = engine::to_source(l.built.shadow, std::filesystem::path{input}.lexically_normal());
    l.bbl = engine::read_file(std::filesystem::path{*l.built.run.pdf}.replace_extension(".bbl")).value_or("");
  }
  co_return l;
}

/// `build_locator_task` on a loop of its own; a stop request on `stop`
/// ends it.
[[nodiscard]] std::expected<Locator, std::string> build_locator(const beamer::Deck& d, const beamer::Outline& o,
                                                                const Built& truth, const Options& opt,
                                                                std::stop_token stop = {})
{ return engine::run_blocking(build_locator_task(d, o, truth, opt), std::move(stop)); }

/// Builds for handing out or for the presenter's notes. Only the root
/// file's preamble changes, in the copy, and the result is never shown in
/// the editor. The pages described below were checked with pdflatex,
/// xelatex and lualatex.
enum class Variant : std::uint8_t
{
  /// Beamer's `handout` mode, one page per frame with `<handout:…>`
  /// honored. `per_sheet` 2 or 4 puts that many on a sheet with pgfpages.
  handout,
  /// Each slide with its notes page on the right, so the truth build's
  /// pages twice as wide.
  notes_beside,
  /// The slides, with each slide of a frame that has notes followed by its
  /// notes page.
  notes_pages,
};

struct VariantOptions
{
  Variant variant{Variant::handout};
  /// Frames on a handout's sheet: 1, 2 or 4.
  int per_sheet{1};
  /// The paper for 2 or 4 a sheet, `a4paper` or `letterpaper`.
  std::string paper{"a4paper"};
  /// For `notes_beside`, the truth build's page count, which must match so
  /// page n's notes belong to slide n. 0 skips the check.
  int truth_pages{0};
};

/// The folder names of a variant's copy and output, beside the truth
/// build's `copy` and `out`.
[[nodiscard]] std::string_view variant_name(Variant v)
{
  switch (v)
  {
    case Variant::handout:
      return "handout";
    case Variant::notes_beside:
      return "notes-beside";
    case Variant::notes_pages:
      return "notes-pages";
  }
  return "variant";
}

/// `edited` with the root file changed for the variant.
[[nodiscard]] std::expected<Files, std::string> variant_files(const beamer::Deck& d, const Files& edited,
                                                              const VariantOptions& v)
{
  if (v.per_sheet != 1 && v.per_sheet != 2 && v.per_sheet != 4)
    //: A handout's slides per printed sheet: {} is the number asked for.
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "a handout puts 1, 2 or 4 slides on a sheet, not {}"), v.per_sheet));
  if (v.paper != "a4paper" && v.paper != "letterpaper")
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}`: a4paper or letterpaper only"), v.paper));
  const beamer::SourceFile& root = d.files.at(d.root);
  std::vector<Splice> splices;
  std::vector<std::string> lines;
  switch (v.variant)
  {
    case Variant::handout:
    {
      const auto list = beamer::class_options(root.bytes, root.tree);
      if (!list)
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the root file has no \\documentclass"));
      static constexpr std::array<std::string_view, 2> modes{"handout", "trans"};
      auto edit = beamer::set_choice_option(root.bytes, *list, modes, "handout");
      if (!edit)
        return std::unexpected(edit.error());
      splices = std::move(*edit);
      if (v.per_sheet > 1)
      {
        lines.emplace_back("\\usepackage{pgfpages}");
        lines.push_back(std::format("\\pgfpagesuselayout{{{} on 1}}[{},border shrink=5mm]", v.per_sheet, v.paper));
      }
      break;
    }
    case Variant::notes_beside:
      lines.emplace_back("\\setbeameroption{show notes on second screen=right}");
      break;
    case Variant::notes_pages:
      lines.emplace_back("\\setbeameroption{show notes}");
      break;
  }
  if (!lines.empty())
  {
    auto added = beamer::add_preamble_lines(root.bytes, root.tree, lines);
    if (!added)
      return std::unexpected(added.error());
    splices.insert(splices.end(), added->begin(), added->end());
  }
  std::ranges::sort(splices, {}, [](const Splice& s) { return s.range.begin; });
  auto bytes = deck::apply(root.bytes, splices);
  if (!bytes)
    return std::unexpected(std::format("{}: {}", d.root.string(), bytes.error()));
  Files out = edited;
  out[d.root] = std::move(*bytes);
  return out;
}

/// A built variant with its PDF's bytes, kept because the next build of the
/// same variant replaces the file.
struct VariantBuilt
{
  Built built;
  std::shared_ptr<const std::string> pdf;
};

/// Build a variant of the deck as written, `edited` included, in folders
/// of its own. Fails when TeX made no PDF, or when `notes_beside` makes a
/// different page count than the truth build. A stop request ends the task
/// with the error `stopped`.
[[nodiscard]] engine::Task<std::expected<VariantBuilt, std::string>>
build_variant_task(beamer::Deck d, beamer::Outline o, Files edited, Options opt, VariantOptions v)
{
  auto files = variant_files(d, edited, v);
  if (!files)
    co_return std::unexpected(files.error());
  const std::string name{variant_name(v.variant)};
  auto built = co_await detail::build_in(std::move(d), std::move(o), std::move(*files), std::move(opt), name + "-copy",
                                         name + "-out", 0, false);
  if (!built)
    co_return std::unexpected(built.error());
  if (!built->run.pdf)
  {
    const auto error = std::ranges::find_if(
      built->reports, [](const beamer::Report& r) { return r.message.severity == beamer::Severity::error; });
    co_return std::unexpected(error != built->reports.end()
                                ? std::format(QT_TRANSLATE_NOOP("Messages", "TeX made no PDF: {}"), error->message.text)
                                : std::string{QT_TRANSLATE_NOOP("Messages", "TeX made no PDF")});
  }
  if (v.variant == Variant::notes_beside && v.truth_pages > 0 && built->log.pages != v.truth_pages)
    co_return std::unexpected(counted(
      std::format(QT_TRANSLATE_N_NOOP("Messages", "the notes build made %n page(s), the slides {}"), v.truth_pages),
      static_cast<std::size_t>(built->log.pages)));
  auto bytes = engine::read_file(*built->run.pdf);
  if (!bytes)
    co_return std::unexpected(bytes.error());
  co_return VariantBuilt{std::move(*built), std::make_shared<const std::string>(std::move(*bytes))};
}

/// `build_variant_task` on a loop of its own; a stop request on `stop`
/// ends it.
[[nodiscard]] std::expected<VariantBuilt, std::string> build_variant(const beamer::Deck& d, const beamer::Outline& o,
                                                                     const Files& edited, const Options& opt,
                                                                     const VariantOptions& v, std::stop_token stop = {})
{ return engine::run_blocking(build_variant_task(d, o, edited, opt, v), std::move(stop)); }

/// A place in the source.
struct Place
{
  std::filesystem::path file;
  std::size_t line{0};
  /// 1-based, in presentation order.
  std::optional<std::size_t> frame;
  /// The innermost block holding the line, indexed from 0, though
  /// `beambu outline --paths` writes paths from 1. Empty when the line is in
  /// no block, such as the title.
  beamer::BlockPath block;
  /// Whether the theme drew it around the frame, as a title bar, navigation
  /// or footer, rather than a line of the frame. `line` is then the frame's
  /// end.
  bool theme{false};
};

namespace detail
{

/// The frame (1-based) whose pages hold `page`.
[[nodiscard]] std::optional<std::size_t> frame_of_page(std::span<const beamer::FramePages> nav, int page)
{
  for (std::size_t i = 0; i < nav.size(); ++i)
    if (nav[i].first <= page && page <= nav[i].last)
      return i + 1;
  return std::nullopt;
}

[[nodiscard]] const beamer::OutlineEntry* frame_entry(const beamer::Outline& o, std::size_t frame)
{
  std::size_t n = 0;
  for (const beamer::OutlineEntry& e : o.entries)
    if (e.kind == beamer::OutlineKind::frame && ++n == frame)
      return &e;
  return nullptr;
}

/// Whether a line can have put text on the page: not blank, and not only
/// `\begin{…}`, `\end{…}`, braces and spaces.
[[nodiscard]] bool has_text(std::string_view l)
{
  while (!l.empty())
  {
    const char c = l.front();
    if (c == ' ' || c == '\t' || c == '\r' || c == '{' || c == '}')
    {
      l.remove_prefix(1);
      continue;
    }
    if (c == '%')
      return false;
    if (l.starts_with("\\begin{") || l.starts_with("\\end{"))
    {
      const std::size_t close = l.find('}');
      if (close == std::string_view::npos)
        return true;
      l.remove_prefix(close + 1);
      continue;
    }
    return true;
  }
  return false;
}

/// `line`, or when it holds no text, the nearest line above it that does,
/// stopping at `first`. TeX breaks a paragraph into lines at its end, such
/// as a blank line or an `\end`, and a visual line that holds only the
/// paragraph's last word carries no other line.
[[nodiscard]] std::size_t text_line(std::string_view bytes, std::size_t first, std::size_t line)
{
  std::vector<std::string_view> lines;
  for (const auto part : std::views::split(bytes, '\n'))
    lines.emplace_back(part.begin(), part.end());
  for (std::size_t l = line; l > first && l <= lines.size(); --l)
    if (has_text(lines[l - 1]))
      return l;
  return line;
}

/// The innermost block whose span holds `line`.
void deepest(std::span<const Block> blocks, std::string_view bytes, std::size_t line, beamer::BlockPath& path)
{
  for (std::size_t i = 0; i < blocks.size(); ++i)
  {
    const Block& b = blocks[i];
    const std::size_t first = line_of(bytes, b.span.begin);
    const std::size_t last = line_of(bytes, b.span.end > 0 ? b.span.end - 1 : 0);
    if (line < first || line > last)
      continue;
    path.push_back(i);
    deepest(b.children, bytes, line, path);
    return;
  }
}

/// Whether line `p.line` of `p.file` holds `word`'s letters and digits in
/// order. Punctuation is left out, since TeX may have made it from markup.
/// False when there are none to look for.
[[nodiscard]] bool line_holds(const beamer::Outline& o, const Place& p, std::string_view word)
{
  std::string core;
  for (const char c : word)
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
        static_cast<unsigned char>(c) >= 0x80)
      core += c;
  if (core.empty())
    return false;
  const auto e = std::ranges::find_if(
    o.entries, [&](const beamer::OutlineEntry& x) { return x.file != nullptr && *x.file == p.file; });
  if (e == o.entries.end() || p.line == 0)
    return false;
  std::string_view bytes = e->bytes;
  for (std::size_t n = 1; n < p.line; ++n)
  {
    const std::size_t next = bytes.find('\n');
    if (next == std::string_view::npos)
      return false;
    bytes.remove_prefix(next + 1);
  }
  return bytes.substr(0, bytes.find('\n')).find(core) != std::string_view::npos;
}

} // namespace detail

/// Where a SyncTeX record of `page` comes from: file, line, frame, and
/// whether the theme drew it. `source_of` adds the block.
[[nodiscard]] std::optional<Place> source_line(const Locator& l, const beamer::Outline& o, int page,
                                               const beamer::SyncRecord& r)
{
  const auto input = l.sync.inputs.find(r.tag);
  if (input == l.sync.inputs.end() || r.line == 0)
    return std::nullopt;
  Place p;
  p.frame = detail::frame_of_page(l.built.nav, page);
  const beamer::OutlineEntry* e =
    p.frame && o.frames == l.built.nav.size() ? detail::frame_entry(o, *p.frame) : nullptr;
  if (e != nullptr && e->file == nullptr)
    e = nullptr;
  const bool from_vrb = std::string_view{input->second}.ends_with(".vrb");
  if (from_vrb)
  {
    if (e == nullptr)
      return std::nullopt;
    p.file = *e->file;
    p.line = detail::text_line(e->bytes, e->line, beamer::vrb_line(e->view, e->bytes, r.line));
  }
  else
  {
    const auto file = l.sources.find(r.tag);
    if (file == l.sources.end())
      return std::nullopt;
    const std::optional<std::filesystem::path>& source = file->second;
    if (!source)
      return std::nullopt;
    p.file = *source;
    p.line = r.line;
  }
  if (e == nullptr || *e->file != p.file)
    return p;
  // A fragile frame's body comes from the .vrb file. Records at its own
  // \end{frame} line were drawn as the frame was finished, so they are the
  // theme's title bar, navigation and footer.
  const std::size_t end_line = e->line + static_cast<std::size_t>(std::ranges::count(text(e->span, e->bytes), '\n'));
  p.theme = !from_vrb && p.line == end_line && (has_fragile(e->view, e->bytes) || can_be_fragile(e->view, e->bytes));
  return p;
}

/// Where a SyncTeX record of `page` comes from in the source, the block
/// holding its line included.
[[nodiscard]] std::optional<Place> source_of(const Locator& l, const beamer::Outline& o, int page,
                                             const beamer::SyncRecord& r)
{
  auto p = source_line(l, o, page, r);
  if (!p || p->theme || !p->frame)
    return p;
  const beamer::OutlineEntry* e = detail::frame_entry(o, *p->frame);
  if (e != nullptr && e->file != nullptr && *e->file == p->file)
    detail::deepest(e->view.blocks, e->bytes, p->line, p->block);
  return p;
}

} // namespace deck::compile

namespace deck::compile::detail
{

/// The smallest line box of `rs` holding (x, y); the last such when two
/// are the same size.
[[nodiscard]] std::optional<std::size_t> smallest_box_at(std::span<const beamer::SyncRecord> rs, double x, double y)
{
  std::optional<std::size_t> best;
  double best_area = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < rs.size(); ++i)
  {
    const beamer::SyncRecord& r = rs[i];
    if (r.kind != beamer::SyncKind::hbox && r.kind != beamer::SyncKind::void_hbox)
      continue;
    const auto [left, top, right, bottom] = r.area();
    if (x < left || x > right || y < top || y > bottom)
      continue;
    const double area = (right - left) * (bottom - top);
    if (area <= best_area)
    {
      best = i;
      best_area = area;
    }
  }
  return best;
}

/// The mark chosen and, when the marks either side of x disagree about the
/// line, the other one.
struct Picked
{
  const beamer::SyncRecord* chosen{nullptr};
  const beamer::SyncRecord* other{nullptr};
};

/// Of the `wanted` marks on `line_box`'s baseline, the one that names the
/// line at x (see `mark_at`).
[[nodiscard]] Picked pick_mark(std::span<const beamer::SyncRecord> rs, const beamer::SyncRecord& line_box, double x,
                               bool (*wanted)(const beamer::SyncRecord&))
{
  const auto [left, top, right, bottom] = line_box.area();
  const beamer::SyncRecord* right_of = nullptr;
  const beamer::SyncRecord* left_of = nullptr;
  const beamer::SyncRecord* last = nullptr;
  for (const beamer::SyncRecord& r : rs)
  {
    if (r.is_box() || !wanted(r) || std::abs(r.y - line_box.y) > 0.01)
      continue;
    // Marks at the box's right edge are the line's end padding.
    if (r.x < left - 0.01 || r.x > right - 0.01)
      continue;
    if (r.x >= x && (right_of == nullptr || r.x < right_of->x))
      right_of = &r;
    if (r.x < x && (left_of == nullptr || r.x > left_of->x))
      left_of = &r;
    if (last == nullptr || r.x >= last->x)
      last = &r;
  }
  if (right_of == nullptr)
    return {left_of, nullptr};
  const bool disagree = left_of != nullptr && (left_of->tag != right_of->tag || left_of->line != right_of->line);
  if (disagree && right_of == last)
    return {left_of, right_of};
  return {right_of, disagree ? left_of : nullptr};
}

// A line box carries the line where its paragraph ended, but the spaces
// between words carry the line each was read on. The space right of a word
// is on the word's own line, even where the source wraps, except after a
// paragraph's last word, where the end-of-paragraph space is read on the
// next line. So take the glue or kern on the box's baseline just right of x,
// unless it is the last one there and the one left of x disagrees. Failing
// glue and kerns, pick any mark the same way; failing that, `chosen` is null
// and the box decides.
[[nodiscard]] Picked mark_at(std::span<const beamer::SyncRecord> rs, const beamer::SyncRecord& line_box, double x)
{
  Picked picked = pick_mark(rs, line_box, x, [](const beamer::SyncRecord& r) {
    return r.kind == beamer::SyncKind::glue || r.kind == beamer::SyncKind::kern;
  });
  if (picked.chosen == nullptr)
    picked = pick_mark(rs, line_box, x, [](const beamer::SyncRecord&) { return true; });
  return picked;
}

} // namespace deck::compile::detail

export namespace deck::compile
{

/// The key of the bibliography entry BibTeX typeset at (`x`, `y`) on
/// `page`: the `\bibitem` above the `.bbl` line SyncTeX gives for the
/// smallest line box there. biber's bibliography is typeset from macros
/// SyncTeX cannot trace to an entry, so its entries are found by their PDF
/// anchors instead.
[[nodiscard]] std::optional<std::string> citation_at(const Locator& l, int page, double x, double y)
{
  if (!l.unusable.empty() || l.bbl.empty())
    return std::nullopt;
  const auto it = std::ranges::find(l.sync.pages, page, &beamer::SyncPage::number);
  if (it == l.sync.pages.end())
    return std::nullopt;
  const std::optional<std::size_t> best = detail::smallest_box_at(it->records, x, y);
  if (!best)
    return std::nullopt;
  const beamer::SyncRecord& r = it->records[*best];
  const auto input = l.sync.inputs.find(r.tag);
  if (input == l.sync.inputs.end() || !input->second.ends_with(".bbl"))
    return std::nullopt;
  return beamer::bbl_key_at(l.bbl, r.line);
}

/// What is drawn at (x, y), in points from the top-left of the 1-based
/// `page`. The smallest line box at the point is found, and a mark on its
/// baseline names the line, as `mark_at` describes. `word`, the word the PDF
/// draws there if known, settles which of two lines the marks either side of
/// it name.
[[nodiscard]] std::optional<Place> locate(const Locator& l, const beamer::Outline& o, int page, double x, double y,
                                          std::string_view word = {})
{
  if (!l.unusable.empty())
    return std::nullopt;
  const auto it = std::ranges::find(l.sync.pages, page, &beamer::SyncPage::number);
  if (it == l.sync.pages.end())
    return std::nullopt;
  const std::vector<beamer::SyncRecord>& rs = it->records;

  const std::optional<std::size_t> best = detail::smallest_box_at(rs, x, y);
  if (!best)
    return std::nullopt;

  const beamer::SyncRecord& line_box = rs[*best];
  const detail::Picked picked = detail::mark_at(rs, line_box, x);
  if (picked.chosen == nullptr)
    return source_of(l, o, page, line_box);
  auto place = source_of(l, o, page, *picked.chosen);
  // `mark_at` infers paragraph ends from the marks alone, and TeX does not
  // always mark them that way: in TeX Live 2026, the space after a line's
  // last word before a \vspace carries the \vspace's line. So the other mark
  // wins when its line holds the clicked word and the chosen one's does not.
  if (!word.empty() && picked.other != nullptr && place)
    if (auto other = source_of(l, o, page, *picked.other);
        other && !detail::line_holds(o, *place, word) && detail::line_holds(o, *other, word))
      return other;
  return place;
}

/// A rectangle on a page, in points from its top-left.
struct Area
{
  int page{0};
  double left{0};
  double top{0};
  double right{0};
  double bottom{0};
};

} // namespace deck::compile

namespace deck::compile::detail
{

/// The lines of the frame's file, to tell lines with content from those
/// without, such as blank lines, `\end{…}` or a closing brace.
struct FrameLines
{
  std::vector<std::string_view> lines;

  /// Whether lines `from`…`to` hold nothing that puts text on the page.
  [[nodiscard]] bool structural(std::size_t from, std::size_t to) const
  {
    if (to > lines.size())
      return false;
    for (std::size_t n = from; n <= to; ++n)
      if (has_text(lines[n - 1]))
        return false;
    return true;
  }
};

/// A line box's source lines. `counts` says how many of its kerns, glue and
/// math were read from each line of the frame's file, in the order first
/// seen. `current` is the line of its first `x` record, which, like the box,
/// carries where the paragraph ended, so a paragraph's wrapped lines start
/// with one from the next \item's line.
struct BoxMarks
{
  std::vector<std::pair<std::size_t, int>> counts;
  std::optional<std::size_t> current;
};

/// The line boxes of a page with marks from `file`, in the order first seen.
struct PageBoxes
{
  std::map<std::size_t, BoxMarks> boxes;
  std::vector<std::size_t> order;
};

/// Each line box of `p` with the lines of `file` its marks were read from.
[[nodiscard]] PageBoxes page_boxes(const Locator& l, const beamer::Outline& o, const std::filesystem::path& file,
                                   const beamer::SyncPage& p)
{
  PageBoxes out;
  // Records repeat their input and line many times over, so each pair is
  // resolved once per page.
  std::map<std::pair<int, std::size_t>, std::optional<std::size_t>> line_in_file;
  for (const beamer::SyncRecord& r : p.records)
  {
    if (r.is_box())
      continue;
    std::optional<std::size_t> up = r.parent;
    while (up && (p.records[*up].kind != beamer::SyncKind::hbox || p.records[*up].width == 0))
      up = p.records[*up].parent;
    if (!up)
      continue;
    auto [it, fresh] = line_in_file.try_emplace({r.tag, r.line}, std::nullopt);
    if (fresh)
    {
      const auto place = source_line(l, o, p.number, r);
      if (place && !place->theme && place->file == file)
        it->second = place->line;
    }
    // Skip marks from elsewhere, such as beamer's own files for colors and
    // overlays.
    if (!it->second)
      continue;
    auto [box, added] = out.boxes.try_emplace(*up);
    if (added)
      out.order.push_back(*up);
    if (r.kind == beamer::SyncKind::current)
    {
      if (!box->second.current)
        box->second.current = *it->second;
      continue;
    }
    auto& counts = box->second.counts;
    if (auto c = std::ranges::find(counts, *it->second, &std::pair<std::size_t, int>::first); c != counts.end())
      ++c->second;
    else
      counts.emplace_back(*it->second, 1);
  }
  return out;
}

/// The line most of a box's marks were read from, with the first seen
/// breaking a tie; otherwise the line of its first `x` record.
[[nodiscard]] std::optional<std::size_t> box_line(const BoxMarks& m)
{
  std::optional<std::size_t> line = m.current;
  int most = 0;
  for (const auto& [at, n] : m.counts)
    if (n > most)
    {
      most = n;
      line = at;
    }
  return line;
}

/// A page's line boxes by where their line lies against the block's.
struct SortedBoxes
{
  std::vector<std::size_t> own;
  std::vector<std::size_t> trailing;
  std::vector<std::size_t> others;
};

// A box belongs to the block when most of its marks were read from the
// block's lines. A majority is needed because a paragraph's closing
// \parfillskip sits on its last line but is read at the next \item, and the
// next part of a paragraph may start with glue from the part before. A box
// whose marks come from lines after the block that hold nothing of their own
// is the block's last line, since a paragraph's last word alone on its line
// has only that glue.
[[nodiscard]] SortedBoxes sort_boxes(const PageBoxes& marks, std::size_t first, std::size_t last,
                                     const FrameLines& source)
{
  SortedBoxes out;
  for (const std::size_t box : marks.order)
  {
    const std::optional<std::size_t> line = box_line(marks.boxes.at(box));
    if (!line)
      continue;
    if (*line >= first && *line <= last)
      out.own.push_back(box);
    else if (*line > last && source.structural(last + 1, *line))
      out.trailing.push_back(box);
    else
      out.others.push_back(box);
  }
  return out;
}

/// `area` grown to take in line box `box` of `p`.
void add_box(std::optional<Area>& area, const beamer::SyncPage& p, std::size_t box)
{
  const auto [left, top, right, bottom] = p.records[box].area();
  if (!area)
  {
    area = Area{p.number, left, top, right, bottom};
  }
  else
  {
    area->left = std::min(area->left, left);
    area->top = std::min(area->top, top);
    area->right = std::max(area->right, right);
    area->bottom = std::max(area->bottom, bottom);
  }
}

/// Whether record `inner` of `p` lies inside box `outer`.
[[nodiscard]] bool box_holds(const beamer::SyncPage& p, std::size_t outer, std::size_t inner)
{
  for (std::optional<std::size_t> up = p.records[inner].parent; up; up = p.records[*up].parent)
    if (*up == outer)
      return true;
  return false;
}

/// Where lines `first`…`last` of `file` are drawn on page `p`, if they are.
[[nodiscard]] std::optional<Area> page_area(const Locator& l, const beamer::Outline& o,
                                            const std::filesystem::path& file, std::size_t first, std::size_t last,
                                            const FrameLines& source, const beamer::SyncPage& p)
{
  std::optional<Area> area;
  const PageBoxes marks = page_boxes(l, o, file, p);
  const SortedBoxes sorted = sort_boxes(marks, first, last, source);
  // Skip boxes that also hold another block's lines. A row of columns is
  // read mostly where the last column starts and holds the first column
  // too, so the second column would be outlined across the whole row.
  auto shared = [&](std::size_t box) {
    return std::ranges::any_of(sorted.others, [&](std::size_t held) { return box_holds(p, box, held); });
  };
  for (const std::size_t box : sorted.own)
    if (!shared(box))
      add_box(area, p, box);
  for (const std::size_t box : sorted.trailing)
    if (!shared(box))
      add_box(area, p, box);
  // A block that shares every line with a larger one, such as a short part
  // of a paragraph, takes each line it has a mark on.
  if (!area)
    for (const std::size_t box : marks.order)
    {
      const BoxMarks& m = marks.boxes.at(box);
      if (std::ranges::any_of(m.counts, [&](const auto& c) { return c.first >= first && c.first <= last; }))
        add_box(area, p, box);
    }
  return area;
}

} // namespace deck::compile::detail

export namespace deck::compile
{

/// Where the lines `first`…`last` of `file` are drawn on the pages of
/// `frame`: per page, the union of the line boxes that come from them.
[[nodiscard]] std::vector<Area> drawn(const Locator& l, const beamer::Outline& o, std::size_t frame,
                                      const std::filesystem::path& file, std::size_t first, std::size_t last)
{
  std::vector<Area> out;
  if (!l.unusable.empty() || frame == 0 || frame > l.built.nav.size())
    return out;
  const beamer::FramePages pages = l.built.nav[frame - 1];
  const beamer::OutlineEntry* entry = detail::frame_entry(o, frame);
  const std::string_view bytes =
    entry != nullptr && entry->file != nullptr && *entry->file == file ? entry->bytes : std::string_view{};
  detail::FrameLines source;
  for (const auto part : std::views::split(bytes, '\n'))
    source.lines.emplace_back(part.begin(), part.end());
  for (const beamer::SyncPage& p : l.sync.pages)
  {
    if (p.number < pages.first || p.number > pages.last)
      continue;
    if (auto area = detail::page_area(l, o, file, first, last, source, p))
      out.push_back(*area);
  }
  return out;
}

/// Where a block of `frame` is drawn.
[[nodiscard]] std::vector<Area> drawn(const Locator& l, const beamer::Outline& o, std::size_t frame, const Block& b)
{
  const beamer::OutlineEntry* e = detail::frame_entry(o, frame);
  if (e == nullptr || e->file == nullptr)
    return {};
  return drawn(l, o, frame, *e->file, line_of(e->bytes, b.span.begin),
               line_of(e->bytes, b.span.end > 0 ? b.span.end - 1 : 0));
}

} // namespace deck::compile
