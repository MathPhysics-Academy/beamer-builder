// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Presenting: the slides full screen for the audience and a presenter view
// with the next slide, notes and a timer. The talk is frozen when it starts.
//
// Include after `import std;` and `import deck.session;`: this header
// includes nothing, so that no standard or Qt header follows the std
// module (GCC does not take that), and names Qt's classes only as
// declarations.
#pragma once

class QImage;
class QWidget;

namespace deck::app
{

/// What a talk asks of the window: every one must be set.
struct PresentHooks
{
  /// Draws 1-based `page` of `pdf` at `width` pixels for view `slot`. The
  /// picture comes back through `rendered`.
  std::function<void(int slot, const std::shared_ptr<const std::string>& pdf, int page, int width)> render;
  /// The talk ended on `page`. Called from inside the talk, so the window
  /// must not delete it until this returns.
  std::function<void(int page)> ended;
  /// Refresh Presentation was asked for, in the presenter view.
  std::function<void()> refresh;
  /// The presenter view's notes switch moved to typeset or text.
  std::function<void(bool typeset)> typeset_notes;
};

/// How a talk starts.
struct PresentOptions
{
  int page{1};
  /// The page's width over its height, until the first picture says.
  double aspect{4.0 / 3.0};
  /// The screen for the slides by name; empty picks one other than the
  /// window's when there is one.
  std::string screen;
  /// A note for the presenter view, such as that an older build is shown.
  std::string notice;
  /// Whether the presenter view shows typeset notes, once built, instead of
  /// the notes' text.
  bool typeset_notes{false};
};

/// The views' renderer slots, counted from the window's first for them.
inline constexpr int present_slots = 8;

/// One talk with its windows, place and timer, on the window's thread.
class Presenting
{
public:
  Presenting(QWidget* owner, session::Talk talk, PresentOptions options, PresentHooks hooks);
  ~Presenting();
  Presenting(const Presenting&) = delete;
  Presenting& operator=(const Presenting&) = delete;

  /// A picture the window drew for view `slot`, of `pdf`'s `page`.
  void rendered(int slot, const std::shared_ptr<const std::string>& pdf, int page, const QImage& image);
  /// Another build to present, the place kept (`session::refreshed`).
  void refresh(session::Talk talk, std::string notice);
  /// Beamer's typeset notes beside each slide, or null to show the notes' text.
  void set_typeset_notes(std::shared_ptr<const std::string> pdf);
  /// A status beside the notes switch, with `detail` as its tooltip; empty
  /// clears it.
  void notes_status(std::string_view status, std::string_view detail = {});
  /// Said in the presenter view; empty clears it.
  void say(std::string_view notice);

  [[nodiscard]] const session::Talk& talk() const;

private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

} // namespace deck::app
