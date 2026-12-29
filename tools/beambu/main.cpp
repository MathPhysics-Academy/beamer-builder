// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// beambu is the command-line front end to the deck reader and its edits.
//
//   beambu outline [--paths] <root.tex>
//   beambu build <root.tex> [build options]
//   beambu edit <root.tex> <frame> <action> [arguments] [--write] [--build]
//   beambu edit <root.tex> --section <n> rename <title> | delete [--write]
//   beambu locate <root.tex> <page> <x> <y> | <frame> --block <path> | --words <page>
//   beambu catalog
//   beambu version
//
// `edit` prints what would change as a diff. Files are written only with
// --write, and only if they have not changed on disk since they were read.
// `build` compiles a deck in a copy of its folder; with `edit --build`, the
// copy holds the unsaved edit.

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#include <signal.h>
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

namespace
{

/// Requested on Ctrl-C or TERM to stop the running build, TeX and its
/// children included. TeX runs in its own process group, which a Ctrl-C at
/// the terminal does not reach, so without this it kept running. On Windows,
/// Ctrl-Break and closing the console request it too. TeX's job ends with
/// beambu there anyway, but this way beambu exits 130 as it does elsewhere.
std::stop_source& interrupted()
{
  static std::stop_source s;
  return s;
}

#if defined(_WIN32)
BOOL WINAPI on_console_event(DWORD)
{
  // Windows calls this on a thread of its own.
  interrupted().request_stop();
  return TRUE;
}
#endif

#if !defined(_WIN32)
/// Does nothing: with a handler, SIGUSR1 is kept for sigwait even where the
/// signals beambu was started with are ignored.
extern "C" void wake_signal(int) {}
#endif

/// Handles Ctrl-C and TERM while it lives. It lives in run_tool so its thread
/// is joined before beambu's statics are destroyed; otherwise a signal during
/// exit could reach a stop_source that is already gone.
class SignalStop
{
public:
  SignalStop()
  {
    // Create it before any signal arrives, so a handler only uses it.
    (void)interrupted();
#if defined(_WIN32)
    ::SetConsoleCtrlHandler(on_console_event, TRUE);
#else
    // Block them before any other thread starts, so every thread inherits
    // the mask and none is interrupted mid-call; one thread waits for them.
    sigemptyset(&wanted_);
    // The parentheses call the function, not macOS's macro, whose
    // int-to-unsigned conversion trips -Wsign-conversion.
    (sigaddset)(&wanted_, SIGINT);
    (sigaddset)(&wanted_, SIGTERM);
    // The destructor's wake. Not SIGINT: a shell starts `beambu … &` with
    // SIGINT ignored, an ignored signal never reaches sigwait, and the join
    // would wait forever.
    (sigaddset)(&wanted_, SIGUSR1);
    struct sigaction wake{};
    wake.sa_handler = wake_signal;
    sigemptyset(&wake.sa_mask);
    if (::sigaction(SIGUSR1, &wake, nullptr) != 0 || ::pthread_sigmask(SIG_BLOCK, &wanted_, nullptr) != 0)
      return;
    taker_ = std::thread{[this] {
      int got = 0;
      if (::sigwait(&wanted_, &got) == 0 && got != SIGUSR1 && !leaving_.load())
        interrupted().request_stop();
    }};
#endif
  }

  ~SignalStop()
  {
#if defined(_WIN32)
    ::SetConsoleCtrlHandler(on_console_event, FALSE);
#else
    if (!taker_.joinable())
      return;
    // Wake the thread's sigwait; `leaving_` keeps a signal that arrives
    // now from counting as a request to stop.
    leaving_.store(true);
    ::pthread_kill(taker_.native_handle(), SIGUSR1);
    taker_.join();
#endif
  }

  SignalStop(const SignalStop&) = delete;
  SignalStop& operator=(const SignalStop&) = delete;

private:
#if !defined(_WIN32)
  sigset_t wanted_{};
  std::atomic<bool> leaving_{false};
  std::thread taker_;
#endif
};

} // namespace

namespace fs = std::filesystem;
using namespace deck::beamer;

