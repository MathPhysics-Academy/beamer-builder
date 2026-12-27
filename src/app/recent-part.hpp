// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// File ▸ Open Recent, a part of the window. Titles are read off the window's
// thread, and a deck that has moved is reported.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;

class RecentPart
{
  // Shares the window's translation context.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// `menu` is File ▸ Open Recent.
  RecentPart(WindowCore& core, QMenu* menu);
  /// Stops the titles' job.
  ~RecentPart();
  RecentPart(const RecentPart&) = delete;
  RecentPart& operator=(const RecentPart&) = delete;

  /// Fills the menu at once, naming each deck by its file until `job_` has
  /// read its title.
  void rebuild();
  /// Stops the titles' job before the window it reports to goes.
  void stop();

private:
  void fill();
  void name();
  void on_named(std::vector<std::pair<std::string, QString>> names);
  void missing(const std::filesystem::path& deck);

  WindowCore& core_;
  QMenu* menu_{nullptr};
  std::map<std::string, QString> names_;
  std::jthread job_;
  bool naming_{false};
  bool again_{false};
};

} // namespace deck::app
