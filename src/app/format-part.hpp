// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The Format sidebar. Its Slide, Deck and Theme tabs show the selection's
// settings, the deck's settings and the deck's look. It is drawn again for
// each selection and each reading.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;
class ThemePreviews;
class LookImport;
namespace kit
{
struct ThemeOwn;
} // namespace kit

class FormatPart
{
  // Its words are the window's: one context, `Window`, for translators.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// The sidebar is made in `parent`, the window, which puts it in its
  /// place beside the slide. The picker's tiles are `previews`'; the
  /// Theme tab brings a look in and saves one with `look`.
  FormatPart(WindowCore& core, ThemePreviews& previews, LookImport& look, QWidget* parent);
  FormatPart(const FormatPart&) = delete;
  FormatPart& operator=(const FormatPart&) = delete;

  /// The sidebar, which scrolls: View ▸ Format shows and hides it.
  [[nodiscard]] QScrollArea* area() const;
  /// Draw the settings of the selection.
  void rebuild();
  /// Whether the colors and theme options TeX resolved for `s` are not
  /// those the sidebar was last given; they are given now.
  bool take_look(const session::Snapshot& s);
  /// The settings the sidebar shows, and a count that grows with each
  /// rebuild, so that a widget of an earlier one (losing focus as it goes)
  /// sends nothing.
  [[nodiscard]] const std::vector<beamer::Setting>& settings() const;
  [[nodiscard]] std::uint64_t generation() const;
  /// Give setting `i` of generation `generation` the value `value`.
  void apply_setting(std::uint64_t generation, std::size_t i, std::optional<std::string> value);

private:
  struct Pages;
  /// What a setting's control sends: its new value, or none.
  using Send = std::function<void(std::optional<std::string>)>;
  /// A theme option's key and value. No value removes the option; an empty
  /// inner value writes the key alone.
  using SetOption = std::function<void(std::string, std::optional<std::optional<std::string>>)>;
  using DefinedColours = std::map<std::string, std::array<int, 3>, std::less<>>;

