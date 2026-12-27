// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// File ▸ New Deck (new-deck.hpp).
#include "window-qt.hpp"

#include "window.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "new-deck.hpp"
#include "theme-previews.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

NewDeck::NewDeck(WindowCore& core, ThemePreviews& previews) : core_{core}, previews_{previews} {}

namespace
{

/// The app's language when a deck can be set up for it, else empty for English.
std::string default_deck_language()
{
  const std::string running = running_language().toStdString();
  for (const std::string_view wanted :
       {std::string_view{running}, std::string_view{running}.substr(0, running.find('_'))})
    for (const auto& [locale, babel] : beamer::starter_languages)
      if (locale == wanted)
        return std::string{locale};
  return {};
}

/// A picture the app carries, as a tile shows it: twice a tile's width.
QPixmap tile_picture(const QImage& image, qreal ratio)
{
  if (image.isNull())
    return QPixmap{};
  QImage scaled = image.scaledToWidth(static_cast<int>(2 * tile_width * ratio), Qt::SmoothTransformation);
  scaled.setDevicePixelRatio(ratio);
  return QPixmap::fromImage(scaled);
}

/// A label for `field` at `row`, `column` of `details`. As the field's
/// buddy it names the field for VoiceOver and gets DeckStyle's text lift.
void add_label(QWidget* main, QGridLayout* details, const QString& text, int row, int column, QWidget* field)
{
  auto* l = new QLabel{text, main};
  l->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  l->setBuddy(field);
  details->addWidget(l, row, column);
}

/// The folder name a title makes. Accents are dropped after decomposing, so
/// "Charla sin título" gives charla-sin-titulo, not charla-sin-t-tulo.
QString folder_slug(const QString& t)
{
  QString out;
  for (const auto those = t.toLower().normalized(QString::NormalizationForm_D); const QChar c : those)
  {
    if (c.category() == QChar::Mark_NonSpacing)
      continue;
    if (c.isLetterOrNumber() && c.unicode() < 128)
      out += c;
    else if (!out.isEmpty() && !out.endsWith('-'))
      out += '-';
  }
  while (out.endsWith('-'))
    out.chop(1);
  return out.isEmpty() ? QString{"deck"} : out;
}

/// Scrolls tile `now` into view after a keyboard or test choice. Its section
/// heading goes to the top when the tile still fits under it, so the sidebar
/// names the right section.
void scroll_to_tile(QScrollArea* scroll, const QListWidget* g, QListWidgetItem* now)
{
  const QRect r = g->visualItemRect(now);
  const int top = g->mapTo(scroll->widget(), r.topLeft()).y();
  const int bottom = top + r.height();
  QScrollBar* bar = scroll->verticalScrollBar();
  const int view = scroll->viewport()->height();
  if (top < bar->value() || bottom > bar->value() + view)
  {
    const auto* heading = qobject_cast<QLabel*>(g->property("heading").value<QObject*>());
    if (heading != nullptr && bottom - heading->y() <= view)
      bar->setValue(heading->y());
    else
      scroll->ensureVisible(0, (top + bottom) / 2, 0, r.height() / 2 + 12);
  }
}

} // namespace

/// A tile of the gallery: a theme, a preset or a whole deck.
struct NewDeck::Tile
{
  QString key; // the theme ("" the default), or "template:<id>"
  QString name;
  QString detail;
  QString about; // the tooltip
};

/// A section of the gallery, under its heading.
struct NewDeck::Section
{
  QString name;
  std::vector<Tile> tiles;
};

