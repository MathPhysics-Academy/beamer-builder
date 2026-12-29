// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The Format sidebar and its theme picker. See format-part.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "format-part.hpp"
#include "look-import.hpp"
#include "theme-previews.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

namespace
{

/// A sidebar group's form in `box`, each label above a field as wide as the
/// column. Side by side, a narrow column left the fields a sliver.
QFormLayout* sidebar_form(QWidget* box)
{
  auto* form = new QFormLayout{box};
  form->setRowWrapPolicy(QFormLayout::WrapAllRows);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  form->setVerticalSpacing(4);
  return form;
}

/// Selects `value` in `combo`, adding it first when it is not among the items.
void select_or_add(QComboBox* combo, const QString& value)
{
  int k = combo->findData(value);
  if (k < 0)
  {
    combo->addItem(value, value);
    k = combo->count() - 1;
  }
  combo->setCurrentIndex(k);
}

/// Choose `name` with `command`, or none (empty `name` with `none`).
session::RootEdit theme_change(std::string command, std::optional<std::string> name)
{
  return [command = std::move(command), name = std::move(name)](std::string_view bytes, const Node& tree) {
    return beamer::set_theme(bytes, tree, command, name ? std::optional<std::string_view>{*name} : std::nullopt);
  };
}

/// The last of `uses` named `name`; null when none is.
template<std::ranges::forward_range R>
  requires requires(std::ranges::range_reference_t<const R> u, std::string_view n) {
    { u.name == n } -> std::convertible_to<bool>;
  }
const std::ranges::range_value_t<R>* last_named(const R& uses, std::string_view name)
{
  const std::ranges::range_value_t<R>* last = nullptr;
  for (const auto& u : uses)
    if (u.name == name)
      last = &u;
  return last;
}

/// Sets the foreground or background of `colour` to `value`, or to the
/// theme's when there is none. The other half stays as written.
session::RootEdit colour_change(std::string colour, bool foreground, std::optional<std::string> value)
{
  return [colour = std::move(colour), foreground, value = std::move(value)](std::string_view bytes, const Node& tree) {
    const std::vector<beamer::ColourUse> uses = beamer::colour_uses(bytes, tree);
    const beamer::ColourUse* u = last_named(uses, colour);
    std::optional<std::string> fg = u != nullptr ? u->fg : std::nullopt;
    std::optional<std::string> bg = u != nullptr ? u->bg : std::nullopt;
    (foreground ? fg : bg) = value;
    return beamer::set_colour(bytes, tree, colour, fg ? std::optional<std::string_view>{*fg} : std::nullopt,
                              bg ? std::optional<std::string_view>{*bg} : std::nullopt);
  };
}

} // namespace

FormatPart::FormatPart(WindowCore& core, ThemePreviews& previews, LookImport& look, QWidget* parent)
  : core_{core}, previews_{previews}, look_{look}
{
  format_area = new QScrollArea{parent};
  format_area->setObjectName("format");
  format_area->setWidgetResizable(true);
  format_area->setMinimumWidth(220);
  format_area->setFrameShape(QFrame::NoFrame);
  // Its fields narrow to the column rather than run off its edge.
  format_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  // Controls use the scroll area as their context object, not themselves,
  // because a replaced body is deleted later and may outlive this part.
}

QScrollArea* FormatPart::area() const { return format_area; }

const std::vector<beamer::Setting>& FormatPart::settings() const { return format_settings; }

std::uint64_t FormatPart::generation() const { return format_generation; }

bool FormatPart::take_look(const session::Snapshot& s)
{
  const bool changed = s.resolved != colours_shown || s.theme_catalogue != options_shown;
  colours_shown = s.resolved;
  options_shown = s.theme_catalogue;
  return changed;
}

/// The sidebar's body, its three tabs and their pages, and the groups of
/// settings made on them so far.
struct FormatPart::Pages
{
  QWidget* body{nullptr};
  QTabWidget* tabs{nullptr};
  QVBoxLayout* slide{nullptr};
  QVBoxLayout* deck{nullptr};
  QVBoxLayout* theme{nullptr};
  std::map<beamer::Target, QFormLayout*> groups;
};

namespace
{

/// A group of settings, `title` its heading, in `body`.
QGroupBox* settings_box(const QString& title, QWidget* body)
{
  auto* box = new QGroupBox{title, body};
  // A heading with no box around the fields; a box inside the sidebar
  // looked out of place.
  box->setFlat(true);
  // Fusion boxes a flat group too, so its border is removed.
  {
    const auto* proxy = qobject_cast<const QProxyStyle*>(box->style());
    const QStyle* base = proxy != nullptr && proxy->baseStyle() != nullptr ? proxy->baseStyle() : box->style();
    if (base->name().compare("macos", Qt::CaseInsensitive) != 0)
      box->setStyleSheet("QGroupBox { border: none; margin-top: 1.3em; padding: 0; }"
                         "QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 0; }");
  }
  return box;
}

} // namespace

void FormatPart::rebuild()
{
  const auto& snap = core_.snapshot();
  ++format_generation;
  const std::uint64_t generation = format_generation;
  format_settings.clear();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  const std::optional<session::Selection>& selection = core_.current_selection();
  if (!snap || !snap->source)
  {
    replace_format_body(no_deck_body());
    return;
  }
  Pages pages = format_pages();
  format_at = session::format_target(*snap->source, frames, selection);
  format_settings = beamer::settings(format_at.at);
  // A title page selected: what it shows is the deck's title data, so
  // that comes first on the Slide tab, named for it.
  bool title_page = false;
  if (selection && selection->level == session::Level::block)
    if (const session::FrameItem* f = frame_item(frames, selection->frame); f != nullptr)
      if (const Block* b = session::block_at(f->entry->view.blocks, selection->block))
        title_page = b->kind == BlockKind::generated;
  for (std::size_t i = 0; i < format_settings.size(); ++i)
  {
    QFormLayout* form = settings_group(pages, format_settings[i].target, selection, frames);
    add_setting(form, pages.body, i, generation);
  }
  if (selection)
    if (const Block* table = session::selected_table(frames, *selection))
      pages.slide->insertWidget(0, table_grid(*selection, *table, pages.body));
  finish_pages(pages, title_page);
  replace_format_body(pages.body);
}

QWidget* FormatPart::no_deck_body()
{
  auto* empty = new QWidget;
  auto* empty_layout = new QVBoxLayout{empty};
  auto* hint = new QLabel{tr("No deck open"), empty};
  hint->setAlignment(Qt::AlignCenter);
  hint->setEnabled(false);
  empty_layout->addWidget(hint, 1);
  return empty;
}

FormatPart::Pages FormatPart::format_pages()
{
  // Three tabs that scroll on their own. Qt's tab row is hidden, and
  // page_switcher puts three equal buttons in its place.
  Pages pages;
  auto* body = new QWidget;
  pages.body = body;
  auto* body_column = new QVBoxLayout{body};
  body_column->setContentsMargins(8, 8, 8, 0);
  body_column->setSpacing(6);
  auto* tabs = new QTabWidget{body};
  pages.tabs = tabs;
  tabs->setObjectName("formatTabs");
  auto add_page = [&](const char* name, const QString& title) {
    auto* scroll = new QScrollArea;
    scroll->setObjectName(name);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* inside = new QWidget;
    auto* column = new QVBoxLayout{inside};
    column->setContentsMargins(0, 4, 0, 8); // edges in line with the buttons above
    scroll->setWidget(inside);
    tabs->addTab(scroll, title);
    return column;
  };
  pages.slide = add_page("formatSlide", tr("Slide"));
  pages.deck = add_page("formatDeck", tr("Deck"));
  pages.theme = add_page("formatTheme", tr("Theme"));
  {
    // Named for its page, not its translated words.
    auto* switcher = page_switcher(
      tabs, body, [tabs](int k) { return QString{"formatTab:%1"}.arg(tabs->widget(k)->objectName().mid(6)); });
    switcher->setObjectName("formatSwitcher");
    body_column->addWidget(switcher);
    body_column->addWidget(tabs, 1);
  }
  return pages;
}

QString FormatPart::block_kind_words(BlockKind kind)
{
  switch (kind)
  {
    case BlockKind::text:
      return tr("Text");
    case BlockKind::list:
      return tr("List");
    case BlockKind::item:
      return tr("Item");
    case BlockKind::block:
      return tr("Block");
    case BlockKind::columns:
      return tr("Columns");
    case BlockKind::column:
      return tr("Column");
    case BlockKind::image:
      return tr("Picture");
    case BlockKind::math:
      return tr("Equation");
    case BlockKind::table:
      return tr("Table");
    case BlockKind::generated:
      return tr("Made by TeX");
    case BlockKind::pause:
      return tr("Pause", "a step marker between blocks, a noun");
    case BlockKind::group:
      return tr("Group");
    case BlockKind::container:
      return tr("Environment");
    case BlockKind::listing:
      return tr("Listing", "code shown as written, a noun");
    case BlockKind::raw:
      return tr("TeX");
  }
  return tr("Block");
}

