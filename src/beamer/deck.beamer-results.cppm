// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:results
//
// What a TeX run left behind, read back in terms of the source:
// messages from the log, the frame-to-page map from the `.nav` file,
// and the engine a deck asks for. Bytes in, values out; no I/O.
//
// The log is read as TeX writes it with `-file-line-error` and a raised
// `max_print_line`, so that no line is wrapped.
module;
// Its words for the window are marked for translation with this, which
// lupdate finds.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.beamer:results;

import std;
import deck.core;
import :outline;
import :tokens;

export namespace deck::beamer
{

enum class Severity : std::uint8_t
{
  error,
  warning
};

/// One message from the log.
struct Message
{
  Severity severity{Severity::error};
  /// As the log names it, relative to the directory TeX ran in, or empty
  /// when the log does not say.
  std::string file;
  /// 1-based; 0 when the log does not say.
  std::size_t line{0};
  std::string text;
  /// The page being built when the message was written (1-based), or 0
  /// before the first page.
  int page{0};
};

struct Log
{
  std::vector<Message> messages;
  /// Pages written: TeX's own count from its last line, else the `[n`
  /// marks counted in the log.
  int pages{0};
  /// The log asks for another run (labels or references changed).
  bool rerun{false};
  /// Commands the deck asked TeX to run that it did not (`runsystem(…)`
  /// lines), in order, without repeats.
  std::vector<std::string> refused;
  /// Some were refused only for not being on TeX's safe list, so the deck
  /// was built with the list and wants more.
  bool refused_off_list{false};
  /// A package said it needs shell escape (minted, TikZ's externalize…)
  /// without TeX refusing a command itself.
  bool asks_for_programs{false};
};

namespace detail
{

[[nodiscard]] constexpr bool is_digit(char c) { return c >= '0' && c <= '9'; }

/// `<file>:<line>: <text>`, the `-file-line-error` form. The file is
/// whatever comes before the first `:<digits>: ` and holds no `": "`, since
/// a drive letter's colon is followed by a slash.
[[nodiscard]] std::optional<Message> file_line_error(std::string_view l)
{
  if (l.empty() || l.front() == ' ')
    return std::nullopt;
  for (std::size_t colon = l.find(':'); colon != std::string_view::npos; colon = l.find(':', colon + 1))
  {
    if (l.substr(colon, 2) == ": ")
      return std::nullopt;
    std::size_t i = colon + 1;
    while (i < l.size() && is_digit(l[i]))
      ++i;
    if (i == colon + 1 || colon == 0)
      continue;
    if (l.substr(i, 2) != ": ")
      continue;
    Message m;
    m.file = std::string{l.substr(0, colon)};
    std::from_chars(l.data() + colon + 1, l.data() + i, m.line);
    m.text = std::string{l.substr(i + 2)};
    return m;
  }
  return std::nullopt;
}

/// "… on input line 12." at the end of a warning.
void take_input_line(Message& m)
{
  static constexpr std::string_view marker = " on input line ";
  const std::size_t at = m.text.rfind(marker);
  if (at == std::string::npos)
    return;
  std::size_t begin = at + marker.size();
  std::size_t end = begin;
  while (end < m.text.size() && is_digit(m.text[end]))
    ++end;
  if (end == begin)
    return;
  std::from_chars(m.text.data() + begin, m.text.data() + end, m.line);
  m.text.erase(at);
  if (!m.text.empty() && m.text.back() == ',')
    m.text.pop_back();
}

/// `LaTeX Warning: …`, `Package x Warning: …`, `Class x Warning: …`.
/// Returns the text after the colon, and the prefix continuation lines
/// start with (`(x)`), if the line is one.
[[nodiscard]] std::optional<std::pair<std::string_view, std::string>> warning_start(std::string_view l)
{
  if (l.starts_with("LaTeX Warning: "))
    return std::pair{l.substr(15), std::string{"(LaTeX)"}};
  for (const std::string_view kind : {"Package ", "Class "})
  {
    if (!l.starts_with(kind))
      continue;
    const std::size_t name_end = l.find(' ', kind.size());
    if (name_end == std::string_view::npos)
      continue;
    if (!l.substr(name_end).starts_with(" Warning: "))
      continue;
    const std::string_view name = l.substr(kind.size(), name_end - kind.size());
    return std::pair{l.substr(name_end + 10), std::format("({})", name)};
  }
  return std::nullopt;
}

/// Count page shipouts on a line: `[n` where n is the next page number,
/// at the start of the line or after a space, `]` or `)`.
void count_pages(std::string_view l, int& pages)
{
  for (std::size_t i = l.find('['); i != std::string_view::npos; i = l.find('[', i + 1))
  {
    if (i > 0 && l[i - 1] != ' ' && l[i - 1] != ']' && l[i - 1] != ')')
      continue;
    std::size_t j = i + 1;
    while (j < l.size() && is_digit(l[j]))
      ++j;
    if (j == i + 1)
      continue;
    int n = 0;
    std::from_chars(l.data() + i + 1, l.data() + j, n);
    if (n == pages + 1)
      pages = n;
  }
}

/// TeX's own count of pages, from its last line, `Output written on
/// <file> (7 pages, 51918 bytes).`, which a long file name breaks across
/// lines. The `[n` marks miss pgfpages' sheets and second-screen notes.
std::optional<int> output_pages(std::string_view log)
{
  const std::size_t at = log.rfind("Output written on ");
  if (at == std::string_view::npos)
    return std::nullopt;
  const std::size_t page = log.find(" page", at);
  if (page == std::string_view::npos)
    return std::nullopt;
  std::size_t start = page;
  while (start > at && is_digit(log[start - 1]))
    --start;
  if (start == page || log[start - 1] != '(')
    return std::nullopt;
  int n = 0;
  std::from_chars(log.data() + start, log.data() + page, n);
  return n;
}

/// A command TeX was asked to run and did not, and whether it was refused
/// only for not being on the safe list. pdfTeX and XeTeX then write
/// `...disabled (restricted).`, LuaTeX `...disabled via shell_escape='p').`.
struct RefusedCommand
{
  std::string command;
  bool off_list{false};
};

[[nodiscard]] std::optional<RefusedCommand> refused_command(std::string_view l)
{
  constexpr std::string_view open = "runsystem(";
  if (!l.starts_with(open))
    return std::nullopt;
  // The command may hold parentheses: its end is the last `)...`.
  const std::size_t close = l.rfind(")...");
  if (close == std::string_view::npos || close < open.size())
    return std::nullopt;
  const std::string_view status = l.substr(close + 4);
  const bool off_list =
    status.starts_with("disabled (restricted)") || status.find("shell_escape='p'") != std::string_view::npos;
  if (!off_list && !status.starts_with("disabled") && status.find("execution disabled") == std::string_view::npos)
    return std::nullopt;
  return RefusedCommand{std::string{l.substr(open.size(), close - open.size())}, off_list};
}

/// `s` with its ASCII capitals lowered.
[[nodiscard]] std::string ascii_lower(std::string_view s)
{
  std::string out{s};
  for (char& c : out)
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  return out;
}

/// A package's message asking for shell escape, from minted, TikZ or
/// shellesc.
[[nodiscard]] bool asks_for_programs(std::string_view text)
{
  const std::string low = ascii_lower(text);
  for (const std::string_view k : {"shell-escape", "shell escape", "system calls", "write18"})
    if (low.find(k) != std::string::npos)
      return true;
  return false;
}

} // namespace detail

/// The problems in the `.blg` log of `program`, "biber" or "bibtex": biber's
/// `ERROR -` and `WARN -` lines, and bibtex's warnings, errors and the
/// files it could not open.
[[nodiscard]] std::vector<Message> bibliography_messages(std::string_view program, std::string_view blg)
{
  std::vector<Message> out;
  std::string_view previous;
  auto add = [&](Severity s, std::string text) { out.push_back({s, {}, 0, std::format("{}: {}", program, text), 0}); };
  while (!blg.empty())
  {
    const std::size_t nl = blg.find('\n');
    std::string_view line = blg.substr(0, nl);
    blg = nl == std::string_view::npos ? std::string_view{} : blg.substr(nl + 1);
    if (line.ends_with('\r'))
      line.remove_suffix(1);
    if (program == "biber")
    {
      // Biber prefixes each line with the time in brackets.
      if (const std::size_t at = line.find("ERROR - "); at != std::string_view::npos)
        add(Severity::error, std::string{line.substr(at + 8)});
      else if (const std::size_t w = line.find("WARN - "); w != std::string_view::npos)
        add(Severity::warning, std::string{line.substr(w + 7)});
    }
    else
    {
      if (line.starts_with("Warning--"))
        add(Severity::warning, std::string{line.substr(9)});
      else if (line.starts_with("---line") && !previous.empty())
        add(Severity::error, std::format("{}{}", previous, line));
      else if (line.find("---line ") != std::string_view::npos || line.starts_with("I couldn't open") ||
               line.starts_with("I found no"))
        add(Severity::error, std::string{line});
    }
    previous = line;
  }
  return out;
}

} // namespace deck::beamer