/// The open dialog's widgets and state, shared by its connections.
struct NewDeck::Form
{
  QDialog* dialog{nullptr};
  QListWidget* sidebar{nullptr};
  QWidget* main{nullptr};
  QVBoxLayout* main_column{nullptr};
  QComboBox* shape{nullptr};
  QScrollArea* scroll{nullptr};
  QWidget* gallery{nullptr};
  QVBoxLayout* page_column{nullptr};
  std::vector<QLabel*> headings;
  std::vector<ThemeGrid*> grids;
  // Along the bottom.
  QLineEdit* title{nullptr};
  QLineEdit* author{nullptr};
  QComboBox* layout{nullptr};
  QLineEdit* folder_name{nullptr};
  QLineEdit* place{nullptr};
  QPushButton* choose{nullptr};
  QComboBox* deck_language{nullptr};
  QLabel* preview{nullptr};
  QLabel* error{nullptr};
  QDialogButtonBox* buttons{nullptr};
  QPushButton* create{nullptr};
  /// Where the presets are kept, and each one's lines by its tile's key.
  fs::path presets_folder;
  std::map<QString, std::vector<std::string>> preset_lines;
  /// The tile chosen among every section, by its key.
  QString chosen;
  /// Whether the title or folder was typed, so it is no longer filled in.
  bool title_typed{false};
  bool folder_typed{false};

  QListWidgetItem* find_item(const QString& key) const
  {
    for (ThemeGrid* g : grids)
      for (int k = 0; k < g->count(); ++k)
        if (g->item(k)->data(Qt::UserRole).toString() == key)
          return g->item(k);
    return nullptr;
  }
  bool from_template() const { return chosen.startsWith("template:"); }
  /// A preset's lines; none for a theme or a template.
  std::vector<std::string> chosen_look() const
  {
    const auto it = preset_lines.find(chosen);
    return it != preset_lines.end() ? it->second : std::vector<std::string>{};
  }
  /// The starter theme the deck begins in; for a preset, its look's theme
  /// when that is a starter.
  std::string chosen_theme() const
  {
    if (from_template())
      return {};
    if (chosen.startsWith("preset:"))
      return session::starter_theme_for(chosen_look());
    return chosen.toStdString();
  }
  /// A word of the new deck's, in its language where the app has it.
  std::string deck_word(const std::string& english) const
  {
    const std::string language = deck_language->currentData().toString().toStdString();
    if (language.empty())
      return english;
    const std::string said = deck_words(language, english);
    return said.empty() ? english : said;
  }
  beamer::Starter starter() const;
  fs::path target() const { return to_path(place->text().trimmed()) / to_path(folder_name->text().trimmed()); }
};

beamer::Starter NewDeck::Form::starter() const
{
  beamer::Starter s;
  // From a template: only the title and author are checked here.
  s.layout =
    from_template() ? beamer::StarterLayout::single : static_cast<beamer::StarterLayout>(layout->currentData().toInt());
  s.title = title->text().trimmed().toStdString();
  s.author = author->text().trimmed().toStdString();
  s.theme = chosen_theme();
  s.wide = shape->currentIndex() == 0;
  s.name = folder_slug(title->text()).toStdString();
  s.language = deck_language->currentData().toString().toStdString();
  beamer::StarterWords& w = s.words;
  for (std::string* word :
       {&w.untitled, &w.introduction, &w.question, &w.matters, &w.follows, &w.conclusion, &w.shown, &w.next})
    *word = deck_word(*word);
  return s;
}

void NewDeck::show()
{
  if (raise_open(core_.window().findChild<QDialog*>("newDeckDialog")))
    return;
  auto f = std::make_shared<Form>();
  make_frame(*f);
  add_heading_and_gallery(*f);
  add_sections(*f, gallery_sections(*f));
  follow_sections(*f);
  // One tile chosen among every section: Beamer's default to begin with.
  if (QListWidgetItem* plain = f->find_item(QString{}))
    plain->listWidget()->setCurrentItem(plain);
  start_previews(f);
  add_details(f);
  add_bottom(*f);
  connect_form(f);
  update_form(*f);
  f->title->setFocus();
  f->dialog->open();
}