QString FormatPart::selection_heading(const session::Selection& selection,
                                      const std::vector<session::FrameItem>& frames)
{
  QStringList path;
  for (const std::size_t i : selection.block)
    path << QString::number(i + 1);
  // Named by kind and place as beambu names it, 2.2.1 being the first in
  // the second in the second. "Block" is only for Beamer's titled boxes.
  const Block* chosen = nullptr;
  if (const session::FrameItem* f = frame_item(frames, selection.frame); f != nullptr)
    chosen = session::block_at(f->entry->view.blocks, selection.block);
  const QString kind = chosen != nullptr ? block_kind_words(chosen->kind) : tr("Block");
  //: The Format sidebar's heading for the selection: its kind
  //: ("Picture", "List"…) and its place in the frame ("2.2.1").
  return tr("%1 %2").arg(kind, path.join('.'));
}

QFormLayout* FormatPart::settings_group(Pages& pages, beamer::Target t,
                                        const std::optional<session::Selection>& selection,
                                        const std::vector<session::FrameItem>& frames)
{
  using beamer::Target;
  if (const auto it = pages.groups.find(t); it != pages.groups.end())
    return it->second;
  QString title = tr("Deck");
  if (t == Target::frame)
    title = tr("Frame %1").arg(selection ? selection->frame : 0);
  if (t == Target::block && selection)
    title = selection_heading(*selection, frames);
  auto* box = settings_box(title, pages.body);
  auto* form = sidebar_form(box);
  form->setLabelAlignment(Qt::AlignLeft);
  form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
  if (t != Target::deck)
    pages.slide->addWidget(box);
  else
    pages.deck->addWidget(box);
  pages.groups.emplace(t, form);
  return form;
}

void FormatPart::add_setting(QFormLayout* form, QWidget* body, std::size_t i, std::uint64_t generation)
{
  const beamer::Setting& s = format_settings[i];
  const QString name = qstr(std::format("format:{}:{}", s.entry->id, s.key));
  const QString label_text = library_words("Format", s.label);
  const QString label_tip = qstr(s.key.empty() ? std::string{s.entry->names} : s.key);
  // The setting's name before its control (a toggle carries its own).
  auto label = [&] {
    auto* l = new QLabel{label_text, body};
    l->setToolTip(label_tip);
    l->setWordWrap(true);
    return l;
  };
  const Send send = [this, generation, i](std::optional<std::string> v) { apply_setting(generation, i, std::move(v)); };
  if (s.source_only)
  {
    // Shown only: it is edited in the source, never from here.
    auto* shown = new QLabel{s.value.empty() ? QString{"—"} : qstr(s.value), body};
    shown->setObjectName(name);
    shown->setEnabled(false);
    shown->setToolTip(tr("Edited in the source"));
    form->addRow(label(), shown);
    return;
  }
  switch (s.control)
  {
    case beamer::Control::toggle:
    {
      // The box carries its own label, on one row.
      auto* box = new QCheckBox{label_text, body};
      box->setObjectName(name);
      box->setToolTip(label_tip);
      box->setChecked(s.set);
      QObject::connect(box, &QCheckBox::toggled, format_area,
                       [send](bool on) { send(on ? std::optional<std::string>{""} : std::nullopt); });
      form->addRow(box);
      break;
    }
    case beamer::Control::choice:
    {
      QComboBox* combo = choice_box(s, name, body, send);
      form->addRow(label(), combo);
      break;
    }
    default:
    {
      QWidget* row = text_field(s, name, body, send);
      form->addRow(label(), row);
      break;
    }
  }
}

QString FormatPart::choice_words(std::string_view id, std::string_view c)
{
  if (id == "listing.numbers")
    return c == "left" ? tr("On the left") : tr("On the right");
  if (id == "block.align")
    return align_words(c);
  //: A list's kind in the Format sidebar: itemize, enumerate and
  //: description, as word processors name them.
  if (id == "list.kind")
    return c == "itemize" ? tr("Bullets") : c == "enumerate" ? tr("Numbers") : tr("Descriptions");
  // Beamer writes a ratio's two numbers run together (169 is 16:9); 141 is
  // A4 paper's 1.41:1.
  if (id == "deck.aspectratio")
  {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> ratios{{{"2013", "20:13"},
                                                                                          {"1610", "16:10"},
                                                                                          {"169", "16:9"},
                                                                                          {"149", "14:9"},
                                                                                          {"141", "1.41:1"},
                                                                                          {"54", "5:4"},
                                                                                          {"43", "4:3"},
                                                                                          {"32", "3:2"}}};
    for (const auto& [written, ratio] : ratios)
      if (c == written)
        return qstr(ratio);
  }
  return qstr(c);
}

QString FormatPart::unset_words(std::string_view id)
{
  QString unset = tr("Not set");
  if (id == "deck.aspectratio")
    unset = tr("Default (4:3)");
  if (id == "deck.fontsize")
    unset = tr("Default (11pt)");
  //: The deck's variant when none is set: the slides as presented, not a
  //: handout or notes. "presentation" is Beamer's own name for it.
  if (id == "deck.variant")
    unset = tr("Default (presentation)");
  if (id == "deck.align")
    unset = tr("Default (centered)");
  if (id == "frame.align" || id == "columns.align")
    unset = tr("Default (the deck's)");
  if (id == "block.align")
    unset = align_words({});
  //: A frame's transition in the Format sidebar, when the deck sets none.
  if (id == "frame.transition")
    unset = tr("None");
  //: A frame's fragile option in the Format sidebar, when not set.
  if (id == "frame.option.fragile" || id == "listing.numbers")
    unset = tr("Off");
  //: A code listing's language in the Format sidebar, when not set.
  if (id == "listing.language")
    unset = tr("Plain text");
  return unset;
}

QComboBox* FormatPart::choice_box(const beamer::Setting& s, const QString& name, QWidget* body, const Send& send)
{
  auto* combo = new QComboBox{body};
  combo->setObjectName(name);
  combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  combo->setMinimumContentsLength(5);
  // Each item carries its value: none for "not set", "" for the bare key.
  // The unset item says what Beamer does then, so it is not read as "none".
  if (!s.required)
    combo->addItem(unset_words(s.entry->id));
  //: A Format sidebar pop-up's choice: the option written without a value.
  if (s.flag_ok)
    combo->addItem(tr("On"), QString{""});
  for (const std::string& c : s.choices)
    combo->addItem(choice_words(s.entry->id, c), qstr(c));
  combo->setCurrentIndex(s.set ? written_choice(combo, s) : 0);
  QObject::connect(combo, &QComboBox::activated, format_area, [combo, send](int k) {
    const QVariant v = combo->itemData(k);
    send(v.isValid() ? std::optional<std::string>{v.toString().toStdString()} : std::nullopt);
  });
  return combo;
}

int FormatPart::written_choice(QComboBox* combo, const beamer::Setting& s)
{
  // The written value is selected, ignoring case for a listing's language
  // as listings does. A value not among the choices is added so that it
  // does not show as not set.
  const Qt::CaseSensitivity cs = s.entry->id == "listing.language" ? Qt::CaseInsensitive : Qt::CaseSensitive;
  int found = -1;
  for (int k = 0; k < combo->count(); ++k)
  {
    const QVariant v = combo->itemData(k);
    if (v.isValid() && v.toString().compare(qstr(s.value), cs) == 0 && (found < 0 || v.toString() == qstr(s.value)))
      found = k;
  }
  if (found < 0)
  {
    combo->addItem(qstr(s.value), qstr(s.value));
    found = combo->count() - 1;
  }
  return found;
}

QWidget* FormatPart::text_field(const beamer::Setting& s, const QString& name, QWidget* body, const Send& send)
{
  auto* row = new QWidget{body};
  auto* h = new QHBoxLayout{row};
  h->setContentsMargins(0, 0, 0, 0);
  QCheckBox* on = nullptr;
  if (s.flag_ok)
  {
    on = new QCheckBox{row};
    on->setObjectName(name + ":on");
    on->setChecked(s.set);
    h->addWidget(on);
  }
  auto* edit = new QLineEdit{row};
  edit->setObjectName(name);
  edit->setMinimumWidth(40);
  edit->setText(s.set ? qstr(s.value) : QString{});
  edit->setCursorPosition(0); // a long value shows its start
  // Beamer's \date, unset, is \today: the title page shows a date.
  // Written but empty (\date{}) is not unset: it shows nothing.
  edit->setPlaceholderText(s.flag_ok                    ? tr("no value")
                           : s.set                      ? tr("empty: nothing is shown")
                           : s.entry->id == "deck.date" ? tr("not set: today's date is shown")
                                                        : tr("not set"));
  edit->setEnabled(on == nullptr || s.set);
  h->addWidget(edit, 1);
  if (s.entry->id == "deck.titlegraphic")
    add_picture_button(row, edit, name, h, send);
  QObject::connect(edit, &QLineEdit::editingFinished, format_area, [edit, on, send] {
    // Only a typed change is an edit. Otherwise clicking in and out can
    // remove an empty \date{}, and Beamer then shows today's date.
    if (!edit->isModified())
      return;
    edit->setModified(false);
    const std::string v = edit->text().toStdString();
    if (on != nullptr)
    {
      if (on->isChecked())
        send(v);
    }
    else
    {
      send(v.empty() ? std::nullopt : std::optional<std::string>{v});
    }
  });
  if (on != nullptr)
    QObject::connect(on, &QCheckBox::toggled, format_area, [edit, send](bool checked) {
      edit->setEnabled(checked);
      send(checked ? std::optional<std::string>{edit->text().toStdString()} : std::nullopt);
    });
  return row;
}