namespace
{

constexpr std::string_view usage_text =
  "usage: beambu outline [--paths] <root.tex>\n"
  "       beambu build <root.tex> [build options]\n"
  "       beambu edit <root.tex> <frame> <action> [arguments] [--write]\n"
  "                  [--build] [build options]\n"
  "       beambu edit <root.tex> --section <n> rename <title> | delete\n"
  "                  [--write] [--build] [build options]\n"
  "       beambu locate <root.tex> <page> <x> <y>\n"
  "       beambu locate <root.tex> <frame> --block <path>\n"
  "       beambu locate <root.tex> --words <page>\n"
  "       beambu export <root.tex> --handout[=1|2|4] | --notes | --notes-beside\n"
  "                    [--paper a4|letter] --to <file.pdf> [build options]\n"
  "       beambu new <folder> [--layout single|sections|frames] [--title <text>]\n"
  "                 [--author <text>] [--theme <name>] [--name <file>] [--narrow]\n"
  "       beambu themes\n"
  "       beambu options <root.tex> [--all]\n"
  "       beambu catalog\n"
  "       beambu version\n"
  "\n"
  "Frames are counted from 1 in presentation order. Blocks are named by\n"
  "path, as `beambu outline --paths` shows them (2.1 is the first item of\n"
  "the second block). Sections and subsections are numbered together from\n"
  "1 in presentation order, as `beambu outline --paths` shows them. Edit\n"
  "actions:\n"
  "\n"
  "  title <text>                  title --remove\n"
  "  subtitle <text>               subtitle --remove\n"
  "  option <key>[=<value>]        option <key> --remove\n"
  "  content <path> <text>\n"
  "  appears <path> <spec>         appears <path> --remove\n"
  "  item-insert <list path> <position> <text>\n"
  "  item-delete <item path>\n"
  "  item-move <item path> <position>\n"
  "  rename <path> <name>\n"
  "  align <path> left|center|right|default\n"
  "  insert-before <path> <kind>   insert-after <path> <kind>\n"
  "      kind: item bullets numbers text block equation columns table code\n"
  "            image <file> rectangle rounded-rectangle circle arrow line\n"
  "            diagram\n"
  "  section <title>               subsection <title>\n"
  "      a new one just before the frame\n"
  "  frame-delete   frame-duplicate   frame-move <position>\n"
  "\n"
  "With --section <n>, the actions are rename <title> and delete (its line\n"
  "alone: its frames join the section before).\n"
  "\n"
  "Build options:\n"
  "  --engine pdflatex|xelatex|lualatex   default: the deck's `% !TEX program`\n"
  "                                     line, else pdflatex\n"
  "  --tex-dir <folder>    look for TeX here first\n"
  "  --out <folder>        build folder (default: one per deck, in the\n"
  "                        temporary folder)\n"
  "  --timeout <seconds>   for each run of TeX (default 300)\n"
  "  --programs none|safe|any\n"
  "                        what the deck's TeX may run: nothing (the\n"
  "                        default), TeX's safe list, or any program\n"
  "\n"
  "locate builds the deck twice (as written, and a hidden copy for\n"
  "locating) and names what is drawn at a point of a page, in points from\n"
  "its top-left; or where a block is drawn; or, with --words, where each\n"
  "word of a page comes from.\n"
  "\n"
  "export builds a copy of the deck changed in its preamble only and\n"
  "writes its PDF: a handout (one page a frame, or 2 or 4 a sheet of A4\n"
  "or letter), the slides with notes pages after them (--notes), or each\n"
  "slide with its notes beside it, twice as wide (--notes-beside).\n";

int usage()
{
  std::print(std::cerr, "{}", usage_text);
  return 2;
}

int fail(std::string_view message)
{
  std::println(std::cerr, "beambu: {}", message);
  return 1;
}

std::optional<Deck> load_deck(std::string_view root)
{
  std::error_code ec;
  const fs::path absolute = fs::absolute(root, ec);
  if (ec)
    return std::nullopt;
  Deck loaded = load(absolute, deck::engine::read_or_none);
  if (!loaded.files.contains(loaded.root))
    return std::nullopt;
  for (const auto& missing : loaded.missing)
    std::println(std::cerr, "beambu: included file not found: {}", missing.string());
  return loaded;
}

int outline_command(std::span<const std::string_view> args)
{
  bool paths = false;
  std::vector<std::string_view> rest;
  for (const std::string_view a : args)
  {
    if (a == "--paths")
      paths = true;
    else
      rest.push_back(a);
  }
  if (rest.size() != 1)
    return usage();
  const auto loaded = load_deck(rest[0]);
  if (!loaded)
    return fail(std::format("cannot read {}", rest[0]));
  std::print("{}", render(outline(*loaded), loaded->root.parent_path(), paths));
  return 0;
}

std::optional<std::size_t> number(std::string_view s)
{
  std::size_t n = 0;
  const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
  if (ec != std::errc{} || end != s.data() + s.size() || n == 0)
    return std::nullopt;
  return n;
}

std::vector<std::string_view> lines_of(std::string_view s)
{
  std::vector<std::string_view> out;
  while (!s.empty())
  {
    const std::size_t nl = s.find('\n');
    const std::size_t take = nl == std::string_view::npos ? s.size() : nl + 1;
    out.push_back(s.substr(0, take));
    s.remove_prefix(take);
  }
  return out;
}

/// The change to one file as hunks of whole lines.
void print_diff(const fs::path& shown, std::string_view before, std::span<const deck::Splice> splices)
{
  const auto after = deck::apply(before, splices);
  if (!after)
    return;

  struct Hunk
  {
    std::size_t begin{};
    std::size_t end{};
  };
  std::vector<Hunk> hunks;
  for (const deck::Splice& s : splices)
  {
    const std::size_t b = deck::line_begin(before, s.range.begin);
    const bool ends_at_line = s.range.end > s.range.begin && before[s.range.end - 1] == '\n';
    const std::size_t e = ends_at_line ? s.range.end : deck::line_after(before, s.range.end);
    if (!hunks.empty() && b <= hunks.back().end)
      hunks.back().end = std::max(hunks.back().end, e);
    else
      hunks.push_back({b, e});
  }

  for (const Hunk& h : hunks)
  {
    const std::size_t nb = deck::map_position(h.begin, splices, deck::Bias::before);
    const std::size_t ne = deck::map_position(h.end, splices, deck::Bias::after);
    std::vector<std::string_view> old_lines = lines_of(before.substr(h.begin, h.end - h.begin));
    std::vector<std::string_view> new_lines = lines_of(std::string_view{*after}.substr(nb, ne - nb));
    std::size_t line = deck::line_of(before, h.begin);
    while (!old_lines.empty() && !new_lines.empty() && old_lines.front() == new_lines.front())
    {
      old_lines.erase(old_lines.begin());
      new_lines.erase(new_lines.begin());
      ++line;
    }
    while (!old_lines.empty() && !new_lines.empty() && old_lines.back() == new_lines.back())
    {
      old_lines.pop_back();
      new_lines.pop_back();
    }
    std::println("@@ {}:{} @@", shown.generic_string(), line);
    auto show = [](char mark, std::string_view l) {
      if (l.ends_with('\n'))
        l.remove_suffix(1);
      if (l.ends_with('\r'))
        l.remove_suffix(1);
      std::println("{}{}", mark, l);
    };
    for (const std::string_view l : old_lines)
      show('-', l);
    for (const std::string_view l : new_lines)
      show('+', l);
  }
}

struct BuildOptions
{
  std::optional<std::string> engine;
  deck::engine::Programs programs{deck::engine::Programs::none};
  std::vector<fs::path> tex_dirs;
  std::optional<fs::path> out;
  std::chrono::seconds timeout{300};
  /// An option given without its value.
  std::optional<std::string> missing;
};

/// Take a build option at `all[i]`, and its value. False if `all[i]` is
/// not one.
bool build_option(std::span<const std::string_view> all, std::size_t& i, BuildOptions& o)
{
  const std::string_view a = all[i];
  if (a != "--engine" && a != "--tex-dir" && a != "--out" && a != "--timeout" && a != "--programs")
    return false;
  if (i + 1 >= all.size())
  {
    o.missing = std::string{a};
    return true;
  }
  const std::string_view v = all[++i];
  if (a == "--engine")
    o.engine = std::string{v};
  if (a == "--tex-dir")
    o.tex_dirs.emplace_back(v);
  if (a == "--out")
    o.out = fs::path{v};
  if (a == "--programs")
  {
    if (v == "none")
      o.programs = deck::engine::Programs::none;
    else if (v == "safe")
      o.programs = deck::engine::Programs::safe_list;
    else if (v == "any")
      o.programs = deck::engine::Programs::any;
    else
      o.missing = "--programs none|safe|any";
  }
  if (a == "--timeout")
  {
    const auto seconds = number(v);
    if (!seconds)
      o.missing = std::string{a};
    else
      o.timeout = std::chrono::seconds{*seconds};
  }
  return true;
}

/// Our own folder for a deck's builds, unless one is given.
fs::path build_folder(const Deck& d, const BuildOptions& o)
{
  if (o.out)
    return fs::absolute(*o.out);
  const std::size_t h = std::hash<std::string>{}(d.root.string());
  return fs::temp_directory_path() / "beamer-builder" / std::format("{}-{:016x}", d.root.stem().string(), h);
}

deck::compile::Options compile_options(const Deck& d, const BuildOptions& opt)
{
  deck::compile::Options o;
  o.engine = opt.engine.value_or("");
  o.tools.chosen = opt.tex_dirs;
  o.folder = build_folder(d, opt);
  o.limit = opt.timeout;
  o.programs = opt.programs;
  return o;
}

/// Say which engine built the deck, and why, unless it was asked for.
void print_engine(const deck::compile::Built& b)
{
  using deck::compile::EngineFrom;
  switch (b.engine.from)
  {
    case EngineFrom::comment:
      std::println("Engine: {}, as the deck's % !TEX program line says", b.engine.name);
      break;
    case EngineFrom::latexmkrc:
      std::println("Engine: {}, as its {} says", b.engine.name, b.engine.because);
      break;
    case EngineFrom::packages:
      std::println("Engine: {}, a guess: {}; add `% !TEX program = {}` to the deck to say so", b.engine.name,
                   b.engine.because, b.engine.name);
      break;
    case EngineFrom::option:
    case EngineFrom::settings:
      break;
  }
}

/// The frames of `o`, in order.
std::vector<const OutlineEntry*> frames_of(const Outline& o)
{
  std::vector<const OutlineEntry*> out;
  for (const OutlineEntry& e : o.entries)
    if (e.kind == OutlineKind::frame)
      out.push_back(&e);
  return out;
}

/// Compare each frame's page range from TeX with the reader's slide count.
void print_frames(const Outline& o, const deck::compile::Built& b)
{
  const std::vector<const OutlineEntry*> frames = frames_of(o);
  if (b.nav.empty())
    return;
  std::size_t differ = 0;
  for (std::size_t i = 0; i < std::min(b.nav.size(), frames.size()); ++i)
  {
    const int pages = b.nav[i].last - b.nav[i].first + 1;
    const std::optional<int> counted = frames[i]->view.slides;
    if (counted == pages)
      continue;
    ++differ;
    std::println("  frame {}: TeX made {} slides, the reader counted {}", i + 1, pages,
                 counted ? std::format("{}", *counted) : "none");
  }
  if (b.nav.size() != frames.size())
    std::println("Frames: TeX typeset {}, the reader found {}", b.nav.size(), frames.size());
  else if (differ == 0)
    std::println("Frames: {}, slides as the reader counted", b.nav.size());
  if (!b.generated_nav.empty())
    std::println("Frames made by section hooks: {}", b.generated_nav.size());
  if (!b.other_nav.empty())
    std::println("Frames made outside the deck's frames (a title page, a theme's section pages): {}",
                 b.other_nav.size());
}

/// The build's messages, each where it is in the source.
void print_reports(const fs::path& base, const deck::compile::Built& b)
{
  for (const Report& r : b.reports)
  {
    const Message& m = r.message;
    std::string where = !r.at.file.empty() ? r.at.file.lexically_relative(base).string() : m.file;
    const std::size_t line = !r.at.file.empty() ? r.at.line : m.line;
    if (line != 0)
      where += std::format(":{}", line);
    std::println(
      "{}{}{}: {}{}{}", where, where.empty() ? "" : ": ", m.severity == Severity::error ? "error" : "warning", m.text,
      r.count > 1 ? std::format(" (×{})", r.count) : "", r.at.frame ? std::format(" [frame {}]", *r.at.frame) : "");
  }
}

/// Print a build's pages, frame counts and messages; returns the exit status.
int print_build(const Deck& d, const Outline& o, const deck::compile::Built& b)
{
  const deck::engine::Outcome& last = b.run.runs.back();
  std::println("{} with {} in {:.1f} s, {} run{}{}", d.root.filename().string(), b.program.string(),
               std::chrono::duration<double>(b.run.elapsed()).count(), b.run.runs.size(),
               b.run.runs.size() == 1 ? "" : "s",
               last.timed_out ? ", stopped at the time limit"
               : last.idle    ? ", stopped for waiting on nothing"
                              : "");
  print_engine(b);
  if (b.run.pdf)
    std::println("PDF: {} ({} pages)", b.run.pdf->string(), b.log.pages);
  else
    std::println("No PDF.");
  print_frames(o, b);
  print_reports(d.root.parent_path(), b);
  if (!b.run.succeeded() || b.errors() != 0)
    return 1;
  return 0;
}

/// Build `d`, with `edited` (unsaved bytes by path) in place of what is on
/// disk, and report pages, frames and messages in terms of the source.
int build_deck(const Deck& d, const deck::Files& edited, const BuildOptions& opt)
{
  if (opt.missing)
    return fail(std::format("{} needs a value", *opt.missing));
  const Outline o = outline(d);
  const auto built = deck::compile::build(d, o, edited, compile_options(d, opt), interrupted().get_token());
  if (!built)
    return fail(built.error());
  return print_build(d, o, *built);
}

int build_command(std::span<const std::string_view> all)
{
  BuildOptions opt;
  std::vector<std::string_view> rest;
  for (std::size_t i = 0; i < all.size(); ++i)
    if (!build_option(all, i, opt))
      rest.push_back(all[i]);
  if (rest.size() != 1)
    return usage();
  const auto loaded = load_deck(rest[0]);
  if (!loaded)
    return fail(std::format("cannot read {}", rest[0]));
  return build_deck(*loaded, {}, opt);
}

/// The parsed arguments of `beambu export`.
struct ExportRequest
{
  BuildOptions build;
  deck::compile::VariantOptions variant;
  std::optional<fs::path> to;
  /// How many kinds of export were asked for; exactly one is allowed.
  int kinds{0};
  std::vector<std::string_view> rest;
};

/// Take the export option at `all[i]` and its value. Returns false if
/// `all[i]` is not one, or the exit status if it is wrong.
std::expected<bool, int> export_option(std::span<const std::string_view> all, std::size_t& i, ExportRequest& r)
{
  const std::string_view a = all[i];
  if (a == "--handout" || a.starts_with("--handout="))
  {
    ++r.kinds;
    r.variant.variant = deck::compile::Variant::handout;
    if (a != "--handout")
    {
      const auto n = number(a.substr(10));
      if (!n || (*n != 1 && *n != 2 && *n != 4))
        return std::unexpected(fail("--handout=1|2|4"));
      r.variant.per_sheet = static_cast<int>(*n);
    }
    return true;
  }
  if (a == "--notes" || a == "--notes-beside")
  {
    ++r.kinds;
    r.variant.variant = a == "--notes" ? deck::compile::Variant::notes_pages : deck::compile::Variant::notes_beside;
    return true;
  }
  if (a != "--paper" && a != "--to")
    return false;
  if (i + 1 >= all.size())
    return std::unexpected(fail(std::format("{} needs a value", a)));
  const std::string_view value = all[++i];
  if (a == "--to")
    r.to = fs::path{value};
  else if (value == "a4" || value == "letter")
    r.variant.paper = std::format("{}paper", value);
  else
    return std::unexpected(fail("--paper a4|letter"));
  return true;
}

/// `beambu export`: build a variant of the deck and write its PDF to a file.
int export_command(std::span<const std::string_view> all)
{
  ExportRequest r;
  for (std::size_t i = 0; i < all.size(); ++i)
  {
    if (build_option(all, i, r.build))
      continue;
    const std::expected<bool, int> taken = export_option(all, i, r);
    if (!taken)
      return taken.error();
    if (!*taken)
      r.rest.push_back(all[i]);
  }
  if (r.rest.size() != 1 || r.kinds != 1 || !r.to)
    return usage();
  if (r.build.missing)
    return fail(std::format("{} needs a value", *r.build.missing));
  const auto loaded = load_deck(r.rest[0]);
  if (!loaded)
    return fail(std::format("cannot read {}", r.rest[0]));
  const Outline o = outline(*loaded);
  const auto built = deck::compile::build_variant(*loaded, o, {}, compile_options(*loaded, r.build), r.variant,
                                                  interrupted().get_token());
  if (!built)
    return fail(built.error());
  std::ofstream file{*r.to, std::ios::binary};
  file.write(built->pdf->data(), static_cast<std::streamsize>(built->pdf->size()));
  file.close();
  if (!file)
    return fail(std::format("cannot write {}", r.to->string()));
  std::println("{}: {} page{}", r.to->string(), built->built.log.pages, built->built.log.pages == 1 ? "" : "s");
  for (const deck::beamer::Report& rep : built->built.reports)
    if (rep.message.severity == Severity::error)
      std::println("error: {}", rep.message.text);
  return built->built.errors() != 0 ? 1 : 0;
}

std::string describe_place(const deck::compile::Place& p, const fs::path& base, const Outline& o)
{
  std::string out = std::format("{}:{}", p.file.lexically_relative(base).string(), p.line);
  if (p.frame)
    out += std::format(", frame {}", *p.frame);
  if (!p.block.empty())
  {
    std::string path;
    for (const std::size_t i : p.block)
      path += std::format("{}{}", path.empty() ? "" : ".", i + 1);
    out += std::format(", block {}", path);
    const std::vector<const OutlineEntry*> frames = frames_of(o);
    if (p.frame && *p.frame >= 1 && *p.frame <= frames.size())
    {
      const OutlineEntry& e = *frames[*p.frame - 1];
      if (const deck::Block* b = find_block(e.view, p.block))
        // One line, cut at whole characters; a byte cut could split one.
        out += std::format(" ({})", deck::beamer::snippet(deck::text(b->content, e.bytes), 40));
    }
  }
  return out;
}

/// A number such as 12.5; NaN if `s` is not one. Uses strtod because
/// libc++'s floating-point from_chars needs macOS 26.
double real_number(std::string_view s)
{
  const std::string text{s};
  char* end = nullptr;
  const double v = std::strtod(text.c_str(), &end);
  if (text.empty() || end != text.c_str() + text.size())
    return std::numeric_limits<double>::quiet_NaN();
  return v;
}

/// beambu locate <root> --words <page>: where each word of the page comes
/// from.
int print_words(std::span<const std::string_view> rest, const Outline& o, const fs::path& pdf_file,
                const deck::compile::Locator& l, const fs::path& base)
{
  const auto page = number(rest[2]);
  if (!page || rest.size() != 3)
    return usage();
  const auto pdf = deck::pdf::Document::open(pdf_file);
  if (!pdf)
    return fail(pdf.error());
  const int index = static_cast<int>(*page) - 1;
  for (const deck::pdf::Word& w : deck::pdf::words(pdf->chars(index)))
  {
    const double x = (w.box.left + w.box.right) / 2;
    const double y = (w.box.top + w.box.bottom) / 2;
    const auto at = deck::compile::locate(l, o, static_cast<int>(*page), x, y, w.text);
    std::println("{:<20} ({:6.1f}, {:6.1f})  {}", w.text, x, y, at ? describe_place(*at, base, o) : std::string{"—"});
  }
  return 0;
}

/// beambu locate <root> <frame> --block <path>: where the block is drawn.
int print_block_areas(std::span<const std::string_view> rest, const Outline& o, const deck::compile::Locator& l)
{
  const auto frame = number(rest[1]);
  const auto path = parse_path(rest[3]);
  if (!frame || !path)
    return usage();
  const std::vector<const OutlineEntry*> frames = frames_of(o);
  if (*frame > frames.size())
    return fail(std::format("the deck has {} frames", frames.size()));
  const deck::Block* b = find_block(frames[*frame - 1]->view, *path);
  if (b == nullptr)
    return fail(std::format("no block {}", rest[3]));
  for (const deck::compile::Area& a : deck::compile::drawn(l, o, *frame, *b))
    std::println("page {}: ({:.1f}, {:.1f}) to ({:.1f}, {:.1f})", a.page, a.left, a.top, a.right, a.bottom);
  return 0;
}

/// beambu locate <root> <page> <x> <y>: what of the source is drawn there.
int print_place_at(std::span<const std::string_view> rest, const Outline& o, const fs::path& pdf_file,
                   const deck::compile::Locator& l, const fs::path& base)
{
  if (rest.size() != 4)
    return usage();
  const auto page = number(rest[1]);
  const double x = real_number(rest[2]);
  const double y = real_number(rest[3]);
  if (!page || std::isnan(x) || std::isnan(y))
    return usage();
  // The word drawn there, which settles a line the marks disagree on.
  std::string word;
  if (const auto pdf = deck::pdf::Document::open(pdf_file))
    for (const deck::pdf::Word& w : deck::pdf::words(pdf->chars(static_cast<int>(*page) - 1)))
      if (w.box.contains(x, y))
        word = w.text;
  const auto at = deck::compile::locate(l, o, static_cast<int>(*page), x, y, word);
  if (!at)
    return fail("nothing of the deck's source is drawn there");
  std::println("{}", describe_place(*at, base, o));
  return 0;
}

/// beambu locate <root> <page> <x> <y>
/// beambu locate <root> <frame> --block <path>
/// beambu locate <root> --words <page>
int locate_command(std::span<const std::string_view> all)
{
  BuildOptions opt;
  std::vector<std::string_view> rest;
  for (std::size_t i = 0; i < all.size(); ++i)
    if (!build_option(all, i, opt))
      rest.push_back(all[i]);
  if (opt.missing)
    return fail(std::format("{} needs a value", *opt.missing));
  if (rest.size() < 3)
    return usage();
  const auto loaded = load_deck(rest[0]);
  if (!loaded)
    return fail(std::format("cannot read {}", rest[0]));
  const Deck& d = *loaded;
  const Outline o = outline(d);
  const deck::compile::Options copt = compile_options(d, opt);
  const auto truth = deck::compile::build(d, o, {}, copt, interrupted().get_token());
  if (!truth)
    return fail(truth.error());
  const std::optional<fs::path>& pdf = truth->run.pdf;
  if (!pdf)
    return fail("the build made no PDF");
  const auto l = deck::compile::build_locator(d, o, *truth, copt, interrupted().get_token());
  if (!l)
    return fail(l.error());
  if (!l->unusable.empty())
    return fail(std::format("cannot locate: {}", l->unusable));
  const fs::path base = d.root.parent_path();

  if (rest[1] == "--words")
    return print_words(rest, o, *pdf, *l, base);
  if (rest.size() == 4 && rest[2] == "--block")
    return print_block_areas(rest, o, *l);
  return print_place_at(rest, o, *pdf, *l, base);
}

/// The parsed arguments of `beambu edit`, with its flags taken out.
struct EditRequest
{
  bool write{false};
  bool remove{false};
  bool build{false};
  BuildOptions build_options;
  /// The section named by `--section`, as written. When set, the edit
  /// applies to it instead of a frame.
  std::optional<std::string_view> section;
  std::vector<std::string_view> args;
};

/// Take the flags and build options out of `beambu edit`'s arguments.
EditRequest parse_edit(std::span<const std::string_view> all)
{
  EditRequest r;
  for (std::size_t i = 0; i < all.size(); ++i)
  {
    const std::string_view a = all[i];
    if (a == "--write")
      r.write = true;
    else if (a == "--remove")
      r.remove = true;
    else if (a == "--section")
      r.section = i + 1 < all.size() ? all[++i] : std::string_view{};
    else if (a == "--build" || build_option(all, i, r.build_options))
      r.build = true;
    else
      r.args.push_back(a);
  }
  return r;
}

/// The frame being edited and the action's arguments.
struct EditTarget
{
  const Deck& loaded;
  const Outline& outline;
  const OutlineEntry& entry;
  /// The frame's index in presentation order.
  std::size_t index{};
  /// The action's arguments.
  std::span<const std::string_view> rest;
  bool remove{false};

