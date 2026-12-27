// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The window's TeX jobs (tex-jobs.hpp).
#include "window-qt.hpp"

#include "window.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "window-core.hpp"
#include "window-kit.hpp"

#include "settings-dialog.hpp"
#include "tex-jobs.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

TexJobs::TexJobs(WindowCore& core) : core_{core} {}

TexJobs::~TexJobs() { stop(); }

void TexJobs::stop()
{
  job_ = {};
  check_job_ = {};
}

fs::path TexJobs::root() const
{
  const engine::Folders& folders = core_.folders_in_use();
  return folders.presets.empty() ? fs::path{} : folders.presets / "tex";
}

void TexJobs::post(Event e)
{
  core_.post([this, e = std::move(e)] { on_event(e); });
}

void TexJobs::check(engine::ToolSearch where)
{
  if (check_busy_)
  {
    check_next_ = std::move(where);
    return;
  }
  check_busy_ = true;
  check_job_ = std::jthread{[this, where = std::move(where)] {
    QStringList lines;
    bool any = false;
    for (const char* name : {"pdflatex", "xelatex", "lualatex"})
    {
      const engine::ToolCheck c = engine::check_tool(name, where);
      if (c.found && c.problem.empty())
      {
        any = true;
        lines << QString{"<b>%1</b>: %2<br><small>%3</small>"}.arg(name, from_path(c.found->program).toHtmlEscaped(),
                                                                   qstr(c.version).toHtmlEscaped());
      }
      else
      {
        lines << QString{"<b>%1</b>: %2"}.arg(name, library_message(c.problem).toHtmlEscaped());
      }
    }
    if (!any)
      lines << tr("No TeX found. Add the folder its programs are in<br>"
                  "(for MacTeX, /Library/TeX/texbin), or install TeX.");
    post({Event::Kind::checked, any ? 1 : 0, {lines.join("<br>"), {}}});
  }};
}

void TexJobs::install_tex()
{
  if (busy_ || root().empty())
    return;
  busy_ = true;
  const fs::path into = root();
  auto hook = core_.window_options().install_tex;
  job_ = std::jthread{[this, into, hook](const std::stop_token& stop) {
    Event done{Event::Kind::installed, 100, {}};
    int last = -1;
    auto percent = [&](int p) {
      if (p == last)
        return;
      last = p;
      post({Event::Kind::progress, p, {}});
    };
    if (hook)
    {
      done.result = hook(from_path(into), percent);
    }
    else
    {
      const auto bin = engine::install_tinytex(
        into,
        [&](engine::InstallStep step, std::uint64_t n, std::optional<std::uint64_t> total) {
          // The download is most of the work; checking and unpacking finish it.
          const int p = step != engine::InstallStep::downloading ? 99
                        : total && *total > 0                    ? static_cast<int>(n * 98 / *total)
                                                                 : 0;
          percent(p);
        },
        stop);
      if (bin)
        done.result.value = from_path(*bin);
      else
        done.result.error = library_message(bin.error());
    }
    post(std::move(done));
  }};
}

void TexJobs::install_packages(fs::path bin, std::string file, std::vector<std::string> several, QString called,
                               engine::TexOwner owner)
{
  busy_ = true;
  auto hook = core_.window_options().install_package;
  job_ = std::jthread{[this, bin = std::move(bin), file = std::move(file), hook, several = std::move(several),
                       called = std::move(called), owner](const std::stop_token& stop) {
    Event done{Event::Kind::package, 100, {}};
    if (hook)
    {
      done.result = hook(from_path(bin), qstr(file));
    }
    else if (!several.empty())
    {
      if (const auto p = engine::install_packages(bin, several, stop, owner))
        done.result.value = called;
      else
        done.result.error = library_message(p.error());
    }
    else if (const auto p = engine::install_package_for(bin, file, stop, owner))
    {
      done.result.value = qstr(*p);
    }
    else
    {
      done.result.error = library_message(p.error());
    }
    post(std::move(done));
  }};
}

void TexJobs::move_data(engine::MovePlan plan)
{
  busy_ = true;
  job_ = std::jthread{[this, plan = std::move(plan)](const std::stop_token& stop) {
    int last = -1;
    auto progress = [&](std::uintmax_t done, std::uintmax_t total) {
      const int p = total == 0 ? 100 : static_cast<int>(done * 100 / total);
      if (p == last)
        return;
      last = p;
      post({Event::Kind::move_progress, p, {}});
    };
    Event done{Event::Kind::moved, 100, {}};
    if (const auto r = engine::move_data(plan, progress, stop); !r)
      done.result.error = library_message(r.error());
    post(std::move(done));
  }};
}

void TexJobs::on_event(const Event& e)
{
  auto job_over = [this] {
    busy_ = false;
    if (job_.joinable())
      job_.join();
  };
  switch (e.kind)
  {
    case Event::Kind::progress:
      core_.settings_dialog().tex_progress(e.percent);
      core_.say(tr("Downloading TeX… %1%").arg(e.percent), 3000);
      return;
    case Event::Kind::installed:
      job_over();
      core_.settings_dialog().tex_installed(e.result);
      return;
    case Event::Kind::package:
      job_over();
      core_.package_installed(e.result);
      return;
    case Event::Kind::move_progress:
      core_.say(tr("Moving the data… %1%").arg(e.percent), 3000);
      return;
    case Event::Kind::checked:
      check_busy_ = false;
      if (check_job_.joinable())
        check_job_.join();
      // Choices changed while it ran: that answer is stale.
      if (std::optional<engine::ToolSearch> next = std::exchange(check_next_, std::nullopt))
      {
        check(std::move(*next));
        return;
      }
      core_.settings_dialog().tex_checked(e.percent == 1, e.result.value);
      return;
    case Event::Kind::moved:
      job_over();
      core_.settings_dialog().data_moved(e.result.error);
      return;
  }
}

} // namespace deck::app
