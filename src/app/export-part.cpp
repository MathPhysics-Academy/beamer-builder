// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// File ▸ Export. See export-part.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "export-part.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

ExportPart::ExportPart(WindowCore& core, QWidget* source_box) : core_{core}
{
  // Shows a running export with Cancel, or a failure with Close.
  const BarParts made = notice_bar(source_box, "exportBar", "exportLabel");
  bar_ = made.bar;
  label_ = made.label;
  button_ = new QPushButton{tr("Cancel"), bar_};
  button_->setObjectName("exportButton");
  made.row->addWidget(button_);
  bar_->hide();
  QObject::connect(button_, &QPushButton::clicked, button_, [this] {
    if (!exporting_)
    {
      bar_->hide();
      return;
    }
    end(tr("canceled"));
    bar_->hide();
    core_.say(tr("Export canceled."), 5000);
  });
}

ExportPart::~ExportPart() { stop(); }

void ExportPart::stop() { job_ = {}; }

void ExportPart::add_menu(QMenu* file)
{
  QMenu* menu = file->addMenu(tr("&Export"));
  menu->setObjectName("exportMenu");
  auto export_action = [](QMenu* into, const QString& text, const char* name, auto run) {
    QAction* a = into->addAction(text);
    a->setObjectName(name);
    QObject::connect(a, &QAction::triggered, a, run);
  };
  export_action(menu, tr("Slides PDF…"), "exportSlides", [this] { export_slides(); });
  QMenu* handout_menu = menu->addMenu(tr("Handout"));
  for (const auto& [n, text, name] :
       {std::tuple{1, tr("1 per Sheet…"), "exportHandout1"}, std::tuple{2, tr("2 per Sheet…"), "exportHandout2"},
        std::tuple{4, tr("4 per Sheet…"), "exportHandout4"}})
    export_action(handout_menu, text, name, [this, per_sheet = n] {
      compile::VariantOptions v;
      v.variant = compile::Variant::handout;
      v.per_sheet = per_sheet;
      export_variant(v);
    });
  export_action(menu, tr("Notes PDF…"), "exportNotes", [this] {
    compile::VariantOptions v;
    v.variant = compile::Variant::notes_pages;
    export_variant(v);
  });
  QMenu* images_menu = menu->addMenu(tr("Slide Images"));
  export_action(images_menu, tr("Every Slide…"), "exportImages", [this] { export_images(false); });
  export_action(images_menu, tr("Last Step of Each Frame…"), "exportLastSteps", [this] { export_images(true); });
  // Offered once there is a build to export, and no export running.
  QObject::connect(menu, &QMenu::aboutToShow, menu, [this, menu] {
    const auto& snap = core_.snapshot();
    const bool can = !exporting_ && snap && snap->shown && snap->shown->succeeded();
    for (const auto those = menu->findChildren<QAction*>(); QAction* a : those)
      if (a->menu() == nullptr)
        a->setEnabled(can);
  });
}

void ExportPart::tint(const QColor& attention, const QColor& offer)
{ tint_bar(bar_, bar_->property("failed").toBool() ? attention : offer); }

std::shared_ptr<const session::Result> ExportPart::source()
{
  if (exporting_)
  {
    core_.say(tr("An export is running: one at a time."), 5000);
    return nullptr;
  }
  const auto& snap = core_.snapshot();
  if (!snap || !snap->shown || !snap->shown->succeeded())
  {
    core_.say(tr("There is nothing built to export yet."), 5000);
    return nullptr;
  }
  return snap->shown;
}

fs::path ExportPart::choose_file(const QString& title, const QString& suggested, const QString& filter)
{
  const auto& snap = core_.snapshot();
  const fs::path folder = snap && snap->source ? snap->source->deck.root.parent_path() : fs::path{};
  const QString offered = from_path(folder / to_path(suggested));
  const WindowOptions& options = core_.window_options();
  const QString chosen = options.choose_save ? options.choose_save(offered)
                                             : QFileDialog::getSaveFileName(&core_.window(), title, offered, filter);
  return chosen.isEmpty() ? fs::path{} : to_path(chosen);
}