namespace deck::beamer
{

namespace results_detail
{

/// A log's lines, each without its `\r`.
[[nodiscard]] std::vector<std::string_view> log_lines(std::string_view log)
{
  std::vector<std::string_view> lines;
  for (const auto part : std::views::split(log, '\n'))
  {
    std::string_view l{part.begin(), part.end()};
    if (l.ends_with('\r'))
      l.remove_suffix(1);
    lines.push_back(l);
  }
  return lines;
}

/// Join to `m` the lines after line `i` that continue a package's or
/// class's error, each starting with its name in parentheses, and move `i`
/// to the last. Without this, fontspec's missing-font text is lost.
void join_error_lines(Message& m, std::span<const std::string_view> lines, std::size_t& i)
{
  for (const std::string_view kind : {"Package ", "Class "})
  {
    const std::size_t at = m.text.find(kind);
    if (at == std::string::npos)
      continue;
    const std::size_t name_end = m.text.find(' ', at + kind.size());
    if (name_end == std::string::npos || !std::string_view{m.text}.substr(name_end).starts_with(" Error:"))
      continue;
    const std::string prefix = std::format("({})", m.text.substr(at + kind.size(), name_end - at - kind.size()));
    while (i + 1 < lines.size() && lines[i + 1].starts_with(prefix))
    {
      std::string_view more = lines[++i].substr(prefix.size());
      while (more.starts_with(' '))
        more.remove_prefix(1);
      while (m.text.ends_with(' '))
        m.text.pop_back();
      m.text += ' ';
      m.text += more;
    }
    return;
  }
}

/// The warning that starts on line `i`, as `warning_start` read it, with
/// its continuation lines joined and `i` moved past them. Nothing for a
/// warning not listed.
[[nodiscard]] std::optional<Message> warning_message(std::span<const std::string_view> lines, std::size_t& i,
                                                     const std::pair<std::string_view, std::string>& start, int page)
{
  Message m;
  m.severity = Severity::warning;
  m.text = std::string{start.first};
  // Continuation lines begin with the package's name in parentheses.
  while (i + 1 < lines.size() && lines[i + 1].starts_with(start.second))
  {
    std::string_view more = lines[++i].substr(start.second.size());
    while (more.starts_with(' '))
      more.remove_prefix(1);
    m.text += ' ';
    m.text += more;
  }
  detail::take_input_line(m);
  m.page = page;
  // epstopdf's "Shell escape feature is not enabled" comes in every pdfTeX
  // or LuaTeX deck without shell escape, since Beamer loads graphicx. A deck
  // with an `.eps` picture also gets a refused `runsystem` line, which asks,
  // so this one is not listed.
  if (start.second == "(epstopdf)" && m.text.find("Shell escape feature is not enabled") != std::string::npos)
    return std::nullopt;
  // shellesc's "Shell escape disabled" likewise comes whenever it is loaded
  // without shell escape, and standalone always loads it, so a deck that
  // runs nothing would ask for programs at every build. A command it does
  // run is refused in a `runsystem` line, which asks.
  if (start.second == "(shellesc)" && m.text.find("Shell escape disabled") != std::string::npos)
    return std::nullopt;
  return m;
}

} // namespace results_detail

} // namespace deck::beamer

export namespace deck::beamer
{

/// Read a log. Lines are taken as TeX wrote them, unwrapped.
[[nodiscard]] Log read_log(std::string_view log)
{
  using namespace results_detail;
  Log out;
  const std::vector<std::string_view> lines = log_lines(log);

  // Whether a message, not a refused command, asks for shell escape.
  bool asked = false;
  auto add = [&](Message m) {
    if (detail::asks_for_programs(m.text))
      asked = true;
    out.messages.push_back(std::move(m));
  };

  for (std::size_t i = 0; i < lines.size(); ++i)
  {
    const std::string_view l = lines[i];
    if (l.find("Rerun to get") != std::string_view::npos || l.find("may have changed. Rerun") != std::string_view::npos)
      out.rerun = true;

    if (auto m = detail::file_line_error(l))
    {
      m->page = out.pages + 1;
      join_error_lines(*m, lines, i);
      add(std::move(*m));
      continue;
    }
    if (l.starts_with("! "))
    {
      Message m;
      m.text = std::string{l.substr(2)};
      m.page = out.pages + 1;
      join_error_lines(m, lines, i);
      add(std::move(m));
      continue;
    }
    if (auto w = detail::warning_start(l))
    {
      if (auto m = warning_message(lines, i, *w, out.pages + 1))
        add(std::move(*m));
      continue;
    }
    if (auto r = detail::refused_command(l))
    {
      out.refused_off_list = out.refused_off_list || r->off_list;
      if (!std::ranges::contains(out.refused, r->command))
        out.refused.push_back(std::move(r->command));
      continue;
    }
    detail::count_pages(l, out.pages);
  }
  if (const auto written = detail::output_pages(log))
    out.pages = *written;
  out.asks_for_programs = out.refused.empty() && asked;
  return out;
}

/// Pages of one frame, as TeX numbered them: 1-based, inclusive.
struct FramePages
{
  int first{0};
  int last{0};
  // Written out: a defaulted operator== here stops GCC 16.2 with an
  // internal compiler error.
  friend bool operator==(const FramePages& a, const FramePages& b) { return a.first == b.first && a.last == b.last; }
};

/// The `\beamer@framepages {first}{last}` lines of a `.nav` file, in
/// order: one per frame TeX typeset.
[[nodiscard]] std::vector<FramePages> read_nav(std::string_view nav)
{
  static constexpr std::string_view key = "\\beamer@framepages";
  std::vector<FramePages> out;
  auto number = [&](std::size_t& at) -> std::optional<int> {
    while (at < nav.size() && nav[at] == ' ')
      ++at;
    if (at >= nav.size() || nav[at] != '{')
      return std::nullopt;
    const std::size_t begin = ++at;
    while (at < nav.size() && detail::is_digit(nav[at]))
      ++at;
    if (at == begin || at >= nav.size() || nav[at] != '}')
      return std::nullopt;
    int n = 0;
    std::from_chars(nav.data() + begin, nav.data() + at, n);
    ++at;
    return n;
  };
  for (std::size_t at = nav.find(key); at != std::string_view::npos; at = nav.find(key, at))
  {
    at += key.size();
    const auto first = number(at);
    if (!first)
      continue;
    const auto last = number(at);
    if (!last)
      continue;
    out.push_back({*first, *last});
  }
  return out;
}

/// Where a section, subsection or subsubsection begins: its page and the
/// short title the navigation bars show (TeX, as written).
struct NavSection
{
  int page{0};
  /// 1 a section, 2 a subsection, 3 a subsubsection.
  int depth{1};
  std::string title;
};

} // namespace deck::beamer