void NewDeck::make_frame(Form& f)
{
  auto* dialog = new QDialog{&core_.window()};
  f.dialog = dialog;
  dialog->setObjectName("newDeckDialog");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(tr("New Deck"));
  // Most of the screen, since choosing the look is what the dialog is for.
  const QRect screen =
    core_.window().screen() != nullptr ? core_.window().screen()->availableGeometry() : QRect{0, 0, 1440, 900};
  dialog->resize(std::min(1240, screen.width() * 9 / 10), std::min(860, screen.height() * 9 / 10));
  auto* outer = new QHBoxLayout{dialog};
  outer->setContentsMargins(0, 0, 0, 0);
  outer->setSpacing(0);

  auto* sidebar = new QListWidget{dialog};
  f.sidebar = sidebar;
  sidebar->setObjectName("newDeckSections");
  sidebar->setFixedWidth(210);
  sidebar->setFrameShape(QFrame::NoFrame);
  sidebar->setSpacing(1);
  // Inset, the chosen section a rounded band with room on both sides.
  sidebar->setStyleSheet("QListWidget#newDeckSections { padding: 14px 10px; }"
                         "QListWidget#newDeckSections::item { padding-left: 10px; border-radius: 6px; }"
                         "QListWidget#newDeckSections::item:selected { background: palette(highlight);"
                         " color: palette(highlighted-text); }");
  {
    QPalette pal = sidebar->palette();
    pal.setColor(QPalette::Base, pal.color(QPalette::Window).darker(112));
    sidebar->setPalette(pal);
  }
  outer->addWidget(sidebar);
  f.main = new QWidget{dialog};
  f.main_column = new QVBoxLayout{f.main};
  f.main_column->setContentsMargins(28, 20, 28, 16);
  f.main_column->setSpacing(10);
  outer->addWidget(f.main, 1);
}

void NewDeck::add_heading_and_gallery(Form& f)
{
  // The heading, and the slides' shape across from it.
  auto* top = new QHBoxLayout;
  auto* heading = new QLabel{tr("Choose a Theme"), f.main};
  {
    QFont font = heading->font();
    font.setPointSizeF(font.pointSizeF() * 2.0);
    font.setWeight(QFont::Bold);
    heading->setFont(font);
  }
  top->addWidget(heading);
  top->addStretch(1);
  f.shape = new QComboBox{f.main};
  f.shape->setObjectName("newDeckShape");
  f.shape->addItem(tr("Wide (16:9)"));
  f.shape->addItem(tr("Standard (4:3)"));
  top->addWidget(f.shape);
  f.main_column->addLayout(top);

  // The sections, one under another on a page that scrolls.
  f.scroll = new QScrollArea{f.main};
  f.scroll->setObjectName("newDeckGallery");
  f.scroll->setFrameShape(QFrame::NoFrame);
  f.scroll->setWidgetResizable(true);
  f.scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  f.gallery = new QWidget{f.scroll};
  f.gallery->setAutoFillBackground(false);
  f.scroll->viewport()->setAutoFillBackground(false);
  f.page_column = new QVBoxLayout{f.gallery};
  f.page_column->setContentsMargins(0, 0, 8, 0);
  f.page_column->setSpacing(4);
  f.scroll->setWidget(f.gallery);
  f.main_column->addWidget(f.scroll, 1);
}

std::vector<NewDeck::Section> NewDeck::gallery_sections(Form& f)
{
  std::vector<Section> sections{
    {tr("Beamer's Own"), {}}, {tr("Popular Themes"), {}}, {tr("Included With the App"), {}}, {tr("Whole Decks"), {}}};
  // The user's presets come first when there are some; otherwise a section
  // at the end says how to make one.
  Section mine = my_presets(f);
  if (mine.tiles.empty())
  {
    add_starter_themes(sections, 0);
    add_whole_decks(sections[3]);
    sections.push_back(std::move(mine));
    return sections;
  }
  sections.insert(sections.begin(), std::move(mine));
  add_starter_themes(sections, 1);
  add_whole_decks(sections[4]);
  return sections;
}

