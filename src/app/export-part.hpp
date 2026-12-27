// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// File ▸ Export, a part of the window: its menu, its bar under the source,
// and the job that writes what it makes.
//
// One export runs at a time, from the build on screen. Handouts and notes
// pages are built as variants from the same bytes; slide pictures are drawn
// by the renderer a little ahead of the job that saves them.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;

class ExportPart
{
  // Shares the window's translation context.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// Makes the bar in `source_box`; the window adds it to that box's layout.
  ExportPart(WindowCore& core, QWidget* source_box);
  /// Stops the job.
  ~ExportPart();
  ExportPart(const ExportPart&) = delete;
  ExportPart& operator=(const ExportPart&) = delete;

  [[nodiscard]] QWidget* bar() const { return bar_; }
  /// File ▸ Export, added to `file`.
  void add_menu(QMenu* file);
  /// The bar's colors, from the window's (`WindowCore::tint_bars`).
  void tint(const QColor& attention, const QColor& offer);
  /// A picture the renderer drew for an export slot, from `kit::export_slot` up.
  void on_rendered(const pdf::RenderJob& job, const pdf::Image& image);
  /// Stops and joins the job before the window it reports to goes away.
  void stop();

private:
  struct Done
  {
    std::uint64_t id{0};
    /// Images saved so far; with `finished`, the export is over.
    int count{0};
    bool finished{false};
    std::string why;
  };
  /// The PDF a running export writes, for its messages. Slide images report
  /// through their queue instead.
  enum class Exported
  {
    handout,
    notes
  };
  /// The pictures drawn and not yet saved, each with its file.
  struct ImageQueue
  {
    std::mutex mutex;
    std::condition_variable_any ready;
    std::deque<std::pair<std::filesystem::path, pdf::Image>> images;
  };

  /// The build to export, or null after saying why in the status bar.
  [[nodiscard]] std::shared_ptr<const session::Result> source();
  /// Where to save the file name `suggested`; empty when none was chosen.
  [[nodiscard]] std::filesystem::path choose_file(const QString& title, const QString& suggested,
                                                  const QString& filter);
  void export_slides();
  void export_variant(compile::VariantOptions v);
  void export_images(bool last_steps);
  /// Runs on the export's thread, saving the `total` images of export `id`
  /// as PNG files as they arrive in `queue`.
  void save_images(const std::stop_token& stop, std::uint64_t id, ImageQueue& queue, int total);
  void request_images();
  void on_done(const Done& done);
  /// Ends the current export; `why` is empty on success.
  void end(const QString& why);
  void show_bar(const QString& text, const QString& button);

  WindowCore& core_;
  QWidget* bar_{nullptr};
  QLabel* label_{nullptr};
  QPushButton* button_{nullptr};
  std::jthread job_;
  std::uint64_t request_{0};
  bool exporting_{false};
  Exported what_{Exported::handout};
  QString to_;
  std::shared_ptr<ImageQueue> image_queue_;
  std::shared_ptr<const std::string> image_pdf_;
  /// The pages to draw (1-based), each saved as the next numbered file.
  std::vector<int> image_pages_;
  std::size_t image_requested_{0};
  int image_saved_{0};
  std::filesystem::path image_folder_;
  std::string image_stem_;
};

} // namespace deck::app