namespace deck::beamer
{

namespace results_detail
{

/// One braced argument of a `.nav` line from `at`, its braces balanced, and
/// `at` moved past it; nothing if there is none.
[[nodiscard]] std::optional<std::string_view> nav_argument(std::string_view nav, std::size_t& at)
{
  while (at < nav.size() && (nav[at] == ' ' || nav[at] == '\n'))
    ++at;
  if (at >= nav.size() || nav[at] != '{')
    return std::nullopt;
  const std::size_t begin = ++at;
  int depth = 1;
  for (; at < nav.size(); ++at)
  {
    if (nav[at] == '\\' && at + 1 < nav.size())
    {
      ++at;
      continue;
    }
    if (nav[at] == '{')
      ++depth;
    if (nav[at] == '}' && --depth == 0)
      return nav.substr(begin, at++ - begin);
  }
  return std::nullopt;
}

} // namespace results_detail

} // namespace deck::beamer

export namespace deck::beamer
{

/// The `\sectionentry`, `\beamer@subsectionentry` and
/// `\beamer@subsubsectionentry` lines of a `.nav` file, in order. Beamer
/// writes them `{section}{title}{page}{name}{part}`,
/// `{part}{section}{subsection}{page}{title}` and
/// `{part}{section}{subsection}{subsubsection}{page}{title}`.
[[nodiscard]] std::vector<NavSection> read_nav_sections(std::string_view nav)
{
  using namespace results_detail;
  struct Kind
  {
    std::string_view key;
    int depth;
    std::size_t args;
    std::size_t page;
    std::size_t title;
  };
  static constexpr std::array<Kind, 3> kinds{{
    {"\\sectionentry", 1, 5, 2, 1},
    {"\\beamer@subsectionentry", 2, 5, 3, 4},
    {"\\beamer@subsubsectionentry", 3, 6, 4, 5},
  }};
  std::vector<std::pair<std::size_t, NavSection>> found;
  for (const Kind& k : kinds)
    for (std::size_t at = nav.find(k.key); at != std::string_view::npos; at = nav.find(k.key, at))
    {
      const std::size_t where = at;
      at += k.key.size();
      std::vector<std::string_view> args;
      while (args.size() < k.args)
        if (const auto a = nav_argument(nav, at))
          args.push_back(*a);
        else
          break;
      if (args.size() < k.args)
        continue;
      int page = 0;
      const std::string_view p = args[k.page];
      if (std::from_chars(p.data(), p.data() + p.size(), page).ec != std::errc{} || page <= 0)
        continue;
      found.emplace_back(where, NavSection{page, k.depth, std::string{args[k.title]}});
    }
  std::ranges::sort(found, {}, &std::pair<std::size_t, NavSection>::first);
  std::vector<NavSection> out;
  for (auto& [where, s] : found)
    out.push_back(std::move(s));
  return out;
}

/// TeX's frames, as the deck's written frames and those its section hooks
/// made (in the order of `OutlineKind::generated` entries).
struct SplitNav
{
  std::vector<FramePages> written;
  std::vector<FramePages> generated;
};

/// Split `nav` when TeX typeset as many frames as the outline expects.
/// Otherwise every frame stays in `written`, and whoever pairs them with
/// the written frames finds the counts differ.
[[nodiscard]] SplitNav split_nav(std::span<const FramePages> nav, const Outline& o)
{
  SplitNav out;
  if (o.generated == 0 || nav.size() != o.frames + o.generated)
  {
    out.written.assign(nav.begin(), nav.end());
    return out;
  }
  std::size_t i = 0;
  for (const OutlineEntry& e : o.entries)
  {
    if (e.kind == OutlineKind::frame)
      out.written.push_back(nav[i++]);
    if (e.kind == OutlineKind::generated)
      out.generated.push_back(nav[i++]);
  }
  return out;
}

/// A line of the deck's own files that a page holds something from, as
/// SyncTeX gives it.
struct PageLine
{
  std::filesystem::path file;
  std::size_t line{0};
};

/// TeX's frames given to the deck's written frames one by one.
struct MatchedNav
{
  /// The pages of each written frame, in order. TeX's frames are joined
  /// when one written frame made several, as `allowframebreaks` does.
  std::vector<FramePages> written;
  /// TeX's frames no written frame made: a title page from `\maketitle`,
  /// the section pages a theme's hooks make.
  std::vector<FramePages> others;
};

} // namespace deck::beamer

namespace deck::beamer
{

namespace results_detail
{

/// A written frame's lines, from its `\begin{frame}` to its `\end{frame}`.
struct FrameLines
{
  const std::filesystem::path* file;
  std::size_t first;
  std::size_t last;
};

/// The lines of each written frame, in order; nothing when one has no file.
[[nodiscard]] std::optional<std::vector<FrameLines>> frame_lines(const Outline& o)
{
  std::vector<FrameLines> frames;
  for (const OutlineEntry& e : o.entries)
  {
    if (e.kind != OutlineKind::frame)
      continue;
    if (e.file == nullptr)
      return std::nullopt;
    const auto ends = static_cast<std::size_t>(std::ranges::count(text(e.span, e.bytes), '\n'));
    frames.push_back({e.file, e.line, e.line + ends});
  }
  return frames;
}

/// The first written frame whose lines hold one of `held`.
[[nodiscard]] std::optional<std::size_t> owning_frame(std::span<const FrameLines> frames,
                                                      const std::vector<PageLine>& held)
{
  for (const PageLine& l : held)
    for (std::size_t j = 0; j < frames.size(); ++j)
      if (*frames[j].file == l.file && frames[j].first <= l.line && l.line <= frames[j].last)
        return j;
  return std::nullopt;
}

} // namespace results_detail

} // namespace deck::beamer

export namespace deck::beamer
{

/// Give each of TeX's frames to the written frame whose lines its pages
/// hold something from, when the counts do not agree; `split_nav` pairs
/// them in order when they do. `lines[i]` are the lines of the deck's files
/// that the pages of `nav[i]` hold something from.
///
/// A normal frame is drawn at its `\end{frame}` line, a fragile one also at
/// its own lines, and a theme's page at the command that made it, outside
/// every frame. Nothing when a written frame gets none of TeX's frames, or
/// they are out of order, or a frame's pages do not follow on.
[[nodiscard]] std::optional<MatchedNav> match_nav(std::span<const FramePages> nav,
                                                  std::span<const std::vector<PageLine>> lines, const Outline& o)
{
  using namespace results_detail;
  const std::optional<std::vector<FrameLines>> found = frame_lines(o);
  if (!found)
    return std::nullopt;
  const std::vector<FrameLines>& frames = *found;
  if (frames.empty() || lines.size() != nav.size())
    return std::nullopt;
  MatchedNav out;
  std::vector<std::optional<FramePages>> written(frames.size());
  std::optional<std::size_t> last_owner;
  for (std::size_t i = 0; i < nav.size(); ++i)
  {
    const auto j = owning_frame(frames, lines[i]);
    if (!j)
    {
      out.others.push_back(nav[i]);
      continue;
    }
    if (last_owner && *j < *last_owner)
      return std::nullopt;
    std::optional<FramePages>& w = written[*j];
    if (w)
    {
      // Only the frame just before may go on, from its last page or the
      // next: the parts of an `allowframebreaks` frame are listed with
      // their first page the last of the part before.
      if (last_owner != j || nav[i].first < w->first || nav[i].first > w->last + 1)
        return std::nullopt;
      w->last = std::max(w->last, nav[i].last);
    }
    else
    {
      w = nav[i];
    }
    last_owner = j;
  }
  for (const auto& w : written)
  {
    if (!w)
      return std::nullopt;
    out.written.push_back(*w);
  }
  return out;
}

/// What a file loads: packages, its class, Beamer themes as the files they
/// name, and whether it runs Lua. Comments and verbatim text are skipped.
struct Loads
{
  std::vector<std::string> packages;
  std::vector<std::string> classes;
  /// File names: `beamertheme<name>.sty` and the like.
  std::vector<std::string> theme_files;
  bool lua{false};
};

} // namespace deck::beamer