void ExportPart::show_bar(const QString& text, const QString& button)
{
  // A build's error can be long: its first line in the bar, all of it in the
  // tooltip.
  label_->setText(text.section('\n', 0, 0));
  label_->setToolTip(text.contains('\n') ? text : QString{});
  button_->setText(button);
  bar_->setProperty("failed", !exporting_);
  core_.tint_bars();
  bar_->show();
}

void ExportPart::export_slides()
{
  const auto result = source();
  if (!result)
    return;
  const std::string stem = engine::to_utf8(result->source->deck.root.stem());
  const fs::path to = choose_file(tr("Export Slides"), qstr(stem + ".pdf"), tr("PDF (*.pdf)"));
  if (to.empty())
    return;
  // The PDF already built is written as it is.
  if (auto written = engine::write_file(to, *result->pdf); !written)
  {
    show_bar(tr("The slides were not exported: %1").arg(library_message(written.error())), tr("Close"));
    return;
  }
  bar_->hide();
  core_.say(tr("Exported the slides to %1.").arg(from_path(to)), 10000);
}

void ExportPart::export_variant(compile::VariantOptions v)
{
  const auto result = source();
  if (!result)
    return;
  const std::string stem = engine::to_utf8(result->source->deck.root.stem());
  const bool handout = v.variant == compile::Variant::handout;
  const std::string name = !handout           ? stem + "-notes.pdf"
                           : v.per_sheet == 1 ? stem + "-handout.pdf"
                                              : std::format("{}-handout-{}-per-sheet.pdf", stem, v.per_sheet);
  const fs::path to = choose_file(handout ? tr("Export Handout") : tr("Export Notes"), qstr(name), tr("PDF (*.pdf)"));
  if (to.empty())
    return;
  // Letter where it is the usual paper, A4 elsewhere; one slide a sheet
  // keeps the slides' own size.
  const QLocale::Territory where = QLocale::system().territory();
  v.paper = where == QLocale::UnitedStates || where == QLocale::Canada ? "letterpaper" : "a4paper";
  const compile::Options opt = session::compile_options_for(core_.session_options(), result->source->deck.root);
  const std::uint64_t id = ++request_;
  exporting_ = true;
  what_ = handout ? Exported::handout : Exported::notes;
  to_ = from_path(to);
  show_bar(handout ? tr("Building the handout…") : tr("Building the notes…"), tr("Cancel"));
  // Builds the source on screen, unsaved edits included, in the variant's
  // own folders.
  job_ = std::jthread{[this, id, result, opt, v, to](const std::stop_token& stop) {
    const session::Source& read = *result->source;
    auto built = compile::build_variant(read.deck, read.outline, read.as_read(), opt, v, stop);
    if (stop.stop_requested())
      return;
    Done done;
    done.id = id;
    done.finished = true;
    if (!built)
      done.why = std::move(built.error());
    else if (auto written = engine::write_file(to, *built->pdf); !written)
      done.why = std::move(written.error());
    core_.post([this, done = std::move(done)] { on_done(done); });
  }};
}

void ExportPart::export_images(bool last_steps)
{
  const auto result = source();
  if (!result)
    return;
  const fs::path deck_folder = result->source->deck.root.parent_path();
  const WindowOptions& options = core_.window_options();
  const QString folder =
    options.choose_export_folder
      ? options.choose_export_folder()
      : QFileDialog::getExistingDirectory(&core_.window(), tr("Where the slide images go"), from_path(deck_folder));
  if (folder.isEmpty())
    return;
  const session::Talk talk = session::make_talk(*result);
  image_pages_.clear();
  if (last_steps)
  {
    for (const session::TalkFrame& f : talk.frames)
      if (f.pages.last >= 1)
        image_pages_.push_back(f.pages.last);
  }
  else
  {
    for (int p = 1; p <= talk.pages; ++p)
      image_pages_.push_back(p);
  }
  if (image_pages_.empty())
  {
    core_.say(tr("There are no slides to save."), 5000);
    return;
  }
  image_folder_ = to_path(folder);
  image_stem_ = engine::to_utf8(result->source->deck.root.stem());
  image_pdf_ = result->pdf;
  image_requested_ = 0;
  image_saved_ = 0;
  image_queue_ = std::make_shared<ImageQueue>();
  exporting_ = true;
  to_ = folder;
  const std::uint64_t id = ++request_;
  const int total = static_cast<int>(image_pages_.size());
  show_bar(tr("Saving slide images… 0 of %1").arg(total), tr("Cancel"));
  // Saving PNG is slower than drawing, so it runs off the window's thread
  // while the renderer draws the next.
  job_ = std::jthread{
    [this, id, queue = image_queue_, total](const std::stop_token& stop) { save_images(stop, id, *queue, total); }};
  request_images();
}