void FormatPart::add_picture_button(QWidget* row, QLineEdit* edit, const QString& name, QHBoxLayout* h,
                                    const Send& send)
{
  // The title graphic is TeX, \titlegraphic{\includegraphics…}. A chosen
  // picture from outside the deck is copied into its images folder.
  edit->setPlaceholderText(tr("not set: a picture, or TeX"));
  auto* pick = new QPushButton{tr("Picture…"), row};
  pick->setObjectName(name + ":picture");
  pick->setToolTip(tr("Choose a picture (a logo) for the title page"));
  h->addWidget(pick);
  QObject::connect(pick, &QPushButton::clicked, format_area, [this, send] {
    const auto& snap = core_.snapshot();
    if (!snap || !snap->source)
      return;
    const fs::path deck_dir = snap->source->deck.root.parent_path();
    const QString chosen =
      core_.window_options().choose_image
        ? core_.window_options().choose_image()
        : QFileDialog::getOpenFileName(&core_.window(), tr("A picture for the title page"), from_path(deck_dir),
                                       tr("Images (*.png *.jpg *.jpeg *.pdf *.eps)"));
    if (chosen.isEmpty())
      return;
    auto placed = session::picture_in_deck(deck_dir, to_path(chosen));
    if (!placed)
    {
      core_.say(library_message(placed.error()), 6000);
      return;
    }
    send(std::format("\\includegraphics[height=1.5cm]{{{}}}", placed->generic_string()));
  });
}

void FormatPart::finish_pages(Pages& pages, bool title_page)
{
  QWidget* body = pages.body;
  QTabWidget* tabs = pages.tabs;
  // A title page shows the deck's title data, which is the Deck tab's.
  if (title_page)
  {
    auto* note = new QLabel{tr("This is the title page: it shows the deck's title, author and date."), body};
    note->setWordWrap(true);
    auto* show = new QPushButton{tr("Edit Them in Deck"), body};
    show->setObjectName("formatShowDeck");
    QObject::connect(show, &QPushButton::clicked, tabs, [tabs] { tabs->setCurrentIndex(1); });
    pages.slide->insertWidget(0, show);
    pages.slide->insertWidget(0, note);
  }
  if (pages.slide->count() == 0)
  {
    auto* hint = new QLabel{tr("Click a frame or something on the slide to set its options here."), body};
    hint->setWordWrap(true);
    hint->setEnabled(false);
    pages.slide->addWidget(hint);
  }
  pages.theme->addWidget(theme_group(body));
  for (QVBoxLayout* column : {pages.slide, pages.deck, pages.theme})
    column->addStretch(1);
  // Pop-ups here shrink with the column and cut their text short. Sized to
  // their longest choice, two in a row made the Theme tab wider than the
  // sidebar. macOS's pop-up asks for at least 128 points, too wide for two
  // in a row, so the least width is our own.
  for (const auto those = body->findChildren<QComboBox*>(); QComboBox* combo : those)
  {
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(6);
    combo->setMinimumWidth(72);
  }
}

namespace
{

/// `table`'s cells in `grid`, `columns` wide, their text from `bytes`;
/// the grid as tall as its rows, up to a dozen.
void fill_cells(QTableWidget* grid, const Block& table, std::string_view bytes, int columns)
{
  for (std::size_t r = 0; r < table.rows.size(); ++r)
  {
    int c = 0;
    for (std::size_t k = 0; k < table.rows[r].size(); ++k)
    {
      const Cell& cell = table.rows[r][k];
      auto* item = new QTableWidgetItem{qstr(text(cell.content, bytes))};
      item->setData(Qt::UserRole, static_cast<qulonglong>(k));
      item->setToolTip(item->text());
      grid->setItem(static_cast<int>(r), c, item);
      if (cell.columns > 1)
        grid->setSpan(static_cast<int>(r), c, 1, cell.columns);
      c += cell.columns;
    }
    // A short row: the rest is not there to type in.
    for (; c < columns; ++c)
    {
      auto* none = new QTableWidgetItem;
      none->setFlags(Qt::NoItemFlags);
      grid->setItem(static_cast<int>(r), c, none);
    }
  }
  grid->resizeColumnsToContents();
  for (int c = 0; c < columns; ++c)
    grid->setColumnWidth(c, std::clamp(grid->columnWidth(c), 48, 220));
  // Tall enough for every row, up to a dozen; more scroll.
  const int shown = std::min(static_cast<int>(table.rows.size()), 12);
  grid->setFixedHeight(grid->horizontalHeader()->sizeHint().height() +
                       shown * grid->verticalHeader()->defaultSectionSize() + 2 * grid->frameWidth() +
                       grid->horizontalScrollBar()->sizeHint().height());
}

} // namespace

QWidget* FormatPart::table_grid(const session::Selection& selection, const Block& table, QWidget* parent)
{
  const std::uint64_t generation = format_generation;
  const session::FrameItem* f = frame_item(core_.deck_frames(), selection.frame);
  const std::string_view bytes = f->entry->bytes;

  // The old grid's cursor, and whether it had the focus: kept over a
  // rebuild, so typing a cell and pressing Tab goes on to the next one.
  int keep_row = -1;
  int keep_column = -1;
  bool keep_focus = false;
  if (QWidget* old = format_area->widget())
    if (const auto* g = old->findChild<QTableWidget*>("format:table"))
    {
      keep_row = g->currentRow();
      keep_column = g->currentColumn();
      const QWidget* focus = QApplication::focusWidget();
      keep_focus = focus != nullptr && (focus == g || g->isAncestorOf(focus));
    }

  int columns = 0;
  for (const std::vector<Cell>& row : table.rows)
  {
    int n = 0;
    for (const Cell& c : row)
      n += c.columns;
    columns = std::max(columns, n);
  }
  auto* box = new QGroupBox{tr("Table cells"), parent};
  auto* v = new QVBoxLayout{box};
  auto* grid = new QTableWidget{static_cast<int>(table.rows.size()), columns, box};
  grid->setObjectName("format:table");
  grid->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
                        QAbstractItemView::AnyKeyPressed | QAbstractItemView::SelectedClicked);
  grid->setSelectionMode(QAbstractItemView::SingleSelection);
  grid->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
  grid->setWordWrap(false);
  grid->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
  grid->verticalHeader()->setDefaultSectionSize(grid->fontMetrics().height() + 8);
  fill_cells(grid, table, bytes, columns);
  if (keep_row >= 0 && keep_row < grid->rowCount() && keep_column >= 0 && keep_column < grid->columnCount())
    grid->setCurrentCell(keep_row, keep_column);
  if (keep_focus)
    QTimer::singleShot(0, grid, [grid] { grid->setFocus(Qt::OtherFocusReason); });

  QObject::connect(grid, &QTableWidget::itemChanged, format_area,
                   [this, generation](QTableWidgetItem* item) { cell_typed(generation, item); });
  v->addWidget(grid);
  auto* hint = new QLabel{tr("Cells as TeX: type to change one; Tab goes on to the next."), box};
  hint->setWordWrap(true);
  hint->setEnabled(false);
  v->addWidget(hint);
  return box;
}

void FormatPart::cell_typed(std::uint64_t generation, const QTableWidgetItem* item)
{
  // A grid from before the last rebuild refers to cells that may have moved.
  const auto& snap = core_.snapshot();
  if (generation != format_generation || core_.deck_session() == nullptr || !snap || !snap->source ||
      !core_.current_selection())
    return;
  const QVariant k = item->data(Qt::UserRole);
  if (!k.isValid())
    return;
  auto change =
    session::edit_cell(core_.deck_frames(), *core_.current_selection(), static_cast<std::size_t>(item->row()),
                       static_cast<std::size_t>(k.toULongLong()), item->text().toStdString());
  if (!change)
  {
    core_.say(library_message(change.error()), 6000);
    rebuild(); // the cell as it is again
    return;
  }
  if (change->empty())
    return;
  core_.deck_session()->edit(snap->source->revision, std::move(*change));
}

void FormatPart::replace_format_body(QWidget* body)
{
  // Taking the scroll area's widget hides the focused field, and Qt then
  // moves the focus into a widget that is gone, which crashes. So the focus
  // is released first and given back to the same field in the new body,
  // with what was typed in it.
  QString focused;
  QString typed;
  int cursor = -1;
  bool typing = false;
  if (QWidget* f = QApplication::focusWidget(); f != nullptr && format_area->isAncestorOf(f))
  {
    focused = f->objectName();
    if (const auto* line = qobject_cast<QLineEdit*>(f))
    {
      typed = line->text();
      cursor = line->cursorPosition();
      typing = line->isModified();
    }
    f->clearFocus();
  }
  // The old body goes later: a widget of it may be in the middle of
  // sending its last signal.
  if (QWidget* old = format_area->takeWidget())
    old->deleteLater();
  format_area->setWidget(body);
  // A click on another frame rebuilds the sidebar: the tab and places kept.
  if (auto* tabs = body->findChild<QTabWidget*>("formatTabs"))
    keep_tab_places(tabs);
  if (focused.isEmpty())
    return;
  QWidget* again = body->findChild<QWidget*>(focused);
  if (again == nullptr || !again->isEnabled())
    return;
  again->setFocus(Qt::OtherFocusReason);
  if (auto* line = qobject_cast<QLineEdit*>(again))
  {
    if (typing)
    {
      line->setText(typed);
      line->setModified(true);
    }
    if (cursor >= 0)
      line->setCursorPosition(std::min(cursor, static_cast<int>(line->text().size())));
  }
}