namespace deck::beamer
{

namespace results_detail
{

/// The file without its comments and verbatim text.
[[nodiscard]] std::string uncommented(std::string_view bytes)
{
  std::string s;
  for (const Node& t : tokenize(bytes))
    if (!is(t, TokenKind::comment) && !is(t, TokenKind::verbatim))
      s += text(t.span, bytes);
  return s;
}

/// `at` moved past white space in `s`.
void skip_spaces(std::string_view s, std::size_t& at)
{
  while (at < s.size() && is_space(s[at]))
    ++at;
}

/// The names, trimmed, in the `{a, b}` after a loading command at `at`,
/// past any `[…]`.
[[nodiscard]] std::vector<std::string> loaded_names(std::string_view s, std::size_t at)
{
  std::vector<std::string> found;
  skip_spaces(s, at);
  if (at < s.size() && s[at] == '[')
  {
    int depth = 0;
    for (; at < s.size(); ++at)
    {
      if (s[at] == '[')
        ++depth;
      if (s[at] == ']' && --depth == 0)
        break;
    }
    ++at;
    skip_spaces(s, at);
  }
  if (at >= s.size() || s[at] != '{')
    return found;
  const std::size_t close = s.find('}', at);
  if (close == std::string::npos)
    return found;
  for (const auto part : std::views::split(s.substr(at + 1, close - at - 1), ','))
  {
    std::string_view name{part.begin(), part.end()};
    while (!name.empty() && (name.front() == ' ' || name.front() == '\n' || name.front() == '\t'))
      name.remove_prefix(1);
    while (!name.empty() && (name.back() == ' ' || name.back() == '\n' || name.back() == '\t' || name.back() == '\r'))
      name.remove_suffix(1);
    // A group left open runs on to the next brace, past other commands:
    // no name holds a backslash or a brace.
    if (!name.empty() && name.find_first_of("\\{") == std::string_view::npos)
      found.emplace_back(name);
  }
  return found;
}

} // namespace results_detail

} // namespace deck::beamer

export namespace deck::beamer
{

/// The kinds of theme, by the command that chooses one.
inline constexpr std::array<std::string_view, 5> theme_commands{"usetheme", "usecolortheme", "usefonttheme",
                                                                "useinnertheme", "useoutertheme"};

/// The theme file names each theme command loads: `beamer<kind>theme<Name>.sty`.
[[nodiscard]] constexpr std::string_view theme_file_prefix(std::string_view command)
{
  if (command == "usetheme")
    return "beamertheme";
  if (command == "usecolortheme")
    return "beamercolortheme";
  if (command == "usefonttheme")
    return "beamerfonttheme";
  if (command == "useinnertheme")
    return "beamerinnertheme";
  if (command == "useoutertheme")
    return "beameroutertheme";
  return {};
}

[[nodiscard]] Loads loads(std::string_view bytes)
{
  using namespace results_detail;
  const std::string s = uncommented(bytes);
  Loads out;
  for (std::size_t at = s.find('\\'); at != std::string::npos; at = s.find('\\', at + 1))
  {
    const std::size_t end = control_word_end(s, at);
    const std::string_view word = std::string_view{s}.substr(at + 1, end - at - 1);
    if (word == "usepackage" || word == "RequirePackage")
    {
      std::ranges::move(loaded_names(s, end), std::back_inserter(out.packages));
    }
    else if (word == "documentclass" || word == "LoadClass")
    {
      std::ranges::move(loaded_names(s, end), std::back_inserter(out.classes));
    }
    else if (word == "directlua" || word == "luaexec")
    {
      out.lua = true;
    }
    else if (std::ranges::contains(theme_commands, word))
    {
      for (const std::string& n : loaded_names(s, end))
        out.theme_files.push_back(std::format("{}{}.sty", theme_file_prefix(word), n));
    }
  }
  return out;
}

} // namespace deck::beamer

namespace deck::beamer
{

namespace results_detail
{

// The babel and polyglossia names, as both write them.
inline constexpr std::array<std::pair<std::string_view, std::string_view>, 62> language_names{{
  {"english", "en"},    {"american", "en"},   {"USenglish", "en"},   {"british", "en"},      {"UKenglish", "en"},
  {"canadian", "en"},   {"australian", "en"}, {"newzealand", "en"},  {"german", "de"},       {"ngerman", "de"},
  {"austrian", "de"},   {"naustrian", "de"},  {"swissgerman", "de"}, {"nswissgerman", "de"}, {"french", "fr"},
  {"francais", "fr"},   {"acadian", "fr"},    {"canadien", "fr"},    {"spanish", "es"},      {"italian", "it"},
  {"portuguese", "pt"}, {"portuges", "pt"},   {"brazil", "pt_BR"},   {"brazilian", "pt_BR"}, {"dutch", "nl"},
  {"russian", "ru"},    {"polish", "pl"},     {"czech", "cs"},       {"slovak", "sk"},       {"slovene", "sl"},
  {"swedish", "sv"},    {"danish", "da"},     {"norsk", "nb"},       {"norwegian", "nb"},    {"nynorsk", "nn"},
  {"finnish", "fi"},    {"icelandic", "is"},  {"greek", "el"},       {"turkish", "tr"},      {"hungarian", "hu"},
  {"magyar", "hu"},     {"ukrainian", "uk"},  {"catalan", "ca"},     {"romanian", "ro"},     {"croatian", "hr"},
  {"serbian", "sr"},    {"bulgarian", "bg"},  {"estonian", "et"},    {"latvian", "lv"},      {"lithuanian", "lt"},
  {"basque", "eu"},     {"galician", "gl"},   {"irish", "ga"},       {"welsh", "cy"},        {"hebrew", "he"},
  {"arabic", "ar"},     {"persian", "fa"},    {"hindi", "hi"},       {"japanese", "ja"},     {"chinese", "zh"},
  {"korean", "ko"},     {"vietnamese", "vi"},
}};

/// The locale a babel or polyglossia language name is written in.
[[nodiscard]] std::optional<std::string_view> locale_of(std::string_view name)
{
  for (const auto& [n, l] : language_names)
    if (n == name)
      return l;
  return std::nullopt;
}

/// A comma-separated list's items, trimmed, the empty ones left out.
[[nodiscard]] std::vector<std::string_view> comma_list(std::string_view list)
{
  std::vector<std::string_view> out;
  for (const auto part : std::views::split(list, ','))
    if (const auto p = trimmed(std::string_view{part.begin(), part.end()}); !p.empty())
      out.push_back(p);
  return out;
}

/// After a command at `at`: its `[options]` (unnested) and `{argument}`.
struct Call
{
  std::string_view options;
  std::string_view argument;
};

[[nodiscard]] Call call_at(std::string_view s, std::size_t at)
{
  Call c;
  skip_spaces(s, at);
  if (at < s.size() && s[at] == '[')
  {
    const std::size_t close = s.find(']', at);
    if (close == std::string::npos)
      return c;
    c.options = s.substr(at + 1, close - at - 1);
    at = close + 1;
    skip_spaces(s, at);
  }
  if (at < s.size() && s[at] == '{')
  {
    const std::size_t close = s.find('}', at);
    if (close != std::string::npos)
      c.argument = trimmed(s.substr(at + 1, close - at - 1));
  }
  return c;
}

/// What a preamble says of its language, as `deck_language` weighs it.
struct LanguageClues
{
  std::optional<std::string_view> polyglossia;
  std::optional<std::string_view> babel_main;
  std::optional<std::string_view> babel_last;
  std::optional<std::string_view> class_last;
  bool babel{false};
  // Packages that set a language up without babel: ctex for Chinese,
  // LuaTeX-ja or the uplatex class option for Japanese, ko.TeX for Korean.
  std::optional<std::string_view> by_package;
};

/// `\documentclass`'s options: a language, or `uplatex`; a ctex class.
void class_clues(const Call& c, LanguageClues& clues)
{
  for (const std::string_view o : comma_list(c.options))
  {
    if (locale_of(o))
      clues.class_last = o;
    if (o == "uplatex")
      clues.by_package = "ja";
  }
  if (c.argument.starts_with("ctex"))
    clues.by_package = "zh_CN";
}

/// A package loaded: one that sets a language up, or babel and its options.
void package_clues(const Call& c, LanguageClues& clues)
{
  for (const std::string_view p : comma_list(c.argument))
  {
    if (p == "ctex" || p == "xeCJK")
      clues.by_package = "zh_CN";
    if (p == "luatexja" || p == "luatexja-preset")
      clues.by_package = "ja";
    if (p == "kotex")
      clues.by_package = "ko";
  }
  if (!std::ranges::contains(comma_list(c.argument), std::string_view{"babel"}))
    return;
  clues.babel = true;
  for (const std::string_view o : comma_list(c.options))
  {
    if (o.starts_with("main="))
      clues.babel_main = trimmed(o.substr(5));
    else if (locale_of(o))
      clues.babel_last = o;
  }
}

/// Every command in `s` that says something of its language.
[[nodiscard]] LanguageClues language_clues(std::string_view s)
{
  LanguageClues clues;
  for (std::size_t at = s.find('\\'); at != std::string::npos; at = s.find('\\', at + 1))
  {
    const std::size_t end = control_word_end(s, at);
    const std::string_view word = s.substr(at + 1, end - at - 1);
    if (word == "setmainlanguage" || word == "setdefaultlanguage")
    {
      if (!clues.polyglossia)
        clues.polyglossia = call_at(s, end).argument;
    }
    else if (word == "documentclass")
    {
      class_clues(call_at(s, end), clues);
    }
    else if (word == "usepackage" || word == "RequirePackage")
    {
      package_clues(call_at(s, end), clues);
    }
    else if (word == "babelprovide")
    {
      const Call c = call_at(s, end);
      if (std::ranges::contains(comma_list(c.options), std::string_view{"main"}))
        clues.babel_main = c.argument;
    }
  }
  return clues;
}

} // namespace results_detail

} // namespace deck::beamer

