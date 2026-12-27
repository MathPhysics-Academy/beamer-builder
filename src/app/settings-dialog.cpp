// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The Settings window (settings-dialog.hpp).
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

namespace
{

/// What a data folder holds, a line each, for asking about a move.
QString listed(const engine::DataSurvey& s, bool moving)
{
  QStringList lines;
  for (const engine::DataItem& i : s.items)
  {
    const QString size = QLocale{}.formattedDataSize(static_cast<qint64>(i.bytes));
    QString what;
    if (!i.ours)
      what = QCoreApplication::translate("Window", "not this app's: stays where it is");
    else if (!i.copied)
      what = moving ? QCoreApplication::translate("Window", "the cache: not copied, made again")
                    : QCoreApplication::translate("Window", "the cache");
    else
      what = size;
    lines << QString{"%1: %2"}.arg(from_path(i.path.filename()), what);
  }
  return lines.join('\n');
}

/// Gives the number boxes one width, enough for the longest text, so none
/// is cut short.
void same_width(const std::array<QSpinBox*, 4>& boxes)
{
  int widest = 0;
  for (QSpinBox* b : boxes)
  {
    QStyleOptionSpinBox o;
    o.initFrom(b);
    o.subControls = QStyle::SC_SpinBoxEditField;
    const QRect field = b->style()->subControlRect(QStyle::CC_SpinBox, &o, QStyle::SC_SpinBoxEditField, b);
    const int around = b->sizeHint().width() - field.width();
    const QFontMetrics m = b->fontMetrics();
    const int text = std::max(m.horizontalAdvance(b->specialValueText()),
                              m.horizontalAdvance(b->prefix() + QString::number(b->maximum()) + b->suffix()));
    widest = std::max(widest, text + around + m.averageCharWidth());
  }
  for (QSpinBox* b : boxes)
    b->setMinimumWidth(widest);
}

} // namespace

/// The controls show() makes, which the settings are read back from.
struct SettingsDialog::Controls
{
  QDialog* dialog{nullptr};
  // TeX.
  QListWidget* folders{nullptr};
  QPushButton* add{nullptr};
  QPushButton* remove{nullptr};
  QCheckBox* search{nullptr};
  QLabel* found{nullptr};
  QPushButton* check{nullptr};
  QPushButton* download{nullptr};
  QProgressBar* progress{nullptr};
  QLabel* download_note{nullptr};
  // General.
  QComboBox* engine_box{nullptr};
  QSpinBox* timeout{nullptr};
  QSpinBox* autosave{nullptr};
  QSpinBox* pane_delay{nullptr};
  QSpinBox* font_size{nullptr};
  QCheckBox* slide_panes{nullptr};
  QComboBox* language_box{nullptr};
  // Folders.
  QPushButton* move{nullptr};
  QPushButton* move_back{nullptr};
  QLabel* move_note{nullptr};
  // Appearance.
  QComboBox* mode_box{nullptr};
  QComboBox* theme_box{nullptr};
  QComboBox* syntax_box{nullptr};
  ThemeSketch* sketch{nullptr};
  QPlainTextEdit* preview{nullptr};
  TexHighlighter* preview_colours{nullptr};
};

SettingsDialog::SettingsDialog(WindowCore& core) : core_{core} {}

SettingsDialog::~SettingsDialog() = default;

void SettingsDialog::show()
{
  // One at a time.
  if (raise_open(dialog_))
    return;
  const engine::Settings& settings = core_.current_settings();
  Controls c;
  auto* dialog = new QDialog{&core_.window()};
  c.dialog = dialog;
  dialog_ = dialog;
  dialog->setObjectName("settings");
  dialog->setWindowTitle(tr("Settings"));
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  auto* layout = new QVBoxLayout{dialog};
  // Tabs, so it fits a laptop's screen; one column was taller than that.
  auto* tabs = new QTabWidget{dialog};
  tabs->setObjectName("settingsTabs");
  layout->addWidget(tabs);
  auto add_page = [tabs](const QString& name) {
    auto* p = new QWidget{tabs};
    auto* l = new QVBoxLayout{p};
    tabs->addTab(p, name);
    return l;
  };
  QVBoxLayout* tex_page = add_page(tr("TeX"));
  QVBoxLayout* build_page = add_page(tr("General"));
  QVBoxLayout* folders_page = add_page(tr("Folders"));
  QVBoxLayout* look_page = add_page(tr("Appearance"));
  add_tex_group(c, tex_page, settings);
  add_building_group(c, build_page, settings);
  add_source_pane_group(c, build_page, settings);
  add_window_group(c, build_page, settings);
  add_language_group(c, build_page, settings);
  build_page->addStretch(1);
  add_folders_group(c, folders_page);
  add_appearance_group(c, look_page, settings);
  auto* buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog};
  layout->addWidget(buttons);
  connect_controls(c, buttons);
  // What the TeX jobs' answers change while it is open.
  open_ = std::make_unique<Controls>(c);
  check_tex(c);
  dialog->open();
}

