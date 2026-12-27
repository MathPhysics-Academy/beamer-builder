// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Saving a deck's look and bringing one in (look-import.hpp).
#include "window-qt.hpp"

#include "window.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "look-import.hpp"
#include "theme-previews.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

LookImport::LookImport(WindowCore& core) : core_{core} {}

LookImport::~LookImport() { stop(); }

void LookImport::stop() { import_job = {}; }

void LookImport::page_drawn(std::size_t k, const std::shared_ptr<const std::string>& from, const pdf::Image& image)
{
  if (from != import_pdf || k >= import_pages.size())
    return;
  import_pages[k] = image; // empty past the last page
  if (std::ranges::all_of(import_pages, [](const auto& p) { return p.has_value(); }))
    on_import_pages();
}

namespace
{

/// What a look's line does, in words, for the review.
QString look_kind_words(beamer::LookKind k)
{
  switch (k)
  {
    //: What a line of a look does, in the Bring In a Look window.
    case beamer::LookKind::theme:
      return QCoreApplication::translate("Window", "Theme");
    case beamer::LookKind::colour_definition:
      return QCoreApplication::translate("Window", "A color it names");
    //: What a line of a look does, in the Bring In a Look window.
    case beamer::LookKind::colour:
      return QCoreApplication::translate("Window", "Color");
    //: What a line of a look does, in the Bring In a Look window: the theme's layout of bars and blocks.
    case beamer::LookKind::template_choice:
      return QCoreApplication::translate("Window", "Layout");
    case beamer::LookKind::template_code:
      return QCoreApplication::translate("Window", "Layout, written as TeX code");
    //: What a line of a look does, in the Bring In a Look window.
    case beamer::LookKind::font:
      return QCoreApplication::translate("Window", "Font");
  }
  return {};
}

/// The lines of a look, each ticked, for `dialog`'s `column`.
QListWidget* add_look_lines(QDialog* dialog, QVBoxLayout* column, const std::vector<beamer::LookLine>& lines)
{
  auto* list = new QListWidget{dialog};
  list->setObjectName("lookLines");
  const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  for (const beamer::LookLine& l : lines)
  {
    auto* item = new QListWidgetItem{qstr(l.text), list};
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(Qt::Checked);
    item->setToolTip(look_kind_words(l.kind));
    item->setFont(mono);
  }
  column->addWidget(list, 1);
  return list;
}

} // namespace

void LookImport::review_look(const QString& from, std::vector<beamer::LookLine> lines, const fs::path& from_folder,
                             std::vector<fs::path> files)
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  if (lines.empty())
  {
    core_.say(tr("%1 has no look of its own to bring in.").arg(from), 6000);
    return;
  }
  auto* dialog = new QDialog{&core_.window()};
  dialog->setObjectName("lookReview");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(tr("Bring In a Look"));
  dialog->resize(640, 420);
  auto* column = new QVBoxLayout{dialog};
  auto* note = new QLabel{tr("From %1. The lines checked take the place of this deck's theme, colors, layout "
                             "and fonts in its preamble; its other color definitions stay. Undo brings it back.")
                            .arg(from),
                          dialog};
  note->setWordWrap(true);
  column->addWidget(note);
  QListWidget* list = add_look_lines(dialog, column, lines);
  QListWidget* file_list =
    files.empty() ? nullptr : add_look_files(dialog, column, files, snap->source->deck.root.parent_path());
  auto* buttons = new QDialogButtonBox{QDialogButtonBox::Cancel, dialog};
  QPushButton* apply = buttons->addButton(tr("Apply"), QDialogButtonBox::AcceptRole);
  apply->setObjectName("applyLook");
  apply->setDefault(true);
  column->addWidget(buttons);
  auto shared = std::make_shared<std::vector<beamer::LookLine>>(std::move(lines));
  QObject::connect(apply, &QPushButton::clicked, dialog, [this, dialog, list, file_list, from_folder, shared] {
    apply_reviewed(dialog, list, file_list, from_folder, *shared);
  });
  QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
  dialog->open();
}