export namespace deck::beamer
{

/// The language a deck is written in, as a locale name such as "pt_BR",
/// from its root file's preamble; empty when it says none or one not known
/// here. The text the app writes into a deck is in this language. Read, in
/// order:
/// - polyglossia's `\setmainlanguage` or `\setdefaultlanguage`;
/// - babel's `main=…` or `\babelprovide[main]`;
/// - the last language in babel's options, else in `\documentclass`'s;
/// - ctex, xeCJK or a ctex class for Chinese, LuaTeX-ja or `uplatex` for
///   Japanese, ko.TeX for Korean.
[[nodiscard]] std::string deck_language(std::string_view bytes)
{
  using namespace results_detail;
  const std::string s = uncommented(bytes);
  const LanguageClues c = language_clues(s);
  for (const std::optional<std::string_view>& chosen :
       {c.polyglossia, c.babel_main, c.babel ? c.babel_last : std::nullopt, c.babel ? c.class_last : std::nullopt})
    if (chosen)
      if (const auto l = locale_of(*chosen))
        return std::string{*l};
  if (c.by_package)
    return std::string{*c.by_package};
  return {};
}

/// The engine a deck needs, and why, from what its files and the packages,
/// classes and themes beside them load. `read` gives those by path from the
/// root file's folder. Nothing when everything runs on pdfLaTeX.
struct EngineNeed
{
  std::string engine;
  /// e.g. "it loads fontspec"; "beamerthemeauriga.sty loads fontspec".
  std::string because;
};

} // namespace deck::beamer

namespace deck::beamer
{

namespace results_detail
{

/// Whether a root file's class is given the `uplatex` option.
[[nodiscard]] bool class_given_uplatex(std::string_view s)
{
  const std::size_t at = s.find("\\documentclass");
  if (at == std::string_view::npos)
    return false;
  std::size_t i = at + 14;
  skip_spaces(s, i);
  if (i >= s.size() || s[i] != '[')
    return false;
  const std::size_t close = s.find(']', i);
  if (close == std::string_view::npos)
    return false;
  for (const auto part : std::views::split(s.substr(i + 1, close - i - 1), ','))
  {
    std::string_view o{part.begin(), part.end()};
    while (!o.empty() && (o.front() == ' ' || o.front() == '\n' || o.front() == '\r'))
      o.remove_prefix(1);
    while (!o.empty() && (o.back() == ' ' || o.back() == '\n' || o.back() == '\r'))
      o.remove_suffix(1);
    if (o == "uplatex")
      return true;
  }
  return false;
}

inline constexpr std::array lua_packages{std::string_view{"luatexja"},        std::string_view{"luatexja-fontspec"},
                                         std::string_view{"luatexja-preset"}, std::string_view{"luacode"},
                                         std::string_view{"luatextra"},       std::string_view{"luapackageloader"}};
inline constexpr std::array xe_packages{std::string_view{"fontspec"},    std::string_view{"unicode-math"},
                                        std::string_view{"polyglossia"}, std::string_view{"xeCJK"},
                                        std::string_view{"ctex"},        std::string_view{"mathspec"},
                                        std::string_view{"xltxtra"},     std::string_view{"xunicode"}};
inline constexpr std::array xe_classes{std::string_view{"ctexbeamer"}, std::string_view{"ctexart"},
                                       std::string_view{"ctexrep"}, std::string_view{"ctexbook"}};

/// The engine one file's loads need. LuaLaTeX returns at once; the first
/// XeLaTeX need is kept in `xe` while the other files are read. `who` names
/// the file in the reason, empty for the deck's own files.
[[nodiscard]] std::optional<EngineNeed> file_engine_need(const Loads& l, const std::string& who,
                                                         std::optional<EngineNeed>& xe)
{
  // Each reason (shown after "a guess:") has a message for "it" and one
  // for a file's name, so that a translation has no English "it" in it.
  const bool own = who.empty();
  if (l.lua)
    //: Why LuaLaTeX was guessed for the deck: "it" is the deck.
    return EngineNeed{"lualatex", own ? std::string{QT_TRANSLATE_NOOP("Messages", "it runs Lua")}
                                      : std::format(QT_TRANSLATE_NOOP("Messages", "{} runs Lua"), who)};
  //: Why an engine was guessed: "it" is the deck, {} a package's name.
  auto loads_reason = [&](const std::string& p) {
    return own ? std::format(QT_TRANSLATE_NOOP("Messages", "it loads {}"), p)
               : std::format(QT_TRANSLATE_NOOP("Messages", "{} loads {}"), who, p);
  };
  for (const std::string& p : l.packages)
    if (std::ranges::contains(lua_packages, p))
      return EngineNeed{"lualatex", loads_reason(p)};
  if (!xe)
    for (const std::string& p : l.packages)
      if (std::ranges::contains(xe_packages, p))
      {
        xe = EngineNeed{"xelatex", loads_reason(p)};
        break;
      }
  if (!xe)
    for (const std::string& c : l.classes)
      if (std::ranges::contains(xe_classes, c))
      {
        //: Why XeLaTeX was guessed: "it" is the deck, {} a LaTeX class's name.
        xe = EngineNeed{"xelatex", own ? std::format(QT_TRANSLATE_NOOP("Messages", "it uses the class {}"), c)
                                       : std::format(QT_TRANSLATE_NOOP("Messages", "{} uses the class {}"), who, c)};
        break;
      }
  return std::nullopt;
}

/// The files a file loads that may be kept beside it, by name: its
/// packages, classes and themes.
[[nodiscard]] std::vector<std::string> local_files(const Loads& l)
{
  std::vector<std::string> local;
  for (const std::string& p : l.packages)
    local.push_back(p + ".sty");
  for (const std::string& c : l.classes)
    local.push_back(c + ".cls");
  std::ranges::copy(l.theme_files, std::back_inserter(local));
  return local;
}

} // namespace results_detail

} // namespace deck::beamer