NewDeck::Section NewDeck::my_presets(Form& f)
{
  f.presets_folder = engine::theme_presets_folder(core_.folders_in_use().presets);
  Section mine{tr("My Themes"), {}};
  for (auto& [file, preset] : engine::theme_presets(f.presets_folder))
  {
    const QString key = "preset:" + from_path(file);
    const std::string base = session::look_theme(preset.lines);
    mine.tiles.push_back({key, qstr(preset.name),
                          base.empty() ? tr("Your own look") : tr("Based on %1").arg(theme_label(base)),
                          tr("Your preset, kept in %1").arg(from_path(file))});
    f.preset_lines[key] = std::move(preset.lines);
  }
  return mine;
}

void NewDeck::add_starter_themes(std::vector<Section>& sections, std::size_t first)
{
  const fs::path carried_from = templates_folder();
  constexpr std::array<std::string_view, 5> packages{"metropolis", "moloch", "focus", "SimplePlus", "SimpleDarkBlue"};
  for (const std::string_view t : beamer::starter_themes)
  {
    Tile tile{qstr(t), theme_label(t), {}, {}};
    const bool lualatex = !beamer::starter_engine(t).empty();
    const auto carried = session::carried_theme_files(carried_from, t);
    const bool comes_along = carried && !carried->empty();
    if (lualatex)
      tile.detail = comes_along ? tr("LuaLaTeX · copied into your deck") : tr("Builds with LuaLaTeX");
    else if (comes_along)
      tile.detail = tr("Copied into your deck");
    if (comes_along)
      tile.about = tr("Not part of TeX Live: the theme's files and its license are copied into the new "
                      "folder, so the deck builds anywhere.");
    const std::size_t at = std::ranges::contains(packages, t) ? 1 : comes_along ? 2 : 0;
    sections[at + first].tiles.push_back(std::move(tile));
  }
}

void NewDeck::add_whole_decks(Section& decks)
{
  for (const session::DeckTemplate& t : session::deck_templates)
  {
    // "Minimalist (Pascal Michaillat)": the name, and by whom.
    QString name = library_words("NewDeck", t.label);
    QString by;
    if (const auto open = name.indexOf(" ("); open > 0 && name.endsWith(')'))
    {
      by = tr("by %1").arg(name.mid(open + 2, name.size() - open - 3));
      name = name.left(open);
    }
    decks.tiles.push_back({"template:" + qstr(t.id), name, by,
                           tr("%1 Its files, and its license, are copied into the new folder.")
                             .arg(library_words("NewDeck", t.description))});
  }
}

void NewDeck::add_sections(Form& f, const std::vector<Section>& sections)
{
  auto* all_item = new QListWidgetItem{tr("All Themes"), f.sidebar};
  all_item->setSizeHint(QSize{0, 32});
  const QSize first_tile{tile_width, tile_width * 9 / 16};
  for (const Section& s : sections)
  {
    auto* item = new QListWidgetItem{s.name, f.sidebar};
    item->setSizeHint(QSize{0, 32});
    auto* label = new QLabel{s.name, f.gallery};
    QFont font = label->font();
    font.setPointSizeF(font.pointSizeF() * 1.25);
    font.setWeight(QFont::DemiBold);
    label->setFont(font);
    label->setContentsMargins(10, 14, 0, 0);
    f.page_column->addWidget(label);
    f.headings.push_back(label);
    if (s.tiles.empty())
    {
      add_how_to_make_presets(f);
      continue;
    }
    auto* grid = new ThemeGrid{f.gallery, first_tile, true};
    grid->setProperty("heading", QVariant::fromValue<QObject*>(label));
    grid->setObjectName("newDeckTheme");
    for (const Tile& t : s.tiles)
    {
      auto* tile_item = new QListWidgetItem{t.name, grid};
      tile_item->setData(Qt::UserRole, t.key);
      tile_item->setData(tile_detail_role, t.detail);
      tile_item->setToolTip(t.about.isEmpty() ? t.name : t.about);
    }
    grid->fit();
    f.page_column->addWidget(grid);
    f.grids.push_back(grid);
  }
  f.page_column->addStretch(1);
  f.sidebar->setCurrentRow(0);
}

