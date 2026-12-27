// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The notice bars under the source, a part of the window. Each says
// something from the latest reading or build that the user can act on, with
// buttons to do it.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;
struct TexJobResult;

class NoticeBars
{
  // Its words are the window's: one context, `Window`, for translators.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// Each bar is made in `source_box` when the window asks for it, since the
  /// source's widgets are made in the order they sit.
  NoticeBars(WindowCore& core, QWidget* source_box);
  NoticeBars(const NoticeBars&) = delete;
  NoticeBars& operator=(const NoticeBars&) = delete;

  /// Offers back, one file at a time, unsaved edits kept from a crash.
  [[nodiscard]] QWidget* make_rescued_bar();
  /// Offers the package for a file TeX lacks; nothing installs unasked.
  [[nodiscard]] QWidget* make_package_bar();
  /// Says which engine a build guessed from what the deck loads, and
  /// writes it into the deck if the user agrees.
  [[nodiscard]] QWidget* make_engine_bar();
  /// What to change for text pdfLaTeX cannot set or fonts ctex cannot find.
  [[nodiscard]] QWidget* make_fonts_bar();
  /// Programs the deck's TeX was refused: decks run none unless allowed.
  [[nodiscard]] QWidget* make_programs_bar();
  /// File ▸ Programs This Deck May Run, added to `file`.
  void add_programs_menu(QMenu* file);

  /// The bars and the Programs menu for the deck as now read.
  void update();
  /// The bars' colors, from the window's (`WindowCore::tint_bars`).
  void tint(const QColor& attention, const QColor& offer);
  /// A package installed into TeX for a build that lacked it, or why not.
  void package_installed(const TexJobResult& result);
  /// A deck is asked to open: a guess dismissed is said again for it.
  void undismiss_engine();
  /// The deck at `root` is opening as the window's `round`th, so font
  /// failures from another deck are not shown for it.
  void fonts_of(const std::filesystem::path& root, std::uint64_t round);
  /// Has macOS download `names`, then runs `then`. A font still missing
  /// afterward failed, whatever macOS said.
  void download_fonts(std::vector<std::string> names, std::function<void()> then);

private:
  void update_rescued_bar();
  /// Whether the TeX in `bin` may be offered a package: the one this app
  /// installed, or a TeX Live of the user's that they can change.
  [[nodiscard]] bool offers_packages(const std::filesystem::path& bin) const;
  void update_package_bar();
  /// What the latest build lacked that a package installs, a `file` or the
  /// Cyrillic fonts, and the TeX's `bin` folder.
  void look_for_missing_file(std::optional<std::string>& file, bool& cyrillic, std::filesystem::path& bin) const;
  /// Whether to offer upLaTeX for a Japanese deck, and into which `bin`.
  void look_for_uplatex(std::filesystem::path& bin);
  /// The package bar's words, for upLaTeX, the Cyrillic fonts, or else the
  /// missing file.
  void say_package_offer();
  void start_package_install();
  void update_engine_bar();
  void keep_engine();
  void update_fonts_bar();
  struct FontsOffer;
  void show_fonts_offer(const FontsOffer& offer);
  /// Forgets failed downloads once the latest build no longer stops on one.
  void forget_stale_not_downloaded();
  /// Offers fonts macOS did not download or a build waits on; false when
  /// there are none.
  bool offer_awaited_fonts(FontsOffer& offer);
  /// Buttons to have macOS download `names`, to open Font Book, and for ctex
  /// to use TeX Live's fonts.
  void offer_download(FontsOffer& offer, const QStringList& names, const QString& button, const QString& tip);
  /// Button `k` gives ctex TeX Live's own Chinese fonts, fontset=fandol.
  void offer_fandol(FontsOffer& offer, std::size_t k);
  /// While the build waits on fonts, a button to build without them.
  void offer_build_without(FontsOffer& offer);
  /// What to do about `c`, a character pdfLaTeX could not set, by its
  /// writing system; `bytes` and `tree` the deck's root file.
  void offer_unset_character(FontsOffer& offer, char32_t c, const std::string& bytes, const Node& tree);
  void offer_chinese(FontsOffer& offer, const QString& shown);
  void offer_japanese(FontsOffer& offer, const QString& shown);
  void offer_korean(FontsOffer& offer, char32_t c, const QString& shown, const std::string& bytes, const Node& tree);
  void offer_other_script(FontsOffer& offer, char32_t c, const QString& shown);
  /// What to do about a font build `b` could not find.
  void offer_missing_font(FontsOffer& offer, const compile::Built& b, const std::string& bytes, const Node& tree);
  [[nodiscard]] engine::Programs open_deck_programs() const;
  void update_programs_bar();
  void update_programs_menu();
  /// Let the open deck run `p`; any program only once the user confirms.
  void allow_programs(engine::Programs p);
  void set_programs(engine::Programs p);

  WindowCore& core_;
  QWidget* source_box_{nullptr};

  QWidget* rescued_bar_{nullptr};
  QLabel* rescued_label_{nullptr};

  QWidget* package_bar_{nullptr};
  QLabel* package_label_{nullptr};
  QPushButton* package_button_{nullptr};
  std::string package_file_;
  /// Or upLaTeX and its Japanese fonts, which that TeX comes without.
  bool package_uplatex_{false};
  /// Or the Cyrillic fonts, whose metrics no package holds by name.
  bool package_cyrillic_{false};
  std::filesystem::path package_bin_;
  /// Whether that TeX is the user's own: said in the offer.
  bool package_theirs_{false};

  QWidget* engine_bar_{nullptr};
  QLabel* engine_label_{nullptr};
  QPushButton* engine_button_{nullptr};
  /// The reading Keep was clicked on. Readings up to it lack the line and
  /// still guess, so their late snapshots must not bring the bar back.
  /// Readings grow across decks.
  std::uint64_t engine_kept_through_{0};
  /// The deck whose guess was dismissed; no bar for it until a deck opens.
  std::filesystem::path engine_dismissed_;

  /// Text or fonts a build could not set, or fonts macOS did not download,
  /// with up to four buttons, each an edit or an action that fixes it.
  QWidget* fonts_bar_{nullptr};
  QLabel* fonts_label_{nullptr};
  std::array<QPushButton*, 4> fonts_buttons_{};
  std::array<session::RootEdit, 4> fonts_fixes_{};
  std::array<std::function<void()>, 4> fonts_actions_{};
  /// Fonts still missing after macOS said it was done, and its reason if
  /// any. Shown while the latest build stops on one, until another deck
  /// opens.
  QStringList fonts_not_downloaded_;
  QString fonts_not_downloaded_why_;
  /// The deck they belong to, since the window may still show the last one.
  std::filesystem::path fonts_root_;
  /// The window's open count at the last `fonts_of`, so a failed download
  /// is shown only for its own deck.
  std::uint64_t open_round_{0};
  /// A download asked for and not yet over: the bar waits for it.
  bool fonts_downloading_{false};

  /// Says a build's TeX was refused a program and offers what the deck may
  /// be allowed. The File menu shows and changes the level.
  QWidget* programs_bar_{nullptr};
  QLabel* programs_label_{nullptr};
  QPushButton* programs_safe_button_{nullptr};
  QPushButton* programs_any_button_{nullptr};
  QMenu* programs_menu_{nullptr};
};

} // namespace deck::app