export namespace deck::beamer
{

[[nodiscard]] std::optional<EngineNeed> engine_needed(const Deck& d, const Reader& read)
{
  using namespace results_detail;
  // A class given the `uplatex` option, the Japanese classes' way, is built
  // with upLaTeX.
  if (const auto root = d.files.find(d.root); root != d.files.end() && class_given_uplatex(root->second.bytes))
    //: Why upLaTeX was guessed: "its" is the deck's.
    return EngineNeed{"uplatex", QT_TRANSLATE_NOOP("Messages", "its class is given the uplatex option")};
  const std::filesystem::path folder = d.root.parent_path();
  std::optional<EngineNeed> xe;
  std::set<std::filesystem::path> seen;
  // A file, then what it loads from the deck's folder.
  auto scan = [&](this auto& self, std::string_view bytes, const std::string& who,
                  int depth) -> std::optional<EngineNeed> {
    const Loads l = loads(bytes);
    if (auto lua = file_engine_need(l, who, xe))
      return lua;
    if (depth >= 4)
      return std::nullopt;
    for (const std::string& name : local_files(l))
    {
      const std::filesystem::path path = (folder / name).lexically_normal();
      if (!seen.insert(path).second)
        continue;
      const std::optional<std::string> found = read(path);
      if (!found)
        continue;
      if (auto lua = self(*found, name, depth + 1))
        return lua;
    }
    return std::nullopt;
  };
  for (const auto& [path, file] : d.files)
    if (auto lua = scan(file.bytes, "", 0))
      return lua;
  return xe;
}

/// The fonts ctex names on macOS when the deck chooses none. Its `mac` set
/// is `macnew` where /System/Library/Fonts/PingFang.ttc exists, which macOS
/// 15 lacks, else `macold`, some of whose fonts macOS downloads on demand.
inline constexpr std::array ctex_macnew_fonts{std::string_view{"Songti SC"}, std::string_view{"Heiti SC"},
                                              std::string_view{"Kaiti SC"}, std::string_view{"PingFang SC"},
                                              std::string_view{"STFangsong"}};
inline constexpr std::array ctex_macold_fonts{std::string_view{"STSong"}, std::string_view{"STHeiti"},
                                              std::string_view{"STXihei"}, std::string_view{"STKaiti"},
                                              std::string_view{"STFangsong"}};

} // namespace deck::beamer

namespace deck::beamer
{

namespace results_detail
{

/// `name` added to `out`, trimmed, unless it is empty, a file's name, a
/// macro or already there.
void add_font(std::vector<std::string>& out, std::string name)
{
  while (!name.empty() && (name.back() == ' ' || name.back() == '\n' || name.back() == '\t'))
    name.pop_back();
  while (!name.empty() && (name.front() == ' ' || name.front() == '\n' || name.front() == '\t'))
    name.erase(name.begin());
  if (name.empty() || name.find_first_of("\\#{}") != std::string::npos)
    return;
  const std::string lower = detail::ascii_lower(name);
  for (const std::string_view ext : {".otf", ".ttf", ".ttc", ".pfb", ".dfont"})
    if (lower.ends_with(ext))
      return;
  if (!std::ranges::contains(out, name))
    out.push_back(std::move(name));
}

/// What comes before a font command's font name: a command being defined
/// (`\newfontfamily\x`), or a family's name (`\setCJKfamilyfont{zhkai}`).
enum class Before : std::uint8_t
{
  nothing,
  command,
  group
};

/// The fontspec and xeCJK commands that name a font. Not a local, because
/// MSVC copies a local constexpr array into each lambda that uses it, and a
/// Debug build then stops with "array iterators incompatible".
inline constexpr std::array<std::pair<std::string_view, Before>, 13> font_commands{{
  {"setmainfont", Before::nothing},
  {"setsansfont", Before::nothing},
  {"setmonofont", Before::nothing},
  {"setmathfont", Before::nothing},
  {"fontspec", Before::nothing},
  {"setCJKmainfont", Before::nothing},
  {"setCJKsansfont", Before::nothing},
  {"setCJKmonofont", Before::nothing},
  {"newfontfamily", Before::command},
  {"newfontface", Before::command},
  {"newCJKfontfamily", Before::command},
  {"setCJKfamilyfont", Before::group},
  {"setCJKmathfont", Before::nothing},
}};

/// A balanced group from `at`, which is at its opening `open`; its
/// inside, and `at` moved past it.
[[nodiscard]] std::optional<std::string> balanced_group(std::string_view s, std::size_t& at, char open, char close)
{
  if (at >= s.size() || s[at] != open)
    return std::nullopt;
  int level = 0;
  const std::size_t start = at + 1;
  for (; at < s.size(); ++at)
  {
    if (s[at] == open)
      ++level;
    if (s[at] == close && --level == 0)
    {
      ++at;
      return std::string{s.substr(start, at - 1 - start)};
    }
  }
  return std::nullopt;
}

/// The fonts `s` names in its font commands, added to `out`.
void fonts_named(std::string_view s, std::vector<std::string>& out)
{
  for (std::size_t at = s.find('\\'); at != std::string::npos; at = s.find('\\', at + 1))
  {
    std::size_t end = at + 1;
    while (end < s.size() && std::isalpha(static_cast<unsigned char>(s[end])) != 0)
      ++end;
    const std::string_view name{s.data() + at + 1, end - at - 1};
    const auto found = std::ranges::find(font_commands, name, &std::pair<std::string_view, Before>::first);
    if (found == font_commands.end())
      continue;
    std::size_t i = end;
    skip_spaces(s, i);
    if (found->second == Before::command)
    {
      if (i < s.size() && s[i] == '\\')
      {
        ++i;
        while (i < s.size() && std::isalpha(static_cast<unsigned char>(s[i])) != 0)
          ++i;
      }
      else if (!balanced_group(s, i, '{', '}'))
      {
        continue;
      }
    }
    else if (found->second == Before::group && !balanced_group(s, i, '{', '}'))
    {
      continue;
    }
    skip_spaces(s, i);
    if (i < s.size() && s[i] == '[')
      (void)balanced_group(s, i, '[', ']');
    skip_spaces(s, i);
    if (const auto font = balanced_group(s, i, '{', '}'))
      add_font(out, *font);
  }
}

/// The last ctex font set chosen in `s`, by `fontset=…` or \ctexset, put in
/// `fontset`.
void read_fontset(std::string_view s, std::optional<std::string>& fontset)
{
  for (std::size_t at = s.find("fontset"); at != std::string::npos; at = s.find("fontset", at + 1))
  {
    std::size_t i = at + 7;
    skip_spaces(s, i);
    if (i >= s.size() || s[i] != '=')
      continue;
    ++i;
    skip_spaces(s, i);
    std::size_t e = i;
    while (e < s.size() && (std::isalnum(static_cast<unsigned char>(s[e])) != 0 || s[e] == '-'))
      ++e;
    if (e > i)
      fontset = std::string{s.substr(i, e - i)};
  }
}

/// Whether a file loads ctex, or a ctex class.
[[nodiscard]] bool loads_ctex(const Loads& l)
{
  return std::ranges::contains(l.packages, std::string_view{"ctex"}) ||
         std::ranges::any_of(l.classes, [](const std::string& c) { return c.starts_with("ctex"); });
}

} // namespace results_detail

} // namespace deck::beamer