QListWidget* LookImport::add_look_files(QDialog* dialog, QVBoxLayout* column, const std::vector<fs::path>& files,
                                        const fs::path& here)
{
  // Theme files beside the other deck are copied beside this one, where TeX
  // finds them. A file already here is left alone.
  auto* files_note = new QLabel{tr("Files it uses, copied beside this deck:"), dialog};
  column->addWidget(files_note);
  auto* file_list = new QListWidget{dialog};
  file_list->setObjectName("lookFiles");
  for (const fs::path& f : files)
  {
    auto* item = new QListWidgetItem{from_path(f), file_list};
    std::error_code ec;
    if (fs::exists(here / f, ec))
    {
      item->setText(tr("%1 (already here, kept)").arg(from_path(f)));
      item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
      continue;
    }
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(Qt::Checked);
    item->setData(Qt::UserRole, from_path(f));
  }
  file_list->setMaximumHeight(120);
  column->addWidget(file_list);
  return file_list;
}

bool LookImport::copy_ticked_files(const QListWidget* file_list, const fs::path& from_folder, const fs::path& here)
{
  std::vector<std::pair<fs::path, std::string>> copies;
  for (int k = 0; k < file_list->count(); ++k)
  {
    const QListWidgetItem* item = file_list->item(k);
    if (!(item->flags() & Qt::ItemIsUserCheckable) || item->checkState() != Qt::Checked)
      continue;
    const fs::path name = to_path(item->data(Qt::UserRole).toString());
    auto bytes = engine::read_file(from_folder / name);
    if (!bytes)
    {
      core_.say(library_message(bytes.error()), 6000);
      return false;
    }
    copies.emplace_back(name, std::move(*bytes));
  }
  if (auto written = engine::create_files(here, copies); !written)
  {
    core_.say(library_message(written.error()), 6000);
    return false;
  }
  return true;
}

void LookImport::apply_reviewed(QDialog* dialog, const QListWidget* list, const QListWidget* file_list,
                                const fs::path& from_folder, const std::vector<beamer::LookLine>& lines)
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  if (file_list != nullptr && !copy_ticked_files(file_list, from_folder, snap->source->deck.root.parent_path()))
    return;
  std::vector<beamer::LookLine> chosen;
  for (int k = 0; k < list->count(); ++k)
    if (list->item(k)->checkState() == Qt::Checked)
      chosen.push_back(lines[static_cast<std::size_t>(k)]);
  core_.edit_root([chosen](std::string_view b, const Node& t) { return beamer::apply_look(b, t, chosen); });
  dialog->accept();
}

void LookImport::import_look_from_deck()
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  const QString start = from_path(snap->source->deck.root.parent_path());
  const QString chosen =
    core_.window_options().choose_deck
      ? core_.window_options().choose_deck()
      : QFileDialog::getOpenFileName(&core_.window(), tr("Bring in the look of a deck"), start, tr("TeX (*.tex)"));
  if (chosen.isEmpty())
    return;
  const fs::path root = to_path(chosen);
  const beamer::Deck other = beamer::load(root, engine::read_or_none);
  const auto it = other.files.find(other.root);
  if (it == other.files.end())
  {
    core_.say(tr("%1 could not be read.").arg(chosen), 6000);
    return;
  }
  std::vector<beamer::LookLine> look = beamer::look_of(it->second.bytes, it->second.tree);
  // Its theme files beside it, and what they use from there, come along.
  std::vector<fs::path> files = session::local_theme_files(root.parent_path(), look);
  review_look(from_path(root.filename()), std::move(look), root.parent_path(), std::move(files));
}

void LookImport::import_look_from_preset(const fs::path& file)
{
  auto bytes = engine::read_file(file);
  if (!bytes)
  {
    core_.say(library_message(bytes.error()), 6000);
    return;
  }
  auto preset = engine::read_preset(*bytes);
  if (!preset)
  {
    core_.say(QString{"%1: %2"}.arg(from_path(file.filename()), library_message(preset.error())), 6000);
    return;
  }
  review_look(tr("the preset “%1”").arg(qstr(preset->name)), beamer::look_from_lines(preset->lines));
}