  // The sidebar's body, made by rebuild.
  /// What the sidebar says with no deck open.
  QWidget* no_deck_body();
  /// The body, its tabs and their (empty) pages.
  Pages format_pages();
  /// A block's kind, as the Slide tab's heading names it.
  static QString block_kind_words(BlockKind kind);
  /// The heading of the selection's group: its kind and its place.
  static QString selection_heading(const session::Selection& selection, const std::vector<session::FrameItem>& frames);
  /// The group of settings for target `t`, made on its page the first time.
  QFormLayout* settings_group(Pages& pages, beamer::Target t, const std::optional<session::Selection>& selection,
                              const std::vector<session::FrameItem>& frames);
  /// Setting `i`'s row in `form`: its label and its control.
  void add_setting(QFormLayout* form, QWidget* body, std::size_t i, std::uint64_t generation);
  /// What a choice not set says, for setting `id`: what Beamer does then.
  static QString unset_words(std::string_view id);
  /// How choice `c` of setting `id` reads in its pop-up: some in words, an
  /// aspect ratio as a ratio, the rest as written.
  static QString choice_words(std::string_view id, std::string_view c);
  QComboBox* choice_box(const beamer::Setting& s, const QString& name, QWidget* body, const Send& send);
  /// The item of `combo` for the value `s` has written, added when not
  /// among its choices.
  static int written_choice(QComboBox* combo, const beamer::Setting& s);
  /// A field for text, a number, a length or slides, with a box to turn
  /// on a frame option that may stand alone.
  QWidget* text_field(const beamer::Setting& s, const QString& name, QWidget* body, const Send& send);
  /// Picture… beside the title graphic's field.
  void add_picture_button(QWidget* row, QLineEdit* edit, const QString& name, QHBoxLayout* h, const Send& send);
  /// The Slide tab's notes, the Theme tab, and the pages' last touches.
  void finish_pages(Pages& pages, bool title_page);
  /// The table of `selection`, `table`, its cells as a grid; a cell typed
  /// in is written to the source.
  QWidget* table_grid(const session::Selection& selection, const Block& table, QWidget* parent);
  /// A cell typed in the grid of rebuild `generation`, written.
  void cell_typed(std::uint64_t generation, const QTableWidgetItem* item);
  void replace_format_body(QWidget* body);
  /// The tab shown, and where each was scrolled to, kept over rebuilds.
  void keep_tab_places(QTabWidget* tabs);
  void keep_scroll_place(QScrollArea* scroll);
  /// The Theme tab, and the picker its Change… opens.
  QWidget* theme_group(QWidget* parent);
  /// A theme line's options (`\usetheme[…]{…}`): a control for each the
  /// theme file declares, and the list as written.
  void add_theme_options(QGroupBox* box, QFormLayout* form, std::string_view bytes, const Node& tree,
                         const std::string& command, bool always);
  void add_theme_option(QWidget* holder, QFormLayout* rows, const std::string& command, const beamer::ThemeOption& o,
                        const std::optional<std::optional<std::string>>& now, const SetOption& set);
  QComboBox* theme_option_choice(QWidget* holder, const QString& object, const beamer::ThemeOption& o,
                                 const std::optional<std::optional<std::string>>& now, const SetOption& set);
  /// Import… and Save…: a look brought in, and this one saved.
  void add_look_buttons(QGroupBox* box, QFormLayout* form);
  /// The color, font, inner and outer themes, each with its options.
  void add_part_themes(QGroupBox* box, QFormLayout* form, std::string_view bytes, const Node& tree);
  void add_part_theme(QGroupBox* box, QFormLayout* form, std::string_view bytes, const Node& tree, const QString& label,
                      const char* object, std::string_view command, std::span<const std::string_view> names);
  /// The files that compile alone, and their look brought in line.
  void add_other_preambles(QWidget* container, QVBoxLayout* stack);
  static QString other_preambles_words(int files, const QStringList& differing, const QString& root_name);
  /// Layout: Beamer's templates, each a choice.
  void add_layout_group(QWidget* container, QVBoxLayout* stack, std::string_view bytes, const Node& tree);
  QComboBox* add_template_row(QGroupBox* layout_box, QFormLayout* layout_form, const std::string& name,
                              const QString& label, const std::vector<std::pair<std::string, QString>>& choices,
                              const kit::ThemeOwn& own, const beamer::TemplateUse* last, int at);
  /// Another template…, for the rest the catalog has.
  void add_more_templates(QGroupBox* layout_box, QFormLayout* layout_form,
                          const std::shared_ptr<const session::ThemeCatalogue>& catalogue,
                          const std::set<std::string, std::less<>>& shown);
  /// Fonts: a size and a style for each.
  void add_fonts_group(QWidget* container, QVBoxLayout* stack, std::string_view bytes, const Node& tree);
  QComboBox* add_font_row(QGroupBox* fonts_box, QFormLayout* fonts_form,
                          const std::shared_ptr<const beamer::ResolvedLook>& resolved, const std::string& font_name,
                          const QString& label, const beamer::FontUse* last, int at);
  QComboBox* font_size_box(QWidget* row, const std::string& font_name, const beamer::ResolvedFont* resolved_font,
                           const beamer::FontUse* last);
  QComboBox* font_style_box(QWidget* row, const std::string& font_name, const beamer::ResolvedFont* resolved_font,
                            const beamer::FontUse* last);
  /// Font `name`'s size and style as chosen, each written with the other
  /// as the file has it then.
  void write_font(const std::string& name, const QComboBox* size, const QComboBox* style);
  /// Colors: a swatch for each one's text and fill.
  void add_colours_group(QWidget* container, QVBoxLayout* stack, std::string_view bytes, const Node& tree);
  void add_colour_row(QGroupBox* box, QFormLayout* form, const std::vector<beamer::ColourUse>& uses,
                      const DefinedColours& defined, const std::string& colour, const QString& label, bool with_fg,
                      bool with_bg);
  QPushButton* colour_swatch(QWidget* row, const DefinedColours& defined, const std::string& colour, bool foreground,
                             const std::optional<std::string>& value);
  /// A swatch drawn in `rgb`: the theme's own with a dashed edge.
  void paint_swatch(QPushButton* b, const std::string& colour, bool foreground, const std::array<int, 3>& rgb,
                    bool from_theme);
  void choose_theme();
  /// The theme chosen in the picker's `grid` used, its files copied
  /// beside the deck when the app carries it.
  void use_chosen_theme(const QListWidget* grid, QDialog* dialog);
  /// A grid of every starter theme's tile, then every installed theme's,
  /// `current` selected; it starts the previews and stops them when it goes.
  QListWidget* theme_grid(QWidget* parent, const std::string& current, bool wide);
  /// The previews drawn on `grid`'s tiles as they come.
  void watch_grid_previews(QListWidget* grid);

  WindowCore& core_;
  ThemePreviews& previews_;
  LookImport& look_;
  QScrollArea* format_area{nullptr};
  /// The tab shown, and where each tab was scrolled to, kept over rebuilds.
  int format_tab{0};
  std::map<QString, int> format_scroll;
  /// The resolved colors and theme options the sidebar was last built with.
  std::shared_ptr<const beamer::ResolvedLook> colours_shown;
  std::shared_ptr<const session::ThemeCatalogue> options_shown;
  /// The settings for the selection, what they act on, and the rebuild
  /// they are of.
  std::vector<beamer::Setting> format_settings;
  session::FormatTarget format_at;
  std::uint64_t format_generation{0};
};

} // namespace deck::app