// Each page records its scroll place and gets it back once its range can
// hold it; a page not yet laid out reads as scrolled to the top. The
// sidebar is the context object because tabs from an old rebuild are
// deleted later and may outlive this part.
void FormatPart::keep_tab_places(QTabWidget* tabs)
{
  tabs->setCurrentIndex(std::clamp(format_tab, 0, tabs->count() - 1));
  QObject::connect(tabs, &QTabWidget::currentChanged, format_area, [this](int k) { format_tab = k; });
  for (const auto those = tabs->findChildren<QScrollArea*>(); auto* scroll : those)
    keep_scroll_place(scroll);
}

void FormatPart::keep_scroll_place(QScrollArea* scroll)
{
  const QString name = scroll->objectName();
  QScrollBar* bar = scroll->verticalScrollBar();
  const auto it = format_scroll.find(name);
  auto pending = std::make_shared<std::optional<int>>();
  if (it != format_scroll.end() && it->second > 0)
    *pending = it->second;
  QObject::connect(bar, &QScrollBar::rangeChanged, format_area, [bar, pending](int, int max) {
    if (!*pending)
      return;
    bar->setValue(std::min(**pending, max));
    if (max >= **pending)
      pending->reset();
  });
  // Only while it is the sidebar's: a page taken out by a rebuild drops
  // to the top as it goes, which is no place to keep.
  QPointer<QScrollArea> mine{scroll};
  QObject::connect(bar, &QScrollBar::valueChanged, format_area, [this, name, pending, mine](int v) {
    if (!*pending && mine && format_area->isAncestorOf(mine))
      format_scroll[name] = v;
  });
  // Laid out already (putting the body in lays it out): back at once.
  if (*pending && bar->maximum() >= **pending)
  {
    bar->setValue(**pending);
    pending->reset();
  }
  // Scrolled by hand before the place came back: that wins.
  QObject::connect(bar, &QScrollBar::actionTriggered, format_area, [pending](int) { pending->reset(); });
}

void FormatPart::apply_setting(std::uint64_t generation, std::size_t i, std::optional<std::string> value)
{
  const auto& snap = core_.snapshot();
  if (generation != format_generation || i >= format_settings.size() || core_.deck_session() == nullptr || !snap ||
      !snap->source)
    return;
  const beamer::Setting& s = format_settings[i];
  // Nothing changed: no edit.
  if (value.has_value() == s.set && (!value || *value == s.value))
    return;
  // An alignment moves the block into its environment or out of one: made
  // as the slide's menu makes it, so that the block stays selected.
  if (s.entry->id == "block.align" && core_.current_selection())
  {
    core_.align_block(*core_.current_selection(), std::move(value));
    return;
  }
  auto change = session::format_edit(format_at, s, value ? std::optional<std::string_view>{*value} : std::nullopt);
  if (!change)
  {
    core_.say(library_message(change.error()), 6000);
    rebuild(); // show the value as it is again
    return;
  }
  core_.deck_session()->edit(snap->source->revision, std::move(*change));
}


// ======================================================================
// The Theme tab and its picker

void FormatPart::choose_theme()
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  if (QWidget* open_already = core_.window().findChild<QDialog*>("themePicker"))
  {
    open_already->raise();
    return;
  }
  const session::FormatTarget t = session::format_target(*snap->source, core_.deck_frames(), core_.current_selection());
  if (t.at.root_tree == nullptr)
    return;
  const std::string current = beamer::theme_of(t.at.root_bytes, *t.at.root_tree, "usetheme").value_or(std::string{});
  const bool wide = snap->source->outline.class_options.contains("aspectratio=16");
  auto* dialog = new QDialog{&core_.window()};
  dialog->setObjectName("themePicker");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(tr("Choose a Theme"));
  // Four tiles a row, two rows and more in view.
  dialog->resize(4 * (tile_width + 24) + 60, 2 * (tile_width * 9 / 16) + 330);
  auto* column = new QVBoxLayout{dialog};
  auto* note = new NoteLabel{tr("Double-click a theme to use it, or choose one and press Use This Theme."), dialog};
  column->addWidget(note);
  QListWidget* grid = theme_grid(dialog, current, wide);
  column->addWidget(grid, 1);
  auto* buttons = new QDialogButtonBox{QDialogButtonBox::Cancel, dialog};
  QPushButton* use = buttons->addButton(tr("Use This Theme"), QDialogButtonBox::AcceptRole);
  use->setObjectName("useTheme");
  use->setDefault(true);
  column->addWidget(buttons);
  auto apply = [this, grid, dialog] { use_chosen_theme(grid, dialog); };
  QObject::connect(use, &QPushButton::clicked, dialog, apply);
  QObject::connect(grid, &QListWidget::itemDoubleClicked, dialog, apply);
  QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
  dialog->open();
}

void FormatPart::use_chosen_theme(const QListWidget* grid, QDialog* dialog)
{
  QListWidgetItem* item = grid->currentItem();
  const auto& snap = core_.snapshot();
  if (item == nullptr || !snap || !snap->source)
    return;
  const std::string name = item->data(Qt::UserRole).toString().toStdString();
  // A theme the app carries: its files and license beside the deck first,
  // so TeX finds it; one already there of that name is left as it is.
  auto carried = session::carried_theme_files(templates_folder(), name);
  if (!carried)
  {
    core_.say(library_message(carried.error()), 6000);
    return;
  }
  if (!carried->empty())
  {
    const fs::path folder = snap->source->deck.root.parent_path();
    std::vector<std::pair<fs::path, std::string>> missing;
    for (auto& [path, bytes] : *carried)
    {
      std::error_code ec;
      if (!fs::exists(folder / path, ec))
        missing.emplace_back(path, std::move(bytes));
    }
    if (auto written = engine::create_files(folder, missing); !written)
    {
      core_.say(library_message(written.error()), 6000);
      return;
    }
  }
  core_.edit_root(theme_change("usetheme", name.empty() ? std::nullopt : std::optional<std::string>{name}));
  dialog->accept();
}

namespace
{

/// A further Theme tab group headed `title`, laid out like the first.
std::pair<QGroupBox*, QFormLayout*> theme_tab_group(QWidget* container, QVBoxLayout* stack, const QString& title,
                                                    const char* name)
{
  auto* g = new QGroupBox{title, container};
  g->setObjectName(name);
  auto* f = sidebar_form(g);
  stack->addWidget(g);
  return std::pair{g, f};
}

/// The catalog's choices for template `name`, by their own names.
std::vector<std::pair<std::string, QString>>
catalogue_choices(const std::shared_ptr<const session::ThemeCatalogue>& catalogue, std::string_view name)
{
  std::vector<std::pair<std::string, QString>> out;
  if (catalogue)
    for (const beamer::TemplateDefinition& d : catalogue->templates)
      if (d.name == name)
        for (const std::string& c : d.choices)
          out.emplace_back(c, qstr(c));
  return out;
}

// Beamer's sizes from \tiny to \Huge, as the Theme tab's pop-up names them.
constexpr std::array<const char*, 10> size_labels{
  //: A font size, the smallest: LaTeX's size tiny.
  QT_TRANSLATE_NOOP("Window", "Tiny"),
  //: A font size, LaTeX's size scriptsize (the size of a sub- or superscript).
  QT_TRANSLATE_NOOP("Window", "Script"),
  //: A font size, LaTeX's size footnotesize (the size of a footnote).
  QT_TRANSLATE_NOOP("Window", "Footnote"),
  //: A font size, LaTeX's size small.
  QT_TRANSLATE_NOOP("Window", "Small"),
  //: A font size, LaTeX's size normalsize (the text's own).
  QT_TRANSLATE_NOOP("Window", "Normal"),
  //: A font size, LaTeX's size large.
  QT_TRANSLATE_NOOP("Window", "Large"),
  //: A font size, LaTeX's size Large, one step above Large.
  QT_TRANSLATE_NOOP("Window", "Larger"),
  //: A font size, LaTeX's size LARGE, one step above Larger.
  QT_TRANSLATE_NOOP("Window", "Largest"),
  //: A font size, LaTeX's size huge.
  QT_TRANSLATE_NOOP("Window", "Huge"),
  //: A font size, the largest: LaTeX's size Huge.
  QT_TRANSLATE_NOOP("Window", "Hugest")};

// A style is a series and a shape.
struct Style
{
  const char* label;
  std::optional<std::string_view> series;
  std::optional<std::string_view> shape;
};
constexpr std::array<Style, 5> styles{{
  {QT_TRANSLATE_NOOP("Window", "Bold"), "\\bfseries", std::nullopt},
  {QT_TRANSLATE_NOOP("Window", "Italic"), std::nullopt, "\\itshape"},
  {QT_TRANSLATE_NOOP("Window", "Bold italic"), "\\bfseries", "\\itshape"},
  {QT_TRANSLATE_NOOP("Window", "Small capitals"), std::nullopt, "\\scshape"},
  //: A font style: neither bold nor italic.
  {QT_TRANSLATE_NOOP("Window", "Regular"), "\\mdseries", "\\upshape"},
}};

} // namespace

