// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The window's TeX jobs: one job at a time that changes the user's TeX or
// data, plus the Settings window's TeX check. Answers come back through
// the window's inbox (WindowCore::post).
//
// Include after window-qt.hpp, window.hpp, `import std;` and
// `import deck.engine;`: this header includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;

class TexJobs
{
  // Shares the window's translation context.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  explicit TexJobs(WindowCore& core);
  ~TexJobs();
  TexJobs(const TexJobs&) = delete;
  TexJobs& operator=(const TexJobs&) = delete;

  /// Where a downloaded TeX goes, the data folder's `tex`; empty if nowhere.
  [[nodiscard]] std::filesystem::path root() const;
  /// Whether a job runs; no other starts until it ends.
  [[nodiscard]] bool busy() const { return busy_; }
  /// Downloads TeX into `root()`, unless a job runs or there is no root.
  void install_tex();
  /// Installs the packages `several`, shown as `called`, or else the package
  /// holding `file`, into the TeX in `bin`. The caller checks no job runs.
  void install_packages(std::filesystem::path bin, std::string file, std::vector<std::string> several, QString called,
                        engine::TexOwner owner);
  /// Copies and checks the data, then the pointer, as `plan` says. The
  /// caller has checked that no job runs.
  void move_data(engine::MovePlan plan);
  /// Finds each engine in `where` and its version. A request during a check
  /// runs once more afterwards with the latest `where`.
  void check(engine::ToolSearch where);
  /// Stops the jobs and waits for them.
  void stop();

private:
  /// What a job reports, through the inbox.
  struct Event
  {
    enum class Kind : std::uint8_t
    {
      progress,
      installed,
      package,
      move_progress,
      moved,
      checked
    };
    Kind kind{Kind::progress};
    int percent{0};
    TexJobResult result;
  };
  /// Called on a job's thread; handles `e` on the window's.
  void post(Event e);
  void on_event(const Event& e);

  WindowCore& core_;
  std::jthread job_;
  bool busy_{false};
  std::jthread check_job_;
  bool check_busy_{false};
  std::optional<engine::ToolSearch> check_next_;
};

} // namespace deck::app