  /// Whether the action has `n` arguments.
  [[nodiscard]] bool takes(std::size_t n) const { return rest.size() == n; }
};

/// The change, or the exit status of an edit that cannot be made, after
/// usage() or fail() has printed why.
using Edited = std::expected<DeckEdit, int>;

/// An edit of the frame's own file.
DeckEdit one_file(const EditTarget& t, const EditResult& r)
{
  if (!r)
    return std::unexpected(r.error());
  return deck::Change{{*t.entry.file, *r}};
}

/// A block and the blocks beside it.
struct FoundBlock
{
  const deck::Block* block{nullptr};
  const deck::Block* parent{nullptr};
  std::span<const deck::Block> siblings;
  std::size_t index{};
};

/// The block at the path `written` (`2.1`) of the frame.
std::optional<FoundBlock> block_at_path(const EditTarget& t, std::string_view written)
{
  const deck::FrameView& view = t.entry.view;
  const auto path = parse_path(written);
  if (!path)
    return std::nullopt;
  FoundBlock f;
  f.block = find_block(view, *path);
  if (!f.block)
    return std::nullopt;
  f.index = path->back();
  const std::span<const std::size_t> up{path->data(), path->size() - 1};
  f.parent = up.empty() ? nullptr : find_block(view, up);
  f.siblings = f.parent ? std::span<const deck::Block>{f.parent->children} : std::span<const deck::Block>{view.blocks};
  return f;
}

/// title <text> | title --remove, and the same for subtitle.
Edited title_edit(const EditTarget& t, TitlePart part)
{
  if (t.remove ? !t.takes(0) : !t.takes(1))
    return std::unexpected(usage());
  return one_file(t, set_title(t.entry.bytes, t.entry.view, part,
                               t.remove ? std::nullopt : std::optional<std::string_view>{t.rest[0]},
                               preferred_title_form(t.outline)));
}

/// option <key>[=<value>] | option <key> --remove
Edited option_edit(const EditTarget& t)
{
  if (!t.takes(1))
    return std::unexpected(usage());
  const std::string_view written = t.rest[0];
  const std::size_t eq = written.find('=');
  const std::string_view key = written.substr(0, eq);
  const std::optional<std::string_view> value =
    eq == std::string_view::npos ? std::nullopt : std::optional{written.substr(eq + 1)};
  const std::string_view bytes = t.entry.bytes;
  const deck::FrameView& view = t.entry.view;
  return one_file(t, t.remove ? unset_option(bytes, frame_options(view), key)
                              : set_option(bytes, frame_options(view), key, value));
}

/// content <path> <text>
Edited content_edit(const EditTarget& t)
{
  if (!t.takes(2))
    return std::unexpected(usage());
  const auto f = block_at_path(t, t.rest[0]);
  if (!f)
    return std::unexpected(fail(std::format("no block {}", t.rest[0])));
  return one_file(t, set_content(t.entry.bytes, t.entry.view, *f->block, t.rest[1]));
}

/// appears <path> <spec> | appears <path> --remove
Edited appears_edit(const EditTarget& t)
{
  if (t.remove ? !t.takes(1) : !t.takes(2))
    return std::unexpected(usage());
  const auto f = block_at_path(t, t.rest[0]);
  if (!f)
    return std::unexpected(fail(std::format("no block {}", t.rest[0])));
  return one_file(t, set_overlay(t.entry.bytes, t.entry.view, *f->block,
                                 t.remove ? std::nullopt : std::optional<std::string_view>{t.rest[1]},
                                 sibling_style(t.entry.bytes, f->siblings)));
}

/// item-insert <list path> <position> <text>
Edited item_insert_edit(const EditTarget& t)
{
  if (!t.takes(3))
    return std::unexpected(usage());
  const auto f = block_at_path(t, t.rest[0]);
  const auto position = number(t.rest[1]);
  if (!f || !position)
    return std::unexpected(usage());
  return one_file(t, insert_item(t.entry.bytes, t.entry.view, *f->block, *position - 1, t.rest[2]));
}

/// item-delete <item path> | item-move <item path> <position>
Edited item_delete_or_move_edit(const EditTarget& t, bool move)
{
  if (!t.takes(move ? 2 : 1))
    return std::unexpected(usage());
  const auto f = block_at_path(t, t.rest[0]);
  if (!f || !f->parent)
    return std::unexpected(fail(std::format("no item {}", t.rest[0])));
  if (!move)
    return one_file(t, delete_item(t.entry.bytes, t.entry.view, *f->parent, f->index));
  const auto position = number(t.rest[1]);
  if (!position)
    return std::unexpected(usage());
  return one_file(t, move_item(t.entry.bytes, t.entry.view, *f->parent, f->index, *position - 1));
}

/// rename <path> <name>
Edited rename_edit(const EditTarget& t)
{
  if (!t.takes(2))
    return std::unexpected(usage());
  const auto f = block_at_path(t, t.rest[0]);
  if (!f)
    return std::unexpected(fail(std::format("no block {}", t.rest[0])));
  return one_file(t, rename_environment(t.entry.bytes, t.entry.view, *f->block, t.rest[1]));
}

/// Select block `written` of the frame the way the window does for a session
/// edit; the exit status if there is no such block.
std::expected<deck::session::Selection, int> select_block(const EditTarget& t, std::string_view written)
{
  const auto path = parse_path(written);
  if (!path || !block_at_path(t, written))
    return std::unexpected(fail(std::format("no block {}", written)));
  return deck::session::Selection{t.index + 1, deck::session::Level::block, *path};
}

/// A session edit's change, or its refusal in the library's words.
Edited from_session(const std::expected<deck::session::Inserted, std::string>& r)
{
  if (!r)
    return DeckEdit{std::unexpected(r.error())};
  return DeckEdit{r->change};
}

/// align <path> left|center|right|default, as the Format sidebar's
/// Alignment sets it.
Edited align_edit(const EditTarget& t)
{
  if (!t.takes(2))
    return std::unexpected(usage());
  const std::string_view to = t.rest[1];
  std::optional<std::string_view> name;
  if (to == "left")
    name = "flushleft";
  else if (to == "center")
    name = "center";
  else if (to == "right")
    name = "flushright";
  else if (to != "default")
    return std::unexpected(fail(std::format("no alignment \"{}\": left, center, right or default", to)));
  const auto selected = select_block(t, t.rest[0]);
  if (!selected)
    return std::unexpected(selected.error());
  // Session edits take the deck as the window reads it.
  const deck::session::Source source{0, t.loaded};
  return from_session(deck::session::align(source, deck::session::frame_items(source, {}), *selected, name));
}

/// The kind of insert named on the command line.
std::optional<deck::session::Insert> insert_kind(std::string_view name)
{
  using deck::session::Insert;
  static constexpr std::array<std::pair<std::string_view, Insert>, 16> kinds{{
    {"item", Insert::item},
    {"bullets", Insert::bullets},
    {"numbers", Insert::numbers},
    {"text", Insert::text},
    {"block", Insert::block},
    {"equation", Insert::equation},
    {"columns", Insert::columns},
    {"table", Insert::table},
    {"code", Insert::code},
    {"image", Insert::image},
    {"rectangle", Insert::rectangle},
    {"rounded-rectangle", Insert::rounded_rectangle},
    {"circle", Insert::circle},
    {"arrow", Insert::arrow},
    {"line", Insert::line},
    {"diagram", Insert::diagram},
  }};
  const auto it = std::ranges::find(kinds, name, &std::pair<std::string_view, Insert>::first);
  if (it == kinds.end())
    return std::nullopt;
  return it->second;
}

/// An image path as the deck should name it, relative to the root file's
/// folder where TeX looks. An absolute path is made relative, as the
/// window's Insert ▸ Image does.
std::string image_name(const Deck& d, std::string_view written)
{
  const fs::path file{std::string{written}};
  if (!file.is_absolute())
    return file.generic_string();
  const fs::path relative = file.lexically_relative(d.root.parent_path());
  return (relative.empty() ? file : relative).generic_string();
}

/// insert-before <path> <kind> | insert-after <path> <kind>, with a file
/// after `image`. Does what the window's Insert and Insert Before ▸ menus do
/// with the block at <path> selected.
Edited insert_edit(const EditTarget& t, bool before)
{
  if (t.rest.size() < 2)
    return std::unexpected(usage());
  const auto kind = insert_kind(t.rest[1]);
  if (!kind)
    return std::unexpected(fail(std::format("no kind \"{}\": item, bullets, numbers, text, block, equation, "
                                            "columns, table, code, image, rectangle, rounded-rectangle, circle, "
                                            "arrow, line or diagram",
                                            t.rest[1])));
  const bool image = *kind == deck::session::Insert::image;
  if (!t.takes(image ? 3 : 2))
    return std::unexpected(usage());
  const auto selected = select_block(t, t.rest[0]);
  if (!selected)
    return std::unexpected(selected.error());
  const std::string file = image ? image_name(t.loaded, t.rest[2]) : std::string{};
  const deck::session::Source source{0, t.loaded};
  const std::vector<deck::session::FrameItem> frames = deck::session::frame_items(source, {});
  const std::optional<deck::session::Selection> s{*selected};
  return from_session(before ? deck::session::insert_before(source, frames, s, *kind, file)
                             : deck::session::insert(source, frames, s, *kind, file));
}

/// section <title> | subsection <title>: insert one, already titled, before
/// the frame. This calls the library directly; the session's
/// insert_section_before wraps it with the deck's words for "New section".
Edited section_insert_edit(const EditTarget& t, int level)
{
  if (!t.takes(1))
    return std::unexpected(usage());
  auto made = insert_section(t.loaded, t.outline, t.index, level, t.rest[0]);
  if (!made)
    return DeckEdit{std::unexpected(made.error())};
  return DeckEdit{std::move(made->change)};
}

/// frame-delete
Edited frame_delete_edit(const EditTarget& t)
{
  if (!t.takes(0))
    return std::unexpected(usage());
  return remove_frame(t.loaded, t.outline, t.index);
}

/// frame-duplicate
Edited frame_duplicate_edit(const EditTarget& t)
{
  if (!t.takes(0))
    return std::unexpected(usage());
  return one_file(t, duplicate_frame(t.entry.bytes, t.entry.view));
}

/// frame-move <position>
Edited frame_move_edit(const EditTarget& t)
{
  if (!t.takes(1))
    return std::unexpected(usage());
  const auto position = number(t.rest[0]);
  if (!position)
    return std::unexpected(usage());
  return move_frame(t.loaded, t.outline, t.index, *position - 1);
}

/// The edit `action` asks for.
Edited make_edit(const EditTarget& t, std::string_view action)
{
  if (action == "title" || action == "subtitle")
    return title_edit(t, action == "title" ? TitlePart::title : TitlePart::subtitle);
  if (action == "option")
    return option_edit(t);
  if (action == "content")
    return content_edit(t);
  if (action == "appears")
    return appears_edit(t);
  if (action == "item-insert")
    return item_insert_edit(t);
  if (action == "item-delete" || action == "item-move")
    return item_delete_or_move_edit(t, action == "item-move");
  if (action == "rename")
    return rename_edit(t);
  if (action == "align")
    return align_edit(t);
  if (action == "insert-before" || action == "insert-after")
    return insert_edit(t, action == "insert-before");
  if (action == "section" || action == "subsection")
    return section_insert_edit(t, action == "section" ? 1 : 2);
  if (action == "frame-delete")
    return frame_delete_edit(t);
  if (action == "frame-duplicate")
    return frame_duplicate_edit(t);
  if (action == "frame-move")
    return frame_move_edit(t);
  return DeckEdit{std::unexpected(std::format("unknown action `{}`", action))};
}

/// Print `change` as a diff, then build it unsaved and write it if asked.
int apply_edit(const Deck& loaded, const deck::Change& change, const EditRequest& request)
{
  const fs::path base = loaded.root.parent_path();
  for (const deck::FileChange& fc : change)
    print_diff(fc.file.lexically_relative(base), loaded.files.at(fc.file).bytes, fc.splices);

  deck::Files files;
  for (const deck::FileChange& fc : change)
    files[fc.file] = loaded.files.at(fc.file).bytes;
  if (auto applied = deck::apply(files, change); !applied)
    return fail(applied.error());

  if (request.build)
  {
    // Reload the deck from the edited bytes so TeX sees the edit.
    const Deck edited = load(loaded.root, [&](const fs::path& p) {
      if (const auto it = files.find(p); it != files.end())
        return std::optional{it->second};
      return deck::engine::read_or_none(p);
    });
    if (const int status = build_deck(edited, files, request.build_options); status != 0)
      return status;
  }
  if (!request.write)
    return 0;

  for (const auto& [path, written] : files)
    if (auto ok = deck::engine::save(path, loaded.files.at(path).bytes, written); !ok)
      return fail(ok.error().message);
  std::println(std::cerr, "beambu: wrote {} file{}", files.size(), files.size() == 1 ? "" : "s");
  return 0;
}

/// beambu edit <root.tex> --section <n> rename <title> | delete. Sections and
/// subsections are numbered together from 1, as `beambu outline --paths`
/// shows them, and the edit is the one the Frames list makes.
int section_edit_command(const EditRequest& request)
{
  const std::vector<std::string_view>& args = request.args;
  const auto n = number(request.section.value_or(""));
  if (args.size() < 2 || !n)
    return usage();
  const auto loaded = load_deck(args[0]);
  if (!loaded)
    return fail(std::format("cannot read {}", args[0]));
  // Session edits take the deck as the window reads it.
  const deck::session::Source source{0, *loaded};
  DeckEdit change;
  if (args[1] == "rename" && args.size() == 3)
    change = deck::session::rename_section(source, *n, args[2]);
  else if (args[1] == "delete" && args.size() == 2)
    change = deck::session::delete_section(source, *n);
  else
    return usage();
  if (!change)
    return fail(change.error());
  return apply_edit(source.deck, *change, request);
}

int edit_command(std::span<const std::string_view> all)
{
  const EditRequest request = parse_edit(all);
  if (request.section)
    return section_edit_command(request);
  const std::vector<std::string_view>& args = request.args;
  if (args.size() < 3)
    return usage();

  const auto loaded = load_deck(args[0]);
  if (!loaded)
    return fail(std::format("cannot read {}", args[0]));
  const Outline o = outline(*loaded);
  const std::vector<const OutlineEntry*> frames = frames_of(o);
  const auto frame_number = number(args[1]);
  if (!frame_number || *frame_number > frames.size())
    return fail(std::format("the deck has {} frames", frames.size()));
  const std::size_t index = *frame_number - 1;
  const EditTarget target{*loaded,       o, *frames[index], index, std::span<const std::string_view>{args}.subspan(3),
                          request.remove};
  const Edited change = make_edit(target, args[2]);
  if (!change)
    return change.error();
  if (!*change)
    return fail(change->error());
  return apply_edit(*loaded, **change, request);
}

/// This program's file with links resolved; empty when the system won't say.
fs::path own_program()
{
  std::error_code ec;
#if defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  if (_NSGetExecutablePath(path.data(), &size) != 0)
    return {};
  path.resize(std::strlen(path.c_str()));
  return fs::canonical(path, ec);
#elif defined(_WIN32)
  std::wstring path(32768, L'\0');
  const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  path.resize(length);
  return fs::canonical(path, ec);
#else
  return fs::canonical("/proc/self/exe", ec);
#endif
}

/// The folder of themes and decks the app carries. `BEAMER_BUILDER_TEMPLATES`
/// comes first, then the copy installed with this program, where the window
/// also looks, then the source tree's `resources/templates`.
fs::path templates_folder()
{
  if (const auto set = deck::environment("BEAMER_BUILDER_TEMPLATES"); set && !set->empty())
    return fs::path{*set};
  if (const fs::path self = own_program(); !self.empty())
    for (const fs::path& candidate :
         {self.parent_path() / "../Resources/templates", self.parent_path() / "../share/beamer-builder/templates"})
      if (std::error_code ec; fs::exists(candidate / "kmbeamer", ec))
        return candidate.lexically_normal();
#ifdef DECK_SOURCE_TEMPLATES
  return fs::path{DECK_SOURCE_TEMPLATES};
#else
  return {};
#endif
}

/// Write the starter deck `s` into `folder`, with the files of a theme
/// the app carries, and name each file written.
int write_starter(const fs::path& folder, const Starter& s)
{
  auto made = starter(s);
  if (!made)
    return fail(made.error());
  std::vector<std::pair<fs::path, std::string>> files;
  for (StarterFile& f : made->files)
    files.emplace_back(f.path, std::move(f.bytes));
  // A carried theme's files and license go beside the root file, as New Deck
  // writes them.
  auto carried = deck::session::carried_theme_files(templates_folder(), s.theme);
  if (!carried)
    return fail(carried.error());
  for (auto& [path, bytes] : *carried)
    files.emplace_back(made->root.parent_path() / path, std::move(bytes));
  if (auto written = deck::engine::create_files(folder, files, made->folders); !written)
    return fail(written.error());
  for (const auto& [path, bytes] : files)
    std::println("{}", (folder / path).generic_string());
  return 0;
}

/// beambu new <folder> [--layout single|sections|frames] [--title <t>]
/// [--author <a>] [--theme <name>] [--name <file>] [--narrow]
int new_command(std::span<const std::string_view> args)
{
  if (args.empty())
    return usage();
  const fs::path folder{std::string{args[0]}};
  Starter s;
  for (std::size_t i = 1; i < args.size(); ++i)
  {
    const std::string_view a = args[i];
    if (a == "--narrow")
    {
      s.wide = false;
      continue;
    }
    if (i + 1 >= args.size())
      return usage();
    const std::string value{args[++i]};
    if (a == "--layout")
    {
      const auto layout = starter_layout(value);
      if (!layout)
        return fail(std::format("no layout \"{}\": single, sections or frames", value));
      s.layout = *layout;
    }
    else if (a == "--title")
    {
      s.title = value;
    }
    else if (a == "--author")
    {
      s.author = value;
    }
    else if (a == "--theme")
    {
      s.theme = value == "default" ? std::string{} : value;
    }
    else if (a == "--name")
    {
      s.name = value;
    }
    else
    {
      return usage();
    }
  }
  return write_starter(folder, s);
}

int catalog_command()
{
  std::size_t edit = 0;
  std::size_t names = 0;
  for (const Entry& e : catalog())
  {
    std::println("{:<34} {:<13} {:<7} {:<5} {}", e.id, name_of(e.shape), name_of(e.scope), name_of(e.level), e.names);
    if (e.level == Level::edit)
      ++edit;
    names += names_of(e).size();
  }
  std::println("\n{} entries ({} Edit, {} Show), {} names", catalog().size(), edit, catalog().size() - edit, names);
  return 0;
}

/// The options each theme line of a deck's root file can take, as the
/// Theme tab offers them.
int options_command(std::string_view root, bool all_too)
{
  const std::filesystem::path path{root};
  auto bytes = deck::engine::read_file(path);
  if (!bytes)
    return fail(bytes.error());
  const deck::Node tree = deck::beamer::read(*bytes);
  const deck::engine::ToolSearch tools;
  const auto catalogue = deck::session::theme_catalogue_for(*bytes, tree, std::filesystem::absolute(path).parent_path(),
                                                            tools, deck::session::beamer_base_files(tools));
  const auto& all = catalogue.options;
  if (all.empty())
    std::println("no theme lines, or their files were not found");
  for (const auto& [command, options] : all)
  {
    std::println("\\{}{{{}}}  [{}]", command, deck::beamer::theme_of(*bytes, tree, command).value_or(""),
                 deck::beamer::theme_options_of(*bytes, tree, command));
    if (options.empty())
      std::println("  (declares no options)");
    for (const deck::beamer::ThemeOption& o : options)
    {
      std::string what = !o.takes_value       ? "bare"
                         : !o.choices.empty() ? "one of"
                         : o.is_switch()      ? "true or false"
                                              : "=value";
      for (const std::string& c : o.choices)
        what += " " + c;
      std::println("  {:24} {}", o.name, what);
    }
  }
  if (all_too)
  {
    std::println("templates ({}), with the choices each takes bare:", catalogue.templates.size());
    for (const deck::beamer::TemplateDefinition& t : catalogue.templates)
    {
      std::string choices;
      for (const std::string& c : t.choices)
        choices += std::format(" [{}]", c);
      std::println("  {:34}{}", t.name, choices);
    }
    std::println("fonts ({}):", catalogue.fonts.size());
    for (const std::string& n : catalogue.fonts)
      std::println("  {}", n);
  }
  return 0;
}

/// Run the tool and return its exit status.
int run_tool(int argc, char** argv)
{
  const SignalStop signal_stop;
  const std::vector<std::string_view> args(argv + 1, argv + argc);
  if (args.empty())
    return usage();
  const std::span<const std::string_view> rest = std::span<const std::string_view>{args}.subspan(1);
  // A command still running when a stop was requested exits 130, as if the
  // signal had ended it.
  auto or_interrupted = [](int status) { return interrupted().stop_requested() ? 130 : status; };
  if (args[0] == "version" || args[0] == "--version")
  {
    std::println("beambu {} ({}, {} {}, {})", deck::config::version_string, deck::config::git_hash,
                 deck::config::compiler_id, deck::config::compiler_version, deck::config::build_type);
    // The app's templates when installed with it, else the source tree's.
    std::println("templates: {}", templates_folder().string());
    return 0;
  }
  if (args[0] == "catalog" && rest.empty())
    return catalog_command();
  if (args[0] == "outline")
    return outline_command(rest);
  if (args[0] == "new")
    return new_command(rest);
  if (args[0] == "themes" && rest.empty())
  {
    // The themes the TeX found can load, by their \usetheme names.
    const auto themes = deck::engine::installed_themes(deck::engine::ToolSearch{});
    if (themes.empty())
      return fail("no themes found (is TeX installed, with kpsewhich?)");
    for (const std::string& t : themes)
      std::println("{}", t);
    return 0;
  }
  if (args[0] == "options" && rest.size() == 1)
    return options_command(rest[0], false);
  if (args[0] == "options" && rest.size() == 2 && rest[1] == "--all")
    return options_command(rest[0], true);
  if (args[0] == "build")
    return or_interrupted(build_command(rest));
  if (args[0] == "locate")
    return or_interrupted(locate_command(rest));
  if (args[0] == "edit")
    return or_interrupted(edit_command(rest));
  if (args[0] == "export")
    return or_interrupted(export_command(rest));
  return usage();
}

} // namespace

int main(int argc, char** argv)
{
  try
  {
    return run_tool(argc, argv);
  }
  catch (const std::exception& e)
  {
    std::println(std::cerr, "beambu: {}", e.what());
    return 1;
  }
}