namespace
{

/// The theme command and name the files `chosen` make, from their names
/// such as beamertheme<Name>.sty or beamercolortheme<Name>.sty.
std::optional<std::pair<std::string, std::string>> theme_files_use(const QStringList& chosen)
{
  std::optional<std::pair<std::string, std::string>> use;
  for (const QString& c : chosen)
  {
    const fs::path p = to_path(c);
    if (p.extension() != ".sty")
      continue;
    const std::string stem = p.stem().string();
    // A presentation theme wins over its color, font, inner and outer kin.
    for (const std::string_view command : beamer::theme_commands)
    {
      const std::string_view prefix = beamer::theme_file_prefix(command);
      if (stem.starts_with(prefix) && stem.size() > prefix.size() && (!use || command == "usetheme"))
        use = std::pair{std::string{command}, stem.substr(prefix.size())};
    }
  }
  return use;
}

} // namespace

void LookImport::import_theme_files()
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  const fs::path folder = snap->source->deck.root.parent_path();
  const QStringList chosen =
    core_.window_options().choose_theme_files
      ? core_.window_options().choose_theme_files()
      : QFileDialog::getOpenFileNames(&core_.window(), tr("A theme's files, to copy beside the deck"), QDir::homePath(),
                                      tr("Beamer themes (*.sty);;All files (*)"));
  if (chosen.isEmpty())
    return;
  // Copied beside the root file, where TeX finds them and they travel with
  // the deck. A file of the same name already there is left alone.
  std::vector<std::pair<fs::path, std::string>> files;
  QStringList skipped;
  for (const QString& c : chosen)
  {
    const fs::path from = to_path(c);
    auto bytes = engine::read_file(from);
    if (!bytes)
    {
      core_.say(library_message(bytes.error()), 6000);
      return;
    }
    std::error_code ec;
    if (fs::exists(folder / from.filename(), ec))
    {
      skipped << from_path(from.filename());
      continue;
    }
    files.emplace_back(from.filename(), std::move(*bytes));
  }
  if (auto written = engine::create_files(folder, files); !written)
  {
    core_.say(library_message(written.error()), 6000);
    return;
  }
  // The theme they make, used.
  const std::optional<std::pair<std::string, std::string>> use = theme_files_use(chosen);
  QString said = tr("Copied %n file(s) beside the deck.", nullptr, static_cast<int>(files.size()));
  if (!skipped.isEmpty())
    said += ' ' + tr("Already there, left as they are: %1.").arg(skipped.join(", "));
  if (use)
  {
    const auto [command, name] = *use;
    core_.edit_root(
      [command, name](std::string_view b, const Node& t) { return beamer::set_theme(b, t, command, name); });
    said += ' ' + tr("Now using \\%1{%2}.").arg(qstr(command), qstr(name));
  }
  core_.say(said, 8000);
}

namespace
{

/// The pixels of an ARGB32 `image`, row by row, as the 0xAARRGGBB values the
/// furniture is read from.
std::vector<std::uint32_t> argb_of(const QImage& image)
{
  const auto row = static_cast<std::size_t>(image.width());
  std::vector<std::uint32_t> out(row * static_cast<std::size_t>(image.height()));
  for (int y = 0; y < image.height(); ++y)
    std::memcpy(out.data() + static_cast<std::size_t>(y) * row, image.constScanLine(y), row * sizeof(std::uint32_t));
  return out;
}

/// The grid furniture is read on: 64 columns, rows to the page's shape.
std::pair<int, int> furniture_grid(bool wide) { return {64, wide ? 36 : 48}; }

} // namespace

void LookImport::import_look_from_pdf()
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  const QString chosen =
    core_.window_options().choose_pdf
      ? core_.window_options().choose_pdf()
      : QFileDialog::getOpenFileName(&core_.window(), tr("Bring in the look of a compiled deck"),
                                     from_path(snap->source->deck.root.parent_path()), tr("PDF (*.pdf)"));
  if (chosen.isEmpty())
    return;
  auto bytes = engine::read_file(to_path(chosen));
  if (!bytes)
  {
    core_.say(library_message(bytes.error()), 6000);
    return;
  }
  import_pdf = std::make_shared<const std::string>(std::move(*bytes));
  import_pdf_name = from_path(to_path(chosen).filename());
  import_pages.assign(import_pages_wanted, std::nullopt);
  // The renderer draws them on PDFium's one thread; on_import_pages runs once
  // all are in.
  for (int k = 0; k < import_pages_wanted; ++k)
    core_.request_render(import_slot + static_cast<std::uint64_t>(k), import_pdf, k, 640);
  core_.say(tr("Reading %1…").arg(import_pdf_name), 4000);
}

