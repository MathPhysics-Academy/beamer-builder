// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Beamer Builder ▸ Install the beambu Command (macOS), a part of the
// window. beambu lives inside the app bundle, where a terminal cannot find
// it, so this links it as /usr/local/bin/beambu. macOS asks for an
// administrator's password when that folder is not the user's.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;

class CommandTool
{
  // Its words are the window's: one context, `Window`, for translators.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// Adds its item to `menu`; macOS moves it to the application menu.
  CommandTool(WindowCore& core, QMenu* menu);
  CommandTool(const CommandTool&) = delete;
  CommandTool& operator=(const CommandTool&) = delete;

  /// The link made, or why not, said in the status bar.
  void install();

private:
  /// Runs `ln` as an administrator through osascript, which shows macOS's
  /// password dialog.
  void install_as_administrator(const QString& program, const QString& link);
  void administrator_done(int code, const QString& error, const QString& link);

  WindowCore& core_;
  QAction* action_{nullptr};
};

} // namespace deck::app