QWidget* FormatPart::theme_group(QWidget* parent)
{
  const session::FormatTarget t = format_at;
  auto* box = new QGroupBox{tr("Theme"), parent};
  box->setObjectName("themeGroup");
  auto* form = sidebar_form(box);
  if (t.at.root_tree == nullptr)
    return box;
  const std::string_view bytes = t.at.root_bytes;
  const Node& tree = *t.at.root_tree;

  auto* theme_row = new QWidget{box};
  auto* theme_h = new QHBoxLayout{theme_row};
  theme_h->setContentsMargins(0, 0, 0, 0);
  const std::string current = beamer::theme_of(bytes, tree, "usetheme").value_or(std::string{});
  auto* name = new QLabel{theme_label(current), theme_row};
  name->setObjectName("themeName");
  auto* change = new QPushButton{tr("Change…"), theme_row};
  change->setObjectName("themeChange");
  theme_h->addWidget(name, 1);
  theme_h->addWidget(change);
  QObject::connect(change, &QPushButton::clicked, format_area, [this] { choose_theme(); });
  form->addRow(theme_row);
  add_theme_options(box, form, bytes, tree, "usetheme", true);
  add_look_buttons(box, form);
  add_part_themes(box, form, bytes, tree);

  // Navigation symbols: Beamer's row of little arrows at the foot.
  auto* navigation = new QCheckBox{tr("Navigation symbols"), box};
  navigation->setObjectName("themeNavigation");
  navigation->setToolTip(tr("Beamer's small arrows at the bottom right of each slide"));
  navigation->setChecked(!beamer::navigation_symbols_hidden(bytes, tree));
  QObject::connect(navigation, &QCheckBox::toggled, format_area, [this](bool shown) {
    core_.edit_root(
      [shown](std::string_view b, const Node& parsed) { return beamer::set_navigation_symbols(b, parsed, shown); });
  });
  form->addRow(navigation);
  auto* gap = new QWidget{box};
  gap->setFixedHeight(8);
  form->addRow(gap);
  gap->hide();

  auto* container = new QWidget{parent};
  auto* stack = new QVBoxLayout{container};
  stack->setContentsMargins(0, 0, 0, 0);
  stack->setSpacing(10);
  box->setParent(container);
  stack->addWidget(box);
  add_other_preambles(container, stack);
  add_layout_group(container, stack, bytes, tree);
  add_fonts_group(container, stack, bytes, tree);
  add_colours_group(container, stack, bytes, tree);
  return container;
}

void FormatPart::add_theme_options(QGroupBox* box, QFormLayout* form, std::string_view bytes, const Node& tree,
                                   const std::string& command, bool always)
{
  const auto& snap = core_.snapshot();
  const auto line_name = beamer::theme_of(bytes, tree, command);
  if (!line_name)
    return;
  const std::string written = beamer::theme_options_of(bytes, tree, command);
  const std::vector<beamer::ThemeOption>* declared = nullptr;
  if (snap && snap->theme_catalogue)
    if (const auto it = snap->theme_catalogue->options.find(command); it != snap->theme_catalogue->options.end())
      declared = &it->second;
  if (!always && written.empty() && (declared == nullptr || declared->empty()))
    return;
  const auto pairs = beamer::option_pairs(written);
  auto value_of = [&](const std::string& key) -> std::optional<std::optional<std::string>> {
    for (const auto& [k, v] : pairs)
      if (k == key)
        return v;
    return std::nullopt;
  };
  const SetOption set = [this, command](std::string key, std::optional<std::optional<std::string>> value) {
    core_.edit_root([command, key, value](std::string_view b, const Node& t) {
      const std::string now = beamer::theme_options_of(b, t, command);
      return beamer::set_theme_options(b, t, command, beamer::with_option(now, key, value));
    });
  };
  auto* holder = new QWidget{box};
  holder->setObjectName(qstr(std::format("themeOptions:{}", command)));
  auto* rows = new QFormLayout{holder};
  rows->setContentsMargins(12, 0, 0, 0);
  rows->setVerticalSpacing(2);
  rows->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  if (declared != nullptr)
    for (const beamer::ThemeOption& o : *declared)
      add_theme_option(holder, rows, command, o, value_of(o.name), set);
  // The list as written, for options the file does not declare in a form
  // read here, or keys a theme passes on.
  auto* raw = new QLineEdit{qstr(written), holder};
  raw->setObjectName(qstr(std::format("options:{}", command)));
  raw->setPlaceholderText(tr("Options, as key=value, …"));
  raw->setToolTip(tr("What goes in \\%1[…]{%2}").arg(qstr(command), qstr(*line_name)));
  QObject::connect(raw, &QLineEdit::editingFinished, format_area, [this, raw, command] {
    const std::string v = raw->text().toStdString();
    core_.edit_root(
      [command, v](std::string_view b, const Node& t) { return beamer::set_theme_options(b, t, command, v); });
  });
  rows->addRow(declared != nullptr && !declared->empty() ? tr("As written") : tr("Options"), raw);
  form->addRow(holder);
}

void FormatPart::add_theme_option(QWidget* holder, QFormLayout* rows, const std::string& command,
                                  const beamer::ThemeOption& o, const std::optional<std::optional<std::string>>& now,
                                  const SetOption& set)
{
  const QString theirs = tr("The theme's default");
  const QString object = qstr(std::format("option:{}:{}", command, o.name));
  if (!o.takes_value)
  {
    auto* check = new QCheckBox{qstr(o.name), holder};
    check->setObjectName(object);
    check->setChecked(now.has_value());
    QObject::connect(check, &QCheckBox::toggled, format_area, [set, key = o.name](bool on) {
      set(key, on ? std::optional<std::optional<std::string>>{std::optional<std::string>{}} : std::nullopt);
    });
    rows->addRow(check);
  }
  else if (!o.choices.empty() || o.is_switch())
  {
    QComboBox* combo = theme_option_choice(holder, object, o, now, set);
    rows->addRow(qstr(o.name), combo);
  }
  else
  {
    auto* field = new QLineEdit{holder};
    field->setObjectName(object);
    field->setPlaceholderText(theirs);
    if (now && *now)
      field->setText(qstr(**now));
    QObject::connect(field, &QLineEdit::editingFinished, format_area, [set, field, key = o.name] {
      const std::string v = field->text().trimmed().toStdString();
      if (v.empty())
      {
        set(key, std::nullopt);
      }
      else
      {
        set(key, std::optional<std::string>{v});
      }
    });
    rows->addRow(qstr(o.name), field);
  }
}

QComboBox* FormatPart::theme_option_choice(QWidget* holder, const QString& object, const beamer::ThemeOption& o,
                                           const std::optional<std::optional<std::string>>& now, const SetOption& set)
{
  auto* combo = new QComboBox{holder};
  combo->setObjectName(object);
  combo->addItem(tr("The theme's default"));
  if (o.is_switch())
  {
    //: A theme option's choice, in the Format sidebar's Theme tab.
    combo->addItem(tr("On"), "true");
    //: A theme option's choice, in the Format sidebar's Theme tab.
    combo->addItem(tr("Off"), "false");
  }
  else
  {
    for (const std::string& c : o.choices)
      combo->addItem(qstr(c), qstr(c));
  }
  if (now)
    select_or_add(combo, qstr(now->value_or(o.fallback.value_or("true"))));
  QObject::connect(combo, &QComboBox::activated, format_area, [set, combo, key = o.name](int k) {
    const QVariant v = combo->itemData(k);
    if (!v.isValid())
    {
      set(key, std::nullopt);
    }
    else
    {
      set(key, std::optional<std::string>{v.toString().toStdString()});
    }
  });
  return combo;
}

void FormatPart::add_look_buttons(QGroupBox* box, QFormLayout* form)
{
  auto* io_row = new QWidget{box};
  auto* io_h = new QHBoxLayout{io_row};
  io_h->setContentsMargins(0, 0, 0, 0);
  auto* import_button = new QPushButton{tr("Import…"), io_row};
  import_button->setObjectName("themeImport");
  auto* import_menu = new QMenu{import_button};
  import_menu->setObjectName("themeImportMenu");
  import_menu->addAction(tr("From Another Deck…"), format_area, [this] { look_.import_look_from_deck(); })
    ->setObjectName("importFromDeck");
  import_menu->addAction(tr("Theme Files (.sty)…"), format_area, [this] { look_.import_theme_files(); })
    ->setObjectName("importThemeFiles");
  import_menu->addAction(tr("From a PDF (Best Effort)…"), format_area, [this] { look_.import_look_from_pdf(); })
    ->setObjectName("importFromPdf");
  import_menu->addSeparator();
  const auto presets = engine::theme_presets(engine::theme_presets_folder(core_.folders_in_use().presets));
  if (presets.empty())
  {
    import_menu->addAction(tr("No presets saved yet"))->setEnabled(false);
  }
  else
  {
    for (const auto& [file, preset] : presets)
    {
      QAction* a = import_menu->addAction(tr("Preset: %1").arg(qstr(preset.name)));
      a->setObjectName(QString{"importPreset:%1"}.arg(qstr(preset.name)));
      QObject::connect(a, &QAction::triggered, format_area, [this, file] { look_.import_look_from_preset(file); });
    }
  }
  import_button->setMenu(import_menu);
  auto* save_theme = new QPushButton{tr("Save…"), io_row};
  save_theme->setObjectName("themeSave");
  auto* save_menu = new QMenu{save_theme};
  save_menu->addAction(tr("As a Preset…"), format_area, [this] { look_.save_look_as_preset(); })
    ->setObjectName("saveAsPreset");
  save_menu->addAction(tr("As a Theme File…"), format_area, [this] { look_.save_look_as_theme_file(); })
    ->setObjectName("saveAsThemeFile");
  save_theme->setMenu(save_menu);
  io_h->addWidget(import_button, 1);
  io_h->addWidget(save_theme, 1);
  form->addRow(io_row);
}

