// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Theme previews (theme-previews.hpp).
#include "window-qt.hpp"

#include "window.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "theme-previews.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

QImage carried_preview(std::string_view theme, bool wide, int page)
{
  return QImage{QString{":/theme-previews/%1-%2-%3.png"}
                  .arg(theme.empty() ? QString{"default"} : qstr(theme), wide ? "169" : "43")
                  .arg(page)};
}

QString theme_label(std::string_view theme)
{
  if (theme.empty())
    return QCoreApplication::translate("Window", "Beamer's default");
  if (theme == "metropolis")
    return "Metropolis";
  if (theme == "moloch")
    return "Moloch";
  if (theme == "focus")
    return "Focus";
  return qstr(theme);
}

fs::path theme_cache(const WindowCore& core)
{
  const QString build_folder = core.window_options().build_folder;
  fs::path cache = build_folder.isEmpty() ? core.folders_in_use().cache : to_path(build_folder);
  if (cache.empty())
    cache = engine::fallback_cache();
  return cache;
}

ThemePreviews::ThemePreviews(WindowCore& core) : core_{core} {}

ThemePreviews::~ThemePreviews() { stop(); }

void ThemePreviews::stop_previews() { jobs_.clear(); }

void ThemePreviews::stop()
{
  jobs_.clear();
  installed_job_ = {};
}

namespace
{

/// A theme's preview deck built in `cache`, or why not. A "preset:<file>"
/// key builds the preset's look.
std::expected<fs::path, std::string> build_theme_preview(const fs::path& cache, const compile::Options& opt,
                                                         const std::string& theme, bool wide,
                                                         const std::stop_token& stop, const fs::path& templates,
                                                         const session::PreviewWords& words)
{
  std::vector<std::string> look;
  if (theme.starts_with("preset:"))
    if (auto bytes = engine::read_file(fs::path{theme.substr(7)}))
      if (auto preset = engine::read_preset(*bytes))
        look = std::move(preset->lines);
  return look.empty() ? session::theme_preview(cache, opt, theme, wide, stop, 1, templates, {}, words)
                      : session::theme_preview(cache, opt, session::starter_theme_for(look), wide, stop, 1, templates,
                                               look, words);
}

} // namespace

void ThemePreviews::request(const std::string& first, bool wide)
{
  const std::uint64_t id = ++request_;
  if (wide != preview_wide)
    gallery_pdfs.clear(); // the tiles were of the other shape
  preview_wide = wide;
  preview_theme = first;
  preview_pdf.reset();
  const std::set<std::string> carried = show_carried(first, wide);
  show_first(id, first, carried);
  const session::PreviewWords words = preview_words();
  start_builds(id, build_order(first, carried, words.language.empty()), wide, words);
}

std::set<std::string> ThemePreviews::show_carried(const std::string& first, bool wide)
{
  // Carried pictures show at once; TeX builds only themes without one.
  const qreal ratio = core_.slide_pixel_ratio();
  std::set<std::string> carried;
  for (const std::string_view t : grid_themes)
  {
    const QImage title = carried_preview(t, wide, 1);
    if (title.isNull())
      continue;
    carried.emplace(t);
    if (on_tile)
    {
      QImage tile = title.scaledToWidth(static_cast<int>(tile_width * ratio), Qt::SmoothTransformation);
      tile.setDevicePixelRatio(ratio);
      on_tile(std::string{t}, tile, false);
    }
    if (t != first)
      continue;
    if (on_preview_status)
      on_preview_status({});
    if (on_preview)
      for (const int shown : {1, 2})
      {
        QImage large = carried_preview(t, wide, shown);
        large.setDevicePixelRatio(ratio);
        on_preview(shown - 1, large);
      }
  }
  return carried;
}

void ThemePreviews::show_first(std::uint64_t id, const std::string& first, const std::set<std::string>& carried)
{
  if (carried.contains(first))
    return; // shown already
  if (const auto it = gallery_pdfs.find(first); it != gallery_pdfs.end())
    on_done({id, it->second, {}, first}); // built already: drawn large at once
  else if (on_preview_status)
  {
    on_preview_status(beamer::starter_engine(first).empty()
                        ? tr("Building a preview with your TeX…")
                        : tr("Building with LuaLaTeX: the first time, it makes a list of "
                             "your fonts, about a minute; after that it is quick."));
  }
}

session::PreviewWords ThemePreviews::preview_words() const
{
  // The title page in the new deck's language. Carried pictures are English,
  // so for another language they show only until TeX builds its own.
  session::PreviewWords words;
  words.language = preview_language;
  for (std::string* word : {&words.title, &words.author})
    if (const std::string said = preview_language.empty() ? std::string{} : deck_words(preview_language, *word);
        !said.empty())
      *word = said;
  return words;
}

