// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Theme previews for New Deck and the theme picker. Carried pictures show at
// once. For other themes TeX builds a small deck, four at a time with the
// selected theme first, and caches it.
//
// Include after window-qt.hpp, `import std;`, `import deck.engine;`,
// `import deck.pdf;`, `import deck.session;` and window-core.hpp: this
// header includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;

/// A carried picture of a starter theme, page 1 its title page and 2 a frame;
/// null if none.
QImage carried_preview(std::string_view theme, bool wide, int page);
/// A theme as the grid and the Theme group name it.
QString theme_label(std::string_view theme);
/// Where previews and theme colors are built: the window's build folder when
/// it has one, as in tests, else the cache.
std::filesystem::path theme_cache(const WindowCore& core);

class ThemePreviews
{
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  explicit ThemePreviews(WindowCore& core);
  /// Stops the jobs and waits for them.
  ~ThemePreviews();
  ThemePreviews(const ThemePreviews&) = delete;
  ThemePreviews& operator=(const ThemePreviews&) = delete;

  /// Builds previews of `grid_themes` in `wide` or 4:3, starting with
  /// `first`, which is drawn large.
  void request(const std::string& first, bool wide);
  /// Passes the installed themes to `on_installed`, listing them first if
  /// needed.
  void list_installed();
  /// Stops the jobs building previews and waits for them.
  void stop_previews();
  /// Stops every job, including the one listing installed themes, and waits.
  void stop();
  /// A picture the renderer drew of `from`, for tile `index` or the large
  /// view's `page`.
  void tile_drawn(std::size_t index, const std::shared_ptr<const std::string>& from, const pdf::Image& image);
  void preview_drawn(int page, const std::shared_ptr<const std::string>& from, const pdf::Image& image);

  /// The theme drawn large, and its PDF once built.
  std::string preview_theme;
  /// The new deck's locale, empty for English, which the previews use.
  std::string preview_language;
  std::shared_ptr<const std::string> preview_pdf;
  bool preview_wide{true};
  /// Each theme's PDF, as the job gave it, for its tile.
  std::map<std::string, std::shared_ptr<const std::string>> gallery_pdfs;
  /// The grid's themes in order: the starter themes, then in the picker the
  /// installed ones TeX can load.
  std::vector<std::string> grid_themes;
  /// The installed themes, once listed.
  std::optional<std::vector<std::string>> installed_themes;

  /// Set while a dialog shows previews. The large view gets page 0 or 1, or
  /// a status instead.
  std::function<void(int, const QImage&)> on_preview;
  std::function<void(const QString&)> on_preview_status;
  /// A theme's tile, or why it has none. `built` means TeX made it here.
  std::function<void(const std::string&, const QImage&, bool built)> on_tile;
  std::function<void(const std::string&, const QString&)> on_tile_failed;
  /// The open grid's handler for the installed themes.
  std::function<void(const std::vector<std::string>&)> on_installed;

private:
  /// A built preview PDF, or why not, for request `id`.
  struct Done
  {
    std::uint64_t id{0};
    std::shared_ptr<const std::string> pdf;
    std::string why;
    std::string theme;
  };
  void on_done(const Done& done);
  /// Shows carried pictures as tiles and returns the themes that have one.
  std::set<std::string> show_carried(const std::string& first, bool wide);
  /// Draws `first` large at once if built before, else shows a status.
  void show_first(std::uint64_t id, const std::string& first, const std::set<std::string>& carried);
  /// The title page's words and setup in `preview_language`.
  session::PreviewWords preview_words() const;
  /// The themes TeX builds, in the order it builds them.
  std::vector<std::string> build_order(const std::string& first, const std::set<std::string>& carried,
                                       bool in_english) const;
  /// Builds the previews of `order`, four at once, for request `id`.
  void start_builds(std::uint64_t id, std::vector<std::string> order, bool wide, const session::PreviewWords& words);

  WindowCore& core_;
  std::vector<std::jthread> jobs_;
  std::uint64_t request_{0};
  std::jthread installed_job_;
};

} // namespace deck::app