void NewDeck::add_how_to_make_presets(Form& f)
{
  // None yet: how to make one, where a tile would be.
  auto* how = new QLabel{f.gallery};
  how->setObjectName("newDeckNoPresets");
  how->setWordWrap(true);
  how->setTextFormat(Qt::RichText);
  how->setText(tr("<p>Your own themes show up here.</p>"
                  "<p>To make one, open a deck and give it the look you want in the Format "
                  "sidebar’s <b>Theme</b> tab: a theme, colors, fonts. Then choose "
                  "<b>Save… ▸ As a Preset…</b> there and name it. Next time you make a deck, "
                  "it is one of these.</p>"
                  "<p>Presets are kept in %1</p>")
                 .arg(from_path(f.presets_folder).toHtmlEscaped()));
  how->setContentsMargins(14, 12, 14, 12);
  how->setFrameShape(QFrame::StyledPanel);
  how->setMaximumWidth(620);
  auto* row = new QHBoxLayout;
  row->setContentsMargins(10, 4, 0, 0);
  row->addWidget(how);
  row->addStretch(1);
  f.page_column->addLayout(row);
}

void NewDeck::follow_sections(const Form& f)
{
  QScrollArea* scroll = f.scroll;
  QListWidget* sidebar = f.sidebar;
  const std::vector<QLabel*>& headings = f.headings;
  QObject::connect(sidebar, &QListWidget::currentRowChanged, f.dialog, [scroll, headings](int row) {
    if (row <= 0)
    {
      scroll->verticalScrollBar()->setValue(0);
      return;
    }
    scroll->verticalScrollBar()->setValue(headings[static_cast<std::size_t>(row - 1)]->y());
  });
  // The sidebar follows the page: the section at its top chosen there.
  QObject::connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged, f.dialog,
                   [sidebar, headings, scroll](int value) {
                     int row = 0;
                     for (std::size_t k = 0; k < headings.size(); ++k)
                       if (headings[k]->y() <= value + 24)
                         row = static_cast<int>(k) + 1;
                     if (value == 0)
                       row = 0;
                     // The last headings never reach the top, so at the
                     // bottom the last one in the upper half wins.
                     if (value > 0 && value == scroll->verticalScrollBar()->maximum())
                       for (std::size_t k = 0; k < headings.size(); ++k)
                         if (headings[k]->y() <= value + scroll->viewport()->height() / 2)
                           row = static_cast<int>(k) + 1;
                     const QSignalBlocker quiet{sidebar};
                     sidebar->setCurrentRow(row);
                   });
}

void NewDeck::show_pictures(const Form& f, bool wide)
{
  // Carried pictures show the title page, and a frame on hover. TeX builds
  // any theme without one.
  const qreal ratio = core_.slide_pixel_ratio();
  const QSize shape_tile{tile_width, wide ? tile_width * 9 / 16 : tile_width * 3 / 4};
  for (ThemeGrid* g : f.grids)
  {
    g->set_tile(shape_tile);
    for (int k = 0; k < g->count(); ++k)
    {
      QListWidgetItem* item = g->item(k);
      QString key = item->data(Qt::UserRole).toString();
      const bool is_template = key.startsWith("template:");
      if (is_template)
        key = "template-" + key.mid(9);
      const QPixmap title = tile_picture(carried_preview(key.toStdString(), wide, 1), ratio);
      item->setIcon(title.isNull() ? QIcon{} : QIcon{title});
      item->setData(tile_alternate_role, tile_picture(carried_preview(key.toStdString(), wide, 2), ratio));
      item->setData(Qt::UserRole + 1, !title.isNull()); // drawn: for tests
      item->setData(tile_built_role, false);
    }
  }
}

