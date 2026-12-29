// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine without TeX: running programs, saving, the copy a build runs
// in, and finding programs.
//
// Usage: deck_engine_tests
//        deck_engine_tests <path to deck_child.exe>      (Windows)
//
// Windows has no /bin/sh, so deck_child stands in for it and the fake TeX
// is built from tests/support/faketex.cpp. On Windows, process_tests
// covers running a program.

import std;
import deck.core;
import deck.engine;
import deck.test;

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using deck::engine::Command;
using deck::engine::Outcome;
using deck::test::check;

namespace
{

/// A fresh folder for one test program run, removed at the end.
struct Scratch
{
  fs::path dir;
  Scratch()
  {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    dir = fs::temp_directory_path() / std::format("deck-engine-tests-{}", stamp);
    fs::create_directories(dir);
  }
  ~Scratch()
  {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  Scratch(const Scratch&) = delete;
  Scratch& operator=(const Scratch&) = delete;
};

void put(const fs::path& p, std::string_view bytes)
{
  fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

/// deck_child, on Windows.
fs::path child;

/// A program that sleeps for `wait`, then prints `word` and a newline
/// (nothing, if `word` is empty).
[[nodiscard]] Command after(std::chrono::milliseconds wait, std::string_view word)
{
  Command c;
#if defined(_WIN32)
  c.program = child;
  c.args = {"after", std::to_string(wait.count())};
  if (!word.empty())
    c.args.emplace_back(word);
#else
  c.program = "/bin/sh";
  const std::string then = word.empty() ? std::string{} : std::format("; echo {}", word);
  c.args = {"-c", std::format("sleep {:.1f}{}", static_cast<double>(wait.count()) / 1000.0, then)};
#endif
  c.limit = 10s;
  return c;
}

/// A program that prints each of `pieces` as given, `gap` apart.
[[nodiscard]] Command printing(std::chrono::milliseconds gap, std::initializer_list<std::string_view> pieces)
{
  Command c;
#if defined(_WIN32)
  c.program = child;
  c.args = {"pieces", std::to_string(gap.count())};
  for (const std::string_view piece : pieces)
    c.args.emplace_back(piece);
#else
  std::string script;
  for (const std::string_view piece : pieces)
  {
    if (!script.empty())
      script += std::format("; sleep {:.1f}; ", static_cast<double>(gap.count()) / 1000.0);
    script += std::format("printf {}", piece);
  }
  c.program = "/bin/sh";
  c.args = {"-c", std::move(script)};
#endif
  return c;
}

#if !defined(_WIN32)
Outcome sh(std::string script, std::chrono::milliseconds limit = 10s, std::stop_token stop = {})
{
  Command c;
  c.program = "/bin/sh";
  c.args = {"-c", std::move(script)};
  c.limit = limit;
  return deck::engine::run(c, std::move(stop));
}

void test_process(const fs::path& scratch)
{
  const Outcome a = sh("echo out; echo err >&2; exit 3");
  check(a.exit_code == 3 && a.output == "out\nerr\n" && a.error.empty() && !a.timed_out,
        "exit code, both streams in order");
  check(!a.succeeded(), "a nonzero exit is not success");

  Command env;
  env.program = "/bin/sh";
  env.args = {"-c", "echo \"$DECK_X\"; pwd -P"};
  env.env = {{"DECK_X", "set here"}};
  env.cwd = scratch;
  const Outcome b = deck::engine::run(env);
  check(b.succeeded() && b.output == std::format("set here\n{}\n", fs::canonical(scratch).string()),
        "environment and working folder");

  const Outcome c = sh("cat");
  check(c.succeeded() && c.output.empty(), "standard input is empty");

  const Outcome d = sh("echo started; sleep 30", 300ms);
  check(d.timed_out && !d.exit_code && d.output == "started\n" && d.elapsed < 5s,
        std::format("the time limit ends it ({} ms)", d.elapsed.count()));

  // A child that leaves a grandchild holding the output open: the whole
  // group goes at the limit, or reading would wait for the grandchild.
  const Outcome e = sh("sleep 30 & echo $!; sleep 30", 300ms);
  check(e.timed_out && e.elapsed < 5s, std::format("the group ends at the limit ({} ms)", e.elapsed.count()));
  // …and the grandchild is gone, not left running.
  const std::string grandchild{std::string_view{e.output}.substr(0, e.output.find('\n'))};
  bool gone = false;
  for (int i = 0; i < 40 && !gone && !grandchild.empty(); ++i)
  {
    // Ended but not yet reaped counts: in a container nothing may reap it.
    gone = sh(std::format("kill -0 {0} 2>/dev/null && ! grep -qs '^State:[[:space:]]*Z' /proc/{0}/status", grandchild))
             .exit_code != 0;
    if (!gone)
      std::this_thread::sleep_for(50ms);
  }
  check(gone, std::format("the grandchild ({}) was ended too", grandchild));

  std::stop_source stop;
  std::jthread stopper{[&] {
    std::this_thread::sleep_for(200ms);
    stop.request_stop();
  }};
  const Outcome f = sh("sleep 30", 10s, stop.get_token());
  check(f.stopped && !f.exit_code && f.elapsed < 5s,
        std::format("a stop from another thread ends it ({} ms)", f.elapsed.count()));

  // The idle limit: a child that neither prints nor works is ended, as
  // TeX waiting on macOS's font download dialog is.
  auto idle_sh = [](std::string script, std::chrono::milliseconds limit) {
    Command cmd;
    cmd.program = "/bin/sh";
    cmd.args = {"-c", std::move(script)};
    cmd.limit = limit;
    cmd.idle_limit = 1s;
    return deck::engine::run(cmd);
  };
  const Outcome waiting = idle_sh("echo asked; sleep 30", 20s);
  check(waiting.idle && !waiting.timed_out && !waiting.exit_code && waiting.output == "asked\n" &&
          waiting.elapsed >= 1s && waiting.elapsed < 4s,
        std::format("waiting on nothing: ended as idle ({} ms)", waiting.elapsed.count()));
  const Outcome working = idle_sh("while :; do :; done", 2500ms);
  check(working.timed_out && !working.idle,
        std::format("working without printing is not idle ({} ms)", working.elapsed.count()));
  const Outcome printing = idle_sh("i=0; while [ $i -lt 8 ]; do echo $i; sleep 0.3; i=$((i+1)); done", 20s);
  check(printing.succeeded() && !printing.idle,
        std::format("printing now and then is not idle ({} ms)", printing.elapsed.count()));
  // A program showing a window to the user, such as macOS's font offer,
  // isn't idle while the window is up.
  {
    Command cmd;
    cmd.program = "/bin/sh";
    cmd.args = {"-c", "sleep 30"};
    cmd.limit = 20s;
    cmd.idle_limit = 1s;
    const auto started = std::chrono::steady_clock::now();
    cmd.waiting_on_person = [started] { return std::chrono::steady_clock::now() - started < 2500ms; };
    const Outcome asked = deck::engine::run(cmd);
    check(asked.idle && asked.elapsed >= 2400ms && asked.elapsed < 8s,
          std::format("a window waiting on the person holds off the idle limit ({} ms)", asked.elapsed.count()));
  }
#if !defined(_WIN32)
  // A program killed by a signal we didn't send keeps that signal.
  const Outcome killed = sh("kill -SEGV $$");
  check(killed.signal == 11 && !killed.exit_code && !killed.succeeded() && !killed.idle,
        std::format("ended by a signal: {}", killed.signal.value_or(-1)));
#endif

  std::stop_source early;
  early.request_stop();
  const Outcome g = sh("sleep 30", 10s, early.get_token());
  check(g.stopped && g.elapsed < 5s, "already stopped: ends at once");

  const std::string line = "0123456789abcdefghijklmnopqrstuvwxyz";
  const Outcome h = sh(std::format("i=0; while [ $i -lt 20000 ]; do echo {}; i=$((i+1)); done", line));
  check(h.succeeded() && h.output.size() == 20000u * (line.size() + 1),
        std::format("much output, all of it ({} bytes)", h.output.size()));

  Command capped;
  capped.program = "/bin/sh";
  capped.args = {"-c", "yes | head -c 100000"};
  capped.max_output = 1000;
  const Outcome i = deck::engine::run(capped);
  check(i.succeeded() && i.output.size() == 1000, "output beyond the cap is dropped");

  Command missing;
  missing.program = scratch / "no-such-program";
  const Outcome j = deck::engine::run(missing);
  check(!j.error.empty() && !j.exit_code, "a missing program is an error");
}
#endif

void test_save(const fs::path& scratch)
{
  const fs::path f = scratch / "save" / "deck.tex";
  put(f, "one\r\ntwo\n");
  fs::permissions(f, fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read);
  const auto before = fs::last_write_time(f);

  auto same = deck::engine::save(f, "one\r\ntwo\n", "one\r\ntwo\n");
  check(same.has_value() && fs::last_write_time(f) == before, "saving unchanged bytes writes nothing");

  auto saved = deck::engine::save(f, "one\r\ntwo\n", "one\r\n2\n");
  check(saved.has_value() && deck::test::read_file(f) == "one\r\n2\n", "save writes the bytes as given");
#if !defined(_WIN32)
  check((fs::status(f).permissions() & fs::perms::all) ==
          (fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read),
        "permissions kept");
#endif
  check(!fs::exists(fs::path{f} += ".deck-new"), "no temporary file left");

  put(f, "changed elsewhere\n");
  auto refused = deck::engine::save(f, "one\r\n2\n", "mine\n");
  check(!refused && refused.error().reason == deck::engine::SaveRefused::Reason::changed_outside &&
          deck::test::read_file(f) == "changed elsewhere\n",
        "an outside change is not overwritten");

  const fs::path target = scratch / "save" / "real.tex";
  const fs::path link = scratch / "save" / "link.tex";
  put(target, "a\n");
  // Windows lets only an administrator, or Developer Mode, make a link:
  // without either, the link's check is skipped.
  std::error_code link_error;
  fs::create_symlink(target, link, link_error);
  if (link_error)
  {
    std::println("skipped: saving through a link ({})", link_error.message());
    put(target, "b\n");
  }
  else
  {
    auto through = deck::engine::save(link, "a\n", "b\n");
    check(through.has_value() && fs::is_symlink(link) && deck::test::read_file(target) == "b\n",
          "a link is written through and stays a link");
  }

  const std::map<fs::path, std::string> read{
    {f, "changed elsewhere\n"}, {target, "b\n"}, {scratch / "save" / "gone.tex", ""}};
  put(target, "c\n");
  const auto changed = deck::engine::changed_on_disk(read);
  check(changed == std::vector<fs::path>{scratch / "save" / "gone.tex", target}, "changed and missing files are found");

  check(!deck::engine::save(scratch / "save" / "absent.tex", "", "x"), "a missing file is not saved");
}

void test_shadow(const fs::path& scratch)
{
  const fs::path src = scratch / "deck";
  put(src / "all" / "all.tex", "root");
  put(src / "frame2" / "frame-2.tex", "frame two");
  put(src / "img.png", "PNG");
  put(src / ".git" / "HEAD", "ref");
  put(src / "build" / "copy" / "junk", "not mirrored");
  const deck::engine::Shadow s{src, src / "build" / "copy"};
  // Windows lets only an administrator, or Developer Mode, make a link.
  // Without either the copy holds hard links, and the checks of linked
  // folders are skipped.
  std::error_code link_error;
  fs::create_symlink(src / "img.png", scratch / "link-probe", link_error);
  const bool linked = !link_error;
  if (linked)
    fs::remove(scratch / "link-probe");
  auto shows = [&](const fs::path& in_copy, const fs::path& original) {
    std::error_code ec;
    return linked ? fs::is_symlink(in_copy) : fs::equivalent(in_copy, original, ec) && !ec;
  };

  auto first = deck::engine::sync_shadow(s, {});
  check(first.has_value() && first->files == 3,
        std::format("three files mirrored: {}", first ? std::to_string(first->files) : first.error()));
  check(shows(s.dir / "all" / "all.tex", src / "all" / "all.tex") &&
          deck::test::read_file(s.dir / "frame2" / "frame-2.tex") == "frame two",
        "unedited files are links");
  check(!fs::exists(s.dir / ".git") && !fs::exists(s.dir / "build" / "copy") && !fs::exists(s.dir / "junk"),
        "hidden folders and the copy itself are not mirrored; strays go");

  auto again = deck::engine::sync_shadow(s, {});
  check(again.has_value() && again->changed == 0, "a second sync changes nothing");

  const deck::Files edited{{src / "frame2" / "frame-2.tex", "edited"}, {src / "frame3" / "frame-3.tex", "new file"}};
  auto with_edit = deck::engine::sync_shadow(s, edited);
  check(with_edit.has_value(), "sync with edits");
  check(!shows(s.dir / "frame2" / "frame-2.tex", src / "frame2" / "frame-2.tex") &&
          deck::test::read_file(s.dir / "frame2" / "frame-2.tex") == "edited" &&
          deck::test::read_file(src / "frame2" / "frame-2.tex") == "frame two",
        "an edited file is a real file in the copy; the original is untouched");
  check(deck::test::read_file(s.dir / "frame3" / "frame-3.tex") == "new file", "an edited file not on disk yet");

  fs::remove(src / "img.png");
  auto after_save = deck::engine::sync_shadow(s, {});
  check(after_save.has_value() && shows(s.dir / "frame2" / "frame-2.tex", src / "frame2" / "frame-2.tex") &&
          !fs::exists(s.dir / "frame3") && !fs::exists(s.dir / "img.png"),
        "without edits, links again; removed files leave the copy");

  // A hard link in the copy must not let an edit reach the original.
  fs::remove(s.dir / "all" / "all.tex");
  fs::create_hard_link(src / "all" / "all.tex", s.dir / "all" / "all.tex");
  auto hard = deck::engine::sync_shadow(s, {{src / "all" / "all.tex", "root"}});
  check(hard.has_value() && fs::hard_link_count(src / "all" / "all.tex") == 1,
        "an edit replaces a hard link rather than writing through it");

  check(!deck::engine::sync_shadow(s, {{scratch / "elsewhere.tex", "x"}}),
        "an edited file outside the folder is refused");
  check(!deck::engine::sync_shadow(s, {}, 1), "too many files is refused");

  check(deck::engine::in_shadow(s, src / "frame2" / "frame-2.tex") == s.dir / "frame2" / "frame-2.tex", "in_shadow");
  check(deck::engine::to_source(s, s.dir / "all" / ".." / "frame2" / "frame-2.tex") == src / "frame2" / "frame-2.tex",
        "to_source, through ..");
  check(!deck::engine::to_source(s, scratch / "other.tex"), "to_source outside");

  const std::array files{src / "all" / "all.tex", src / "frame2" / "f.tex"};
  check(deck::engine::common_folder(files) == src, "common folder");

  // Links in the deck's folder: a linked folder is mirrored as a link,
  // not walked; a folder where the copy had a file takes its place.
  if (!linked)
  {
    std::println("skipped: links in the deck's folder ({})", link_error.message());
  }
  else
  {
    put(scratch / "shared" / "logo.png", "PNG");
    fs::create_directory_symlink(scratch / "shared", src / "pictures");
    fs::create_symlink(src / "all" / "all.tex", src / "alias.tex");
    put(s.dir / "later", "a file in the copy");
    put(src / "later" / "inside.tex", "now a folder");
    auto links = deck::engine::sync_shadow(s, {});
    check(links.has_value(), std::format("sync with links: {}", links ? "ok" : links.error()));
    check(fs::is_symlink(s.dir / "pictures") && fs::read_symlink(s.dir / "pictures") == src / "pictures" &&
            deck::test::read_file(s.dir / "pictures" / "logo.png") == "PNG",
          "a linked folder is a link in the copy");
    check(fs::is_directory(fs::symlink_status(s.dir / "later")) &&
            deck::test::read_file(s.dir / "later" / "inside.tex") == "now a folder",
          "a folder replaces a file of the same name in the copy");
    auto links_again = deck::engine::sync_shadow(s, {});
    check(links_again && links_again->changed == 0, "links already in place: nothing changes");

    const auto print = deck::engine::folder_fingerprint(s, {});
    check(print.has_value(), "a fingerprint of a folder with a linked folder");
    check(!deck::engine::folder_fingerprint(s, {}, 1), "a fingerprint of too many files is refused");
    fs::remove(src / "pictures");
    put(scratch / "shared" / "logo.png", "changed");
    const auto print_after = deck::engine::folder_fingerprint(s, {});
    check(print && print_after && *print != *print_after, "the link gone: the fingerprint changes");
  }

  const deck::engine::Shadow missing{scratch / "no such deck", scratch / "no such copy"};
  check(!deck::engine::sync_shadow(missing, {}), "a deck folder that is not there");
  check(!deck::engine::folder_fingerprint(missing, {}), "a fingerprint of a folder not there");
}

void test_tools(const fs::path& scratch)
{
  const fs::path bin = deck::test::fake_tex(scratch / "bin", "#!/bin/sh\n");
  const fs::path program = deck::engine::detail::program_file(bin, "pdflatex");
#if !defined(_WIN32)
  put(bin / "notrunnable", "");
  fs::permissions(bin / "notrunnable", fs::perms::owner_read | fs::perms::owner_write);
#endif

  deck::engine::ToolSearch chosen;
  chosen.chosen = {scratch / "missing", bin};
  chosen.search_path = "";
  chosen.install_folders = false;
  const auto a = deck::engine::find_program("pdflatex", chosen);
  check(a && a->program == program && a->where == deck::engine::FoundIn::chosen, "found in a chosen folder");

  deck::engine::ToolSearch path;
#if defined(_WIN32)
  path.search_path = std::format("C:\\nonexistent;;{}", bin.string());
#else
  path.search_path = std::format("/nonexistent::{}", bin.string());
#endif
  path.install_folders = false;
  const auto b = deck::engine::find_program("pdflatex", path);
  check(b && b->where == deck::engine::FoundIn::search_path, "found on the path");
#if !defined(_WIN32)
  check(!deck::engine::find_program("notrunnable", path), "not runnable: not found");
#endif
  check(!deck::engine::find_program("absent", path), "absent: not found");
}

/// Programs as tasks on one loop: the loop's thread is not held by any of
/// them, so they run at the same time, and a stop from another thread
/// reaches the one it was started with.
void test_loop()
{
  using deck::engine::Loop;
  using deck::engine::Task;
  auto keep = [](Command c, Outcome& into) -> Task<void> { into = co_await deck::engine::run_task(std::move(c)); };

  {
    Loop loop;
    Outcome a;
    Outcome b;
    const auto start = std::chrono::steady_clock::now();
    loop.start(keep(after(600ms, "a"), a));
    loop.start(keep(after(600ms, "b"), b));
    loop.run();
    const auto took = std::chrono::steady_clock::now() - start;
    check(a.succeeded() && a.output == "a\n" && b.succeeded() && b.output == "b\n",
          "two programs on one loop, each with its own output");
    check(took < 1100ms, std::format("…run at the same time ({} ms)",
                                     std::chrono::duration_cast<std::chrono::milliseconds>(took).count()));
  }

  {
    Loop loop;
    std::stop_source stop;
    Outcome stopped;
    Outcome other;
    loop.start(keep(after(30s, ""), stopped), stop.get_token());
    loop.start(keep(after(500ms, "done"), other));
    std::jthread stopper{[&] {
      std::this_thread::sleep_for(200ms);
      stop.request_stop();
    }};
    const auto start = std::chrono::steady_clock::now();
    loop.run();
    const auto took = std::chrono::steady_clock::now() - start;
    check(stopped.stopped && !stopped.exit_code, "a stop from another thread ends its task's program");
    check(other.succeeded() && other.output == "done\n", "…and not the other task's");
    check(took < 3s,
          std::format("…promptly ({} ms)", std::chrono::duration_cast<std::chrono::milliseconds>(took).count()));
  }

  {
    // A wake from another thread, one before the wait kept, and a
    // deadline that passes with none.
    Loop loop;
    deck::engine::Waker waker;
    std::vector<bool> woken;
    auto waits = [&]() -> Task<void> {
      woken.push_back(co_await waker.wait());
      woken.push_back(co_await waker.wait());
      woken.push_back(co_await waker.wait(std::chrono::steady_clock::now() + 100ms));
    };
    waker.wake();
    loop.start(waits());
    std::jthread other{[&] {
      std::this_thread::sleep_for(100ms);
      waker.wake();
    }};
    loop.run();
    check(woken == std::vector<bool>{true, true, false},
          "a waker: woken before the wait, from another thread, and not by the deadline");
  }

  {
    // A stopped wait ends without a wake.
    Loop loop;
    deck::engine::Waker waker;
    std::stop_source stop;
    std::optional<bool> woken;
    auto waits = [&]() -> Task<void> { woken = co_await waker.wait(); };
    loop.start(waits(), stop.get_token());
    std::jthread stopper{[&] {
      std::this_thread::sleep_for(100ms);
      stop.request_stop();
    }};
    loop.run();
    check(woken == false, "a stopped wait ends, not woken");
  }
}

} // namespace

/// Output handed over as it comes, TeX's page marks counted from it, and a
/// build's progress, with a shell script standing in for TeX.
void test_progress(const fs::path& scratch)
{
  // Each piece is handed over as it is read, before the program ends.
  Command slow = printing(1s, {"first", "second"});
  std::vector<std::pair<std::string, std::chrono::steady_clock::time_point>> pieces;
  slow.on_output = [&](std::string_view piece) { pieces.emplace_back(piece, std::chrono::steady_clock::now()); };
  const auto started = std::chrono::steady_clock::now();
  const Outcome o = deck::engine::run(slow);
  const auto ended = std::chrono::steady_clock::now();
  std::string joined;
  for (const auto& [piece, at] : pieces)
    joined += piece;
  check(o.succeeded() && o.output == "firstsecond" && joined == o.output, "every piece is handed over");
  check(pieces.size() >= 2 && pieces.front().first == "first" && pieces.front().second - started < 900ms &&
          ended - pieces.front().second > 500ms,
        "the first piece comes before the program ends");

  using deck::engine::detail::PageMarks;
  PageMarks marks;
  int grew = 0;
  for (const std::string_view piece : {"This is pdfTeX\n(./talk.tex [1", "{/usr/pdftex.map}] [", "2] [3]", "\n[4"})
    if (marks.feed(piece))
      ++grew;
  check(marks.pages() == 3 && grew == 2, std::format("a mark split across pieces, and the last one waits for "
                                                     "what follows it: {} pages",
                                                     marks.pages()));
  marks.feed("]");
  check(marks.pages() == 4, "then counts");
  PageMarks others;
  others.feed("see [5] and x[1] and [2a] (section [1]) ");
  check(others.pages() == 1, std::format("only the next page, after a space, ] or ): {}", others.pages()));
  PageMarks start;
  start.feed("[1]");
  check(start.pages() == 1, "a mark at the very start");

  // A build: each run from page 0, each page, then the next run.
  const fs::path bin =
    deck::test::fake_tex(scratch / "progress-bin",
                         "#!/bin/sh\nprintf '(talk.tex [1] '; sleep 0.2; printf '[2] '; sleep 0.2; printf '[3]\\n'\n");
  const fs::path tex = deck::engine::detail::program_file(bin, "pdflatex");
  fs::create_directories(scratch / "progress-deck");
  {
    std::ofstream out{scratch / "progress-deck" / "talk.tex", std::ios::binary};
    out << "PAGES\n"; // what the Windows fake TeX prints pages for
  }
  deck::engine::BuildJob job;
  job.program = tex;
  job.root = scratch / "progress-deck" / "talk.tex";
  job.out = scratch / "progress-out";
  job.max_runs = 2;
  std::vector<deck::engine::BuildProgress> said;
  job.progress = [&](const deck::engine::BuildProgress& p) { said.push_back(p); };
  const deck::engine::BuildRun run = deck::engine::build(job);
  std::string seen;
  for (const auto& p : said)
    seen += std::format("{}:{} ", p.run, p.pages);
  // The script writes no auxiliary files: nothing changes, one run.
  check(run.runs.size() == 1 && seen == "1:0 1:1 1:2 1:3 ", std::format("each page of the run, in order: {}", seen));

#if !defined(_WIN32)
  // A run killed by a stray signal, as XeTeX can be right after macOS
  // downloads a font, is run once more. A second such end fails the build.
  const fs::path crashing = bin / "crashtex";
  const fs::path marker = scratch / "progress-crashed";
  {
    std::ofstream out{crashing, std::ios::binary};
    out << "#!/bin/sh\nif [ ! -e '" << marker.string() << "' ]; then : > '" << marker.string()
        << "'; kill -SEGV $$; fi\necho done\n";
  }
  fs::permissions(crashing, fs::perms::owner_all);
  job.program = crashing;
  job.progress = nullptr;
  const deck::engine::BuildRun again = deck::engine::build(job);
  check(again.succeeded() && again.restarts == 1 && again.runs.size() == 2 && again.runs.front().signal == 11,
        std::format("ended by a signal once: run again, and done ({} runs, {} restarts)", again.runs.size(),
                    again.restarts));
  const fs::path always = bin / "alwayscrash";
  {
    std::ofstream out{always, std::ios::binary};
    out << "#!/bin/sh\nkill -SEGV $$\n";
  }
  fs::permissions(always, fs::perms::owner_all);
  job.program = always;
  const deck::engine::BuildRun twice = deck::engine::build(job);
  check(!twice.succeeded() && twice.restarts == 1 && twice.runs.size() == 2 && twice.runs.back().signal == 11,
        std::format("ended so twice: not run a third time ({} runs)", twice.runs.size()));
#endif
}

int main(int argc, char** argv)
{
#if defined(_WIN32)
  if (argc != 2)
  {
    std::println(std::cerr, "usage: deck_engine_tests <deck_child.exe>");
    return 2;
  }
  child = argv[1];
#else
  (void)argc;
  (void)argv;
#endif
  const Scratch scratch;
#if !defined(_WIN32)
  test_process(scratch.dir);
#endif
  test_progress(scratch.dir);
  test_loop();
  test_save(scratch.dir);
  test_shadow(scratch.dir);
  test_tools(scratch.dir);
  return deck::test::finish();
}
