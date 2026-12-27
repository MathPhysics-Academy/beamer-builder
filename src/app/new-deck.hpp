// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// File ▸ New Deck: a gallery of themes, presets and whole decks to start
// from, with the deck's name, file layout and place along the bottom.
//
// Include after window-qt.hpp, `import std;` and the deck modules: this
// header includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;
class ThemePreviews;

class NewDeck
{
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// `previews` draws the tiles. The window keeps it and this part alive
  /// until its widgets are gone.
  NewDeck(WindowCore& core, ThemePreviews& previews);
  NewDeck(const NewDeck&) = delete;
  NewDeck& operator=(const NewDeck&) = delete;

  /// Opens the dialog, or raises it when it is already open.
  void show();

private:
  struct Tile;
  struct Section;
  struct Form;
  void make_frame(Form& f);
  void add_heading_and_gallery(Form& f);
  std::vector<Section> gallery_sections(Form& f);
  Section my_presets(Form& f);
  /// Fills `sections` from `first` on with Beamer's, popular and carried themes.
  static void add_starter_themes(std::vector<Section>& sections, std::size_t first);
  static void add_whole_decks(Section& decks);
  void add_sections(Form& f, const std::vector<Section>& sections);
  /// Shown instead of the presets' grid when there are none.
  void add_how_to_make_presets(Form& f);
  /// Keeps the sidebar and the page in step.
  static void follow_sections(const Form& f);
  /// The pictures the app carries on the tiles, in `wide` or 4:3.
  void show_pictures(const Form& f, bool wide);
  /// Has TeX build previews for tiles without a picture, again when the
  /// shape changes.
  void start_previews(const std::shared_ptr<Form>& f);
  void add_details(const std::shared_ptr<Form>& f);
  void add_layout_box(Form& f);
  void add_place(Form& f, QGridLayout* details);
  void add_deck_language(Form& f, QGridLayout* details);
  void add_bottom(Form& f);
  /// Updates the summary and enabled state for what the dialog holds now.
  void update_form(Form& f);
  void connect_form(const std::shared_ptr<Form>& f);
  /// Makes `now` the only chosen tile, scrolls to it and builds its preview.
  void tile_chosen(Form& f, QListWidget* g, QListWidgetItem* now);
  void language_chosen(Form& f);
  /// Writes the deck's files and opens it.
  void create_deck(Form& f);

  WindowCore& core_;
  ThemePreviews& previews_;
};

} // namespace deck::app