void SettingsDialog::add_tex_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings)
{
  // TeX: where its programs come from, and what was found there.
  auto* tex = new QGroupBox{tr("TeX"), c.dialog};
  auto* tex_layout = new QVBoxLayout{tex};
  tex_layout->addWidget(new QLabel{tr("Folders to look in first:"), tex});
  c.folders = new QListWidget{tex};
  c.folders->setObjectName("texFolders");
  c.folders->setMaximumHeight(90);
  for (const std::string& f : settings.tools.tex_folders)
    c.folders->addItem(qstr(f));
  tex_layout->addWidget(c.folders);
  auto* folder_buttons = new QHBoxLayout;
  c.add = new QPushButton{tr("Add…"), tex};
  c.add->setObjectName("addTexFolder");
  c.remove = new QPushButton{tr("Remove"), tex};
  c.remove->setObjectName("removeTexFolder");
  folder_buttons->addWidget(c.add);
  folder_buttons->addWidget(c.remove);
  folder_buttons->addStretch(1);
  tex_layout->addLayout(folder_buttons);
  c.search = new QCheckBox{tr("Then the search path and the usual install folders"), tex};
  c.search->setObjectName("texSearch");
  c.search->setChecked(settings.tools.search);
  tex_layout->addWidget(c.search);
  c.found = new QLabel{tex};
  c.found->setObjectName("texFound");
  c.found->setTextInteractionFlags(Qt::TextSelectableByMouse);
  // Not wrapped: its lines already break where they should, and a wrapped
  // label filled in later got too little room. Room for three programs of
  // two lines is kept from the start, since a tab page does not relayout.
  c.found->setMinimumHeight(c.found->fontMetrics().lineSpacing() * 6);
  c.found->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  tex_layout->addWidget(c.found);
  c.check = new QPushButton{tr("Check Again"), tex};
  c.check->setObjectName("checkTex");
  tex_layout->addWidget(c.check, 0, Qt::AlignLeft);
  add_tex_download(c, tex, tex_layout);
  page->addWidget(tex);
  page->addStretch(1);
}

void SettingsDialog::add_tex_download(Controls& c, QGroupBox* tex, QVBoxLayout* tex_layout)
{
  // A TeX for this app only, in the data folder, for when there is none or
  // the user does not want the one there.
  auto* download_row = new QHBoxLayout;
  const auto release = engine::pinned_tinytex();
  auto* download = new QPushButton{
    release ? tr("Download TeX for Me (%1 MB)…").arg(release->size / 1'000'000) : tr("Download TeX for Me…"), tex};
  download->setObjectName("downloadTex");
  download->setEnabled((release || core_.window_options().install_tex) && !core_.tex_jobs().busy() &&
                       !core_.tex_jobs().root().empty());
  auto* progress = new QProgressBar{tex};
  progress->setObjectName("texProgress");
  progress->setRange(0, 100);
  progress->setVisible(core_.tex_jobs().busy());
  download_row->addWidget(download);
  download_row->addWidget(progress, 1);
  tex_layout->addLayout(download_row);
  auto* download_note = new QLabel{tex};
  download_note->setObjectName("texDownloadNote");
  download_note->setWordWrap(true);
  download_note->setText(
    release ? tr("Installs TinyTeX %1, a small TeX distribution that includes Beamer, in %2. The download is "
                 "checked against the SHA-256 TinyTeX publishes before it is installed. If a deck later needs "
                 "a package TinyTeX doesn't have, Beamer Builder offers to install it.")
                .arg(qstr(release->version), home_shortened(from_path(core_.tex_jobs().root())))
            : tr("No TeX download is offered for this system yet."));
  tex_layout->addWidget(download_note);
  QObject::connect(download, &QPushButton::clicked, c.dialog, [this, download, progress] {
    download->setEnabled(false);
    progress->setValue(0);
    progress->show();
    core_.tex_jobs().install_tex();
  });
  c.download = download;
  c.progress = progress;
  c.download_note = download_note;
}