export namespace deck::beamer
{

/// The fonts a deck asks for by name, from its root file and the packages,
/// classes and themes beside it, which `read` gives by path from `folder`.
/// They come from fontspec and xeCJK commands and, with `mac`, from the Mac
/// font set ctex uses: `macnew` where `pingfang`, else `macold`. Each name
/// once, in order found; fonts named by file or macro are left out.
[[nodiscard]] std::vector<std::string> fonts_asked(std::string_view root_bytes, const std::filesystem::path& folder,
                                                   const Reader& read, bool mac, bool pingfang = true)
{
  using namespace results_detail;
  std::vector<std::string> out;
  bool ctex = false;
  std::optional<std::string> fontset;
  std::set<std::filesystem::path> seen;
  auto scan = [&](this auto& self, std::string_view bytes, int depth) -> void {
    const std::string s = uncommented(bytes);
    fonts_named(s, out);
    // ctex, and a font set chosen: `fontset=…` in its options or \ctexset.
    read_fontset(s, fontset);
    const Loads l = loads(bytes);
    if (loads_ctex(l))
      ctex = true;
    if (depth >= 4)
      return;
    for (const std::string& file : local_files(l))
    {
      const std::filesystem::path path = (folder / file).lexically_normal();
      if (!seen.insert(path).second)
        continue;
      if (const std::optional<std::string> bytes_there = read(path))
        self(*bytes_there, depth + 1);
    }
  };
  scan(root_bytes, 0);
  if (mac && ctex && (!fontset || fontset->starts_with("mac")))
  {
    const bool newer = fontset == "macnew" || (fontset != "macold" && pingfang);
    for (const std::string_view f : newer ? std::span{ctex_macnew_fonts} : std::span{ctex_macold_fonts})
      add_font(out, std::string{f});
  }
  return out;
}

/// The engine a deck's `latexmkrc` chooses, in lower case: `$pdf_mode = 5`
/// is XeLaTeX, `4` LuaLaTeX, and `1` whatever `$pdflatex` names.
[[nodiscard]] std::optional<std::string> latexmkrc_engine(std::string_view rc)
{
  std::string s;
  for (const auto part : std::views::split(rc, '\n'))
  {
    std::string_view l{part.begin(), part.end()};
    if (const std::size_t hash = l.find('#'); hash != std::string_view::npos)
      l = l.substr(0, hash);
    s += l;
    s += '\n';
  }
  auto value_of = [&](std::string_view name) -> std::optional<std::string_view> {
    std::optional<std::string_view> last;
    for (std::size_t at = s.find(name); at != std::string::npos; at = s.find(name, at + 1))
    {
      std::size_t i = at + name.size();
      if (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_'))
        continue;
      while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
        ++i;
      if (i >= s.size() || s[i] != '=')
        continue;
      ++i;
      while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\'' || s[i] == '"'))
        ++i;
      std::size_t e = i;
      while (e < s.size() && (std::isalnum(static_cast<unsigned char>(s[e])) || s[e] == '-'))
        ++e;
      if (e > i)
        last = std::string_view{s}.substr(i, e - i);
    }
    return last;
  };
  const auto mode = value_of("$pdf_mode");
  // DVI through dvipdfmx, with upLaTeX as the latex: the Japanese setup.
  if (mode == "3" && value_of("$latex") == "uplatex")
    return "uplatex";
  if (mode == "5")
    return "xelatex";
  if (mode == "4")
    return "lualatex";
  if (mode == "1" || !mode)
  {
    if (const auto named = value_of("$pdflatex"))
      for (const std::string_view e : {"xelatex", "lualatex", "pdflatex"})
        if (*named == e)
          return std::string{e};
    if (mode == "1")
      return "pdflatex";
  }
  return std::nullopt;
}

/// The engine a deck names in a `% !TEX program = …` line (also
/// `TS-program`), among the comment lines at the top of the file, before
/// anything else. Lower case, e.g. "xelatex".
[[nodiscard]] std::optional<std::string> program_comment(std::string_view bytes)
{
  for (const auto part : std::views::split(bytes, '\n'))
  {
    std::string_view l{part.begin(), part.end()};
    while (!l.empty() && (l.front() == ' ' || l.front() == '\t'))
      l.remove_prefix(1);
    while (!l.empty() && (l.back() == '\r' || l.back() == ' '))
      l.remove_suffix(1);
    if (l.empty())
      continue;
    if (!l.starts_with('%'))
      break;
    const std::string low = detail::ascii_lower(l);
    std::string_view rest{low};
    rest.remove_prefix(1);
    while (rest.starts_with(' '))
      rest.remove_prefix(1);
    if (!rest.starts_with("!tex "))
      continue;
    rest.remove_prefix(5);
    while (rest.starts_with(' '))
      rest.remove_prefix(1);
    if (rest.starts_with("ts-"))
      rest.remove_prefix(3);
    if (!rest.starts_with("program"))
      continue;
    rest.remove_prefix(7);
    while (rest.starts_with(' '))
      rest.remove_prefix(1);
    if (!rest.starts_with('='))
      continue;
    rest.remove_prefix(1);
    while (rest.starts_with(' '))
      rest.remove_prefix(1);
    if (rest.empty())
      continue;
    return std::string{rest};
  }
  return std::nullopt;
}

/// The character a build stopped on because pdfLaTeX's fonts cannot set
/// it, from LaTeX's "Unicode character Н (U+041D)". The first, as TeX stops
/// there.
[[nodiscard]] std::optional<char32_t> unset_character(std::string_view log)
{
  static constexpr std::string_view marker = "LaTeX Error: Unicode character ";
  const std::size_t at = log.find(marker);
  if (at == std::string_view::npos)
    return std::nullopt;
  const std::size_t open = log.find("(U+", at + marker.size());
  if (open == std::string_view::npos || open > at + marker.size() + 8)
    return std::nullopt;
  std::uint32_t code = 0;
  const char* first = log.data() + open + 3;
  const char* last = log.data() + std::min(log.size(), open + 3 + 8);
  const auto [end, ec] = std::from_chars(first, last, code, 16);
  if (ec != std::errc{} || end == first || end == last || *end != ')' || code == 0 || code > 0x10FFFF)
    return std::nullopt;
  return static_cast<char32_t>(code);
}

/// The writing systems a deck's text is offered a fix for, by what pdfLaTeX
/// can do for each.
enum class Script : std::uint8_t
{
  /// pdfLaTeX sets it with the T2A encoding.
  cyrillic,
  /// pdfLaTeX sets it with the T5 encoding.
  vietnamese,
  /// Chinese characters: XeLaTeX with ctex; in a deck with kana,
  /// Japanese (`has_kana`).
  han,
  /// Japanese kana: LuaLaTeX with LuaTeX-ja.
  kana,
  /// Korean Hangul: ko.TeX under any engine, with its own fonts.
  hangul,
  /// Written right to left, such as Hebrew or Arabic. A font alone sets it
  /// backwards; no fix is offered yet.
  right_to_left,
  /// Anything else outside pdfLaTeX's fonts: XeLaTeX with a font that has
  /// it.
  other,
};

/// The writing system of `c`, as far as the fixes offered go.
[[nodiscard]] constexpr Script script_of(char32_t c)
{
  if ((c >= 0x0400 && c <= 0x052F) || (c >= 0x1C80 && c <= 0x1C8F) || (c >= 0x2DE0 && c <= 0x2DFF) ||
      (c >= 0xA640 && c <= 0xA69F))
    return Script::cyrillic;
  // Vietnamese: its letters with two marks (Latin Extended Additional) and
  // ơ, ư, đ.
  if ((c >= 0x1EA0 && c <= 0x1EF9) || c == 0x01A0 || c == 0x01A1 || c == 0x01AF || c == 0x01B0 || c == 0x0110 ||
      c == 0x0111)
    return Script::vietnamese;
  if ((c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0x20000 && c <= 0x2A6DF) ||
      (c >= 0xF900 && c <= 0xFAFF) || (c >= 0x3000 && c <= 0x303F) || (c >= 0xFF00 && c <= 0xFFEF))
    return Script::han;
  if ((c >= 0x3040 && c <= 0x30FF) || (c >= 0x31F0 && c <= 0x31FF) || (c >= 0xFF66 && c <= 0xFF9F))
    return Script::kana;
  // Syllables, the jamo and their compatibility forms.
  if ((c >= 0xAC00 && c <= 0xD7AF) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F) ||
      (c >= 0xA960 && c <= 0xA97F) || (c >= 0xD7B0 && c <= 0xD7FF))
    return Script::hangul;
  if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF))
    return Script::right_to_left;
  return Script::other;
}