void NewDeck::start_previews(const std::shared_ptr<Form>& f)
{
  previews_.grid_themes.assign(beamer::starter_themes.begin(), beamer::starter_themes.end());
  // The presets' tiles too, built by TeX from their lines.
  for (const auto& [key, lines] : f->preset_lines)
    previews_.grid_themes.push_back(key.toStdString());
  previews_.on_tile = [f](const std::string& theme, const QImage& image, bool built) {
    QListWidgetItem* item = f->find_item(qstr(theme));
    // Carried pictures are already drawn. A TeX-built one, needed for
    // another language, replaces it and is kept.
    if (!built || item == nullptr || item->data(tile_built_role).toBool())
      return;
    QPixmap px = QPixmap::fromImage(image);
    px.setDevicePixelRatio(image.devicePixelRatio());
    item->setIcon(QIcon{px});
    item->setData(Qt::UserRole + 1, true);
    item->setData(tile_built_role, built);
  };
  previews_.on_tile_failed = [f](const std::string& theme, const QString& why) {
    QListWidgetItem* item = f->find_item(qstr(theme));
    if (item == nullptr)
      return;
    item->setToolTip(tr("%1: no preview: %2").arg(item->text(), why));
    item->setForeground(f->grids.front()->palette().brush(QPalette::Disabled, QPalette::Text));
    item->setData(Qt::UserRole + 2, true); // failed: for tests
  };
  QObject::connect(f->dialog, &QObject::destroyed, f->dialog, [this] {
    previews_.on_tile = {};
    previews_.on_tile_failed = {};
    previews_.preview_pdf.reset();
    previews_.stop_previews();
    previews_.preview_language.clear();
  });
  previews_.preview_language = default_deck_language();
  show_pictures(*f, true);
  previews_.request("", true);
  QObject::connect(f->shape, &QComboBox::currentIndexChanged, f->dialog, [this, f] {
    const bool wide = f->shape->currentIndex() == 0;
    show_pictures(*f, wide);
    previews_.request(f->chosen_theme(), wide);
  });
}

void NewDeck::add_details(const std::shared_ptr<Form>& f)
{
  auto* rule = new QFrame{f->main};
  rule->setFrameShape(QFrame::HLine);
  rule->setFrameShadow(QFrame::Sunken);
  f->main_column->addWidget(rule);
  auto* details = new QGridLayout;
  details->setHorizontalSpacing(10);
  details->setVerticalSpacing(8);
  details->setColumnStretch(1, 1);
  details->setColumnStretch(3, 1);
  f->title = new QLineEdit{tr("Untitled talk"), f->main};
  f->title->setObjectName("newDeckTitle");
  f->title->selectAll();
  f->author = new QLineEdit{f->main};
  f->author->setObjectName("newDeckAuthor");
  //: Placeholder in the New Deck window's Author field.
  f->author->setPlaceholderText(tr("optional"));
  add_label(f->main, details, tr("Title:"), 0, 0, f->title);
  details->addWidget(f->title, 0, 1);
  add_label(f->main, details, tr("Author:"), 0, 2, f->author);
  details->addWidget(f->author, 0, 3, 1, 2);
  add_layout_box(*f);
  f->folder_name = new QLineEdit{f->main};
  f->folder_name->setObjectName("newDeckFolder");
  add_label(f->main, details, tr("Files:"), 1, 0, f->layout);
  details->addWidget(f->layout, 1, 1);
  add_label(f->main, details, tr("Folder:"), 1, 2, f->folder_name);
  details->addWidget(f->folder_name, 1, 3, 1, 2);
  add_place(*f, details);
  add_deck_language(*f, details);
  f->title->setText(qstr(f->deck_word(beamer::StarterWords{}.untitled)));
  f->title->selectAll();
  QObject::connect(f->title, &QLineEdit::textEdited, f->dialog, [f] { f->title_typed = true; });
  f->main_column->addLayout(details);
}

void NewDeck::add_layout_box(Form& f)
{
  auto* layout = new QComboBox{f.main};
  f.layout = layout;
  layout->setObjectName("newDeckLayout");
  layout->addItem(tr("One file"), static_cast<int>(beamer::StarterLayout::single));
  layout->addItem(tr("A file per section"), static_cast<int>(beamer::StarterLayout::sections));
  layout->addItem(tr("A file per frame"), static_cast<int>(beamer::StarterLayout::frames));
  layout->setItemData(0, tr("The preamble and every frame in one .tex file, named for the title. For short talks."),
                      Qt::ToolTipRole);
  // File names, as made: not translated.
  layout->setItemData(1, "main.tex, sections/01-introduction.tex, sections/02-conclusion.tex, images/",
                      Qt::ToolTipRole);
  layout->setItemData(2,
                      "main.tex, frames/01-title.tex, frames/02-introduction.tex, "
                      "frames/03-conclusion.tex, images/",
                      Qt::ToolTipRole);
}

