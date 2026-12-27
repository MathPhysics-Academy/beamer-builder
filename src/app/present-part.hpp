// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Giving a talk, a part of the window. It starts and ends the talk
// (present.hpp) from the Present menu and builds Beamer's typeset notes off
// the window's thread.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class Presenting;
class WindowCore;

class PresentPart
{
  // Shares the window's translation context.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// The Present menu's items. Refresh is enabled only during a talk.
  PresentPart(WindowCore& core, QAction* from_start, QAction* from_here, QAction* refresh_action);
  /// Ends the talk and stops the notes' job.
  ~PresentPart();
  PresentPart(const PresentPart&) = delete;
  PresentPart& operator=(const PresentPart&) = delete;

  /// Whether a talk is being given.
  [[nodiscard]] bool giving() const;
  /// A picture the renderer drew for a talk view, from `kit::present_slot` up.
  void on_rendered(const pdf::RenderJob& job, const pdf::Image& image);
  /// Ends the talk and stops the notes' job before the window they use goes.
  void stop();

private:
  // Beamer's typeset notes, built from the talk's bytes when it starts and on
  // each Refresh. A newer request's id makes an older result be dropped.
  struct NotesDone
  {
    std::uint64_t id{0};
    std::shared_ptr<const std::string> pdf;
    std::string why;
  };

  void start(int from);
  void end(int at);
  void refresh();
  [[nodiscard]] std::string notice() const;
  void typeset_notes_for(std::shared_ptr<const session::Result> result, int pages);
  void on_notes_done(const NotesDone& done);

  WindowCore& core_;
  QAction* refresh_{nullptr};
  std::unique_ptr<Presenting> presenting_;
  std::jthread notes_job_;
  std::uint64_t notes_request_{0};
};

} // namespace deck::app