void FormatPart::add_part_themes(QGroupBox* box, QFormLayout* form, std::string_view bytes, const Node& tree)
{
  // The color, font, inner and outer themes: Beamer's own.
  //: Label of the color theme pop-up (usecolortheme) in the Format sidebar's Theme tab.
  add_part_theme(box, form, bytes, tree, tr("Colors"), "themeColour", "usecolortheme", beamer::beamer_colour_themes);
  //: Label of the font theme pop-up (usefonttheme) in the Format sidebar's Theme tab.
  add_part_theme(box, form, bytes, tree, tr("Fonts"), "themeFont", "usefonttheme", beamer::beamer_font_themes);
  add_part_theme(box, form, bytes, tree, tr("Inner (lists, blocks)"), "themeInner", "useinnertheme",
                 beamer::beamer_inner_themes);
  add_part_theme(box, form, bytes, tree, tr("Outer (head and foot)"), "themeOuter", "useoutertheme",
                 beamer::beamer_outer_themes);
}

void FormatPart::add_part_theme(QGroupBox* box, QFormLayout* form, std::string_view bytes, const Node& tree,
                                const QString& label, const char* object, std::string_view command,
                                std::span<const std::string_view> names)
{
  auto* combo = new QComboBox{box};
  combo->setObjectName(object);
  //: First choice of a Theme tab pop-up: what the theme itself uses, set nothing.
  combo->addItem(tr("Theme's own"));
  for (const std::string_view n : names)
    combo->addItem(qstr(n), qstr(n));
  const auto chosen = beamer::theme_of(bytes, tree, command);
  if (chosen)
    select_or_add(combo, qstr(*chosen));
  const std::string cmd{command};
  QObject::connect(combo, &QComboBox::activated, format_area, [this, combo, cmd](int k) {
    const QVariant v = combo->itemData(k);
    core_.edit_root(
      theme_change(cmd, v.isValid() ? std::optional<std::string>{v.toString().toStdString()} : std::nullopt));
  });
  form->addRow(label, combo);
  add_theme_options(box, form, bytes, tree, cmd, false);
}

void FormatPart::add_other_preambles(QWidget* container, QVBoxLayout* stack)
{
  // Files that compile alone repeat the look in their own preamble. The
  // sidebar says so and brings them in line only when asked.
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  const std::vector<session::OtherPreamble> others = session::other_preambles(*snap->source);
  QStringList differing;
  for (const session::OtherPreamble& o : others)
    if (o.differs)
      differing << from_path(o.file.filename());
  if (others.empty())
    return;
  auto* note_box = new QGroupBox{tr("Files That Compile Alone"), container};
  note_box->setObjectName("otherPreambles");
  auto* note_column = new QVBoxLayout{note_box};
  const QString root_name = from_path(snap->source->deck.root.filename());
  auto* label = new QLabel{other_preambles_words(static_cast<int>(others.size()), differing, root_name), note_box};
  label->setObjectName("otherPreamblesNote");
  label->setWordWrap(true);
  note_column->addWidget(label);
  if (!differing.isEmpty())
  {
    auto* give = new QPushButton{tr("Give Them This Look"), note_box};
    give->setObjectName("applyLookToOthers");
    give->setToolTip(tr("Each file's theme, color, layout and font lines become %1's, in "
                        "one step to undo")
                       .arg(root_name));
    QObject::connect(give, &QPushButton::clicked, format_area, [this] {
      const auto& now = core_.snapshot();
      if (!now || !now->source || core_.deck_session() == nullptr)
        return;
      core_.send_edit(session::root_look_to_others(*now->source));
    });
    note_column->addWidget(give);
  }
  stack->addWidget(note_box);
}

QString FormatPart::other_preambles_words(int files, const QStringList& differing, const QString& root_name)
{
  if (differing.isEmpty())
    return tr("%n file(s) have a preamble of their own, with this look.", nullptr, files);
  constexpr qsizetype named = 3;
  const QString list = differing.mid(0, named).join(", ");
  return differing.size() <= named ? tr("%1 of %n file(s) with a preamble of their own look different (%2). Changes "
                                        "here go to %3 only.",
                                        nullptr, files)
                                       .arg(differing.size())
                                       .arg(list, root_name)
                                   : tr("%1 of %n file(s) with a preamble of their own look different (%2 and %3 "
                                        "more). Changes here go to %4 only.",
                                        nullptr, files)
                                       .arg(differing.size())
                                       .arg(list)
                                       .arg(differing.size() - named)
                                       .arg(root_name);
}

void FormatPart::add_layout_group(QWidget* container, QVBoxLayout* stack, std::string_view bytes, const Node& tree)
{
  // Beamer's template choices. The common ones come first, then others the
  // deck sets, then Another Template… for the rest of the catalog.
  const auto& snap = core_.snapshot();
  //: Heading of the Theme tab's group of Beamer template choices (bars, bullets, blocks).
  auto [layout_box, layout_form] = theme_tab_group(container, stack, tr("Layout"), "themeLayout");
  const std::vector<beamer::TemplateUse> templates = beamer::template_uses(bytes, tree);
  const std::shared_ptr<const session::ThemeCatalogue> catalogue = snap ? snap->theme_catalogue : nullptr;
  // The deck's last line for a template, if any.
  auto last_of = [&templates](std::string_view name) { return last_named(templates, name); };
  std::set<std::string, std::less<>> shown;
  for (const beamer::TemplateSlot& slot : beamer::template_slots)
  {
    // What the theme chose, as TeX worked it out: one of these, or a design
    // of its own.
    ThemeOwn own = theme_own();
    if (snap && snap->resolved)
      if (const auto it = snap->resolved->templates.find(slot.name); it != snap->resolved->templates.end())
        for (const beamer::TemplateChoice& c : slot.choices)
          if (c.name == it->second)
            own = theme_own_choice(library_words("Theme", c.label));
    std::vector<std::pair<std::string, QString>> choices;
    for (const beamer::TemplateChoice& c : slot.choices)
      choices.emplace_back(c.name, library_words("Theme", c.label));
    add_template_row(layout_box, layout_form, std::string{slot.name}, library_words("Theme", slot.label), choices, own,
                     last_of(slot.name), -1);
    shown.emplace(slot.name);
  }
  for (const beamer::TemplateUse& u : templates)
  {
    if (shown.contains(u.name) || u.name == "navigation symbols")
      continue; // the switch above
    add_template_row(layout_box, layout_form, u.name, qstr(u.name), catalogue_choices(catalogue, u.name), theme_own(),
                     last_of(u.name), -1);
    shown.insert(u.name);
  }
  // The rest: those with a choice to make.
  if (catalogue)
    add_more_templates(layout_box, layout_form, catalogue, shown);
}

QComboBox* FormatPart::add_template_row(QGroupBox* layout_box, QFormLayout* layout_form, const std::string& name,
                                        const QString& label,
                                        const std::vector<std::pair<std::string, QString>>& choices,
                                        const ThemeOwn& own, const beamer::TemplateUse* last, int at)
{
  // A row for template `name`: its choices as (choice, label), and the
  // deck's line for it.
  auto* combo = new SidebarCombo{layout_box};
  combo->setObjectName(qstr(std::format("template:{}", name)));
  if (last != nullptr && last->code)
  {
    // Its own TeX code: shown, edited in the source.
    combo->addItem(tr("Written in the source"));
    combo->setEnabled(false);
    combo->setToolTip(tr("This template is written as TeX code in the preamble"));
  }
  else
  {
    add_theme_own(combo, own);
    for (const auto& [c, l] : choices)
      combo->addItem(l, qstr(c));
    if (last != nullptr && last->choice)
      select_or_add(combo, qstr(*last->choice));
    QObject::connect(combo, &QComboBox::activated, format_area, [this, combo, name](int k) {
      const QVariant v = combo->itemData(k);
      const std::optional<std::string> choice =
        v.isValid() ? std::optional<std::string>{v.toString().toStdString()} : std::nullopt;
      core_.edit_root([name, choice](std::string_view b, const Node& t) {
        return beamer::set_template(b, t, name, choice ? std::optional<std::string_view>{*choice} : std::nullopt);
      });
    });
  }
  layout_form->insertRow(at < 0 ? layout_form->rowCount() : at, label, combo);
  return combo;
}

