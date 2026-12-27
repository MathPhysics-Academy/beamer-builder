// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The Problems pane, a part of the window: the latest build's errors and
// warnings, each opening its line in the source pane.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

namespace kit
{
template<std::derived_from<QAbstractItemView> Base>
class Hinted;
}
class WindowCore;

class ProblemsPart
{
  // Shares the window's translation context.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// Makes the list in `parent`; the window places it and owns `button`.
  ProblemsPart(WindowCore& core, QPushButton* button, QWidget* parent);
  ProblemsPart(const ProblemsPart&) = delete;
  ProblemsPart& operator=(const ProblemsPart&) = delete;

  [[nodiscard]] QListWidget* list() const;
  /// View ▸ Problems, which shows and hides the pane; the button mirrors it.
  void set_show_action(QAction* show);
  /// Go ▸ Next Problem and Previous Problem.
  void set_go_actions(QAction* next, QAction* previous);
  /// What the list says while it is empty.
  void set_hint(const QString& hint);
  /// An error's color, the theme's.
  void set_error_colour(const QColor& colour);
  /// The list and the button for the latest build.
  void rebuild();

private:
  /// Report `r`'s row in the list.
  void add_row(const beamer::Report& r);
  /// Shows the next problem (`direction` 1) or the previous (-1) in the source.
  void go(int direction);
  void show_menu(const QPoint& at);

  WindowCore& core_;
  QPushButton* button_{nullptr};
  kit::Hinted<QListWidget>* list_{nullptr};
  QAction* show_{nullptr};
  QColor error_{0xc0, 0x20, 0x20};
  // The build that last chose whether the pane shows. Each build chooses
  // once, and the user's choice holds until the next.
  const void* build_{nullptr};
};

} // namespace deck::app
