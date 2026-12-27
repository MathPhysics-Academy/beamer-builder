// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:process
//
// Run a program as a child process and collect what it prints. The child
// is waited for without holding the loop, so time limits and stop requests
// work and other tasks go on meanwhile.
//
// The work is in deck.engine-io.cpp, so that importers see none of
// Corosio's or the system's headers.
export module deck.engine:process;

import std;
import :loop;

export namespace deck::engine
{

struct Command
{
  /// A full path; the search path is not used.
  std::filesystem::path program;
  std::vector<std::string> args;
  std::filesystem::path cwd;
  /// Variables set in the child's environment; the rest is inherited.
  std::vector<std::pair<std::string, std::string>> env;
  std::chrono::milliseconds limit{std::chrono::minutes{5}};
  /// Stop the child when it neither prints nor uses the CPU for this long,
  /// since it is waiting on something that will not come. Zero: never.
  std::chrono::milliseconds idle_limit{0};
  /// Whether a system window, such as macOS's offer to download a font, is
  /// waiting on the person. Idle time is not counted while it is.
  std::function<bool()> waiting_on_person;
  /// Output beyond this is read and dropped.
  std::size_t max_output{std::size_t{64} << 20u};
  /// Called with each piece of output as it is read, on the loop that
  /// awaits the run.
  std::function<void(std::string_view)> on_output;
};

struct Outcome
{
  /// Set when the program exited by itself.
  std::optional<int> exit_code;
  /// A signal that ended it which we did not send (POSIX).
  std::optional<int> signal;
  bool timed_out{false};
  /// Stopped by `idle_limit`.
  bool idle{false};
  bool stopped{false};
  /// Standard output and standard error, interleaved as written.
  std::string output;
  /// Why the program could not be run, or reading its output failed.
  std::string error;
  std::chrono::milliseconds elapsed{};

  [[nodiscard]] bool succeeded() const { return error.empty() && exit_code == 0; }
};

/// Run `cmd` on the loop that awaits this, with empty standard input. A
/// stop request ends the child and everything it started.
[[nodiscard]] Task<Outcome> run_task(Command cmd);

/// `run_task` on a loop of its own.
[[nodiscard]] Outcome run(const Command& cmd, std::stop_token stop = {});

} // namespace deck::engine