void FormatPart::add_more_templates(QGroupBox* layout_box, QFormLayout* layout_form,
                                    const std::shared_ptr<const session::ThemeCatalogue>& catalogue,
                                    const std::set<std::string, std::less<>>& shown)
{
  auto* more = new QComboBox{layout_box};
  more->setObjectName("moreTemplates");
  more->addItem(tr("Another template…"));
  for (const beamer::TemplateDefinition& d : catalogue->templates)
    if (!shown.contains(d.name) && d.choices.size() >= 2 && d.name != "navigation symbols")
      more->addItem(qstr(d.name), qstr(d.name));
  more->setToolTip(tr("Every template Beamer and the deck's themes define a choice for"));
  layout_form->addRow(more);
  QObject::connect(more, &QComboBox::activated, format_area, [this, more, layout_box, layout_form, catalogue](int k) {
    const QVariant v = more->itemData(k);
    if (!v.isValid())
      return;
    const std::string name = v.toString().toStdString();
    more->removeItem(k);
    more->setCurrentIndex(0);
    int row = 0;
    QFormLayout::ItemRole role{};
    layout_form->getWidgetPosition(more, &row, &role);
    QComboBox* added = add_template_row(layout_box, layout_form, name, qstr(name), catalogue_choices(catalogue, name),
                                        theme_own(), nullptr, row);
    added->setFocus();
  });
}

void FormatPart::add_fonts_group(QWidget* container, QVBoxLayout* stack, std::string_view bytes, const Node& tree)
{
  // Fonts: size and style for the elements most decks change.
  const auto& snap = core_.snapshot();
  //: Heading of the Theme tab's group of font sizes and styles.
  auto [fonts_box, fonts_form] = theme_tab_group(container, stack, tr("Fonts"), "themeFonts");
  const std::vector<beamer::FontUse> fonts = beamer::font_uses(bytes, tree);
  const std::shared_ptr<const beamer::ResolvedLook> resolved = snap ? snap->resolved : nullptr;
  auto last_of = [&fonts](std::string_view font_name) { return last_named(fonts, font_name); };
  std::set<std::string, std::less<>> shown;
  for (const beamer::FontSlot& slot : beamer::font_slots)
  {
    add_font_row(fonts_box, fonts_form, resolved, std::string{slot.name}, library_words("Theme", slot.label),
                 last_of(slot.name), -1);
    shown.emplace(slot.name);
  }
  // Any other the deck sets, then Another Font… for the rest Beamer and
  // the deck's themes name.
  for (const beamer::FontUse& u : fonts)
  {
    if (shown.contains(u.name))
      continue;
    add_font_row(fonts_box, fonts_form, resolved, u.name, qstr(u.name), last_of(u.name), -1);
    shown.insert(u.name);
  }
  if (snap && snap->theme_catalogue)
  {
    auto* more = new QComboBox{fonts_box};
    more->setObjectName("moreFonts");
    more->addItem(tr("Another font…"));
    for (const std::string& n : snap->theme_catalogue->fonts)
      if (!shown.contains(n))
        more->addItem(qstr(n), qstr(n));
    more->setToolTip(tr("Every font Beamer and the deck's themes name"));
    fonts_form->addRow(more);
    QObject::connect(more, &QComboBox::activated, format_area, [this, more, fonts_box, fonts_form, resolved](int k) {
      const QVariant v = more->itemData(k);
      if (!v.isValid())
        return;
      const std::string n = v.toString().toStdString();
      more->removeItem(k);
      more->setCurrentIndex(0);
      int row = 0;
      QFormLayout::ItemRole role{};
      fonts_form->getWidgetPosition(more, &row, &role);
      add_font_row(fonts_box, fonts_form, resolved, n, qstr(n), nullptr, row)->setFocus();
    });
  }
}

QComboBox* FormatPart::add_font_row(QGroupBox* fonts_box, QFormLayout* fonts_form,
                                    const std::shared_ptr<const beamer::ResolvedLook>& resolved,
                                    const std::string& font_name, const QString& label, const beamer::FontUse* last,
                                    int at)
{
  // A row for font `name`: size and style, with the deck's line for it.
  auto* row = new QWidget{fonts_box};
  auto* h = new QHBoxLayout{row};
  h->setContentsMargins(0, 0, 0, 0);
  // The theme's, as TeX worked it out.
  const beamer::ResolvedFont* resolved_font = nullptr;
  if (resolved)
    if (const auto it = resolved->fonts.find(font_name); it != resolved->fonts.end())
      resolved_font = &it->second;
  QComboBox* size = font_size_box(row, font_name, resolved_font, last);
  QComboBox* style = font_style_box(row, font_name, resolved_font, last);
  h->addWidget(size, 1);
  h->addWidget(style, 1);
  // Each change written with the other as the file has it then.
  auto write = [this, name = font_name, size, style] { write_font(name, size, style); };
  QObject::connect(size, &QComboBox::activated, format_area, write);
  QObject::connect(style, &QComboBox::activated, format_area, write);
  fonts_form->insertRow(at < 0 ? fonts_form->rowCount() : at, label, row);
  return size;
}

QComboBox* FormatPart::font_size_box(QWidget* row, const std::string& font_name,
                                     const beamer::ResolvedFont* resolved_font, const beamer::FontUse* last)
{
  auto* size = new SidebarCombo{row};
  size->setObjectName(qstr(std::format("font:{}:size", font_name)));
  ThemeOwn theme_size = theme_own();
  if (resolved_font != nullptr)
  {
    theme_size = theme_own_choice(qstr(resolved_font->size));
    for (std::size_t k = 0; k < beamer::font_sizes.size(); ++k)
      if (beamer::font_sizes[k] == resolved_font->size)
        theme_size = theme_own_choice(tr(size_labels[k]));
  }
  add_theme_own(size, theme_size);
  for (std::size_t k = 0; k < beamer::font_sizes.size(); ++k)
    size->addItem(tr(size_labels[k]), qstr(beamer::font_sizes[k]));
  if (last != nullptr && last->size)
  {
    const int k = size->findData(qstr(*last->size));
    if (k >= 0)
      size->setCurrentIndex(k);
  }
  return size;
}

QComboBox* FormatPart::font_style_box(QWidget* row, const std::string& font_name,
                                      const beamer::ResolvedFont* resolved_font, const beamer::FontUse* last)
{
  auto* style = new SidebarCombo{row};
  style->setObjectName(qstr(std::format("font:{}:style", font_name)));
  ThemeOwn theme_style = theme_own();
  if (resolved_font != nullptr)
  {
    const bool bold = resolved_font->series == "\\bfseries";
    const std::string& sh = resolved_font->shape;
    theme_style = theme_own_choice(bold && sh == "\\itshape" ? tr("Bold italic")
                                   : bold                    ? tr("Bold")
                                   : sh == "\\itshape"       ? tr("Italic")
                                   : sh == "\\scshape"       ? tr("Small capitals")
                                   : sh == "\\slshape"       ? tr("Slanted")
                                                             : tr("Regular"));
  }
  add_theme_own(style, theme_style);
  for (std::size_t k = 0; k < styles.size(); ++k)
    style->addItem(tr(styles[k].label), static_cast<int>(k));
  if (last != nullptr && (last->series || last->shape))
  {
    bool found = false;
    // The series and the shape each written as the style's, or neither.
    for (std::size_t k = 0; k < styles.size(); ++k)
      if (styles[k].series == last->series && styles[k].shape == last->shape)
      {
        style->setCurrentIndex(static_cast<int>(k) + 1);
        found = true;
      }
    if (!found)
    {
      style->addItem(tr("As written"));
      style->setCurrentIndex(style->count() - 1);
    }
  }
  return style;
}

void FormatPart::write_font(const std::string& name, const QComboBox* size, const QComboBox* style)
{
  const QVariant sv = size->currentData();
  const QVariant st = style->currentData();
  const std::optional<std::string> sz =
    sv.isValid() ? std::optional<std::string>{sv.toString().toStdString()} : std::nullopt;
  std::optional<std::string> series;
  std::optional<std::string> shape;
  const bool keep_style = !st.isValid() && style->currentIndex() != 0; // "As written"
  if (st.isValid())
  {
    const Style& s = styles[static_cast<std::size_t>(st.toInt())];
    if (s.series)
      series = std::string{*s.series};
    if (s.shape)
      shape = std::string{*s.shape};
  }
  core_.edit_root([name, sz, series, shape, keep_style](std::string_view b, const Node& t) {
    std::optional<std::string> se = series;
    std::optional<std::string> sh = shape;
    if (keep_style)
      for (const beamer::FontUse& u : beamer::font_uses(b, t))
        if (u.name == name)
        {
          se = u.series;
          sh = u.shape;
        }
    auto view = [](const std::optional<std::string>& v) {
      return v ? std::optional<std::string_view>{*v} : std::nullopt;
    };
    return beamer::set_font(b, t, name, view(sz), view(se), view(sh));
  });
}

void FormatPart::add_colours_group(QWidget* container, QVBoxLayout* stack, std::string_view bytes, const Node& tree)
{
  //: Heading of the Theme tab's group of color swatches.
  auto [colours_box, colours_form] = theme_tab_group(container, stack, tr("Colors"), "themeColours");
  // A swatch for each color's foreground and background, drawn in the
  // color it names, a \definecolor name or a mix worked out.
  const std::vector<beamer::ColourUse> uses = beamer::colour_uses(bytes, tree);
  const DefinedColours defined = beamer::defined_colours(bytes, tree);
  for (const beamer::ColourSlot& slot : beamer::colour_slots)
    add_colour_row(colours_box, colours_form, uses, defined, std::string{slot.name}, library_words("Theme", slot.label),
                   slot.fg, slot.bg);
  // Every other color the deck sets, by Beamer's name for it.
  std::vector<std::string> others;
  for (const beamer::ColourUse& u : uses)
    if (!std::ranges::contains(beamer::colour_slots, std::string_view{u.name}, &beamer::ColourSlot::name) &&
        !std::ranges::contains(others, u.name))
      others.push_back(u.name);
  for (const std::string& other : others)
    add_colour_row(colours_box, colours_form, uses, defined, other, qstr(other), true, true);
}