std::vector<std::string> ThemePreviews::build_order(const std::string& first, const std::set<std::string>& carried,
                                                    bool in_english) const
{
  // The selected theme first, then those without a tile. Themes needing
  // LuaLaTeX go last unless chosen, because its first run spends about a
  // minute listing fonts.
  auto wanted = [&](std::string_view t) {
    return !(in_english && carried.contains(std::string{t})) && !gallery_pdfs.contains(std::string{t});
  };
  std::vector<std::string> order;
  if (wanted(first))
    order.push_back(first);
  for (const std::string_view t : grid_themes)
    if (t != first && wanted(t) && beamer::starter_engine(t).empty())
      order.emplace_back(t);
  for (const std::string_view t : grid_themes)
    if (t != first && wanted(t) && !beamer::starter_engine(t).empty())
      order.emplace_back(t);
  return order;
}

void ThemePreviews::start_builds(std::uint64_t id, std::vector<std::string> order, bool wide,
                                 const session::PreviewWords& words)
{
  const compile::Options opt = core_.session_options().compile;
  // A window given its own build folder (as tests are) keeps them there.
  const fs::path cache = theme_cache(core_);
  // New workers stop and join the old ones so two never build in one folder.
  // Four at once, each in its own folder, build 13 themes in seconds, not 35.
  jobs_.clear();
  auto queue = std::make_shared<const std::vector<std::string>>(std::move(order));
  auto next = std::make_shared<std::atomic<std::size_t>>(0);
  const std::size_t workers = std::min<std::size_t>(4, queue->size());
  const fs::path templates = templates_folder();
  for (std::size_t k = 0; k < workers; ++k)
    jobs_.emplace_back([this, id, queue, next, wide, opt, cache, templates, words](const std::stop_token& stop) {
      for (std::size_t i = next->fetch_add(1); i < queue->size(); i = next->fetch_add(1))
      {
        const std::string& theme = (*queue)[i];
        auto made = build_theme_preview(cache, opt, theme, wide, stop, templates, words);
        if (stop.stop_requested())
          return;
        Done done;
        done.id = id;
        done.theme = theme;
        if (made)
        {
          if (auto read = engine::read_file(*made))
            done.pdf = std::make_shared<const std::string>(std::move(*read));
          else
            done.why = read.error();
        }
        else
        {
          done.why = made.error();
        }
        // Through the window's inbox, whose lock the thread sanitizer can see,
        // unlike a queued Qt call. The jobs end before this object does.
        core_.post([this, done] { on_done(done); });
      }
    });
}

void ThemePreviews::on_done(const Done& done)
{
  if (done.id != request_)
    return; // asked again since: its job gives it
  const auto index = std::ranges::find(grid_themes, done.theme) - grid_themes.begin();
  if (!done.pdf)
  {
    if (on_tile_failed)
      on_tile_failed(done.theme, library_message(done.why));
    if (done.theme == preview_theme && on_preview_status)
      on_preview_status(tr("No preview: %1").arg(library_message(done.why)));
    return;
  }
  gallery_pdfs[done.theme] = done.pdf;
  const qreal ratio = core_.slide_pixel_ratio();
  // Tiles past their reserved slots are skipped, or their pictures would be
  // taken for an import's. Drawn at twice a tile's width, as carried ones are.
  if (on_tile && static_cast<std::size_t>(index) < grid_themes.size() &&
      static_cast<std::uint64_t>(index) < import_slot - tile_slot)
    core_.request_render(tile_slot + static_cast<std::uint64_t>(index), done.pdf, 0,
                         static_cast<int>(2 * tile_width * ratio));
  if (done.theme != preview_theme)
    return;
  preview_pdf = done.pdf;
  if (on_preview_status)
    on_preview_status({});
  if (on_preview)
  {
    const int width = static_cast<int>(preview_width * ratio);
    core_.request_render(preview_slot, done.pdf, 0, width);
    core_.request_render(preview_slot + 1, done.pdf, 1, width);
  }
}

void ThemePreviews::list_installed()
{
  if (installed_themes)
  {
    on_installed(*installed_themes);
  }
  else if (!installed_job_.joinable())
  {
    const engine::ToolSearch tools = core_.session_options().compile.tools;
    installed_job_ = std::jthread{[this, tools] {
      std::vector<std::string> found = engine::installed_themes(tools);
      core_.post([this, found = std::move(found)] {
        installed_themes = found;
        if (on_installed)
          on_installed(*installed_themes);
      });
    }};
  }
}

void ThemePreviews::tile_drawn(std::size_t index, const std::shared_ptr<const std::string>& from,
                               const pdf::Image& image)
{
  const std::string theme = grid_themes[index];
  if (const auto it = gallery_pdfs.find(theme);
      it != gallery_pdfs.end() && it->second == from && on_tile && !image.pixels.empty())
    on_tile(theme, to_qimage(image, core_.slide_pixel_ratio()), true);
}

void ThemePreviews::preview_drawn(int page, const std::shared_ptr<const std::string>& from, const pdf::Image& image)
{
  if (from == preview_pdf && on_preview && !image.pixels.empty())
    on_preview(page, to_qimage(image, core_.slide_pixel_ratio()));
}

} // namespace deck::app