void NewDeck::add_place(Form& f, QGridLayout* details)
{
  // The field and button go straight in the grid on the label's row; in a
  // row of their own they sat 2 points above the label on macOS.
  QString start = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
  if (start.isEmpty())
    start = QDir::homePath();
  if (const auto& snap = core_.snapshot(); snap && snap->source)
    start = from_path(snap->source->deck.root.parent_path().parent_path());
  f.place = new QLineEdit{start, f.main};
  f.place->setObjectName("newDeckPlace");
  f.choose = new QPushButton{tr("Choose…"), f.main};
  f.choose->setObjectName("newDeckChoose");
  add_label(f.main, details, tr("In:"), 2, 0, f.place);
  details->addWidget(f.place, 2, 1, 1, 3);
  details->addWidget(f.choose, 2, 4);
}

void NewDeck::add_deck_language(Form& f, QGridLayout* details)
{
  // The deck's language sets up its preamble and its frames' words. It
  // starts as the app's language when a deck can be set up for it.
  auto* deck_language = new QComboBox{f.main};
  f.deck_language = deck_language;
  deck_language->setObjectName("newDeckLanguage");
  deck_language->addItem(language_name("en"), QString{});
  QList<QPair<QString, QString>> offered;
  for (const auto& [locale, babel] : beamer::starter_languages)
    offered.append({language_name(qstr(locale)), qstr(locale)});
  std::ranges::sort(offered, [](const auto& a, const auto& b) { return a.first.localeAwareCompare(b.first) < 0; });
  for (const auto& [name, locale] : std::as_const(offered))
    deck_language->addItem(name, locale);
  deck_language->setCurrentIndex(std::max(0, deck_language->findData(qstr(previews_.preview_language))));
  deck_language->setToolTip(tr("The language the deck is written in: its preamble is set up for it, and its "
                               "first frames' words are in it"));
  add_label(f.main, details, tr("Language:"), 3, 0, deck_language);
  details->addWidget(deck_language, 3, 1);
}

void NewDeck::add_bottom(Form& f)
{
  auto* bottom = new QHBoxLayout;
  auto* says = new QVBoxLayout;
  f.preview = new QLabel{f.main};
  f.preview->setObjectName("newDeckPreview");
  f.preview->setEnabled(false);
  says->addWidget(f.preview);
  f.error = new QLabel{f.main};
  f.error->setObjectName("newDeckError");
  f.error->setWordWrap(true);
  f.error->setStyleSheet("color: #b3261e;");
  f.error->hide();
  says->addWidget(f.error);
  bottom->addLayout(says, 1);
  f.buttons = new QDialogButtonBox{QDialogButtonBox::Cancel, f.main};
  f.create = f.buttons->addButton(tr("Create"), QDialogButtonBox::AcceptRole);
  f.create->setObjectName("createDeck");
  f.create->setDefault(true);
  bottom->addWidget(f.buttons);
  f.main_column->addLayout(bottom);
}

void NewDeck::update_form(Form& f)
{
  if (!f.folder_typed)
    f.folder_name->setText(folder_slug(f.title->text()));
  const auto made = beamer::starter(f.starter());
  f.error->hide();
  // A template brings its own files: no layout to choose.
  f.layout->setEnabled(!f.from_template());
  f.layout->setToolTip(f.from_template() ? tr("A whole deck brings its own files.") : QString{});
  if (!made)
  {
    f.preview->setText(library_message(made.error()));
    f.create->setEnabled(false);
    return;
  }
  f.create->setEnabled(!f.folder_name->text().trimmed().isEmpty() && !f.place->text().trimmed().isEmpty());
  f.preview->setText(
    tr("Makes %1").arg(from_path(f.target() / (f.from_template() ? fs::path{"main.tex"} : made->root))));
}