/// Whether `bytes` hold Japanese kana anywhere: the mark of Japanese text,
/// whose kanji are in the same block as Chinese characters.
[[nodiscard]] bool has_kana(std::string_view bytes)
{
  // Kana are U+3040 to U+30FF: in UTF-8, E3 81 80 to E3 83 BF.
  for (std::size_t at = bytes.find('\xE3'); at != std::string_view::npos && at + 2 < bytes.size();
       at = bytes.find('\xE3', at + 1))
  {
    const auto second = static_cast<unsigned char>(bytes[at + 1]);
    if (second >= 0x81 && second <= 0x83)
      return true;
  }
  return false;
}

/// A font a deck asks for, by name, that is not installed: fontspec's
/// `The font "STHeiti" cannot be found`. The first.
[[nodiscard]] std::optional<std::string> font_not_found(std::string_view log)
{
  static constexpr std::string_view before = "The font \"";
  static constexpr std::string_view after = "\" cannot be found";
  const std::size_t at = log.find(before);
  if (at == std::string_view::npos)
    return std::nullopt;
  const std::size_t from = at + before.size();
  const std::size_t to = log.find(after, from);
  if (to == std::string_view::npos || to - from > 200)
    return std::nullopt;
  return std::string{log.substr(from, to - from)};
}

/// The fonts ctex names on Windows when the deck chooses none, by family
/// and by file. SimHei, KaiTi and FangSong come only with the optional
/// "Chinese (Simplified) Supplemental Fonts", so English Windows lacks them.
inline constexpr std::array ctex_windows_fonts{
  std::string_view{"simsun"}, std::string_view{"simhei"},          std::string_view{"kaiti"},
  std::string_view{"simkai"}, std::string_view{"fangsong"},        std::string_view{"simfang"},
  std::string_view{"msyh"},   std::string_view{"microsoft yahei"}, std::string_view{"msyhbd"},
  std::string_view{"lisu"},   std::string_view{"simli"},           std::string_view{"youyuan"},
  std::string_view{"simyou"}};

/// Whether `font`, as fontspec names one it cannot find, is one of ctex's
/// Windows fonts; letters' case aside.
[[nodiscard]] bool ctex_windows_font(std::string_view font)
{
  std::string lower{font};
  for (char& c : lower)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return std::ranges::contains(ctex_windows_fonts, std::string_view{lower});
}

/// The TeX Live file of a ctex Fandol font that fontspec could not find by
/// name, such as `FandolSong-Regular`. `tlmgr install ctex` does not bring
/// the fandol package. Nothing for any other font.
[[nodiscard]] std::optional<std::string> tex_live_font_file(std::string_view font)
{
  if (!font.starts_with("Fandol") || font.find_first_of(" /\\.") != std::string_view::npos)
    return std::nullopt;
  return std::string{font} + ".otf";
}

/// Where a message points once it is placed in the deck.
struct Placed
{
  /// The original of the file the message names, or empty when it names
  /// no file of the deck's folder (a package, say).
  std::filesystem::path file;
  std::size_t line{0};
  /// The frame the message belongs to, from 1 in presentation order: the
  /// frame around its line in the deck's folder, else the frame whose pages
  /// hold its page.
  std::optional<std::size_t> frame;
};

/// The source line of line `n` (1-based) of the `.vrb` file Beamer writes
/// for a fragile frame, which holds the frame's body while it is typeset.
///
/// Beamer writes the body from where the frame's arguments end: the rest
/// of that line, if anything but spaces follows them, then each following
/// line. A title or subtitle given as an argument comes first, as one
/// `\frametitle{…}` line.
[[nodiscard]] std::size_t vrb_line(const FrameView& v, std::string_view bytes, std::size_t n)
{
  std::size_t at = v.body.begin;
  while (at < bytes.size() && (bytes[at] == ' ' || bytes[at] == '\t'))
    ++at;
  const bool rest_empty = at >= bytes.size() || bytes[at] == '\n' || bytes[at] == '\r';
  const std::size_t header_end = line_of(bytes, v.body.begin);
  const std::size_t first = rest_empty ? header_end + 1 : header_end;
  const bool title_line = v.title_form == TitleForm::argument || v.subtitle_form == TitleForm::argument;
  if (title_line && n == 1)
    return header_end; // the title arguments end on the header's last line
  return first + (n - 1) - (title_line ? 1 : 0);
}

/// Place a message in the deck.
///
/// `to_source` turns a file name from the log into a path, or nothing. A
/// line of the `.vrb` file becomes a line of the fragile frame it was
/// written for (`vrb_line`); the frame is the one whose pages hold the
/// message's page, counted the same way by TeX and the reader.
[[nodiscard]] Placed place(const Message& m, std::span<const FramePages> nav, const Outline& o,
                           const std::function<std::optional<std::filesystem::path>(std::string_view)>& to_source)
{
  Placed out;
  for (std::size_t i = 0; i < nav.size(); ++i)
    if (nav[i].first <= m.page && m.page <= nav[i].last)
      out.frame = i + 1;

  if (m.file.ends_with(".vrb"))
  {
    if (!out.frame)
      return out;
    std::size_t n = 0;
    for (const OutlineEntry& e : o.entries)
    {
      if (e.kind != OutlineKind::frame || ++n != *out.frame)
        continue;
      // Only if the reader and TeX agree on how many frames there are.
      if (o.frames != nav.size() || e.file == nullptr)
        return out;
      out.file = *e.file;
      out.line = vrb_line(e.view, e.bytes, m.line);
      return out;
    }
    return out;
  }
  if (m.file.empty())
    return out;
  auto p = to_source(m.file);
  if (!p)
    return out;
  out.file = std::move(*p);
  out.line = m.line;

  // A line in the deck's folder: its frame is the one around that line,
  // or none (a preamble, say), whatever the page. The reader's frames are
  // numbered as TeX's only when both count the same number.
  out.frame.reset();
  std::size_t n = 0;
  for (const OutlineEntry& e : o.entries)
  {
    if (e.kind != OutlineKind::frame)
      continue;
    ++n;
    if (e.file == nullptr || *e.file != out.file)
      continue;
    const auto lines = std::ranges::count(text(e.span, e.bytes), '\n');
    const std::size_t last = e.line + static_cast<std::size_t>(lines);
    if (out.line < e.line || out.line > last)
      continue;
    if (nav.empty() || o.frames == nav.size())
      out.frame = n;
    break;
  }
  return out;
}

/// A message placed in the deck, with its repeats folded in.
struct Report
{
  Message message;
  Placed at;
  /// How many times it came, at the same place. A normal frame is typeset
  /// once per slide, so its errors repeat.
  int count{1};
};

/// Every message of `log`, placed; a message that repeats at the same
/// place, in the same frame, is listed once with its count.
[[nodiscard]] std::vector<Report>
report(const Log& log, std::span<const FramePages> nav, const Outline& o,
       const std::function<std::optional<std::filesystem::path>(std::string_view)>& to_source)
{
  std::vector<Report> out;
  for (const Message& m : log.messages)
  {
    Placed at = place(m, nav, o, to_source);
    const auto same = std::ranges::find_if(out, [&](const Report& r) {
      return r.message.severity == m.severity && r.message.text == m.text && r.at.frame == at.frame &&
             (at.file.empty() ? r.at.file.empty() && r.message.file == m.file && r.message.line == m.line
                              : r.at.file == at.file && r.at.line == at.line);
    });
    if (same != out.end())
    {
      ++same->count;
      continue;
    }
    out.push_back({m, std::move(at), 1});
  }
  return out;
}

} // namespace deck::beamer
