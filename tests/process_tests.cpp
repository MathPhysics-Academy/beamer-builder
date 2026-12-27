// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:process on Windows: running a program through `run_task`,
// with deck_child (tests/support/child.cpp) in place of the POSIX tests'
// /bin/sh. The same checks as engine_tests' test_process.
//
//   deck_process_tests <path to deck_child.exe>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

import std;
import deck.engine;
import deck.test;

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using deck::engine::Command;
using deck::engine::Outcome;
using deck::test::check;

namespace
{

fs::path child;

Outcome run_child(std::vector<std::string> args, std::chrono::milliseconds limit = 10s, std::stop_token stop = {})
{
  Command c;
  c.program = child;
  c.args = std::move(args);
  c.limit = limit;
  return deck::engine::run(c, std::move(stop));
}

/// Whether the process `id` has ended (or never was).
bool ended(unsigned long id)
{
  const HANDLE h = ::OpenProcess(SYNCHRONIZE, FALSE, id);
  if (h == nullptr)
    return true;
  const bool done = ::WaitForSingleObject(h, 0) == WAIT_OBJECT_0;
  ::CloseHandle(h);
  return done;
}

} // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::println(std::cerr, "usage: deck_process_tests <deck_child.exe>");
    return 2;
  }
  child = argv[1];

  const Outcome a = run_child({"streams", "3"});
  check(a.exit_code == 3 && a.output == "out\nerr\n" && a.error.empty() && !a.timed_out,
        std::format("exit code, both streams in order: {} {:?} {:?}", a.exit_code.value_or(-1), a.output, a.error));
  check(!a.succeeded(), "a nonzero exit is not success");

  Command env;
  env.program = child;
  env.args = {"env", "DECK_TEST_VALUE"};
  env.env = {{"deck_test_value", "set here"}};
  const Outcome b = deck::engine::run(env);
  check(b.succeeded() && b.output == "set here\n",
        std::format("a variable set for the child, its name without case: {:?}", b.output));
  env.args = {"env", "PATH"};
  const Outcome path = deck::engine::run(env);
  check(path.succeeded() && path.output != "(unset)\n" && path.output.size() > 2, "the rest inherited");

  const Outcome c = run_child({"stdin"});
  check(c.succeeded() && c.output == "0\n", "standard input is empty");

  const Outcome d = run_child({"sleep", "30000"}, 300ms);
  check(d.timed_out && !d.exit_code && d.output == "started\n" && d.elapsed < 5s,
        std::format("the time limit ends it ({} ms)", d.elapsed.count()));

  const Outcome e = run_child({"grandchild"}, 500ms);
  check(e.timed_out && e.elapsed < 5s, "a grandchild holding the output: the limit still ends it");
  unsigned long grandchild = 0;
  std::from_chars(e.output.data(), e.output.data() + e.output.size(), grandchild);
  bool gone = false;
  for (int i = 0; i < 40 && !gone; ++i)
  {
    gone = grandchild != 0 && ended(grandchild);
    if (!gone)
      std::this_thread::sleep_for(50ms);
  }
  check(gone, std::format("the grandchild ({}) was ended too", grandchild));

  {
    std::stop_source stop;
    std::jthread stopper{[&] {
      std::this_thread::sleep_for(200ms);
      stop.request_stop();
    }};
    const Outcome f = run_child({"sleep", "30000"}, 10s, stop.get_token());
    check(f.stopped && !f.exit_code && f.elapsed < 5s,
          std::format("a stop request ends it ({} ms)", f.elapsed.count()));
  }
  {
    std::stop_source early;
    early.request_stop();
    const Outcome g = run_child({"sleep", "30000"}, 10s, early.get_token());
    check(g.stopped && g.elapsed < 5s, "already stopped: ends at once");
  }

  // The idle limit: neither printing nor working is idle.
  auto idle_run = [](std::vector<std::string> args, std::chrono::milliseconds limit) {
    Command cmd;
    cmd.program = child;
    cmd.args = std::move(args);
    cmd.limit = limit;
    cmd.idle_limit = 1s;
    return deck::engine::run(cmd);
  };
  const Outcome waiting = idle_run({"sleep", "30000"}, 20s);
  check(waiting.idle && !waiting.timed_out && !waiting.exit_code && waiting.output == "started\n" &&
          waiting.elapsed < 5s,
        std::format("waiting on nothing: ended as idle ({} ms)", waiting.elapsed.count()));
  const Outcome working = idle_run({"busy", "30000"}, 2500ms);
  check(working.timed_out && !working.idle,
        std::format("working without printing is not idle ({} ms)", working.elapsed.count()));
  const Outcome printing = idle_run({"tick"}, 20s);
  check(printing.succeeded() && !printing.idle,
        std::format("printing now and then is not idle ({} ms)", printing.elapsed.count()));

  const Outcome h = run_child({"lines", "20000"});
  check(h.succeeded() && h.output.size() == 20000u * 41, "a lot of output, all of it");
  Command capped;
  capped.program = child;
  capped.args = {"lines", "20000"};
  capped.max_output = 1000;
  const Outcome i = deck::engine::run(capped);
  check(i.succeeded() && i.output.size() == 1000, "output beyond the cap is dropped");

  // Arguments as the C runtime reads them back.
  const std::vector<std::string> odd{"plain",
                                     "two words",
                                     "",
                                     "a\"quote",
                                     "trailing\\",
                                     "back\\\\slashes",
                                     "quoted \"inside\" too",
                                     "dir with space\\",
                                     "\\\\server\\share"};
  std::vector<std::string> args{"args"};
  args.insert(args.end(), odd.begin(), odd.end());
  const Outcome k = run_child(args);
  std::string expected;
  for (const std::string& o : odd)
    expected += std::format("[{}]\n", o);
  check(k.succeeded() && k.output == expected, std::format("arguments kept: {:?}", k.output));

  Command missing;
  missing.program = child.parent_path() / "no-such-program.exe";
  const Outcome j = deck::engine::run(missing);
  check(!j.error.empty() && !j.exit_code, "a missing program is an error");
  Command batch;
  batch.program = child.parent_path() / "script.bat";
  const Outcome l = deck::engine::run(batch);
  check(!l.error.empty() && l.error.contains(".exe"), "a batch file is refused");

  Command elsewhere;
  elsewhere.program = child;
  elsewhere.args = {"streams", "0"};
  elsewhere.cwd = fs::temp_directory_path();
  check(deck::engine::run(elsewhere).succeeded(), "run in a folder of its own");

  return deck::test::finish();
}