void NewDeck::connect_form(const std::shared_ptr<Form>& f)
{
  // The folder follows the title until it is typed in.
  f->folder_name->setText(folder_slug(f->title->text()));
  QObject::connect(f->folder_name, &QLineEdit::textEdited, f->dialog, [f](const QString&) { f->folder_typed = true; });
  auto update = [this, f] { update_form(*f); };
  for (ThemeGrid* g : f->grids)
    QObject::connect(g, &QListWidget::currentItemChanged, f->dialog,
                     [this, f, g](QListWidgetItem* now, QListWidgetItem*) { tile_chosen(*f, g, now); });
  QObject::connect(f->title, &QLineEdit::textChanged, f->dialog, update);
  QObject::connect(f->deck_language, &QComboBox::currentIndexChanged, f->dialog, [this, f] { language_chosen(*f); });
  QObject::connect(f->author, &QLineEdit::textChanged, f->dialog, update);
  QObject::connect(f->folder_name, &QLineEdit::textChanged, f->dialog, update);
  QObject::connect(f->place, &QLineEdit::textChanged, f->dialog, update);
  QObject::connect(f->layout, &QComboBox::currentIndexChanged, f->dialog, update);
  QObject::connect(f->choose, &QPushButton::clicked, f->dialog, [this, place = f->place, dialog = f->dialog] {
    const QString picked = core_.window_options().choose_folder
                             ? core_.window_options().choose_folder()
                             : QFileDialog::getExistingDirectory(dialog, tr("Where the deck goes"), place->text());
    if (!picked.isEmpty())
      place->setText(picked);
  });
  QObject::connect(f->buttons, &QDialogButtonBox::rejected, f->dialog, &QDialog::reject);
  QObject::connect(f->create, &QPushButton::clicked, f->dialog, [this, f] { create_deck(*f); });
  // A tile double-clicked: that one, made at once.
  for (ThemeGrid* g : f->grids)
    QObject::connect(g, &QListWidget::itemDoubleClicked, f->dialog, [create = f->create](QListWidgetItem*) {
      if (create->isEnabled())
        create->click();
    });
}

void NewDeck::tile_chosen(Form& f, QListWidget* g, QListWidgetItem* now)
{
  if (now == nullptr)
    return;
  // The others let go of theirs: one chosen in all.
  for (ThemeGrid* other : f.grids)
    if (other != g)
    {
      const QSignalBlocker quiet{other};
      other->clearSelection();
      other->setCurrentItem(nullptr);
    }
  f.chosen = now->data(Qt::UserRole).toString();
  scroll_to_tile(f.scroll, g, now);
  if (!f.from_template())
    previews_.request(f.chosen.toStdString(), f.shape->currentIndex() == 0);
  update_form(f);
}

void NewDeck::language_chosen(Form& f)
{
  if (!f.title_typed)
    f.title->setText(qstr(f.deck_word(beamer::StarterWords{}.untitled)));
  // The previews in its words and its setup, built again.
  previews_.preview_language = f.deck_language->currentData().toString().toStdString();
  previews_.gallery_pdfs.clear();
  show_pictures(f, previews_.preview_wide);
  previews_.request(previews_.preview_theme, previews_.preview_wide);
  update_form(f);
}

void NewDeck::create_deck(Form& f)
{
  const auto root =
    f.from_template()
      ? session::create_deck_from_template(f.target(), templates_folder(), f.chosen.mid(9).toStdString(),
                                           f.title->text().trimmed().toStdString(),
                                           f.author->text().trimmed().toStdString(), f.shape->currentIndex() == 0)
      : session::create_deck(f.target(), f.starter(), templates_folder(), f.chosen_look());
  if (!root)
  {
    f.error->setText(library_message(root.error()));
    f.error->show();
    return;
  }
  f.dialog->accept();
  core_.window().open(from_path(*root));
}

} // namespace deck::app