void SettingsDialog::add_building_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings)
{
  // Building and editing.
  auto* build = new QGroupBox{tr("Building"), c.dialog};
  auto* form = new QFormLayout{build};
  auto* engine_box = new QComboBox{build};
  engine_box->setObjectName("engine");
  for (const char* name : {"pdflatex", "xelatex", "lualatex"})
    engine_box->addItem(QString::fromUtf8(name), QString::fromUtf8(name));
  //: upLaTeX, the Japanese engine, as Settings offers it: supported in part.
  engine_box->addItem(tr("uplatex (experimental)"), QStringLiteral("uplatex"));
  engine_box->setCurrentIndex(std::max(0, engine_box->findData(qstr(settings.compile.engine))));
  form->addRow(tr("Engine (unless the deck names one):"), engine_box);
  auto* timeout = new QSpinBox{build};
  timeout->setObjectName("timeout");
  timeout->setRange(10, 3600);
  //: Unit after a number of seconds in Settings.
  timeout->setSuffix(tr(" s"));
  timeout->setValue(settings.compile.timeout_seconds);
  form->addRow(tr("Stop a build after:"), timeout);
  const QString off = tr("Off: only %1").arg(QKeySequence{QKeySequence::Save}.toString(QKeySequence::NativeText));
  auto* autosave = new QSpinBox{build};
  autosave->setObjectName("autosave");
  autosave->setRange(0, 3600);
  //: Unit after a number of seconds in Settings.
  autosave->setSuffix(tr(" s"));
  autosave->setSpecialValueText(off);
  autosave->setValue(settings.editing.autosave_seconds);
  form->addRow(tr("Save edits after:"), autosave);
  auto* pane_delay = new QSpinBox{build};
  pane_delay->setObjectName("paneDelay");
  pane_delay->setRange(0, 10000);
  pane_delay->setSingleStep(250);
  //: Unit after a number of milliseconds in Settings.
  pane_delay->setSuffix(tr(" ms"));
  pane_delay->setSpecialValueText(off);
  pane_delay->setValue(settings.editing.pane_send_milliseconds);
  form->addRow(tr("Build source typed after:"), pane_delay);
  page->addWidget(build);
  c.engine_box = engine_box;
  c.timeout = timeout;
  c.autosave = autosave;
  c.pane_delay = pane_delay;
}

void SettingsDialog::add_source_pane_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings)
{
  // The source pane's text.
  auto* pane_group = new QGroupBox{tr("Source Pane"), c.dialog};
  auto* pane_form = new QFormLayout{pane_group};
  auto* font_size = new QSpinBox{pane_group};
  font_size->setObjectName("sourceFontSize");
  font_size->setRange(5, 72);
  //: Unit after a font size in points in Settings.
  font_size->setSuffix(tr(" pt"));
  font_size->setSpecialValueText(
    tr("System (%1 pt)").arg(QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSize()));
  font_size->setValue(settings.editing.source_font_size > 0 ? settings.editing.source_font_size : 5);
  pane_form->addRow(tr("Text size:"), font_size);
  same_width({c.timeout, c.autosave, c.pane_delay, font_size});
  page->addWidget(pane_group);
  c.font_size = font_size;
}

void SettingsDialog::add_window_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings)
{
  // The window's own behavior.
  auto* window_group = new QGroupBox{tr("Window"), c.dialog};
  auto* window_form = new QFormLayout{window_group};
  auto* slide_panes = new QCheckBox{tr("Slide panes in and out as they are shown and hidden"), window_group};
  slide_panes->setObjectName("slidePanes");
  slide_panes->setChecked(settings.window.slide_panes);
  window_form->addRow(slide_panes);
  page->addWidget(window_group);
  c.slide_panes = slide_panes;
}