void FormatPart::add_colour_row(QGroupBox* box, QFormLayout* form, const std::vector<beamer::ColourUse>& uses,
                                const DefinedColours& defined, const std::string& colour, const QString& label,
                                bool with_fg, bool with_bg)
{
  const beamer::ColourUse* last = last_named(uses, colour);
  std::optional<std::string> fg = last != nullptr ? last->fg : std::nullopt;
  std::optional<std::string> bg = last != nullptr ? last->bg : std::nullopt;
  auto* row = new QWidget{box};
  auto* h = new QHBoxLayout{row};
  h->setContentsMargins(0, 0, 0, 0);
  if (with_fg)
    h->addWidget(colour_swatch(row, defined, colour, true, fg));
  if (with_bg)
    h->addWidget(colour_swatch(row, defined, colour, false, bg));
  h->addStretch(1);
  // The name and its reset button on one line, the swatches below. On one
  // row they were wider than the sidebar.
  auto* head = new QWidget{box};
  auto* head_row = new QHBoxLayout{head};
  head_row->setContentsMargins(0, 6, 0, 0);
  head_row->addWidget(new QLabel{label, head}, 1);
  auto* reset = new QPushButton{head}; // a full-size button: a tool button's text was small
  reset->setObjectName(qstr(std::format("colour:{}:reset", colour)));
  //: Button beside a color in the Theme tab: back to the theme's own color.
  reset->setText(tr("Theme's"));
  reset->setToolTip(tr("Back to the theme's own color"));
  reset->setEnabled(fg.has_value() || bg.has_value());
  QObject::connect(reset, &QPushButton::clicked, format_area, [this, colour] {
    core_.edit_root([colour](std::string_view b, const Node& t) {
      return beamer::set_colour(b, t, colour, std::nullopt, std::nullopt);
    });
  });
  head_row->addWidget(reset);
  form->addRow(head);
  form->addRow(row);
}

QPushButton* FormatPart::colour_swatch(QWidget* row, const DefinedColours& defined, const std::string& colour,
                                       bool foreground, const std::optional<std::string>& value)
{
  const auto& snap = core_.snapshot();
  auto* b = new QPushButton{row};
  b->setObjectName(qstr(std::format("colour:{}:{}", colour, foreground ? "fg" : "bg")));
  //: Tooltip of a color swatch: the text color of a Beamer color, %1, as the deck sets it, %2.
  b->setToolTip(
    value ? (foreground ? tr("Text of \"%1\": %2") : tr("Fill of \"%1\": %2")).arg(qstr(colour), qstr(*value))
          : (foreground ? tr("Text of \"%1\": the theme's") : tr("Fill of \"%1\": the theme's")).arg(qstr(colour)));
  // As written and worked out here, else as TeX resolved it for this
  // preamble, which is the theme's own when the deck does not set it.
  std::optional<std::array<int, 3>> rgb = value ? beamer::resolve_colour(*value, defined) : std::nullopt;
  bool from_theme = false;
  if (!rgb && snap && snap->resolved)
    if (const auto it = snap->resolved->colours.find(colour); it != snap->resolved->colours.end())
    {
      rgb = foreground ? it->second.fg : it->second.bg;
      from_theme = rgb.has_value() && !value;
    }
  if (rgb)
    paint_swatch(b, colour, foreground, *rgb, from_theme);
  else
  {
    //: A color swatch's button for the text color, when no color is known to draw.
    const QString text = tr("Text…");
    //: A color swatch's button for the fill (background) color, when no color is known to draw.
    const QString fill = tr("Fill…");
    b->setText(value ? qstr(*value) : foreground ? text : fill);
  }
  QObject::connect(b, &QPushButton::clicked, format_area, [this, colour, foreground, rgb] {
    auto* dialog = new QColorDialog{rgb ? QColor{(*rgb)[0], (*rgb)[1], (*rgb)[2]} : QColor{Qt::black}, &core_.window()};
    dialog->setObjectName("colourDialog");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(dialog, &QColorDialog::colorSelected, dialog, [this, colour, foreground](const QColor& c) {
      core_.edit_root(colour_change(colour, foreground, beamer::rgb_colour(c.red(), c.green(), c.blue())));
    });
    dialog->open();
  });
  return b;
}

void FormatPart::paint_swatch(QPushButton* b, const std::string& colour, bool foreground, const std::array<int, 3>& rgb,
                              bool from_theme)
{
  // The theme's own: a dashed edge; the deck's: a solid one.
  b->setStyleSheet(QString{"background: rgb(%1,%2,%3); min-width: 36px; min-height: 18px;"
                           " border: 1px %4 palette(mid);"}
                     .arg(rgb[0])
                     .arg(rgb[1])
                     .arg(rgb[2])
                     .arg(from_theme ? "dashed" : "solid"));
  b->setProperty("shown", QColor{rgb[0], rgb[1], rgb[2]}.name()); // for tests
  b->setProperty("fromTheme", from_theme);
  if (from_theme)
    b->setToolTip((foreground ? tr("Text of \"%1\": the theme's, rgb(%2, %3, %4); click to set your own")
                              : tr("Fill of \"%1\": the theme's, rgb(%2, %3, %4); click to set your own"))
                    .arg(qstr(colour))
                    .arg(rgb[0])
                    .arg(rgb[1])
                    .arg(rgb[2]));
}

QListWidget* FormatPart::theme_grid(QWidget* parent, const std::string& current, bool wide)
{
  const QSize icon{tile_width, wide ? tile_width * 9 / 16 : tile_width * 3 / 4};
  auto* grid = new ThemeGrid{parent, icon};
  grid->setObjectName("themeGrid");
  QPixmap blank{icon};
  blank.fill(grid->palette().color(QPalette::Mid));
  auto add_tile = [grid, blank, current](std::string_view t) {
    auto* item = new QListWidgetItem{QIcon{blank}, theme_label(t), grid};
    item->setData(Qt::UserRole, qstr(t));
    item->setToolTip(tr("%1: building its preview…").arg(theme_label(t)));
    if (t == current)
      grid->setCurrentItem(item);
  };
  previews_.grid_themes.assign(beamer::starter_themes.begin(), beamer::starter_themes.end());
  for (const std::string& t : previews_.grid_themes)
    add_tile(t);
  grid->setMinimumHeight(grid->row_height() + 24);
  watch_grid_previews(grid);
  QPointer<QListWidget> guard{grid};
  previews_.request(current, wide);
  // Every theme the TeX can load comes after the starters, their tiles
  // built in turn behind the chosen one.
  previews_.on_installed = [this, guard, add_tile, wide](const std::vector<std::string>& themes) {
    if (!guard)
      return;
    for (const std::string& t : themes)
    {
      if (t == "default" || std::ranges::contains(previews_.grid_themes, t))
        continue;
      previews_.grid_themes.push_back(t);
      add_tile(t);
    }
    const QListWidgetItem* chosen = guard->currentItem();
    previews_.request(chosen != nullptr ? chosen->data(Qt::UserRole).toString().toStdString() : "", wide);
  };
  previews_.list_installed();
  return grid;
}

void FormatPart::watch_grid_previews(QListWidget* grid)
{
  // Each tile drawn as its preview comes, or marked as having none; and
  // no more once the grid is gone.
  QPointer<QListWidget> guard{grid};
  previews_.on_tile = [guard](const std::string& theme, const QImage& image, bool) {
    if (!guard)
      return;
    for (int k = 0; k < guard->count(); ++k)
      if (guard->item(k)->data(Qt::UserRole).toString().toStdString() == theme)
      {
        QPixmap px = QPixmap::fromImage(image);
        px.setDevicePixelRatio(image.devicePixelRatio());
        guard->item(k)->setIcon(QIcon{px});
        guard->item(k)->setToolTip(theme_label(theme));
        guard->item(k)->setData(Qt::UserRole + 1, true); // drawn: for tests
      }
  };
  previews_.on_tile_failed = [guard](const std::string& theme, const QString& why) {
    if (!guard)
      return;
    for (int k = 0; k < guard->count(); ++k)
      if (guard->item(k)->data(Qt::UserRole).toString().toStdString() == theme)
      {
        guard->item(k)->setToolTip(tr("%1: no preview: %2").arg(theme_label(theme), why));
        guard->item(k)->setForeground(guard->palette().brush(QPalette::Disabled, QPalette::Text));
        guard->item(k)->setData(Qt::UserRole + 2, true); // failed: for tests
      }
  };
  QObject::connect(grid, &QObject::destroyed, grid, [this] {
    previews_.on_tile = {};
    previews_.on_tile_failed = {};
    previews_.on_preview = {};
    previews_.on_preview_status = {};
    previews_.on_installed = {};
    previews_.preview_pdf.reset();
    previews_.stop_previews();
  });
}

} // namespace deck::app
