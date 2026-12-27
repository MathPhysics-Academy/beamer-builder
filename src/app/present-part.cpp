// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Giving a talk. See present-part.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "present-part.hpp"
#include "present.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;

PresentPart::PresentPart(WindowCore& core, QAction* from_start, QAction* from_here, QAction* refresh_action)
  : core_{core}, refresh_{refresh_action}
{
  QObject::connect(from_start, &QAction::triggered, from_start, [this] { start(1); });
  QObject::connect(from_here, &QAction::triggered, from_here, [this] { start(core_.current_page()); });
  refresh_->setEnabled(false);
  QObject::connect(refresh_, &QAction::triggered, refresh_, [this] { refresh(); });
}

PresentPart::~PresentPart() { stop(); }

void PresentPart::stop()
{
  // A talk's windows go before what they ask of.
  presenting_.reset();
  notes_job_ = {};
}

bool PresentPart::giving() const { return presenting_ != nullptr; }

void PresentPart::on_rendered(const pdf::RenderJob& job, const pdf::Image& image)
{
  // At full size; the talk's views scale it themselves.
  if (presenting_ && !image.pixels.empty())
    presenting_->rendered(static_cast<int>(job.slot - present_slot), job.pdf, job.page + 1, to_qimage(image, 1.0));
}

/// The presenter view's note that the talk shows an older build because the
/// latest failed.
std::string PresentPart::notice() const
{
  const auto& snap = core_.snapshot();
  if (snap && snap->latest && !snap->latest->succeeded())
    return tr("The latest build failed; this is the last one that worked.").toStdString();
  return {};
}

void PresentPart::start(int from)
{
  if (presenting_)
    return;
  const auto& snap = core_.snapshot();
  session::Talk talk =
    snap && snap->shown && snap->shown->succeeded() ? session::make_talk(*snap->shown) : session::Talk{};
  if (talk.pages == 0)
  {
    core_.say(tr("There is nothing built to present yet."), 5000);
    return;
  }
  const engine::Settings& settings = core_.current_settings();
  PresentOptions how;
  how.page = from;
  if (const auto aspect = core_.page_aspect())
    how.aspect = *aspect;
  how.screen = settings.present.screen;
  how.notice = notice();
  how.typeset_notes = settings.present.typeset_notes;
  PresentHooks hooks;
  hooks.render = [this](int slot, const std::shared_ptr<const std::string>& bytes, int at, int width) {
    core_.request_render(present_slot + static_cast<std::uint64_t>(slot), bytes, at - 1, width);
  };
  // Called from inside the talk: it is ended once that call returns.
  hooks.ended = [this](int at) { QTimer::singleShot(0, &core_.window(), [this, at] { end(at); }); };
  hooks.refresh = [this] { refresh(); };
  // Remembered for the next talk, except a fallback to text after the typeset
  // notes failed, which the user did not choose.
  hooks.typeset_notes = [this](bool typeset) {
    if (core_.current_settings().present.typeset_notes == typeset)
      return;
    engine::Settings s = core_.current_settings();
    s.present.typeset_notes = typeset;
    core_.apply_settings(std::move(s));
  };
  const int pages = talk.pages;
  presenting_ = std::make_unique<Presenting>(&core_.window(), std::move(talk), std::move(how), std::move(hooks));
  refresh_->setEnabled(true);
  core_.lock_for_talk();
  typeset_notes_for(snap->shown, pages);
}

void PresentPart::typeset_notes_for(std::shared_ptr<const session::Result> result, int pages)
{
  const std::uint64_t id = ++notes_request_;
  if (presenting_)
    presenting_->notes_status(tr("Typesetting…").toStdString());
  const compile::Options opt = session::compile_options_for(core_.session_options(), result->source->deck.root);
  // Stops and joins the previous job so two never build in one folder.
  notes_job_ = std::jthread{[this, id, result = std::move(result), opt, pages](const std::stop_token& stop) {
    compile::VariantOptions v;
    v.variant = compile::Variant::notes_beside;
    v.truth_pages = pages;
    const session::Source& read = *result->source;
    auto built = compile::build_variant(read.deck, read.outline, read.as_read(), opt, v, stop);
    if (stop.stop_requested())
      return;
    NotesDone done;
    done.id = id;
    if (built)
      done.pdf = std::move(built->pdf);
    else
      done.why = std::move(built.error());
    core_.post([this, done = std::move(done)] { on_notes_done(done); });
  }};
}

void PresentPart::on_notes_done(const NotesDone& done)
{
  if (done.id != notes_request_ || !presenting_)
    return;
  presenting_->set_typeset_notes(done.pdf);
  if (done.pdf)
    presenting_->notes_status({});
  else
    //: The presenter view's notes, when TeX could not typeset them.
    presenting_->notes_status(tr("Not typeset").toStdString(), library_message(done.why).toStdString());
}

void PresentPart::end(int at)
{
  if (!presenting_)
    return;
  for (int slot = 0; slot < present_slots; ++slot)
    core_.cancel_render(present_slot + static_cast<std::uint64_t>(slot));
  ++notes_request_;
  notes_job_ = {};
  presenting_.reset();
  refresh_->setEnabled(false);
  core_.lock_for_talk();
  Window& w = core_.window();
  w.raise();
  w.activateWindow();
  // The window shows where the talk ended.
  if (at >= 1 && at <= core_.pages())
    core_.go_to_page(at, true);
}

void PresentPart::refresh()
{
  if (!presenting_)
    return;
  const auto& snap = core_.snapshot();
  if (!snap || !snap->shown || !snap->shown->succeeded())
    return;
  if (snap->shown->pdf == presenting_->talk().pdf)
  {
    presenting_->say(snap->state == session::State::building || snap->state == session::State::locating
                       ? tr("Still building; this is the latest build that is done.").toStdString()
                       : tr("This is already the latest build.").toStdString());
    return;
  }
  presenting_->refresh(session::make_talk(*snap->shown), notice());
  typeset_notes_for(snap->shown, presenting_->talk().pages);
}

} // namespace deck::app