void SettingsDialog::add_language_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings)
{
  // The app's language, read as the app starts.
  auto* language_group = new QGroupBox{tr("Language"), c.dialog};
  auto* language_form = new QFormLayout{language_group};
  auto* language_box = new QComboBox{language_group};
  language_box->setObjectName("languageBox");
  language_box->addItem(tr("Same as the system"), QString{});
  // By name, as a reader of each would look for it.
  std::vector<std::pair<QString, QString>> languages;
  // Each marked by how far it is translated (language_entry).
  const auto& counted = language_progress();
  for (const auto those = built_in_languages(); const QString& name : those)
  {
    const auto counts = counted.find(name);
    languages.emplace_back(language_entry(name, counts != counted.end() ? std::optional{counts->second} : std::nullopt),
                           name);
  }
  std::ranges::sort(languages, [](const auto& a, const auto& b) { return a.first.localeAwareCompare(b.first) < 0; });
  for (const auto& [shown, name] : languages)
    language_box->addItem(shown, name);
  // A language set by hand that is not built in, `pseudo` among them,
  // stays chosen.
  const QString current_language = qstr(settings.language.app);
  if (language_box->findData(current_language) < 0)
    language_box->addItem(current_language, current_language);
  language_box->setCurrentIndex(language_box->findData(current_language));
  language_form->addRow(tr("App language:"), language_box);
  auto* language_note =
    new NoteLabel{tr("Changes when Beamer Builder starts again. In a language not yet translated, only the "
                     "standard buttons and dialogs change; machine translations have not been checked by "
                     "a person. Translations are welcome: see docs/translating.md in the "
                     "source."),
                  language_group};
  language_note->setObjectName("languageNote");
  language_form->addRow(language_note);
  page->addWidget(language_group);
  c.language_box = language_box;
}

void SettingsDialog::add_folders_group(Controls& c, QVBoxLayout* page)
{
  // Where the user's files are, and moving them.
  auto* where = new QGroupBox{tr("Folders"), c.dialog};
  auto* where_form = new QFormLayout{where};
  auto shown = [&](const fs::path& p, const char* name) {
    //: Settings ▸ Folders: in place of a folder, when there is none.
    auto* l = new QLabel{p.empty() ? tr("none") : from_path(p), where};
    l->setObjectName(name);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
  };
  where_form->addRow(tr("Settings:"), shown(core_.folders_in_use().settings, "settingsFolder"));
  where_form->addRow(tr("Themes and TeX:"), shown(core_.folders_in_use().presets, "presetsFolder"));
  where_form->addRow(tr("Cache:"), shown(core_.folders_in_use().cache, "cacheFolder"));
  auto* move_buttons = new QHBoxLayout;
  auto* move = new QPushButton{tr("Move…"), where};
  move->setObjectName("moveData");
  auto* move_back = new QPushButton{tr("Move Back to the Usual Place"), where};
  move_back->setObjectName("moveDataBack");
  const std::optional<engine::Folders>& usual = core_.usual_folders();
  move_back->setVisible(usual && core_.folders_in_use() != *usual);
  move_buttons->addWidget(move);
  move_buttons->addWidget(move_back);
  move_buttons->addStretch(1);
  where_form->addRow(move_buttons);
  auto* move_note = new QLabel{why_fixed_ != nullptr ? tr(why_fixed_) : QString{}, where};
  move_note->setObjectName("moveNote");
  move_note->setWordWrap(true);
  move_note->setVisible(why_fixed_ != nullptr);
  where_form->addRow(move_note);
  move->setEnabled(usual.has_value());
  move_back->setEnabled(usual.has_value());
  page->addWidget(where);
  page->addStretch(1);
  c.move = move;
  c.move_back = move_back;
  c.move_note = move_note;
}