void ExportPart::save_images(const std::stop_token& stop, std::uint64_t id, ImageQueue& queue, int total)
{
  for (int saved = 0; saved < total;)
  {
    std::pair<fs::path, pdf::Image> next;
    {
      std::unique_lock lock{queue.mutex};
      if (!queue.ready.wait(lock, stop, [&] { return !queue.images.empty(); }))
        return;
      next = std::move(queue.images.front());
      queue.images.pop_front();
    }
    Done done;
    done.id = id;
    done.count = ++saved;
    done.finished = saved == total;
    if (!to_qimage(next.second, 1.0).save(from_path(next.first), "PNG"))
    {
      done.finished = true;
      done.why = tr("%1 could not be written").arg(from_path(next.first)).toStdString();
    }
    const bool over = done.finished;
    core_.post([this, done = std::move(done)] { on_done(done); });
    if (over)
      return;
  }
}

/// Two pictures ahead of what is saved, so that a long deck is never all
/// in memory at once.
void ExportPart::request_images()
{
  while (image_requested_ < image_pages_.size() && image_requested_ < static_cast<std::size_t>(image_saved_) + 2)
  {
    core_.request_render(export_slot + image_requested_, image_pdf_, image_pages_[image_requested_] - 1,
                         export_image_width);
    ++image_requested_;
  }
}

void ExportPart::on_rendered(const pdf::RenderJob& job, const pdf::Image& image)
{
  if (!image_queue_ || job.pdf != image_pdf_)
    return;
  const std::size_t k = job.slot - export_slot;
  if (k >= image_pages_.size())
    return;
  require(job.page + 1 == image_pages_[k], "an exported image is of the page its slot asked for");
  if (image.pixels.empty())
  {
    end(tr("page %1 could not be drawn").arg(job.page + 1));
    return;
  }
  // Numbered in order, as wide as the last number needs (at least two).
  const int digits = std::max(2, static_cast<int>(std::to_string(image_pages_.size()).size()));
  fs::path file = image_folder_ / engine::from_utf8(std::format("{}-slide-{:0{}}.png", image_stem_, k + 1, digits));
  {
    const std::scoped_lock lock{image_queue_->mutex};
    image_queue_->images.emplace_back(std::move(file), image);
  }
  image_queue_->ready.notify_one();
}

void ExportPart::on_done(const Done& done)
{
  if (done.id != request_ || !exporting_)
    return;
  if (!done.why.empty())
  {
    end(library_message(done.why));
    return;
  }
  if (image_queue_)
  {
    image_saved_ = done.count;
    if (!done.finished)
    {
      label_->setText(tr("Saving slide images… %1 of %2").arg(done.count).arg(image_pages_.size()));
      request_images();
      return;
    }
  }
  end({});
}

void ExportPart::end(const QString& why)
{
  const bool images = image_queue_ != nullptr;
  ++request_;
  for (std::size_t k = 0; k < image_requested_; ++k)
    core_.cancel_render(export_slot + k);
  // Joining stops the job's TeX or waits for the saving to end.
  job_ = {};
  image_queue_.reset();
  image_pdf_.reset();
  exporting_ = false;
  if (why.isEmpty())
  {
    bar_->hide();
    core_.say(images                       ? tr("Saved %n slide image(s) in %1.", nullptr, image_saved_).arg(to_)
              : what_ == Exported::handout ? tr("Exported the handout to %1.").arg(to_)
                                           : tr("Exported the notes to %1.").arg(to_),
              10000);
    return;
  }
  show_bar(images                       ? tr("The slide images were not exported: %1").arg(why)
           : what_ == Exported::handout ? tr("The handout was not exported: %1").arg(why)
                                        : tr("The notes were not exported: %1").arg(why),
           tr("Close"));
}

} // namespace deck::app