/// A theme the app has a picture of, scored by how like the PDF its frame
/// looks, overall and by layout alone.
struct LookImport::Candidate
{
  std::string theme;
  double score{0};
  double layout{0};
  beamer::Furniture furniture;
  QImage picture;
};

void LookImport::on_import_pages()
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  std::vector<const pdf::Image*> drawn;
  for (const auto& p : import_pages)
    if (p && !p->pixels.empty())
      drawn.push_back(&*p);
  if (drawn.empty())
  {
    core_.say(tr("%1 could not be read as a PDF.").arg(import_pdf_name), 6000);
    return;
  }
  const bool wide = static_cast<double>(drawn.front()->width) / drawn.front()->height > 1.5;
  const auto [columns, rows] = furniture_grid(wide);
  // The title page looks unlike the frames, so it is left out when there are
  // enough frames to vote.
  std::vector<beamer::Pixels> voters;
  for (std::size_t k = drawn.size() >= 3 ? 1 : 0; k < drawn.size(); ++k)
    voters.push_back({drawn[k]->width, drawn[k]->height, drawn[k]->pixels});
  const beamer::Furniture found = beamer::furniture_of(voters, columns, rows);
  show_pdf_matches(*drawn[drawn.size() >= 2 ? 1 : 0], wide, found, pdf_candidates(found, wide));
}

std::vector<LookImport::Candidate> LookImport::pdf_candidates(const beamer::Furniture& found, bool wide)
{
  const auto [columns, rows] = furniture_grid(wide);
  // Each theme the app has a picture of, by its frame's furniture.
  std::vector<Candidate> candidates;
  for (const std::string_view theme : beamer::starter_themes)
  {
    // Its last page, a frame in every theme (theme-shots).
    QImage frame{QString{":/theme-previews/%1-%2-frame.png"}.arg(theme.empty() ? QString{"default"} : qstr(theme),
                                                                 wide ? "169" : "43")};
    if (frame.isNull())
      continue;
    frame = frame.convertToFormat(QImage::Format_ARGB32);
    const std::vector<std::uint32_t> argb = argb_of(frame);
    const beamer::Pixels one{frame.width(), frame.height(), argb};
    beamer::Furniture f = beamer::furniture_of(std::span{&one, 1}, columns, rows);
    const double layout = beamer::layout_alike(found, f);
    // Color only tells apart themes laid out alike.
    const double score = layout + 0.1 * beamer::colours_alike(found, f);
    candidates.push_back({std::string{theme}, score, layout, std::move(f), std::move(frame)});
  }
  std::ranges::sort(candidates, std::greater{}, &Candidate::score);
  if (candidates.size() > 6)
    candidates.resize(6);
  return candidates;
}

void LookImport::show_pdf_matches(const pdf::Image& shown, bool wide, const beamer::Furniture& found,
                                  std::vector<Candidate> candidates)
{
  auto* dialog = new QDialog{&core_.window()};
  dialog->setObjectName("pdfMatch");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(tr("Bring In the Look of a PDF"));
  auto* column = new QVBoxLayout{dialog};
  auto* note = new QLabel{tr("A best effort: a PDF does not say which theme made it. These themes draw their "
                             "bars and bands where %1 does; the one chosen is recolored to match it. Logos, "
                             "pictures and shading are not brought in.")
                            .arg(import_pdf_name),
                          dialog};
  note->setWordWrap(true);
  column->addWidget(note);
  auto* row = new QHBoxLayout;
  auto* original = new QLabel{dialog};
  original->setObjectName("pdfPage");
  original->setPixmap(QPixmap::fromImage(to_qimage(shown, 1.0).scaledToWidth(tile_width, Qt::SmoothTransformation)));
  original->setToolTip(tr("A frame of %1").arg(import_pdf_name));
  row->addWidget(original, 0, Qt::AlignTop);
  auto shared = std::make_shared<std::vector<Candidate>>(std::move(candidates));
  QListWidget* list = add_candidate_list(dialog, wide, *shared);
  row->addWidget(list, 1);
  column->addLayout(row, 1);
  auto* buttons = new QDialogButtonBox{QDialogButtonBox::Cancel, dialog};
  QPushButton* use = buttons->addButton(tr("Use This Theme"), QDialogButtonBox::AcceptRole);
  use->setObjectName("usePdfMatch");
  use->setDefault(true);
  column->addWidget(buttons);
  dialog->resize(3 * (tile_width + 24) + tile_width + 80, 2 * (tile_width * 9 / 16) + 260);
  auto apply = [this, dialog, list, shared, found] { use_pdf_match(dialog, list, *shared, found); };
  QObject::connect(use, &QPushButton::clicked, dialog, apply);
  QObject::connect(list, &QListWidget::itemDoubleClicked, dialog, apply);
  QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
  dialog->open();
}