void SettingsDialog::add_appearance_group(Controls& c, QVBoxLayout* page, const engine::Settings& settings)
{
  // Light, dark or the system's for the whole app, and a theme for what the
  // window draws itself, previewed in a sketch.
  auto* look = new QGroupBox{tr("Appearance"), c.dialog};
  auto* look_form = new QFormLayout{look};
  c.mode_box = new QComboBox{look};
  c.mode_box->setObjectName("appearanceMode");
  c.mode_box->addItem(tr("Same as the system"), QString{});
  c.mode_box->addItem(tr("Light"), QStringLiteral("light"));
  c.mode_box->addItem(tr("Dark"), QStringLiteral("dark"));
  c.mode_box->setCurrentIndex(std::max(0, c.mode_box->findData(qstr(settings.appearance.mode))));
  look_form->addRow(tr("Appearance:"), c.mode_box);
  c.theme_box = new QComboBox{look};
  c.theme_box->setObjectName("paneTheme");
  c.syntax_box = new QComboBox{look};
  c.syntax_box->setObjectName("syntaxColors");
  c.syntax_box->addItem(tr("Same as the theme"), QString{});
  for (const PaneTheme& t : pane_themes())
  {
    // Its own name, not translated; a theme with one look says which.
    QString name = QString::fromUtf8(t.name);
    if (!t.light)
      name = tr("%1 (dark only)").arg(name);
    c.theme_box->addItem(name, qstr(t.id));
    c.syntax_box->addItem(name, qstr(t.id));
  }
  c.theme_box->setCurrentIndex(std::max(0, c.theme_box->findData(qstr(settings.appearance.theme))));
  c.syntax_box->setCurrentIndex(std::max(0, c.syntax_box->findData(qstr(settings.appearance.syntax))));
  look_form->addRow(tr("Theme:"), c.theme_box);
  look_form->addRow(tr("TeX colors:"), c.syntax_box);
  add_theme_sketch(c, look, look_form);
  auto* look_note = new NoteLabel{tr("A theme colors the whole window; buttons, pop-up menus and tabs keep the "
                                     "system's look, light or dark as the theme is."),
                                  look};
  look_note->setObjectName("appearanceNote");
  look_form->addRow(look_note);
  page->addWidget(look);
  page->addStretch(1);
  for (QComboBox* box : {c.mode_box, c.theme_box, c.syntax_box})
    QObject::connect(box, &QComboBox::currentIndexChanged, c.dialog, [c] { show_sketch_colours(c); });
  show_sketch_colours(c);
}

void SettingsDialog::add_theme_sketch(Controls& c, QGroupBox* look, QFormLayout* look_form)
{
  auto* sketch = new ThemeSketch{look};
  sketch->setObjectName("themeSketch");
  sketch->setAccessibleName(tr("The window in the chosen colors"));
  QPlainTextEdit* preview = sketch->code();
  preview->setObjectName("themePreview");
  preview->setPlainText(QStringLiteral("\\begin{frame}{Results}\n"
                                       "  % the main finding\n"
                                       "  \\begin{itemize}\n"
                                       "    \\item<2-> Growth as $x^2$\n"
                                       "  \\end{itemize}\n"
                                       "\\end{frame}"));
  // The source font at the General page's size, where 5 means the system's.
  auto preview_font = [preview, sketch, font_size = c.font_size] {
    preview->setFont(source_font(font_size->value() > 5 ? font_size->value() : 0));
    sketch->fit(preview->fontMetrics().lineSpacing() * 7 + 8);
  };
  preview_font();
  QObject::connect(c.font_size, &QSpinBox::valueChanged, c.dialog, preview_font);
  c.preview_colours = new TexHighlighter{preview->document(), PaneColors{}};
  look_form->addRow(sketch);
  c.sketch = sketch;
  c.preview = preview;
}

void SettingsDialog::show_sketch_colours(const Controls& c)
{
  const bool dark =
    shown_dark(c.mode_box->currentData().toString().toStdString(), c.theme_box->currentData().toString().toStdString());
  const PaneColors colours =
    pane_colors(c.theme_box->currentData().toString().toStdString(),
                c.syntax_box->currentData().toString().toStdString(), dark, QGuiApplication::palette());
  QPalette p = c.preview->palette();
  p.setColor(QPalette::Base, colours.background);
  p.setColor(QPalette::Text, colours.text);
  c.preview->setPalette(p);
  c.preview->setProperty("background", colours.background.name());
  c.preview_colours->set_colors(colours);
  // The app's own theme leaves the window to the system's palette.
  PaneColors whole = colours;
  const QPalette app = QGuiApplication::palette();
  if (!whole.window.isValid())
    whole.window = app.color(QPalette::Window);
  if (!whole.highlight.isValid())
    whole.highlight = app.color(QPalette::Highlight);
  if (!whole.highlighted_text.isValid())
    whole.highlighted_text = app.color(QPalette::HighlightedText);
  if (!whole.canvas.isValid())
    whole.canvas = QColor{0x50, 0x50, 0x50};
  c.sketch->set_colors(whole);
  c.sketch->setProperty("window", whole.window.name());
}

