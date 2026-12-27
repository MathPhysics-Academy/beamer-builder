// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Saving a deck's look as a preset or theme file, and importing one from
// another deck, a preset, theme files or a compiled PDF. Imports are
// reviewed line by line before they are applied.
//
// Include after window-qt.hpp, `import std;` and the deck modules
// (deck.beamer, deck.pdf): this header includes nothing (see
// window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;

class LookImport
{
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  explicit LookImport(WindowCore& core);
  /// Stops the job working out a theme's colors and waits for it.
  ~LookImport();
  LookImport(const LookImport&) = delete;
  LookImport& operator=(const LookImport&) = delete;

  /// Reviews a look's lines, each kept or left out, then applies them.
  /// `files` in `from_folder` are copied beside the deck with the look.
  void review_look(const QString& from, std::vector<beamer::LookLine> lines,
                   const std::filesystem::path& from_folder = {}, std::vector<std::filesystem::path> files = {});
  void import_look_from_deck();
  void import_look_from_preset(const std::filesystem::path& file);
  void import_theme_files();
  /// Import ▸ From a PDF. The PDF's layout is matched against the themes the
  /// app has pictures of, and the chosen theme is recolored to match.
  void import_look_from_pdf();
  /// A page the renderer drew of the PDF `from`, the `k`th asked for.
  void page_drawn(std::size_t k, const std::shared_ptr<const std::string>& from, const pdf::Image& image);
  void save_look_as_preset();
  void save_look_as_theme_file();
  /// Stops the job working out a theme's colors and waits for it.
  void stop();

private:
  struct ImportColours
  {
    std::string theme;
    std::expected<beamer::ResolvedColours, std::string> colours;
    beamer::Furniture found;
    beamer::Furniture reference;
    std::filesystem::path carried_folder; // the carried theme's files, written there
    std::vector<std::filesystem::path> carried;
  };
  struct Candidate;
  /// The theme files a look uses, listed in the review to be copied beside
  /// the deck in `here` unless already there.
  QListWidget* add_look_files(QDialog* dialog, QVBoxLayout* column, const std::vector<std::filesystem::path>& files,
                              const std::filesystem::path& here);
  /// Copies the ticked files from `from_folder` to `here`. False, after
  /// saying why, when one fails.
  bool copy_ticked_files(const QListWidget* file_list, const std::filesystem::path& from_folder,
                         const std::filesystem::path& here);
  /// The review's Apply: copies the ticked files and applies the ticked lines.
  void apply_reviewed(QDialog* dialog, const QListWidget* list, const QListWidget* file_list,
                      const std::filesystem::path& from_folder, const std::vector<beamer::LookLine>& lines);
  void on_import_pages();
  /// The themes whose frames are most like the PDF's furniture `found`,
  /// best first, six at most.
  std::vector<Candidate> pdf_candidates(const beamer::Furniture& found, bool wide);
  /// The window choosing among `candidates`, beside the PDF's page `shown`.
  void show_pdf_matches(const pdf::Image& shown, bool wide, const beamer::Furniture& found,
                        std::vector<Candidate> candidates);
  QListWidget* add_candidate_list(QDialog* dialog, bool wide, const std::vector<Candidate>& candidates);
  /// Works out the chosen theme's colors with TeX off the window's thread,
  /// then recolors it in on_import_colours.
  void use_pdf_match(QDialog* dialog, const QListWidget* list, const std::vector<Candidate>& candidates,
                     const beamer::Furniture& found);
  void on_import_colours(ImportColours& done);
  /// Asks for a name and passes it, trimmed, to `done`, which says why when
  /// it cannot be used.
  void ask_name(const QString& title, const QString& label, const QString& start,
                std::function<std::optional<QString>(const QString&)> done);

  WindowCore& core_;
  std::shared_ptr<const std::string> import_pdf;
  QString import_pdf_name;
  std::vector<std::optional<pdf::Image>> import_pages;
  /// One at a time: no other is started until its result is handled.
  std::jthread import_job;
  /// A preset name refused as already there: saving it again replaces it.
  QString last_preset_refused;
};

} // namespace deck::app