QListWidget* LookImport::add_candidate_list(QDialog* dialog, bool wide, const std::vector<Candidate>& candidates)
{
  auto* list = new QListWidget{dialog};
  list->setObjectName("pdfCandidates");
  list->setViewMode(QListView::IconMode);
  list->setIconSize(QSize{tile_width, tile_width * (wide ? 9 : 3) / (wide ? 16 : 4)});
  list->setResizeMode(QListView::Adjust);
  list->setMovement(QListView::Static);
  list->setSpacing(8);
  for (std::size_t k = 0; k < candidates.size(); ++k)
  {
    const Candidate& c = candidates[k];
    auto* item = new QListWidgetItem{
      QIcon{QPixmap::fromImage(c.picture.scaledToWidth(tile_width, Qt::SmoothTransformation))},
      tr("%1 — %2% alike").arg(theme_label(c.theme), QString::number(std::lround(c.layout * 100))), list};
    item->setData(Qt::UserRole, qstr(c.theme));
    item->setData(Qt::UserRole + 1, static_cast<int>(k));
  }
  if (list->count() > 0)
    list->setCurrentRow(0);
  return list;
}

void LookImport::use_pdf_match(QDialog* dialog, const QListWidget* list, const std::vector<Candidate>& candidates,
                               const beamer::Furniture& found)
{
  QListWidgetItem* item = list->currentItem();
  if (item == nullptr || import_job.joinable())
    return;
  const Candidate& c = candidates[static_cast<std::size_t>(item->data(Qt::UserRole + 1).toInt())];
  const compile::Options opt = core_.session_options().compile;
  const fs::path cache = theme_cache(core_);
  const fs::path templates = templates_folder();
  // The colors the theme paints with, from TeX, off the window's thread.
  import_job = std::jthread{
    [this, opt, cache, templates, theme = c.theme, found, reference = c.furniture](const std::stop_token& stop) {
      ImportColours done{theme, session::theme_colours(cache, opt, theme, stop, templates), found, reference, {}, {}};
      if (auto carried = session::carried_theme_files(templates, theme); carried && !carried->empty())
      {
        done.carried_folder = session::theme_colours_source(cache, theme);
        for (const auto& [path, bytes] : *carried)
          done.carried.push_back(path);
      }
      if (stop.stop_requested())
        return;
      // The job ends before this goes (~LookImport).
      core_.post([this, done = std::move(done)]() mutable { on_import_colours(done); });
    }};
  core_.say(tr("Working out %1's colors…").arg(theme_label(c.theme)), 0);
  dialog->accept();
}

void LookImport::on_import_colours(ImportColours& done)
{
  if (import_job.joinable())
    import_job.join();
  std::vector<std::string> lines;
  if (!done.theme.empty())
    lines.push_back(std::format("\\usetheme{{{}}}", done.theme));
  QString from = tr("%1, a best effort").arg(import_pdf_name);
  if (done.colours)
  {
    const auto pairs = beamer::colour_pairs(done.found, done.reference);
    for (std::string& l : beamer::recolour_lines(pairs, *done.colours))
      lines.push_back(std::move(l));
    core_.window().statusBar()->clearMessage();
  }
  else
  {
    core_.say(tr("The theme's colors could not be worked out (%1): the theme alone.")
                .arg(library_message(done.colours.error())),
              8000);
  }
  if (lines.empty())
  {
    //: Bring In a Look from a PDF: the PDF (%1, its file name) is drawn in
    //: Beamer's default look, so there is nothing to copy from it.
    core_.say(tr("%1 is in Beamer's default look: nothing to bring in.").arg(import_pdf_name), 8000);
    return;
  }
  review_look(from, beamer::look_from_lines(lines), done.carried_folder, done.carried);
}