engine::Settings SettingsDialog::edited(const Controls& c) const
{
  engine::Settings s = core_.current_settings();
  s.tools.tex_folders.clear();
  for (int i = 0; i < c.folders->count(); ++i)
    s.tools.tex_folders.push_back(c.folders->item(i)->text().toStdString());
  s.tools.search = c.search->isChecked();
  s.compile.engine = c.engine_box->currentData().toString().toStdString();
  s.compile.timeout_seconds = c.timeout->value();
  s.editing.autosave_seconds = c.autosave->value();
  s.editing.pane_send_milliseconds = c.pane_delay->value();
  s.editing.source_font_size = c.font_size->value() > 5 ? c.font_size->value() : 0;
  s.language.app = c.language_box->currentData().toString().toStdString();
  s.window.slide_panes = c.slide_panes->isChecked();
  s.appearance.mode = c.mode_box->currentData().toString().toStdString();
  s.appearance.theme = c.theme_box->currentData().toString().toStdString();
  s.appearance.syntax = c.syntax_box->currentData().toString().toStdString();
  return s;
}

void SettingsDialog::check_tex(const Controls& c)
{
  engine::ToolSearch where = core_.tex_search(edited(c));
  if (c.found->text().isEmpty())
    c.found->setText(tr("Looking for TeX…"));
  c.found->setProperty("checking", true);
  core_.tex_jobs().check(std::move(where));
}

void SettingsDialog::connect_controls(const Controls& c, QDialogButtonBox* buttons)
{
  QDialog* dialog = c.dialog;
  // Each engine: where it is under the dialog's choices, and its version.
  auto recheck = [this, c] { check_tex(c); };
  QObject::connect(c.check, &QPushButton::clicked, dialog, recheck);
  QObject::connect(c.search, &QCheckBox::toggled, dialog, recheck);
  QObject::connect(c.add, &QPushButton::clicked, dialog, [this, c] {
    const QString dir = core_.window_options().choose_folder
                          ? core_.window_options().choose_folder()
                          : QFileDialog::getExistingDirectory(c.dialog, tr("A folder TeX's programs are in"));
    if (dir.isEmpty())
      return;
    c.folders->addItem(QDir::toNativeSeparators(dir));
    check_tex(c);
  });
  QObject::connect(c.remove, &QPushButton::clicked, dialog, [this, c] {
    // Removing row -1, when none is chosen, does nothing.
    c.folders->model()->removeRow(c.folders->currentRow());
    check_tex(c);
  });
  // A move takes the settings as the dialog has them.
  QObject::connect(c.move, &QPushButton::clicked, dialog, [this, c] { move_to_chosen(c); });
  QObject::connect(c.move_back, &QPushButton::clicked, dialog, [this, c] {
    core_.apply_settings(edited(c));
    start_move(std::nullopt);
  });
  QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, [this, c] {
    core_.apply_settings(edited(c));
    c.dialog->accept();
  });
  QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
}

void SettingsDialog::move_to_chosen(const Controls& c)
{
  const QString dir = core_.window_options().choose_folder
                        ? core_.window_options().choose_folder()
                        : QFileDialog::getExistingDirectory(c.dialog, tr("Where to keep beamer-builder's data"));
  if (dir.isEmpty())
    return;
  // In a folder of its own, apart from what else the chosen folder holds.
  fs::path to = to_path(dir).lexically_normal();
  if (to.filename().empty())
    to = to.parent_path();
  if (to.filename() != "beamer-builder")
    to /= "beamer-builder";
  core_.apply_settings(edited(c));
  start_move(to);
}

