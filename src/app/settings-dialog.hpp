// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The Settings window, opened over the main window, one at a time.
//
// Include after window-qt.hpp, window.hpp, `import std;` and
// `import deck.engine;`: this header includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;

class SettingsDialog
{
  // Shares the window's translation context.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  explicit SettingsDialog(WindowCore& core);
  ~SettingsDialog();
  SettingsDialog(const SettingsDialog&) = delete;
  SettingsDialog& operator=(const SettingsDialog&) = delete;

  /// Opens the window, or raises it when it is open.
  void show();
  /// Why the data cannot be moved from here, or null. Left untranslated
  /// because it is set before the language is.
  void set_why_fixed(const char* why) { why_fixed_ = why; }

  // What the TeX jobs (tex-jobs.hpp) report, shown here while the window
  // is open.
  /// Downloading TeX: how far.
  void tex_progress(int percent);
  /// TeX downloaded, or why not. Its programs' folder goes first in the
  /// TeX search path.
  void tex_installed(const TexJobResult& result);
  /// What the TeX check found; `any` is true when an engine was found.
  void tex_checked(bool any, const QString& text);
  /// The data moved, or why not (`error`).
  void data_moved(const QString& error);

private:
  struct Controls;
  void add_tex_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings);
  /// Downloading TeX for this app, under the TeX group's other controls.
  void add_tex_download(Controls& c, QGroupBox* tex, QVBoxLayout* tex_layout);
  void add_building_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings);
  void add_source_pane_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings);
  void add_window_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings);
  void add_language_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings);
  void add_folders_group(Controls& c, QVBoxLayout* page);
  void add_appearance_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings);
  /// A small sketch of the window in the chosen colors.
  void add_theme_sketch(Controls& c, QGroupBox* look, QFormLayout* look_form);
  /// The sketch in the colors the Appearance page has now.
  static void show_sketch_colours(const Controls& c);
  /// The settings as the window shows them now.
  engine::Settings edited(const Controls& c) const;
  /// Finds each engine and its version under the window's current choices.
  void check_tex(const Controls& c);
  void connect_controls(const Controls& c, QDialogButtonBox* buttons);
  /// Moves the data to a folder the user chooses, with the settings as shown.
  void move_to_chosen(const Controls& c);
  /// Asks how to move the data to `to`, or back to the platform's folders
  /// when empty, then moves it on the TeX job's thread.
  void start_move(std::optional<std::filesystem::path> to);
  /// Shows what is `here` and asks how to move it to `place`.
  void ask_how_to_move(const engine::MovePlan& base, const engine::DataSurvey& here, const engine::DataSurvey& there,
                       const QString& place);
  /// Starts the chosen move on the TeX job's thread.
  void move_as(const engine::MovePlan& plan);
  void finish_move(const QString& error);
  /// Shows `text` under the move buttons, if open, and in the status bar.
  void note_move(const QString& text);

  WindowCore& core_;
  QPointer<QDialog> dialog_;
  // Its widgets, which the TeX jobs' answers change while it is open.
  std::unique_ptr<Controls> open_;
  const char* why_fixed_{nullptr};
  /// A move under way: where it goes, and what it leaves.
  engine::Folders moving_to_;
  engine::Folders moving_from_;
};

} // namespace deck::app