void LookImport::ask_name(const QString& title, const QString& label, const QString& start,
                          std::function<std::optional<QString>(const QString&)> done)
{
  auto* dialog = new QDialog{&core_.window()};
  dialog->setObjectName("nameDialog");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(title);
  auto* form = new QFormLayout{dialog};
  auto* field = new QLineEdit{start, dialog};
  field->setObjectName("nameField");
  field->selectAll();
  form->addRow(label, field);
  auto* error = new QLabel{dialog};
  error->setObjectName("nameError");
  error->setWordWrap(true);
  error->setStyleSheet("color: #b3261e;");
  error->hide();
  form->addRow(error);
  auto* buttons = new QDialogButtonBox{QDialogButtonBox::Cancel, dialog};
  QPushButton* ok = buttons->addButton(tr("Save"), QDialogButtonBox::AcceptRole);
  ok->setObjectName("nameOk");
  ok->setDefault(true);
  form->addRow(buttons);
  QObject::connect(ok, &QPushButton::clicked, dialog, [dialog, field, error, done] {
    const QString name = field->text().trimmed();
    if (name.isEmpty())
    {
      error->setText(tr("A name, please."));
      error->show();
      return;
    }
    if (const auto why = done(name))
    {
      error->setText(*why);
      error->show();
      return;
    }
    dialog->accept();
  });
  QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
  dialog->open();
}

void LookImport::save_look_as_preset()
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  const auto& root = snap->source->deck.files.at(snap->source->deck.root);
  std::vector<std::string> lines;
  for (const beamer::LookLine& l : beamer::look_of(root.bytes, root.tree))
    lines.push_back(l.text);
  if (lines.empty())
  {
    core_.say(tr("This deck has no look of its own to save: it uses Beamer's default."), 6000);
    return;
  }
  const fs::path folder = engine::theme_presets_folder(core_.folders_in_use().presets);
  const QString start = qstr(snap->source->deck.root.parent_path().filename().string());
  ask_name(tr("Save the Look as a Preset"), tr("Name:"), start,
           [this, folder, lines](const QString& name) -> std::optional<QString> {
             const engine::ThemePreset p{name.toStdString(), lines};
             const auto saved = engine::save_preset(folder, p, false);
             // Already there: a second Save writes over it.
             if (!saved && !engine::save_preset(folder, p, last_preset_refused == name))
             {
               last_preset_refused = name;
               return tr("%1. Save again to replace it.").arg(library_message(saved.error()));
             }
             last_preset_refused.clear();
             core_.say(tr("Saved the preset “%1”.").arg(name), 6000);
             core_.rebuild_format(); // the Import menu lists it
             return std::nullopt;
           });
}

void LookImport::save_look_as_theme_file()
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  const auto& root = snap->source->deck.files.at(snap->source->deck.root);
  const std::vector<beamer::LookLine> look = beamer::look_of(root.bytes, root.tree);
  if (look.empty())
  {
    core_.say(tr("This deck has no look of its own to save: it uses Beamer's default."), 6000);
    return;
  }
  const fs::path folder = snap->source->deck.root.parent_path();
  // The suggested name stays English: it becomes \usetheme{MyTheme}, letters only.
  ask_name(tr("Save the Look as a Theme File"), tr("Theme name:"), "MyTheme",
           [this, folder, look](const QString& name) -> std::optional<QString> {
             const std::string n = name.toStdString();
             if (!std::ranges::all_of(n, [](char c) {
                   return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
                 }))
               return tr("Letters and digits only: it becomes \\usetheme{%1}.").arg(name);
             const fs::path file = std::format("beamertheme{}.sty", n);
             const std::vector<std::pair<fs::path, std::string>> files{{file, beamer::theme_file_text(n, look)}};
             if (auto written = engine::create_files(folder, files); !written)
               return library_message(written.error());
             // The deck now loads it: its own look lines become the one line.
             const std::vector<beamer::LookLine> one =
               beamer::look_from_lines(std::vector<std::string>{std::format("\\usetheme{{{}}}", n)});
             core_.edit_root([one](std::string_view b, const Node& t) { return beamer::apply_look(b, t, one); });
             core_.say(tr("Wrote %1 beside the deck; it now uses \\usetheme{%2}.").arg(from_path(file), name), 8000);
             return std::nullopt;
           });
}

} // namespace deck::app