void SettingsDialog::start_move(std::optional<fs::path> to)
{
  const std::optional<engine::Folders>& usual = core_.usual_folders();
  if (!usual)
    return;
  if (core_.tex_jobs().busy())
  {
    note_move(tr("Wait for the TeX download or install to finish, then move the data."));
    return;
  }
  const engine::Folders& from = core_.folders_in_use();
  const engine::MovePlan base{from, *usual, std::move(to), engine::MoveChoice::move};
  const engine::Folders dest = engine::destination(base);
  const engine::DataSurvey here = engine::survey(from);
  const engine::DataSurvey there = engine::survey(dest);
  const QString place = from_path(base.to ? *base.to : dest.settings);
  if (const auto no = engine::refuse_move({base.from, base.defaults, base.to, engine::MoveChoice::start_empty}))
  {
    note_move(library_message(*no));
    return;
  }
  ask_how_to_move(base, here, there, place);
}

void SettingsDialog::ask_how_to_move(const engine::MovePlan& base, const engine::DataSurvey& here,
                                     const engine::DataSurvey& there, const QString& place)
{
  // Shows what is here and asks how to move it.
  auto* box = new QMessageBox{dialog_ != nullptr ? static_cast<QWidget*>(dialog_.data()) : &core_.window()};
  box->setObjectName("moveDataQuestion");
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setIcon(QMessageBox::Question);
  box->setWindowTitle(tr("Move the Data"));
  box->setText(tr("Keep this app's settings, themes and downloaded TeX in %1?").arg(place));
  QString about = here.items.empty()
                    ? tr("There is nothing in the folder used now.")
                    //: %1 is how much would be copied (12 MB), %2 the list of what is there.
                    : tr("In the folder used now, %1 to copy:\n%2")
                        .arg(QLocale{}.formattedDataSize(static_cast<qint64>(here.copied_bytes)), listed(here, true));
  if (there.has_settings)
    about += tr("\n\n%1 already holds settings of this app; they can be used as they are.").arg(place);
  about += tr("\n\nThe folder used now is left as it is until you choose to remove it.");
  box->setInformativeText(about);
  auto add = [&](const QString& text, const char* name, QMessageBox::ButtonRole role) {
    QPushButton* b = box->addButton(text, role);
    b->setObjectName(name);
    return b;
  };
  QPushButton* use = nullptr;
  QPushButton* copy = nullptr;
  if (there.has_settings)
    use = add(tr("Use What's There"), "useExisting", QMessageBox::AcceptRole);
  else if (!here.items.empty())
    copy = add(tr("Move"), "moveIt", QMessageBox::AcceptRole);
  QPushButton* empty = add(tr("Start Empty There"), "startEmpty", QMessageBox::ActionRole);
  add(tr("Cancel"), "cancelMove", QMessageBox::RejectRole);
  box->setDefaultButton(use != nullptr ? use : copy != nullptr ? copy : empty);

  QObject::connect(box, &QMessageBox::buttonClicked, box, [this, base, use, copy, empty](QAbstractButton* clicked) {
    engine::MovePlan plan = base;
    if (clicked == use)
      plan.choice = engine::MoveChoice::use_existing;
    else if (clicked == copy)
      plan.choice = engine::MoveChoice::move;
    else if (clicked == empty)
      plan.choice = engine::MoveChoice::start_empty;
    else
      return;
    move_as(plan);
  });
  box->open();
}

void SettingsDialog::move_as(const engine::MovePlan& plan)
{
  if (core_.tex_jobs().busy())
    return;
  if (const auto no = engine::refuse_move(plan))
  {
    finish_move(library_message(*no));
    return;
  }
  // Copies and checks the data, then writes the pointer, off this thread.
  moving_from_ = plan.from;
  moving_to_ = engine::destination(plan);
  core_.tex_jobs().move_data(plan);
  core_.say(tr("Moving the data…"), 0);
}

void SettingsDialog::finish_move(const QString& error)
{
  if (!error.isEmpty())
  {
    note_move(tr("The data was not moved: %1").arg(error));
    return;
  }
  // The app runs from the new place from now on.
  const engine::Folders old = moving_from_;
  core_.use_folders(moving_to_);
  // The settings window shows the new place.
  if (dialog_ != nullptr)
  {
    QDialog* closing = std::exchange(dialog_, nullptr);
    closing->setObjectName({});
    closing->close();
    show();
  }
  const engine::Folders& now = core_.folders_in_use();
  const QString place =
    from_path(now.settings.parent_path() == now.presets.parent_path() ? now.settings.parent_path() : now.settings);
  core_.say(tr("The data is now in %1").arg(place), 10000);

  // The old copy is removed only if asked, and only what this app made.
  const engine::DataSurvey old_survey = engine::survey(old);
  if (std::ranges::none_of(old_survey.items, [](const engine::DataItem& i) { return i.ours; }))
    return;
  auto* box = new QMessageBox{dialog_ != nullptr ? static_cast<QWidget*>(dialog_.data()) : &core_.window()};
  box->setObjectName("removeOldData");
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setIcon(QMessageBox::Question);
  box->setWindowTitle(tr("Remove the Old Copy"));
  box->setText(tr("The data is now in %1. Remove the old copy from %2?").arg(place, from_path(old.settings)));
  box->setInformativeText(tr("%1\n\nOnly what this app made is removed.").arg(listed(old_survey, false)));
  QPushButton* remove = box->addButton(tr("Remove Old Copy"), QMessageBox::DestructiveRole);
  remove->setObjectName("removeOld");
  box->addButton(tr("Keep It"), QMessageBox::RejectRole)->setObjectName("keepOld");
  QObject::connect(remove, &QPushButton::clicked, box, [this, old] {
    const std::optional<engine::Folders>& usual = core_.usual_folders();
    if (!usual)
      return;
    const auto r = engine::remove_old_data(old, core_.folders_in_use(), *usual);
    if (!r)
    {
      core_.say(tr("The old copy was not removed: %1").arg(library_message(r.error())), 10000);
      return;
    }
    QStringList kept;
    for (const fs::path& p : *r)
      kept << from_path(p.filename());
    core_.say(kept.isEmpty() ? tr("The old copy is removed.")
                             : tr("The old copy is removed; left there, not this app's: %1").arg(kept.join(", ")),
              10000);
  });
  box->open();
}

void SettingsDialog::note_move(const QString& text)
{
  if (dialog_ != nullptr)
  {
    open_->move_note->setText(text);
    open_->move_note->show();
  }
  core_.say(text, 10000);
}

void SettingsDialog::data_moved(const QString& error) { finish_move(error); }

void SettingsDialog::tex_progress(int percent)
{
  if (dialog_ == nullptr)
    return;
  open_->progress->show();
  open_->progress->setValue(percent);
}

void SettingsDialog::tex_installed(const TexJobResult& result)
{
  if (dialog_ != nullptr)
  {
    open_->progress->hide();
    open_->download->setEnabled(true);
  }
  if (!result.error.isEmpty())
  {
    if (dialog_ != nullptr)
      open_->download_note->setText(tr("The download failed: %1").arg(result.error));
    core_.say(tr("TeX was not installed: %1").arg(result.error), 10000);
    return;
  }
  // First among the folders TeX is looked for in.
  engine::Settings s = core_.current_settings();
  const std::string bin = result.value.toStdString();
  std::erase(s.tools.tex_folders, bin);
  s.tools.tex_folders.insert(s.tools.tex_folders.begin(), bin);
  core_.apply_settings(std::move(s));
  // The open settings window shows it too, and keeps it on OK.
  if (dialog_ != nullptr)
  {
    open_->download_note->setText(tr("TeX is installed, for this app only."));
    if (open_->folders->findItems(result.value, Qt::MatchExactly).isEmpty())
      open_->folders->insertItem(0, result.value);
    open_->check->click();
  }
  core_.say(tr("TeX is installed; building again."), 6000);
}

void SettingsDialog::tex_checked(bool any, const QString& text)
{
  if (dialog_ == nullptr)
    return;
  open_->found->setText(text);
  open_->found->setProperty("anyFound", any);
  open_->found->setProperty("checking", false);
  // The answer came after layout, so the window grows to hold it if needed.
  dialog_->resize(dialog_->width(), std::max(dialog_->height(), dialog_->sizeHint().height()));
}

} // namespace deck::app
