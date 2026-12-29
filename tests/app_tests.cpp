// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Tests of the window on Qt's offscreen platform, with real TeX building a
// copy of the sample deck.
//
// Usage: deck_app_tests <tests/corpus>
#include "window.hpp"

#include <QAbstractAnimation>
#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QAbstractTextDocumentLayout>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QFontDatabase>
#include <QGroupBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QStyleOptionSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTest>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextEdit>
#include <QTextLayout>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>

import std;
import deck.engine;
import deck.pdf;
import deck.test;

namespace fs = std::filesystem;
using deck::test::check;

namespace
{

struct Scratch
{
  fs::path dir;
  Scratch()
  {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    dir = fs::temp_directory_path() / std::format("deck-app-tests-{}", stamp);
    fs::create_directories(dir);
  }
  ~Scratch()
  {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  Scratch(const Scratch&) = delete;
  Scratch& operator=(const Scratch&) = delete;
};

QString state(const deck::app::Window& w) { return w.findChild<QLabel*>("state")->text(); }

/// The Problems pane's rows, joined for a message.
std::string problems_said(const deck::app::Window& w)
{
  QStringList out;
  if (const auto* list = w.findChild<QListWidget*>("problems"))
    for (int i = 0; i < list->count(); ++i)
      out << list->item(i)->text();
  return out.join(" / ").toStdString();
}

/// Writes what every thread is doing, from macOS's `sample`, beside the
/// DECK_APP_SHOTS pictures or in the temporary folder. For a wait that should
/// not have run out; at most twice a run, as each takes a few seconds.
void dump_threads(int seconds)
{
#if defined(Q_OS_MACOS)
  static int dumps = 0;
  if (++dumps > 2)
    return;
  QString folder = qEnvironmentVariable("DECK_APP_SHOTS");
  if (folder.isEmpty())
    folder = QDir::tempPath();
  const QString file =
    QDir{folder}.filePath(QString{"deck-app-threads-%1-%2.txt"}.arg(QCoreApplication::applicationPid()).arg(dumps));
  const int rc = QProcess::execute(
    "/usr/bin/sample", {QString::number(QCoreApplication::applicationPid()), "3", "-mayDie", "-file", file});
  std::println(stderr, "A wait of {} s ran out; every thread's stack {}: {}", seconds,
               rc == 0 ? "is in" : "could not be written to", file.toStdString());
#else
  (void)seconds;
#endif
}

bool wait_for(const std::function<bool()>& done, int seconds)
{
  const bool met = QTest::qWaitFor(done, QDeadlineTimer{std::chrono::seconds{seconds}});
  // Short waits are those expected to run out, checking that something
  // does not happen.
  if (!met && seconds >= 60)
    dump_threads(seconds);
  return met;
}

/// Whether the open deck built. A failed build ends the wait too, or a deck
/// missing a package would wait out the test's time limit.
bool built(const deck::app::Window& w, int seconds)
{
  bool ready = false;
  wait_for(
    [&] {
      const QString now = state(w);
      ready = now.startsWith("Ready");
      return ready || now.startsWith("Build failed");
    },
    seconds);
  if (!ready)
    std::println(stderr, "not built: {}", state(w).toStdString());
  return ready;
}

/// Of `files`, those the TeX found on the search path lacks.
std::vector<std::string> tex_lacks(std::initializer_list<std::string_view> files)
{
  const deck::engine::ToolSearch tools;
  std::vector<std::string> out;
  for (const std::string_view f : files)
    if (!deck::engine::find_tex_file(tools, f))
      out.emplace_back(f);
  return out;
}

/// Replace the first `from` in a file on disk, as another program would.
void edit_on_disk(const fs::path& file, std::string_view from, std::string_view to)
{
  std::string bytes = deck::test::read_file(file);
  const auto at = bytes.find(from);
  check(at != std::string::npos, std::format("{} holds {}", file.string(), from));
  if (at == std::string::npos)
    return;
  bytes.replace(at, from.size(), to);
  check(deck::engine::write_file(file, bytes).has_value(), "written on disk");
}

// ---- The layout check ----
//
// Finds what a person would see as uneven by drawing each widget with its
// text and without it; the pixels that differ are the text. That works
// under any style, the offscreen one and macOS's own (DECK_APP_NATIVE=1).

/// Where a widget's text is drawn, in points: its left edge, measured from
/// the box drawn, and its vertical middle in `top`'s coordinates.
struct Ink
{
  double left{0};
  double middle{0};
};

std::optional<Ink> ink_between(const QImage& with, const QImage& without, qreal ratio, QWidget* w, QWidget* top)
{
  if (with.size() != without.size())
    return std::nullopt;
  int x0 = with.width();
  int y0 = with.height();
  int y1 = -1;
  for (int y = 0; y < with.height(); ++y)
  {
    const auto* a = reinterpret_cast<const QRgb*>(with.constScanLine(y));
    const auto* b = reinterpret_cast<const QRgb*>(without.constScanLine(y));
    for (int x = 0; x < with.width(); ++x)
    {
      const int d = std::max({std::abs(qRed(a[x]) - qRed(b[x])), std::abs(qGreen(a[x]) - qGreen(b[x])),
                              std::abs(qBlue(a[x]) - qBlue(b[x]))});
      if (d < 40)
        continue;
      x0 = std::min(x0, x);
      y0 = std::min(y0, y);
      y1 = std::max(y1, y);
    }
  }
  if (y1 < 0)
    return std::nullopt;
  // Measured from the box drawn, not the widget, since macOS keeps room
  // around the box for the focus ring. The edge is the first pixel along the
  // text's middle row that differs from the one at the widget's left edge.
  int edge = 0;
  {
    const int y = (y0 + y1) / 2;
    const auto* row = reinterpret_cast<const QRgb*>(without.constScanLine(y));
    const QRgb outside = row[0];
    for (int x = 1; x < x0; ++x)
    {
      const int d = std::max({std::abs(qRed(row[x]) - qRed(outside)), std::abs(qGreen(row[x]) - qGreen(outside)),
                              std::abs(qBlue(row[x]) - qBlue(outside))});
      if (d >= 12)
      {
        edge = x;
        break;
      }
    }
  }
  const double origin = w->mapTo(top, QPoint{0, 0}).y();
  return Ink{(x0 - edge) / ratio, origin + (y0 + y1) / 2.0 / ratio};
}

QImage drawn(QWidget* w) { return w->grab().toImage().convertToFormat(QImage::Format_ARGB32); }

/// Where a field's text is drawn: a line edit's text or placeholder, or a
/// pop-up's chosen item. Given `sample`, that text is drawn instead, so that
/// two fields are measured on the same letters.
std::optional<Ink> field_ink(QWidget* w, QWidget* top, const QString& sample = {})
{
  const qreal ratio = w->devicePixelRatioF();
  // Signals blocked, or New Deck's Folder field would refill itself when
  // emptied.
  const QSignalBlocker quiet{w};
  if (auto* edit = qobject_cast<QLineEdit*>(w))
  {
    const QString text = edit->text();
    const QString placeholder = edit->placeholderText();
    if (!sample.isEmpty())
    {
      edit->setPlaceholderText({});
      edit->setText(sample);
    }
    else if (text.isEmpty() && placeholder.isEmpty())
    {
      edit->setText("Mg");
    }
    const QImage with = drawn(edit);
    edit->setText({});
    edit->setPlaceholderText({});
    const QImage without = drawn(edit);
    edit->setText(text);
    edit->setPlaceholderText(placeholder);
    return ink_between(with, without, ratio, w, top);
  }
  if (auto* box = qobject_cast<QComboBox*>(w))
  {
    if (box->isEditable())
      return field_ink(box->lineEdit(), top, sample);
    const int k = box->currentIndex();
    if (k < 0 || !box->itemIcon(k).isNull() || box->itemText(k).isEmpty())
      return std::nullopt;
    const QString text = box->itemText(k);
    if (!sample.isEmpty())
      box->setItemText(k, sample);
    const QImage with = drawn(box);
    box->setItemText(k, " ");
    const QImage without = drawn(box);
    box->setItemText(k, text);
    return ink_between(with, without, ratio, w, top);
  }
  return std::nullopt;
}

std::optional<Ink> label_ink(QLabel* label, QWidget* top, const QString& sample = {})
{
  const QString text = label->text();
  if (text.isEmpty() || !label->pixmap().isNull())
    return std::nullopt;
  if (!sample.isEmpty())
    label->setText(sample);
  const QImage with = drawn(label);
  label->setText(" ");
  const QImage without = drawn(label);
  label->setText(text);
  return ink_between(with, without, label->devicePixelRatioF(), label, top);
}

QString widget_name(const QWidget* w)
{
  if (!w->objectName().isEmpty())
    return w->objectName();
  if (const auto* l = qobject_cast<const QLabel*>(w))
    return QString{"label \"%1\""}.arg(l->text().left(30));
  return w->metaObject()->className();
}

/// A text field of the kind the check compares: a framed line edit of its
/// own (not a spin box's or a pop-up's), or a pop-up.
bool text_field(QWidget* w)
{
  if (auto* edit = qobject_cast<QLineEdit*>(w))
    return edit->hasFrame() && (edit->alignment() & Qt::AlignHCenter) == 0 &&
           qobject_cast<QAbstractSpinBox*>(edit->parentWidget()) == nullptr &&
           qobject_cast<QComboBox*>(edit->parentWidget()) == nullptr;
  return qobject_cast<QComboBox*>(w) != nullptr;
}

/// WCAG's relative luminance of a color.
double luminance(QRgb c)
{
  auto lin = [](int v) {
    const double s = v / 255.0;
    return s <= 0.03928 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * lin(qRed(c)) + 0.7152 * lin(qGreen(c)) + 0.0722 * lin(qBlue(c));
}

/// WCAG's contrast ratio of a label's or button's text, at the pixel the
/// text changes most between the widget drawn with it and without it. Not
/// taken from the commonest color, since Fusion's buttons are a gradient.
std::optional<double> text_contrast(QWidget* w, QWidget* top)
{
  auto* label = qobject_cast<QLabel*>(w);
  auto* button = qobject_cast<QAbstractButton*>(w);
  const QString text = label != nullptr ? label->text() : button->text();
  const QRect r{w->mapTo(top, QPoint{0, 0}), w->size()};
  const QSignalBlocker quiet{w};
  auto set = [&](const QString& t) { label != nullptr ? label->setText(t) : button->setText(t); };
  // Drawn at three times the size, so that a thin stroke still has a pixel
  // of full ink and the colors are measured, not the smoothing.
  auto large = [&] {
    QPixmap page{r.size() * 3};
    page.setDevicePixelRatio(3);
    page.fill(Qt::transparent);
    top->render(&page, QPoint{}, QRegion{r});
    return page.toImage().convertToFormat(QImage::Format_ARGB32);
  };
  const QImage with = large();
  set(" ");
  const QImage without = large();
  set(text);
  if (with.size() != without.size())
    return std::nullopt;
  double best = 0;
  std::optional<double> contrast;
  for (int y = 0; y < with.height(); ++y)
    for (int x = 0; x < with.width(); ++x)
    {
      const double a = luminance(with.pixel(x, y));
      const double b = luminance(without.pixel(x, y));
      if (std::abs(a - b) <= best)
        continue;
      best = std::abs(a - b);
      contrast = (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
    }
  return contrast;
}

/// Checks the layout of `top`. Every field's text starts as far in as the
/// others', a label beside a field shares its line, and no label is cut
/// short; each fault fails a check that names the widgets.
void lint_layout(QWidget* top, std::string_view where)
{
#if defined(_WIN32)
  // Qt's offscreen platform on Windows draws with Fusion and its own fonts,
  // which place text unlike Windows 11's style. There the layout is checked
  // on the real display alone, in the test app_native.
  if (QGuiApplication::platformName() == "offscreen")
    return;
#endif
  QApplication::processEvents();
  std::vector<std::pair<QWidget*, Ink>> fields;
  for (QWidget* w : top->findChildren<QWidget*>())
  {
    if (!w->isVisibleTo(top) || !text_field(w))
      continue;
    // The same letters in each, or one script's wider side bearing would
    // read as a field set further in.
    if (auto ink = field_ink(w, top, "Hx"))
      fields.emplace_back(w, *ink);
  }
  if (qEnvironmentVariableIsSet("DECK_APP_LINT_PRINT"))
    for (const auto& [w, ink] : fields)
      std::println("{}: {} text at {:.1f}, middle {:.1f}", where, widget_name(w).toStdString(), ink.left, ink.middle);
  if (fields.size() >= 2)
  {
    const auto [least, most] = std::ranges::minmax_element(fields, {}, [](const auto& f) { return f.second.left; });
    check(most->second.left - least->second.left <= 2.0,
          std::format("{}: fields' text starts {:.0f} points in ({}) and {:.0f} ({})", where, least->second.left,
                      widget_name(least->first).toStdString(), most->second.left,
                      widget_name(most->first).toStdString()));
  }
  // A page that does not scroll sideways fits its width: else Qt lays it
  // out wider, cut off, and a field given the keyboard slides it across.
  for (QScrollArea* area : top->findChildren<QScrollArea*>())
  {
    if (!area->isVisibleTo(top) || area->widget() == nullptr ||
        area->horizontalScrollBarPolicy() != Qt::ScrollBarAlwaysOff)
      continue;
    const int needs = area->widget()->minimumSizeHint().width();
    std::string widest;
    if (needs > area->viewport()->width())
    {
      // Names the innermost widgets that are too wide, often several in a row.
      const int room = area->viewport()->width();
      for (QWidget* c : area->widget()->findChildren<QWidget*>())
      {
        if (!c->isVisibleTo(top) || c->minimumSizeHint().width() <= room)
          continue;
        const auto kids = c->findChildren<QWidget*>(Qt::FindDirectChildrenOnly);
        if (std::ranges::any_of(kids,
                                [&](QWidget* k) { return k->isVisibleTo(top) && k->minimumSizeHint().width() > room; }))
          continue;
        widest += std::format(" {} ({}: {})", widget_name(c).toStdString(), c->minimumSizeHint().width(), [&] {
          std::string parts;
          for (QWidget* k : kids)
            if (k->isVisibleTo(top))
              parts += std::format("{} {}, ", widget_name(k).toStdString(), k->minimumSizeHint().width());
          return parts;
        }());
      }
    }
    check(needs <= area->viewport()->width(),
          std::format("{}: {} needs {} points across, has {}; widest:{}", where, widget_name(area).toStdString(), needs,
                      area->viewport()->width(), widest));
  }
  for (QLabel* label : top->findChildren<QLabel*>())
  {
    if (!label->isVisibleTo(top) || label->text().isEmpty() || !label->pixmap().isNull())
      continue;
    const QRect r{label->mapTo(top, QPoint{0, 0}), label->size()};
    // Cut short: a one-line label narrower than its text.
    if (!label->wordWrap() && label->textFormat() != Qt::RichText && !label->text().contains('<'))
      check(label->sizeHint().width() <= label->width() + 1,
            std::format("{}: {} is cut short ({} of {} points)", where, widget_name(label).toStdString(),
                        label->width(), label->sizeHint().width()));
    // Its field is the nearest one to its right at the same height, under
    // the same parent, so the source pane's locked lines are no labels of
    // the Format sidebar's fields.
    QWidget* field = nullptr;
    int gap = 48;
    for (const auto& [w, ink] : fields)
    {
      if (label->parentWidget() != nullptr && !label->parentWidget()->isAncestorOf(w))
        continue;
      const QRect f{w->mapTo(top, QPoint{0, 0}), w->size()};
      if (f.left() < r.right() - 2 || f.bottom() < r.top() || f.top() > r.bottom())
        continue;
      if (f.left() - r.right() < gap)
      {
        gap = f.left() - r.right();
        field = w;
      }
    }
    if (field == nullptr && qEnvironmentVariableIsSet("DECK_APP_LINT_PRINT"))
      std::println("{}: {} at {},{} {}x{}: no field beside it", where, widget_name(label).toStdString(), r.x(), r.y(),
                   r.width(), r.height());
    if (field == nullptr || label->wordWrap())
      continue;
    // Both on the same letters: their middles then differ only as their
    // lines do.
    const auto own = label_ink(label, top, "Hx");
    const auto theirs = field_ink(field, top, "Hx");
    if (!own || !theirs)
      continue;
    if (qEnvironmentVariableIsSet("DECK_APP_LINT_PRINT"))
      std::println("{}: {} middle {:.1f}, {} {:.1f}", where, widget_name(label).toStdString(), own->middle,
                   widget_name(field).toStdString(), theirs->middle);
    check(std::abs(own->middle - theirs->middle) <= 1.0,
          std::format("{}: {} sits {:+.1f} points off the line of {}", where, widget_name(label).toStdString(),
                      own->middle - theirs->middle, widget_name(field).toStdString()));
  }
  // Every enabled label's and button's text, as drawn, has a contrast of at
  // least 3 to 1, WCAG's minimum for large text.
  for (QWidget* w : top->findChildren<QWidget*>())
  {
    auto* label = qobject_cast<QLabel*>(w);
    auto* button = qobject_cast<QPushButton*>(w);
    if ((label == nullptr || label->text().isEmpty() || !label->pixmap().isNull()) &&
        (button == nullptr || button->text().isEmpty()))
      continue;
    if (!w->isVisibleTo(top) || !w->isEnabled() || w->width() < 4 || w->height() < 4)
      continue;
    const auto contrast = text_contrast(w, top);
    if (!contrast)
      continue;
    if (qEnvironmentVariableIsSet("DECK_APP_LINT_PRINT"))
      std::println("{}: {} contrast {:.1f}", where, widget_name(w).toStdString(), *contrast);
    check(*contrast >= 3.0, std::format("{}: {}'s text is hard to read, contrast {:.1f} to 1", where,
                                        widget_name(w).toStdString(), *contrast));
  }
}

/// Checked, and with DECK_APP_SHOTS=<folder> photographed as <name>.png.
void look_at(QWidget* top, const QString& name)
{
  lint_layout(top, name.toStdString());
  if (const QString shots = qEnvironmentVariable("DECK_APP_SHOTS"); !shots.isEmpty())
    top->grab().save(shots + "/" + name + ".png");
}

/// The Frames list's rows, joined for a message.
std::string frame_rows(const QTreeWidget* frames)
{
  QStringList out;
  for (int i = 0; i < frames->topLevelItemCount(); ++i)
    out << frames->topLevelItem(i)->text(0).section('\n', 0, 0);
  return out.join(" / ").toStdString();
}

/// The first Frames row starting with `text`; null if none.
QTreeWidgetItem* row_named(const QTreeWidget* frames, const QString& text)
{
  for (int i = 0; i < frames->topLevelItemCount(); ++i)
    if (frames->topLevelItem(i)->text(0).startsWith(text))
      return frames->topLevelItem(i);
  return nullptr;
}

/// Lets the window come to rest while a menu is up, before one of its
/// actions is triggered. Qt's offscreen platform on Windows takes the
/// activation away a moment after a popup shows, closing an in-place editor
/// opened before that. The menu deletes itself once closed, so the wait
/// cannot come after.
void settle_under_menu() { QTest::qWait(250); }

/// The editor renaming a row of the Frames list in place, once it is open.
QLineEdit* row_editor(QTreeWidget* frames)
{
  QLineEdit* found = nullptr;
  wait_for(
    [&] {
      for (auto* e : frames->viewport()->findChildren<QLineEdit*>())
        if (e->isVisible())
          found = e;
      return found != nullptr;
    },
    30);
  return found;
}

/// New Deck's tile for `key` (a theme, "" the default, or
/// "template:<id>"), in whichever section it is; null if none.
QListWidgetItem* new_deck_tile(QDialog* dialog, const QString& key)
{
  for (auto* grid : dialog->findChildren<QListWidget*>("newDeckTheme"))
    for (int k = 0; k < grid->count(); ++k)
      if (grid->item(k)->data(Qt::UserRole).toString() == key)
        return grid->item(k);
  return nullptr;
}

/// That tile chosen, as a click would.
bool choose_new_deck_tile(QDialog* dialog, const QString& key)
{
  QListWidgetItem* item = new_deck_tile(dialog, key);
  if (item == nullptr)
    return false;
  item->listWidget()->setCurrentItem(item);
  return true;
}

void run(const fs::path& corpus)
{
  const Scratch s;
  fs::copy(corpus / "sample-deck", s.dir / "deck", fs::copy_options::recursive);
  const fs::path frame12 = s.dir / "deck" / "frame12" / "frame-12.tex";

  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  int asked = 0;
  options.choose_deck = [&] {
    ++asked;
    return QString::fromStdString((s.dir / "deck" / "all" / "all.tex").string());
  };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();

  // Before a deck: every pane says why it is empty, and nothing edits.
  check(w.findChild<QWidget*>("slide")->property("hint").toString().contains("Open"),
        "the empty slide says how to open a deck");
  check(!w.findChild<QWidget*>("frames")->property("hint").toString().isEmpty() &&
          !w.findChild<QWidget*>("files")->property("hint").toString().isEmpty() &&
          !w.findChild<QWidget*>("problems")->property("hint").toString().isEmpty(),
        "the empty lists say so");
  check(w.findChild<QPlainTextEdit*>("source")->isReadOnly(), "no frame, nothing to edit");
  // DECK_APP_EMPTY_SCREENSHOT=<file.png>: the window before a deck.
  if (const QString shot = qEnvironmentVariable("DECK_APP_EMPTY_SCREENSHOT"); !shot.isEmpty())
    check(w.grab().save(shot), "empty screenshot saved");

  // Only a click on the words "No deck open" asks for a deck: not one on
  // the empty source pane, nor on the slide area away from the words.
  auto* slide = w.findChild<QWidget*>("slide");
  auto* empty_source = w.findChild<QPlainTextEdit*>("source");
  QTest::mouseClick(empty_source->viewport(), Qt::LeftButton, {}, empty_source->viewport()->rect().center());
  QTest::mouseClick(slide, Qt::LeftButton, {}, QPoint{5, 5});
  check(asked == 0, "clicks away from the words open nothing");
  QTest::mouseClick(slide, Qt::LeftButton, {}, slide->rect().center());
  check(asked == 1, "a click on the slide's words asks which deck to open");

  auto* frames = w.findChild<QTreeWidget*>("frames");
  auto* source = w.findChild<QPlainTextEdit*>("source");
  auto* label = w.findChild<QLabel*>("sourceLabel");
  auto* conflict = w.findChild<QWidget*>("conflictBar");
  auto* save = w.findChild<QAction*>("save");
  check(slide && frames && source && label && conflict && save, "the panes exist");
  if (!slide || !frames || !source || !label || !conflict || !save)
    return;

  // Built and located; frames listed; the first slide drawn.
  const bool ready = wait_for([&] { return state(w).startsWith("Ready"); }, 300);
  check(ready, std::format("the deck builds: {}", state(w).toStdString()));
  if (!ready)
    return;
  check(frames->property("frameCount").toInt() == 13, std::format("13 frames listed: {}", frame_rows(frames)));
  check(wait_for([&] { return slide->property("page").toInt() == 1; }, 30), "the first slide is drawn");
  check(!source->toPlainText().isEmpty(), "the source pane shows the first frame");

  // A slide of frame 12, then a click on its words.
  w.show_page(49);
  check(wait_for([&] { return slide->property("page").toInt() == 49; }, 30), "slide 49 is drawn");
  check(label->text().contains("frame-12.tex"), "the pane follows to frame 12's file");
  const double scale = slide->property("pageScale").toDouble();
  const QPoint at{static_cast<int>(slide->property("pageOriginX").toDouble() + 74.8 * scale),
                  static_cast<int>(slide->property("pageOriginY").toDouble() + 107.6 * scale)};
  QTest::mouseClick(slide, Qt::LeftButton, {}, at);
  check(slide->property("located").toString() == "frame-12.tex:47",
        std::format("the click is located: {}", slide->property("located").toString().toStdString()));
  check(source->textCursor().hasSelection(), "its block is selected in the pane");
  // Edit ▸ Cut, as the Edit menu offers it when it opens, with the slide
  // holding the keyboard: for a block written in the frame, which it takes
  // out; not for a title, which it would only copy.
  auto cut_offered = [&] {
    QMenu* edit = nullptr;
    for (QAction* top : w.menuBar()->actions())
      if (top->text() == "&Edit")
        edit = top->menu();
    auto* cut = w.findChild<QAction*>("cut");
    if (edit == nullptr || cut == nullptr)
      return std::optional<bool>{};
    slide->setFocus();
    QMetaObject::invokeMethod(edit, "aboutToShow");
    const bool on = cut->isEnabled();
    QMetaObject::invokeMethod(edit, "aboutToHide");
    return std::optional{on};
  };
  check(cut_offered() == true, "Cut offered for a block");
  auto* head = w.findChild<QLabel*>("frameHead");
  auto* foot = w.findChild<QLabel*>("frameFoot");
  check(head && head->isVisible() && head->property("plainText").toString().contains("\\begin{frame}") && foot &&
          foot->isVisible() && foot->property("plainText").toString().trimmed() == "\\end{frame}",
        "the frame's opening and closing lines are shown, locked");
  check(head && foot && head->text().contains("<b>\\begin{frame}</b>") && foot->text().contains("<b>\\end{frame}</b>"),
        "\\begin{frame} and \\end{frame} in bold");
  check(foot && foot->sizeHint().height() < 2 * QFontMetrics{foot->font()}.lineSpacing() + 4,
        std::format("the closing line one line high: {}", foot ? foot->sizeHint().height() : -1));
  check(!source->toPlainText().contains("\\begin{frame}") && !source->toPlainText().contains("\\end{frame}"),
        "and are not in the editor");
  check(slide->property("highlights").toInt() >= 1, "and outlined on the slide");

  // The click lands in the item's first paragraph but selects the whole
  // item, \uncover and all. Escape widens the selection to the list, then to
  // the frame.
  check(slide->property("selection").toString() == "block 1.1",
        std::format("the item is selected: {}", slide->property("selection").toString().toStdString()));
  check(source->textCursor().selectedText().startsWith("\\uncover"), "the item with its \\uncover, in the pane");
  check(slide->hasFocus(), "the slide has the keyboard after a click");
  auto* appears = w.findChild<QLineEdit*>("format:overlay.wrapper:");
  check(appears && appears->text() == "2-", "the sidebar shows the slides it appears on");
  QTest::keyClick(slide, Qt::Key_Escape);
  check(slide->property("selection").toString() == "block 1", "Escape: its list");
  check(source->textCursor().selectedText().startsWith("\\begin{itemize}"), "the list is selected in the pane");
  QTest::keyClick(slide, Qt::Key_Escape);
  check(slide->property("selection").toString() == "frame" && slide->property("pageOutline").toBool() &&
          slide->property("highlights").toInt() == 0,
        "Escape again: the frame, outlined");
  QTest::keyClick(slide, Qt::Key_Escape);
  check(slide->property("selection").toString() == "frame", "a frame stays selected");

  // The title, drawn by the theme, found by its words and selected.
  check(slide->property("titles").toInt() >= 1, "the title is found on the slide");
  const QPoint title_at{
    static_cast<int>(slide->property("pageOriginX").toDouble() + slide->property("titleX").toDouble() * scale),
    static_cast<int>(slide->property("pageOriginY").toDouble() + slide->property("titleY").toDouble() * scale)};
  QTest::mouseClick(slide, Qt::LeftButton, {}, title_at);
  check(slide->property("selection").toString() == "title" &&
          slide->property("highlights").toInt() == slide->property("titles").toInt(),
        "a click on the title selects it, wherever it is drawn");
  check(source->textCursor().selectedText() == "Until next time", "its text in the pane");
  check(cut_offered() == false, "Cut not offered for a title, which it would only copy");
  QTest::keyClick(slide, Qt::Key_Escape);
  check(slide->property("selection").toString() == "frame", "Escape: the frame");

  // Another frame's slide selects that frame.
  w.show_page(1);
  check(slide->property("selection").toString() == "frame", "a slide of another frame selects that frame");
  w.show_page(49);
  check(wait_for([&] { return slide->property("page").toInt() == 49; }, 30), "back to slide 49");
  QTest::mouseClick(slide, Qt::LeftButton, {}, at);
  // DECK_APP_SCREENSHOT=<file.png>: how the window looks at this point.
  if (const QString shot = qEnvironmentVariable("DECK_APP_SCREENSHOT"); !shot.isEmpty())
    check(w.grab().save(shot), "screenshot saved");

  // Edit in the pane and save: written, built, read back.
  QTextCursor c = source->textCursor();
  c.setPosition(c.selectionEnd());
  c.insertText(" XYZZY");
  source->setTextCursor(c);
  check(w.isWindowModified(), "unsaved changes are shown");
  save->trigger();
  check(wait_for([&] { return deck::test::read_file(frame12).contains("XYZZY"); }, 30), "the save is written");
  check(wait_for([&] { return !w.isWindowModified() && state(w).startsWith("Ready"); }, 300),
        "the save is built and read back");

  // Undo reaches back past the save: unsaved again, shown, not written.
  auto* undo = w.findChild<QAction*>("undo");
  auto* redo = w.findChild<QAction*>("redo");
  check(undo && redo && undo->isEnabled() && !redo->isEnabled(), "the save can be undone");
  if (!undo || !redo)
    return;
  undo->trigger();
  check(wait_for([&] { return !source->toPlainText().contains("XYZZY"); }, 30), "undone in the pane");
  check(w.isWindowModified() && redo->isEnabled(), "unsaved, and can be redone");
  check(deck::test::read_file(frame12).contains("XYZZY"), "the disk keeps the save");
  redo->trigger();
  check(wait_for([&] { return source->toPlainText().contains("XYZZY"); }, 30), "redone");
  check(wait_for([&] { return !w.isWindowModified() && state(w).startsWith("Ready"); }, 300),
        "back to what the disk holds, and built");

  // Changed by another program: the pane, unmodified, follows.
  edit_on_disk(frame12, "XYZZY", "PLUGH");
  check(wait_for([&] { return source->toPlainText().contains("PLUGH"); }, 60),
        "an outside change is read into the pane");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "and built");

  // Changed by another program over unsaved edits: offered, not taken.
  c = source->textCursor();
  c.movePosition(QTextCursor::End);
  c.insertText("\n% mine");
  source->setTextCursor(c);
  edit_on_disk(frame12, "PLUGH", "THEIRS");
  check(wait_for([&] { return conflict->isVisible(); }, 60), "the conflict is offered");
  check(source->toPlainText().contains("% mine") && source->toPlainText().contains("PLUGH"),
        "the unsaved edits are kept meanwhile");
  w.findChild<QPushButton*>("conflictKeep")->click();
  check(wait_for([&] { return deck::test::read_file(frame12).contains("% mine"); }, 30),
        "kept: the pane's text is written over theirs");
  check(!deck::test::read_file(frame12).contains("THEIRS"), "their change is replaced");
  check(wait_for([&] { return !w.isWindowModified() && state(w).startsWith("Ready"); }, 300), "and built");

  // Text edited on the slide: a double-click on the item
  // opens its text over the slide; Return makes the edit, unsaved.
  w.show_page(49);
  check(wait_for([&] { return slide->property("page").toInt() == 49 && slide->property("titles").toInt() >= 1; }, 30),
        "slide 49 again");
  auto* editor = w.findChild<QTextEdit*>("inPlace");
  check(editor != nullptr && !editor->isVisible(), "no editor until asked");
  if (editor == nullptr)
    return;
  QTest::mouseDClick(slide, Qt::LeftButton, {}, at);
  check(editor->isVisible() && editor->toPlainText().startsWith("Everything I have shared here comes from"),
        std::format("the item's text opens over the slide: {}", editor->toPlainText().left(40).toStdString()));
  {
    // The editor is one line of the item's text tall, not all its lines,
    // and starts where its words start, so the bullet stays in sight.
    const int lines = editor->property("lines").toInt();
    const double line = editor->property("lineHeight").toDouble();
    const int px = editor->font().pixelSize();
    check(lines >= 2 && line > 0 && px >= line * 0.9 && px <= line * 1.3,
          std::format("a {}-line item, a line {:.1f}px tall, in a {}px font", lines, line, px));
    const double text_left = editor->property("textLeft").toDouble();
    check(std::abs(editor->x() + 3 - text_left) <= 2,
          std::format("its text where the slide's starts: {} for {:.1f}", editor->x() + 3, text_left));
    check(editor->height() <= (lines + 1) * line * 1.4 + 8,
          std::format("as tall as its lines: {} for {}", editor->height(), lines));
    // Its lines are as far apart as the slide's, and its first line's
    // letters sit where the slide's are.
    const double pitch = editor->property("pitch").toDouble();
    const QTextBlock first = editor->document()->begin();
    const QTextLayout* layout = first.layout();
    const bool two = layout != nullptr && layout->lineCount() >= 2;
    const double apart = two ? layout->lineAt(1).y() - layout->lineAt(0).y() : 0;
    check(two && std::abs(apart - pitch) <= 1.0,
          std::format("lines {:.1f}px apart, as the slide's {:.1f}", apart, pitch));
    if (layout != nullptr && layout->lineCount() > 0)
    {
      const QTextLine l0 = layout->lineAt(0);
      const double glyph_top = editor->y() + 2 + editor->document()->documentLayout()->blockBoundingRect(first).top() +
                               l0.y() + l0.ascent() - QFontMetricsF{editor->font()}.capHeight();
      const double slide_top = editor->property("textTop").toDouble();
      check(std::abs(glyph_top - slide_top) <= 2.0,
            std::format("its first line's letters at {:.1f}, the slide's at {:.1f}", glyph_top, slide_top));
    }
  }
  editor->selectAll();
  QTest::keyClicks(editor, "Edited on the slide");
  QTest::keyClick(editor, Qt::Key_Return);
  check(!editor->isVisible(), "Return makes the edit");
  check(wait_for([&] { return source->toPlainText().contains("\\item Edited on the slide}"); }, 30),
        "the edit is read back into the pane");
  check(w.isWindowModified(), "unsaved");
  check(!deck::test::read_file(frame12).contains("Edited on the slide"), "the disk is untouched");
  check(wait_for([&] { return state(w).startsWith("Ready") && slide->property("titles").toInt() >= 1; }, 300),
        "and built");

  // The title, drawn by the theme, edited the same way.
  QTest::mouseDClick(slide, Qt::LeftButton, {}, title_at);
  check(editor->isVisible() && editor->toPlainText() == "Until next time",
        std::format("the title's text opens over the slide: '{}'", editor->toPlainText().toStdString()));
  // DECK_APP_SCREENSHOT_EDIT=<file.png>: the editor over the slide.
  if (const QString shot = qEnvironmentVariable("DECK_APP_SCREENSHOT_EDIT"); !shot.isEmpty())
    check(w.grab().save(shot), "screenshot saved");
  editor->selectAll();
  QTest::keyClicks(editor, "Farewell");
  QTest::keyClick(editor, Qt::Key_Return);
  check(wait_for([&] { return source->toPlainText().contains("\\frametitle{Farewell}"); }, 30), "the title is edited");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "and built");

  // Escape leaves everything as it was. The point is taken from the new
  // title once it is drawn, since "Ready" may still be the build before.
  check(wait_for(
          [&] {
            for (const QString& word : slide->property("words").toStringList())
              if (word.startsWith("Farewell "))
                return true;
            return false;
          },
          120),
        "the new title is drawn on the slide");
  const QPoint new_title_at{
    static_cast<int>(slide->property("pageOriginX").toDouble() + slide->property("titleX").toDouble() * scale),
    static_cast<int>(slide->property("pageOriginY").toDouble() + slide->property("titleY").toDouble() * scale)};
  QTest::mouseDClick(slide, Qt::LeftButton, {}, new_title_at);
  check(editor->isVisible(), "the editor opens again");
  editor->selectAll();
  QTest::keyClicks(editor, "Not this");
  QTest::keyClick(editor, Qt::Key_Escape);
  check(!editor->isVisible(), "Escape closes it");
  check(!wait_for([&] { return source->toPlainText().contains("Not this"); }, 2), "and makes no edit");

  // Undo takes back the title; ⌘S writes what is left.
  auto* undo_again = w.findChild<QAction*>("undo");
  undo_again->trigger();
  check(wait_for([&] { return source->toPlainText().contains("\\frametitle{Until next time}"); }, 30),
        "the title edit is undone");
  save->trigger();
  // The undone title is what tells this save's file from one autosave may
  // have written while the edit stood.
  check(wait_for(
          [&] {
            const std::string text = deck::test::read_file(frame12);
            return text.contains("Edited on the slide") && text.contains("\\frametitle{Until next time}");
          },
          30),
        "⌘S writes the slide's edits");
  check(!deck::test::read_file(frame12).contains("Farewell"), "not the one undone");
  check(wait_for([&] { return !w.isWindowModified() && state(w).startsWith("Ready"); }, 300), "saved and built");

  // The Format sidebar, for frame 12 selected whole.
  QTest::mouseClick(slide, Qt::LeftButton, {}, title_at);
  QTest::keyClick(slide, Qt::Key_Escape);
  check(slide->property("selection").toString() == "frame", "frame 12 selected");
  auto* format = w.findChild<QWidget*>("format");
  auto* plain = w.findChild<QCheckBox*>("format:frame.option.plain:plain");
  auto* title_field = w.findChild<QLineEdit*>("format:frame.title:frametitle");
  auto* font_size = w.findChild<QComboBox*>("format:deck.fontsize:");
  check(format && format->isVisible() && plain && title_field && font_size,
        "the sidebar has the frame's and the deck's settings");
  if (!plain || !title_field || !font_size)
    return;
  check(!plain->isChecked() && title_field->text() == "Until next time" && font_size->currentText() == "Default (11pt)",
        "each as the source has it: not set is not a value");
  check(w.findChild<QWidget*>("format:image.width:width") == nullptr, "and nothing that does not apply");
  // DECK_APP_SCREENSHOT_FORMAT=<file.png>: the sidebar for a frame.
  if (const QString shot = qEnvironmentVariable("DECK_APP_SCREENSHOT_FORMAT"); !shot.isEmpty())
    w.grab().save(shot);
  // The editor has the pane's height, not a box the size of the frame;
  // the frame's last locked line sits right under its text.
  {
    QTextCursor end{source->document()};
    end.movePosition(QTextCursor::End);
    const int text_bottom = source->viewport()->y() + source->cursorRect(end).bottom();
    const int sheet = source->parentWidget()->height();
    check(source->height() >= sheet - head->height() - 16,
          std::format("the editor fills the pane: {} of {}", source->height(), sheet));
    check(source->verticalScrollBar()->maximum() == 0, "a frame shorter than the pane does not scroll");
    check(foot != nullptr && foot->isVisible() && foot->parentWidget() == source &&
            foot->geometry().top() - text_bottom >= -2 && foot->geometry().top() - text_bottom <= 8,
          std::format("\\end{{frame}} right under the frame's text: {} below it",
                      foot ? foot->geometry().top() - text_bottom : -1));
  }
  // A frame taller than the pane: it scrolls; its last locked line shows
  // only with the last line in view, under it, never over the text.
  {
    auto* rows = w.findChild<QSplitter*>("rows");
    const QList<int> before = rows->sizes();
    rows->setSizes({before[0] + before[1] - 140, 140});
    QApplication::processEvents();
    // Where what stands above the editor is taller, as on Windows offscreen,
    // the pane gets more room so that a few lines still show.
    if (const int lacking = 90 - source->height(); lacking > 0)
    {
      rows->setSizes({before[0] + before[1] - 140 - lacking, 140 + lacking});
      QApplication::processEvents();
    }
    QScrollBar* bar = source->verticalScrollBar();
    check(bar->maximum() > 0, std::format("a short pane scrolls: {} tall", source->height()));
    bar->setValue(0);
    QApplication::processEvents();
    check(foot != nullptr && !foot->isVisible(), "the last locked line hidden while the text goes on");
    bar->setValue(bar->maximum());
    QApplication::processEvents();
    QTextCursor end{source->document()};
    end.movePosition(QTextCursor::End);
    const int text_bottom = source->viewport()->y() + source->cursorRect(end).bottom();
    check(foot != nullptr && foot->isVisible() && foot->geometry().top() >= text_bottom - 2 &&
            foot->geometry().bottom() <= source->height(),
          std::format("scrolled to the end: under the last line ({} vs {}), inside the editor ({} to {} of {})",
                      foot ? foot->geometry().top() : -1, text_bottom, foot ? foot->geometry().top() : -1,
                      foot ? foot->geometry().bottom() : -1, source->height()));
    rows->setSizes(before);
    QApplication::processEvents();
  }
  // TeX in color: a control word is drawn apart from plain text.
  {
    const QTextBlock first = source->document()->firstBlock();
    const auto formats = first.layout()->formats();
    check(!formats.isEmpty() &&
            std::ranges::any_of(
              formats, [](const QTextLayout::FormatRange& r) { return r.format.foreground().style() != Qt::NoBrush; }),
          std::format("the source is highlighted: {}", first.text().toStdString()));
    // \begin and \end, with the environment's name, in bold; plain words not.
    auto bold_at = [](const QTextBlock& b, qsizetype column) {
      return std::ranges::any_of(b.layout()->formats(), [&](const QTextLayout::FormatRange& r) {
        return r.start <= column && column < r.start + r.length && r.format.fontWeight() == QFont::Bold;
      });
    };
    bool begin_bold = false;
    bool text_plain = true;
    for (QTextBlock b = source->document()->begin(); b.isValid(); b = b.next())
    {
      const qsizetype begin_at = b.text().indexOf("\\begin{");
      if (begin_at >= 0)
        begin_bold = bold_at(b, begin_at) && bold_at(b, begin_at + 7);
      const qsizetype item = b.text().indexOf("\\item ");
      if (item >= 0 && bold_at(b, item + 6))
        text_plain = false;
    }
    check(begin_bold, "\\begin and its environment's name in bold");
    check(text_plain, "an item's words not bold");
  }

  // A frame option: one unsaved edit, read back.
  plain->click();
  check(wait_for([&] { return head->property("plainText").toString().contains("\\begin{frame}[plain]"); }, 30),
        std::format("the option is written: {}", head->property("plainText").toString().toStdString()));
  check(w.isWindowModified() && !deck::test::read_file(frame12).contains("[plain]"), "unsaved");
  // A class option, in the root file.
  font_size = w.findChild<QComboBox*>("format:deck.fontsize:");
  check(font_size != nullptr, "the font size after the rebuild");
  if (font_size == nullptr)
    return;
  font_size->activated(font_size->findText("11pt"));
  check(wait_for(
          [&] {
            auto* now = w.findChild<QComboBox*>("format:deck.fontsize:");
            return now != nullptr && now->currentText() == "11pt";
          },
          30),
        "the class option is set");
  // The title, from the sidebar.
  title_field = w.findChild<QLineEdit*>("format:frame.title:frametitle");
  // Leaving an empty field without typing makes no edit. Otherwise an empty
  // \date{} would be removed and Beamer would show today's date.
  title_field->setText({});
  title_field->editingFinished();
  check(!wait_for([&] { return !source->toPlainText().contains("\\frametitle{Until next time}"); }, 2),
        "a field left untouched is no edit");
  title_field->setText("From the sidebar");
  title_field->setModified(true); // as typing does
  title_field->editingFinished();
  check(wait_for([&] { return source->toPlainText().contains("\\frametitle{From the sidebar}"); }, 30),
        "the title is set from the sidebar");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "and built");

  // The sidebar rebuilt, here by an undo, while a field has the focus
  // mid-edit: the field keeps the focus and what was typed.
  title_field = w.findChild<QLineEdit*>("format:frame.title:frametitle");
  title_field->setFocus(Qt::MouseFocusReason);
  title_field->selectAll();
  QTest::keyClicks(title_field, "Half typ");
  undo_again->trigger();
  check(wait_for([&] { return !source->toPlainText().contains("From the sidebar"); }, 60),
        "the title's edit undone, the field focused");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "and built");
  auto* again = w.findChild<QLineEdit*>("format:frame.title:frametitle");
  check(again != nullptr && again != title_field && again->hasFocus() && again->text() == "Half typ" &&
          again->cursorPosition() == 8,
        std::format("the rebuilt field has the focus and the typing: '{}'",
                    again ? again->text().toStdString() : std::string{"(none)"}));
  if (again != nullptr)
  {
    // Put back as the source has it, so leaving it is no edit.
    again->setText("Until next time");
    again->setModified(false);
    slide->setFocus();
  }

  // The other two undone: nothing left unsaved.
  for (int k = 0; k < 2; ++k)
    undo_again->trigger();
  check(wait_for([&] { return !w.isWindowModified(); }, 60), "undone, nothing unsaved");
  check(head->property("plainText").toString().contains("\\begin{frame}\n") ||
          !head->property("plainText").toString().contains("[plain]"),
        "the option is gone");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "built again");

  // The title page: what it shows is the deck's \title and the rest, so
  // the sidebar puts them first, and a double-click on one edits it there.
  w.show_page(1);
  check(wait_for([&] { return slide->property("page").toInt() == 1; }, 30), "the title page");
  QPoint deck_title_at;
  for (const QString& word : slide->property("words").toStringList())
  {
    const QStringList parts = word.split(' ');
    if (parts.size() == 3 && parts[0] == "Introduction")
    {
      const double page_scale = slide->property("pageScale").toDouble();
      deck_title_at =
        QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + parts[1].toDouble() * page_scale),
               static_cast<int>(slide->property("pageOriginY").toDouble() + parts[2].toDouble() * page_scale)};
    }
  }
  check(!deck_title_at.isNull(), "the deck's title is found on it");
  QTest::mouseClick(slide, Qt::LeftButton, {}, deck_title_at);
  check(slide->property("selection").toString() == "block 1",
        std::format("the title page is selected: {} at {}", slide->property("selection").toString().toStdString(),
                    slide->property("located").toString().toStdString()));
  // The title page shows the deck's title data: the Slide tab leads to the
  // Deck tab, which always has it.
  auto* show_deck = w.findChild<QPushButton*>("formatShowDeck");
  check(show_deck != nullptr, "the Slide tab leads to the deck's title data");
  if (show_deck != nullptr)
  {
    show_deck->click();
    auto* format_tabs = w.findChild<QTabWidget*>("formatTabs");
    auto* deck_title = w.findChild<QLineEdit*>("format:deck.title:title");
    check(format_tabs->currentIndex() == 1 && deck_title != nullptr && deck_title->isVisible(),
          "and shows it in the Deck tab");
    format_tabs->setCurrentIndex(0);
  }
  // The deck's colors as it names them (\definecolor{ruby}{RGB}{125,25,34}),
  // the bars of head and foot among them, and those under other names.
  {
    auto* bars = w.findChild<QPushButton*>("colour:palette primary:bg");
    check(bars != nullptr && bars->property("shown").toString() == "#7d1922",
          std::format("the bars' ruby is drawn as a color: {}",
                      bars ? bars->property("shown").toString().toStdString() : ""));
    auto* example = w.findChild<QPushButton*>("colour:block title example:bg");
    check(example != nullptr && example->property("shown").toString() == "#cba3a7",
          "a color under another name, a mix (ruby!40!white), worked out");
  }
  QTest::mouseDClick(slide, Qt::LeftButton, {}, deck_title_at);
  check(editor->isVisible() && editor->toPlainText() == "Introduction to Math/Physics Academy",
        std::format("the deck's title opens over the title page: '{}'", editor->toPlainText().toStdString()));
  editor->selectAll();
  QTest::keyClicks(editor, "Retitled");
  QTest::keyClick(editor, Qt::Key_Return);
  check(wait_for(
          [&] {
            auto* field = w.findChild<QLineEdit*>("format:deck.title:title");
            return field != nullptr && field->text() == "Retitled" && w.isWindowModified();
          },
          60),
        "the deck's \\title is edited, unsaved");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "and built");
  undo_again->trigger();
  check(wait_for([&] { return !w.isWindowModified(); }, 60), "undone");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "built again");

  // The Files tab: a file's row shows the frame it holds, as the frame's
  // own row does.
  auto* files = w.findChild<QTreeWidget*>("files");
  QTreeWidgetItem* file_row = nullptr;
  for (int k = 0; files != nullptr && k < files->topLevelItemCount(); ++k)
    if (files->topLevelItem(k)->text(0).endsWith("frame-12.tex"))
      file_row = files->topLevelItem(k);
  check(file_row != nullptr, "frame 12's file is listed");
  if (file_row != nullptr)
  {
    files->setCurrentItem(file_row);
    check(wait_for([&] { return label->text().contains("frame-12.tex") && slide->property("page").toInt() >= 49; }, 30),
          std::format("its frame is shown: page {}, {}", slide->property("page").toInt(), label->text().toStdString()));
  }

  // Whole file ticked, then unticked: back to the frame.
  auto* whole = w.findChild<QCheckBox*>("wholeFile");
  const QString frame_label = label->text();
  whole->click();
  check(whole->isChecked() && head->isHidden() && label->text() != frame_label,
        std::format("the whole file: {}", label->text().toStdString()));
  whole->click();
  check(!whole->isChecked() && !head->isHidden() && label->text() == frame_label,
        std::format("unticked, the frame again: {}", label->text().toStdString()));
}

} // namespace

/// Frame files that compile alone, each with its own preamble's look. The
/// Theme tab says so and gives them the root's look on request.
void run_other_preambles()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck" / "frames");
  const fs::path root = s.dir / "deck" / "main.tex";
  {
    std::ofstream{root, std::ios::binary} << "\\documentclass{beamer}\n\\usepackage[subpreambles=false]{standalone}\n"
                                             "\\usetheme{Madrid}\n\\definecolor{ruby}{RGB}{125,25,34}\n"
                                             "\\setbeamercolor{structure}{fg=ruby}\n\\begin{document}\n"
                                             "\\input{frames/one}\n\\input{frames/two}\n\\end{document}\n";
    for (const char* name : {"one", "two"})
      std::ofstream{s.dir / "deck" / "frames" / std::format("{}.tex", name), std::ios::binary}
        << "\\documentclass{beamer}\n\\usetheme{Madrid}\n\\setbeamercolor{structure}{fg=blue}\n"
           "\\begin{document}\n\\begin{frame}{"
        << name << "}x\\end{frame}\n\\end{document}\n";
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto ready = [&] { return wait_for([&] { return state(w).startsWith("Ready"); }, 300); };
  check(ready(), std::format("the deck builds: {}", state(w).toStdString()));
  check(wait_for(
          [&] {
            auto* note = w.findChild<QLabel*>("otherPreamblesNote");
            return note != nullptr && note->text().startsWith("2 of 2 files");
          },
          30),
        std::format("the two frame files' own look is said: {}",
                    w.findChild<QLabel*>("otherPreamblesNote")
                      ? w.findChild<QLabel*>("otherPreamblesNote")->text().toStdString()
                      : ""));
  auto* give = w.findChild<QPushButton*>("applyLookToOthers");
  check(give != nullptr, "and offered the root's");
  if (give == nullptr)
    return;
  give->click();
  w.findChild<QAction*>("save")->trigger();
  const fs::path one = s.dir / "deck" / "frames" / "one.tex";
  check(wait_for([&] { return deck::test::read_file(one).contains("\\setbeamercolor{structure}{fg=ruby}"); }, 30),
        std::format("a frame file has the root's color, and what it names: {}", deck::test::read_file(one)));
  // Waited for: the save writes the files one after another.
  check(wait_for(
          [&] {
            return deck::test::read_file(one).contains("\\definecolor{ruby}{RGB}{125,25,34}") &&
                   deck::test::read_file(s.dir / "deck" / "frames" / "two.tex").contains("fg=ruby");
          },
          30),
        "both, with the definition the color names");
  check(wait_for(
          [&] {
            auto* note = w.findChild<QLabel*>("otherPreamblesNote");
            return note != nullptr && note->text().startsWith("2 files have a preamble of their own, with this look");
          },
          30) &&
          w.findChild<QPushButton*>("applyLookToOthers") == nullptr,
        "then the same look: nothing offered");
  check(ready(), std::format("and it builds: {}", state(w).toStdString()));
  // One step to undo, for all of them.
  w.findChild<QAction*>("undo")->trigger();
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return deck::test::read_file(one).contains("fg=blue"); }, 30), "undone in one step");
}

/// Frames the theme makes, such as a title page or section pages, are
/// listed where they fall, grayed; the written frames keep their own slides.
void run_theme_frames(const fs::path& corpus)
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  fs::copy(corpus / "theme-frames", s.dir / "deck");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString((s.dir / "deck" / "theme-frames.tex").string()));
  auto* slide = w.findChild<QWidget*>("slide");
  auto* frames = w.findChild<QTreeWidget*>("frames");
  const bool ready = wait_for([&] { return state(w).startsWith("Ready"); }, 300);
  check(ready, std::format("the theme frames deck builds: {}", state(w).toStdString()));
  if (!ready)
    return;
  QStringList rows;
  for (int i = 0; i < frames->topLevelItemCount(); ++i)
    rows << frames->topLevelItem(i)->text(0);
  check(frames->property("themePages").toInt() == 3 && rows.size() == 9,
        std::format("nine rows, three the theme's and two the deck's sections: {}", rows.join(" | ").toStdString()));
  if (rows.size() != 9)
    return;
  // A theme's section page is named for its section and listed after the
  // section's row; the title page belongs to no section. Every frame is
  // listed with its slides.
  check(rows[0] == "–  Made by the theme\n     Slide 1" && rows[1] == "1  First\n     Slide 2" &&
          rows[2] == "§ Middle" && rows[3] == "–  Middle\n     Slide 3 · section break" &&
          rows[4] == "2  Grouped\n     Slide 4" && rows[5] == "3  Long\n     Slides 5–6" && rows[6] == "§ End" &&
          rows[7] == "–  End\n     Slide 7 · section break" && rows[8] == "4  Last\n     Slide 8",
        std::format("in the order TeX made them: {}", rows.join(" | ").toStdString()));
  look_at(&w, "theme-frames");
  // A click on the theme's row shows its page.
  frames->setCurrentItem(frames->topLevelItem(3));
  check(wait_for([&] { return slide->property("page").toInt() == 3; }, 30),
        std::format("the section page is shown: {}", slide->property("page").toInt()));
  // The pane on the \section the theme's page is made for, not the frame
  // moved from.
  auto* source = w.findChild<QPlainTextEdit*>("source");
  check(
    source->textCursor().selectedText() == "\\section{Middle}" &&
      !source->toPlainText().startsWith("\\begin{frame}{First}"),
    std::format("the section page's \\section, in the pane: '{}'", source->textCursor().selectedText().toStdString()));
  frames->setCurrentItem(frames->topLevelItem(4));
  check(wait_for([&] { return slide->property("page").toInt() == 4; }, 30), "the grouped frame's page is shown");
  check(source->toPlainText().contains("A frame in a group of its own"),
        std::format("then the grouped frame's source: '{}'", source->toPlainText().left(60).toStdString()));
  // ↑ from there, on the slide: the section page again, and its \section.
  w.findChild<QAction*>("previousPage")->trigger();
  check(wait_for([&] { return slide->property("page").toInt() == 3; }, 30) &&
          source->textCursor().selectedText() == "\\section{Middle}",
        std::format("Previous Slide to the section page: '{}'", source->textCursor().selectedText().toStdString()));
  // The theme's title page, at no section: nothing of the deck's to show.
  frames->setCurrentItem(frames->topLevelItem(0));
  check(wait_for([&] { return slide->property("page").toInt() == 1; }, 30) && source->toPlainText().isEmpty() &&
          source->isReadOnly() && w.findChild<QLabel*>("sourceLabel")->text() == "Generated, not editable",
        std::format("the theme's title page: nothing to edit, and said ('{}'; '{}')",
                    source->toPlainText().left(40).toStdString(),
                    w.findChild<QLabel*>("sourceLabel")->text().toStdString()));
  look_at(&w, "theme-frames-title-page");
  frames->setCurrentItem(frames->topLevelItem(4));
  wait_for([&] { return slide->property("page").toInt() == 4; }, 30);
  // A frame's own slides, each with its number in the PDF.
  const QTreeWidgetItem* long_frame = frames->topLevelItem(5);
  check(long_frame->childCount() == 2 && long_frame->child(0)->text(0) == "3.1 · Slide 5" &&
          long_frame->child(1)->text(0) == "3.2 · Slide 6",
        std::format("a frame's slides numbered: '{}'",
                    long_frame->childCount() > 0 ? long_frame->child(0)->text(0).toStdString() : std::string{}));
  // ← on a slide's row: its frame, which stays the current row though its
  // slide is shown; ← again folds it.
  if (long_frame->childCount() == 2)
  {
    QTreeWidgetItem* frame_row = frames->topLevelItem(5);
    frame_row->setExpanded(true);
    frames->setFocus();
    frames->setCurrentItem(frame_row->child(1));
    wait_for([&] { return slide->property("page").toInt() == 6; }, 30);
    QTest::keyClick(frames, Qt::Key_Left);
    QApplication::processEvents();
    check(frames->currentItem() == frame_row,
          std::format("← on a slide: its frame ('{}')", frames->currentItem()->text(0).toStdString()));
    QTest::keyClick(frames, Qt::Key_Left);
    QApplication::processEvents();
    check(frames->currentItem() == frame_row && !frame_row->isExpanded(), "← again: the frame folds");
  }
}

/// The panes hidden and shown from their buttons and the View menu, and kept
/// in the settings. The problems pane shows for an error and hides for a
/// clean build; its button's dot says which.
void run_panes()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "talk.tex";
  const std::string clean =
    "\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{One}\n  Text.\n\\end{frame}\n\\end{document}\n";
  std::string broken = clean;
  broken.replace(broken.find("Text."), 5, "\\nosuchcommand");
  check(deck::engine::write_file(root, clean).has_value(), "panes: deck written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  {
    deck::app::Window w{options};
    w.resize(1200, 900);
#if defined(_WIN32)
    // Qt's offscreen platform on Windows draws text twice as wide as the
    // real display, so at 1200 points the source's buttons leave the
    // problems no width. A wider window leaves them room.
    if (QGuiApplication::platformName() == "offscreen")
      w.resize(1600, 900);
#endif
    w.show();
    w.open(QString::fromStdString(root.string()));
    auto* problems = w.findChild<QWidget*>("problems");
    auto* problems_button = w.findChild<QPushButton*>("problemsButton");
    auto* format = w.findChild<QWidget*>("format");
    auto* frames = w.findChild<QWidget*>("frames");
    check(!problems->isVisible() && frames->isVisible() && format->isVisible(),
          "panes: the problems hidden at first, the sidebars shown");
    check(wait_for([&] { return state(w).startsWith("Ready"); }, 180),
          std::format("panes: the deck builds ({})", state(w).toStdString()));
    auto* show_problems = w.findChild<QAction*>("showProblems");
    auto* bar = w.findChild<QToolBar*>("panesBar");
    check(bar != nullptr && bar->findChild<QToolButton*>("sidebarButton") != nullptr &&
            bar->findChild<QToolButton*>("formatButton") != nullptr &&
            bar->findChild<QPushButton*>("problemsButton") == nullptr &&
            w.findChild<QWidget*>("sourceBox") != nullptr &&
            w.findChild<QWidget*>("sourceBox")->isAncestorOf(problems_button),
          "panes: the sidebars' buttons in the toolbar, the problems' on the source's row");
    check(
      problems_button->text() == "Show Problems Pane",
      std::format("panes: the problems' button says Show Problems Pane ('{}')", problems_button->text().toStdString()));
    check(!problems->isVisible() && !show_problems->isChecked() &&
            problems_button->property("dot").toString().isEmpty(),
          std::format("panes: a clean build hides the problems, no dot ({} '{}')", problems->isVisible(),
                      problems_button->property("dot").toString().toStdString()));
    check(deck::engine::write_file(root, broken).has_value(), "panes: an error written");
    check(
      wait_for([&] { return problems->isVisible() && problems_button->property("dot").toString() == "error"; }, 180),
      std::format("panes: an error shows the problems ({})", state(w).toStdString()));
    check(show_problems->isChecked() && problems_button->property("dot").toString() == "error",
          std::format("panes: the menu says shown, the button's dot red ('{}')",
                      problems_button->property("dot").toString().toStdString()));
    check(problems_button->text() == "Hide Problems Pane" && !problems_button->icon().isNull(),
          std::format("panes: the button says Hide Problems Pane, with its dot ('{}')",
                      problems_button->text().toStdString()));
    look_at(&w, "panes-error");
    // A right-click on a message: it, or all of them, copied.
    if (auto* list = qobject_cast<QListWidget*>(problems); list != nullptr && list->count() > 0)
    {
      const QString first = list->item(0)->text();
      QGuiApplication::clipboard()->clear();
      emit list->customContextMenuRequested(list->visualItemRect(list->item(0)).center());
      auto* copy_menu = list->findChild<QMenu*>("problemsMenu");
      check(copy_menu != nullptr, "panes: a right-click on a problem opens its menu");
      if (copy_menu != nullptr)
      {
        QStringList items;
        for (QAction* a : copy_menu->actions())
          items << a->text();
        check(items.join(", ") == "Copy Message, Copy All Messages",
              std::format("panes: its items: {}", items.join(", ").toStdString()));
        for (QAction* a : copy_menu->actions())
          if (a->objectName() == "copyProblem")
            a->trigger();
        check(!first.isEmpty() && QGuiApplication::clipboard()->text() == first,
              std::format("panes: Copy Message puts the message on the clipboard ('{}')",
                          QGuiApplication::clipboard()->text().toStdString()));
        QGuiApplication::clipboard()->clear();
        for (QAction* a : copy_menu->actions())
          if (a->objectName() == "copyProblems")
            a->trigger();
        check(QGuiApplication::clipboard()->text().startsWith(first),
              "panes: Copy All Messages puts them all on the clipboard");
        copy_menu->close();
      }
    }
    else
    {
      check(false, "panes: the problems are a list with a message in it");
    }
    check(problems_button->toolTip().startsWith("Hide Problems Pane (") &&
            problems_button->toolTip().endsWith("\n1 error, 0 warnings"),
          std::format("panes: the tooltip says what a click does, and the counts ('{}')",
                      problems_button->toolTip().toStdString()));
    // Slid out, not at once.
    qunsetenv("DECK_APP_NO_SLIDING");
    const int problems_width = problems->width();
    // A pane with no width has nothing to slide; the message gives the
    // window's and the screen's sizes.
    check(problems_width > 0,
          std::format("panes: the problems have a width to slide ({}; window {}x{}, screen {}x{})", problems_width,
                      w.width(), w.height(), w.screen() ? w.screen()->availableGeometry().width() : 0,
                      w.screen() ? w.screen()->availableGeometry().height() : 0));
    problems_button->click();
    check(problems->isVisible() && !w.findChild<QAction*>("showProblems")->isChecked(),
          "panes: the problems start to slide out, the menu says hidden");
    check(wait_for([&] { return !problems->isVisible(); }, 5), "panes: the button hides the problems, slid out");
    check(problems_button->toolTip().startsWith("Show Problems Pane ("),
          std::format("panes: the tooltip flips ('{}')", problems_button->toolTip().toStdString()));
#ifdef Q_OS_MACOS
    // macOS: the menu says what the item does, and flips.
    auto* problems_item = w.findChild<QAction*>("showProblemsItem");
    check(problems_item != nullptr && problems_item->text() == "Show Problems Pane" && !problems_item->isCheckable(),
          std::format("panes: the menu says Show Problems Pane ('{}')",
                      problems_item != nullptr ? problems_item->text().toStdString() : "none"));
#else
    check(w.findChild<QAction*>("showProblemsItem") == nullptr, "panes: the menu ticks the pane's name");
#endif
    // A pane done sliding: its animation, kept for the next slide, stopped.
    auto slid = [](QWidget* pane) {
      const auto* sliding = pane->findChild<QAbstractAnimation*>("paneSlide");
      return sliding == nullptr || sliding->state() == QAbstractAnimation::Stopped;
    };
    w.findChild<QToolButton*>("sidebarButton")->click();
    w.findChild<QToolButton*>("formatButton")->click();
    check(wait_for([&] { return !frames->isVisible() && !format->isVisible(); }, 5),
          "panes: the frames and Format hidden");
    problems_button->click();
    check(
      wait_for([&] { return problems->isVisible() && slid(problems); }, 5) &&
        std::abs(problems->width() - problems_width) <= 2,
      std::format("panes: the problems slid back in to their width ({} was {})", problems->width(), problems_width));
    problems_button->click();
    check(wait_for([&] { return !problems->isVisible(); }, 5), "panes: and out again");
    look_at(&w, "panes-hidden");
#ifdef Q_OS_MACOS
    w.findChild<QAction*>("showFormatItem")->trigger();
    check(wait_for([&] { return format->isVisible() && slid(format); }, 5) &&
            w.findChild<QAction*>("showFormatItem")->text() == "Hide Format",
          "panes: the menu shows Format again, and says Hide Format");
#else
    w.findChild<QAction*>("showFormat")->trigger();
    check(wait_for([&] { return format->isVisible() && slid(format); }, 5), "panes: the menu shows Format again");
#endif
    qputenv("DECK_APP_NO_SLIDING", "1");
    // Another deck opened: the window says so at once, the deck before
    // gone from it.
    const fs::path other = s.dir / "other" / "second.tex";
    fs::create_directories(other.parent_path());
    check(deck::engine::write_file(other, "\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{A}\n  a\n"
                                          "\\end{frame}\n\\begin{frame}{B}\n  b\n\\end{frame}\n\\end{document}\n")
            .has_value(),
          "panes: a second deck written");
    auto* frames_tree = w.findChild<QTreeWidget*>("frames");
    w.open(QString::fromStdString(other.string()));
    check(state(w).startsWith("Opening second.tex") && frames_tree->topLevelItemCount() == 0,
          std::format("panes: another deck opened, said at once, the first's frames gone ({}; {} rows)",
                      state(w).toStdString(), frames_tree->topLevelItemCount()));
    check(wait_for([&] { return state(w).startsWith("Ready") && frames_tree->topLevelItemCount() == 2; }, 180),
          std::format("panes: then its own frames, built ({}; {} rows)", state(w).toStdString(),
                      frames_tree->topLevelItemCount()));
    w.close();
  }
  const deck::engine::WindowSettings kept = deck::engine::load_settings(s.dir / "settings").settings.window;
  check(kept.hide_sidebar && kept.hide_problems && !kept.hide_format, "panes: kept in the settings");
  deck::app::Window again{options};
  again.resize(1200, 900);
  again.show();
  check(!again.findChild<QWidget*>("frames")->isVisible() && again.findChild<QWidget*>("format")->isVisible(),
        "panes: as they were, opened again");
}

/// A deck whose TeX runs programs is refused by default and told so. The
/// safe list is allowed with a click and any program once confirmed; the
/// choice shows in the File menu and is kept in the settings.
void run_programs()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  // A deck that runs nothing says nothing, though under pdfTeX epstopdf
  // warns "Shell escape feature is not enabled" for every one.
  {
    const fs::path plain = s.dir / "deck" / "plain.tex";
    {
      std::ofstream out{plain, std::ios::binary};
      out << "\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{Plain}\n  Runs nothing.\n"
             "\\end{frame}\n\\end{document}\n";
    }
    deck::app::WindowOptions options;
    options.build_folder = QString::fromStdString((s.dir / "builds").string());
    options.settings_folder = QString::fromStdString((s.dir / "settings").string());
    deck::app::Window w{options};
    w.resize(1200, 900);
    w.show();
    w.open(QString::fromStdString(plain.string()));
    const bool ready = wait_for([&] { return state(w).startsWith("Ready"); }, 300);
    check(ready && !w.findChild<QWidget*>("programsBar")->isVisibleTo(&w),
          std::format("a deck that runs nothing: no programs bar ({})", state(w).toStdString()));
  }
  const fs::path root = s.dir / "deck" / "runs.tex";
  {
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass{beamer}\n\\usepackage{shellesc}\n\\begin{document}\n"
           "\\begin{frame}{Programs}\n  \\ShellEscape{kpsewhich beamer.cls}\n"
           "  \\ShellEscape{mkdir made-it}\n  Asks.\n\\end{frame}\n\\end{document}\n";
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* bar = w.findChild<QWidget*>("programsBar");
  auto* label = w.findChild<QLabel*>("programsLabel");
  auto* safe = w.findChild<QPushButton*>("allowSafeList");
  auto* any = w.findChild<QPushButton*>("allowAnyProgram");
  auto checked = [&](const char* name) { return w.findChild<QAction*>(name)->isChecked(); };
  auto made = [&] {
    for (const auto& e : fs::recursive_directory_iterator(s.dir / "builds"))
      if (e.path().filename() == "made-it")
        return true;
    return false;
  };
  auto level = [&] {
    return deck::engine::programs_for(deck::engine::load_settings(s.dir / "settings").settings.programs, root);
  };
  const bool said = wait_for([&] { return bar->isVisibleTo(&w); }, 300);
  check(said && label->text().contains("kpsewhich") && label->text().contains("and 1 more") && safe->isVisibleTo(&w) &&
          any->isVisibleTo(&w) && checked("programsNone"),
        std::format("refused by default, and said: {}", label->text().toStdString()));
  if (!said)
    return;
  check(!made(), "nothing ran");
  look_at(&w, "programs-bar");

  // The safe list: kpsewhich runs, mkdir (which Windows has too) is still refused, and said so.
  safe->click();
  check(wait_for([&] { return bar->isVisibleTo(&w) && label->text().contains("not on TeX's safe list"); }, 300) &&
          label->text().contains("mkdir") && !safe->isVisibleTo(&w) && checked("programsSafeList"),
        std::format("on the safe list: only what is off it is said: {}", label->text().toStdString()));
  check(!made(), "mkdir still refused");
  look_at(&w, "programs-bar-safe");
  check(level() == deck::engine::Programs::safe_list, "the deck's level is in the settings");

  // Any program: asked first; Cancel changes nothing.
  any->click();
  auto* question = w.findChild<QMessageBox*>("allowAnyQuestion");
  check(question != nullptr && question->isVisible() && question->text().contains("runs.tex"),
        "any program is asked about first");
  if (question == nullptr)
    return;
  question->findChild<QPushButton*>("allowAnyNo")->click();
  QTest::qWait(200);
  check(checked("programsSafeList") && !made(), "canceled: as it was");
  any->click();
  question = w.findChild<QMessageBox*>("allowAnyQuestion");
  check(question != nullptr, "asked again");
  if (question == nullptr)
    return;
  question->findChild<QPushButton*>("allowAnyYes")->click();
  check(wait_for([&] { return made(); }, 300) && checked("programsAny") && level() == deck::engine::Programs::any,
        "any program: mkdir ran");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300) && !bar->isVisibleTo(&w),
        "nothing more to allow: no bar");

  // Taken back in the menu: refused again.
  w.findChild<QAction*>("programsNone")->trigger();
  check(wait_for([&] { return bar->isVisibleTo(&w) && safe->isVisibleTo(&w); }, 300) && checked("programsNone"),
        "taken back: refused again");
  check(level() == deck::engine::Programs::none, "and gone from the settings");
}

/// A deck that loads fontspec and names no engine: built with XeLaTeX,
/// said to be a guess, and kept in the deck with a click.
void run_engine_guess()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "guess.tex";
  const std::string body = "\\documentclass{beamer}\n"
                           "\\usepackage{fontspec}\n"
                           "\\begin{document}\n"
                           "\\begin{frame}{Guessed}\n"
                           "  Built with XeLaTeX.\n"
                           "\\end{frame}\n"
                           "\\end{document}\n";
  {
    std::ofstream out{root, std::ios::binary};
    out << body;
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  const bool ready = wait_for([&] { return state(w).startsWith("Ready"); }, 300);
  check(ready, std::format("the fontspec deck builds: {}", state(w).toStdString()));
  if (!ready)
    return;
  auto* bar = w.findChild<QWidget*>("engineBar");
  auto* label = w.findChild<QLabel*>("engineLabel");
  check(bar != nullptr && bar->isVisibleTo(&w) && label->text().contains("XeLaTeX") &&
          label->text().contains("doesn't name a TeX engine") && label->text().contains("fontspec") &&
          w.findChild<QPushButton*>("keepEngine")->text() == "Always Use XeLaTeX",
        std::format("the guess is said: {}", label ? label->text().toStdString() : ""));
  if (bar == nullptr || !bar->isVisibleTo(&w))
    return;
  // Colored through its palette, so its buttons are the window's own.
  check(bar->styleSheet().isEmpty() && !bar->property("ground").toString().isEmpty(),
        "the bar colored without a style sheet");
  // Dismissed: out of the way, the deck as it was; said again for the
  // deck opened again.
  w.findChild<QPushButton*>("dismissEngine")->click();
  check(!bar->isVisibleTo(&w) && !w.isWindowModified() && deck::test::read_file(root) == body,
        "dismissed: the bar goes, nothing in the deck changes");
  w.open(QString::fromStdString(root.string()));
  // Its own reading, not the one before it: an edit to that would be refused.
  wait_for([&] { return state(w).startsWith("Opening"); }, 5);
  check(wait_for([&] { return state(w).startsWith("Ready") && bar->isVisibleTo(&w); }, 300),
        std::format("said again for the deck opened again ({})", state(w).toStdString()));
  if (!bar->isVisibleTo(&w))
    return;
  w.findChild<QPushButton*>("keepEngine")->click();
  check(!bar->isVisibleTo(&w), "kept: the bar goes");
  // The edit's own update comes before the build: the bar stays gone.
  QTest::qWait(1500);
  check(!bar->isVisibleTo(&w),
        std::format("and stays gone while the deck builds again ({}; {}; said: {})", label->text().toStdString(),
                    state(w).toStdString(), w.statusBar()->currentMessage().toStdString()));
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return deck::test::read_file(root).starts_with("% !TEX program = xelatex\n"); }, 30),
        "the deck now names its engine, at the top");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300) && !bar->isVisibleTo(&w),
        std::format("built again, from the deck's line: no guess to say ({}{}; {})",
                    bar->isVisibleTo(&w) ? "said: " : "", bar->isVisibleTo(&w) ? label->text().toStdString() : "",
                    state(w).toStdString()));

  // XeLaTeX already the engine in Settings: the same guess offers nothing.
  const fs::path other = s.dir / "deck" / "chosen.tex";
  check(deck::engine::write_file(other, body).has_value(), "a second fontspec deck");
  deck::engine::Settings xelatex;
  xelatex.compile.engine = "xelatex";
  check(deck::engine::save_settings(s.dir / "settings-xelatex", xelatex).has_value(), "settings naming XeLaTeX");
  deck::app::WindowOptions chosen_options = options;
  chosen_options.settings_folder = QString::fromStdString((s.dir / "settings-xelatex").string());
  deck::app::Window chosen{chosen_options};
  chosen.resize(1200, 900);
  chosen.show();
  chosen.open(QString::fromStdString(other.string()));
  check(wait_for([&] { return state(chosen).startsWith("Ready"); }, 300) &&
          !chosen.findChild<QWidget*>("engineBar")->isVisibleTo(&chosen),
        std::format("XeLaTeX in Settings: no bar for the same guess ({})", state(chosen).toStdString()));
}

/// A Japanese deck whose class is given the uplatex option: built with
/// upLaTeX, said to be a guess and an experiment, and kept with a click.
void run_uplatex_guess()
{
  if (!deck::engine::find_program("uplatex"))
  {
    std::println("uplatex: not installed, skipped");
    return;
  }
  // The font dvipdfmx puts in the PDF: TeX Live's small scheme has
  // uplatex without it, and the build stops at dvipdfmx.
  if (deck::engine::ToolSearch tools; !deck::engine::find_tex_file(tools, "HaranoAjiMincho-Regular.otf"))
  {
    std::println("uplatex: HaranoAjiMincho-Regular.otf not installed, skipped");
    return;
  }
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "talk.tex";
  check(deck::engine::write_file(root, "\\documentclass[uplatex,dvipdfmx]{beamer}\n\\begin{document}\n"
                                       "\\begin{frame}{T}\n  新しいスライド\n\\end{frame}\n\\end{document}\n")
          .has_value(),
        "uplatex: the deck is written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300),
        std::format("uplatex: the deck builds, through dvipdfmx ({})", state(w).toStdString()));
  auto* bar = w.findChild<QWidget*>("engineBar");
  auto* label = w.findChild<QLabel*>("engineLabel");
  auto* keep = w.findChild<QPushButton*>("keepEngine");
  check(bar != nullptr && bar->isVisibleTo(&w) && label->text().contains("upLaTeX") &&
          label->text().contains("experiment") && keep->text() == "Always Use upLaTeX",
        std::format("uplatex: the guess is said, an experiment: {}", label ? label->text().toStdString() : ""));
  if (bar == nullptr || !bar->isVisibleTo(&w))
    return;
  look_at(&w, "uplatex-guess");
  keep->click();
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "uplatex: built again");
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return deck::test::read_file(root).starts_with("% !TEX program = uplatex\n"); }, 30),
        "uplatex: the deck now names it, at the top");
}

/// A deck naming fonts the system can download asks once, then downloads
/// them before it opens; declined, it opens at once. A font still missing
/// after a download, or one a build stops on, is offered on the fonts bar.
/// The system's font calls are stood in for.
void run_fonts()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "talk.tex";
  std::ofstream{root, std::ios::binary}
    << "\\documentclass{beamer}\n\\usepackage{fontspec}\n\\setmainfont{Installed Serif}\n"
       "\\setsansfont{Offered Sans}\n\\newfontfamily\\other{Offered Mono}\n"
       "\\begin{document}\n\\begin{frame}{A}x\\end{frame}\n\\end{document}\n";
  const fs::path plain = s.dir / "deck" / "plain.tex";
  std::ofstream{plain, std::ios::binary}
    << "\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{B}y\\end{frame}\n\\end{document}\n";
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  // The fonts the stand-in system says are installed. The session's thread
  // asks too, before each build.
  struct Here
  {
    std::mutex lock;
    std::set<std::string> names;
    void set(std::set<std::string> n)
    {
      const std::scoped_lock held{lock};
      names = std::move(n);
    }
    void add(const std::string& n)
    {
      const std::scoped_lock held{lock};
      names.insert(n);
    }
    bool has(const std::string& n)
    {
      const std::scoped_lock held{lock};
      return names.contains(n);
    }
  };
  Here here;
  options.font_downloadable = [&](const std::string& name) { return name.starts_with("Offered") && !here.has(name); };
  QStringList asked;
  bool answer = true;
  int asks = 0;
  options.confirm_fonts = [&](const QStringList& fonts) {
    ++asks;
    asked = fonts;
    return answer;
  };
  std::vector<std::string> downloaded;
  std::function<void(std::string)> finish;
  options.download_fonts = [&](const std::vector<std::string>& names, std::function<void(double)> progress,
                               std::function<void(std::string)> done) {
    downloaded = names;
    progress(0.5);
    finish = std::move(done);
  };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  check(asks == 1 && asked == QStringList{"Offered Sans", "Offered Mono"},
        std::format("asked once, for the fonts not installed: {}", asked.join(", ").toStdString()));
  check(downloaded == std::vector<std::string>{"Offered Sans", "Offered Mono"}, "both downloaded together");
  check(wait_for([&] { return w.statusBar()->currentMessage().contains("50%"); }, 10),
        std::format("its progress said: {}", w.statusBar()->currentMessage().toStdString()));
  check(w.windowFilePath().isEmpty(), "the deck not opened while they download");
  look_at(&w, "fonts-downloading");
  // Done, on the system's thread: then the deck opens.
  here.set({"Offered Sans", "Offered Mono"});
  std::thread{[&] { finish(""); }}.join();
  check(wait_for([&] { return w.windowFilePath() == QString::fromStdString(root.string()); }, 10),
        "opened once they are downloaded");
  check(w.statusBar()->currentMessage().contains("downloaded"),
        std::format("and said so: {}", w.statusBar()->currentMessage().toStdString()));

  // No: opened at once, nothing downloaded.
  here.set({});
  downloaded.clear();
  answer = false;
  w.open(QString::fromStdString(plain.string()));
  w.open(QString::fromStdString(root.string()));
  check(asks == 2 && downloaded.empty() && w.windowFilePath() == QString::fromStdString(root.string()),
        "no: opened without downloading");
  // A deck naming no fonts: opened without asking.
  w.open(QString::fromStdString(plain.string()));
  check(asks == 2 && w.windowFilePath() == QString::fromStdString(plain.string()), "no fonts named: not asked");

  // A download that fails says why, and the deck opens all the same; one
  // asked for meanwhile wins.
  answer = true;
  w.open(QString::fromStdString(root.string()));
  w.open(QString::fromStdString(plain.string()));
  std::thread{[&] { finish("no network"); }}.join();
  QTest::qWait(200);
  check(w.windowFilePath() == QString::fromStdString(plain.string()),
        "a deck asked for while the fonts downloaded is not replaced by the first");
  check(w.statusBar()->currentMessage().contains("no network"),
        std::format("a failed download says why: {}", w.statusBar()->currentMessage().toStdString()));
  auto* bar = w.findChild<QWidget*>("fontsBar");
  auto* said = w.findChild<QLabel*>("fontsLabel");
  auto* again = w.findChild<QPushButton*>("fontsFix1");
  [[maybe_unused]] auto* font_book = w.findChild<QPushButton*>("fontsFix2");
  auto* fandol = w.findChild<QPushButton*>("fontsFix3");
  auto* without = w.findChild<QPushButton*>("fontsFix4");
  check(!bar->isVisibleTo(&w), "the first deck's failed fonts not said of the deck opened since");

  // Done, the system says, and a font not here: on the bar, with what to
  // do, until it is. A deck with ctex is offered TeX Live's own fonts too.
  const fs::path chinese = s.dir / "deck" / "chinese.tex";
  std::ofstream{chinese, std::ios::binary}
    << "\\documentclass{beamer}\n\\usepackage{ctex}\n\\setsansfont{Offered Sans}\n"
       "\\begin{document}\n\\begin{frame}{C}z\\end{frame}\n\\end{document}\n";
  downloaded.clear();
  w.open(QString::fromStdString(chinese.string()));
  check(downloaded == std::vector<std::string>{"Offered Sans"}, "the ctex deck's font asked for");
  std::thread{[&] { finish(""); }}.join();
  check(wait_for([&] { return bar->isVisibleTo(&w) && said->text().contains("Offered Sans"); }, 10),
        std::format("done, but not here: said on the fonts bar ({})", said->text().toStdString()));
  check(again->isVisibleTo(&w) && again->text().contains("Try"), "Try Again offered");
#if defined(__APPLE__)
  check(font_book->isVisibleTo(&w) && font_book->text().contains("Font Book"), "Font Book offered");
#endif
  // Its build waits on the font, rather than TeX on macOS's offer of it.
  check(wait_for([&] { return state(w).startsWith("Waiting"); }, 300),
        std::format("the build waits on the font ({})", state(w).toStdString()));
  check(fandol->isVisibleTo(&w) && fandol->text().contains("TeX Live"), "for ctex, TeX Live's Chinese fonts");
  check(without->isVisibleTo(&w) && without->text().contains("Without"), "building without it offered");
  look_at(&w, "fonts-not-downloaded");
  check(bar->isVisibleTo(&w) && said->text().contains("didn't download"), "still said while the build waits");
  downloaded.clear();
  again->click();
  check(downloaded == std::vector<std::string>{"Offered Sans"}, "tried again");
  check(!bar->isVisibleTo(&w), "the bar gone while it downloads");
  here.add("Offered Sans");
  std::thread{[&] { finish(""); }}.join();
  check(wait_for([&] { return w.statusBar()->currentMessage().contains("downloaded"); }, 10) &&
          (!bar->isVisibleTo(&w) || !said->text().contains("didn't download")),
        std::format("here now: said so, and the bar gone ({})", w.statusBar()->currentMessage().toStdString()));

  // Once the deck no longer names the font, the bar stops offering it, even
  // though the build still fails for another reason.
  const fs::path other = s.dir / "deck" / "other.tex";
  std::ofstream{other, std::ios::binary}
    << "\\documentclass{beamer}\n\\usepackage{fontspec}\n\\setsansfont{Offered Other}\n"
       "\\begin{document}\n\\begin{frame}{O}\\undefinedthing\\end{frame}\n\\end{document}\n";
  downloaded.clear();
  w.open(QString::fromStdString(other.string()));
  check(downloaded == std::vector<std::string>{"Offered Other"},
        std::format("the other deck's font asked for ({})", downloaded.empty() ? "none" : downloaded.front()));
  std::thread{[&] { finish(""); }}.join();
  // Not here: its build waits on it, and it is said.
  check(
    wait_for(
      [&] {
        return w.findChild<QTreeWidget*>("frames")->topLevelItemCount() == 1 && state(w).startsWith("Waiting") &&
               bar->isVisibleTo(&w) && said->text().contains("Offered Other");
      },
      300),
    std::format("the other deck waits on its font, said ({}; {})", said->text().toStdString(), state(w).toStdString()));
  edit_on_disk(other, "\\setsansfont{Offered Other}\n", "");
  check(
    wait_for(
      [&] { return state(w).contains("failed") && (!bar->isVisibleTo(&w) || !said->text().contains("Offered Other")); },
      300),
    std::format("the font no longer named, the deck failing otherwise: no longer said ({}; {})",
                said->text().toStdString(), state(w).toStdString()));

  // A font named after the deck opened: its build waits and the bar offers
  // it. Asked to build without it, the build no longer waits on it.
  w.open(QString::fromStdString(plain.string()));
  check(wait_for([&] { return state(w).startsWith("Ready") || state(w).contains("failed"); }, 300),
        std::format("a deck naming no fonts built ({})", state(w).toStdString()));
  downloaded.clear();
  edit_on_disk(plain, "\\begin{document}", "\\usepackage{fontspec}\n\\setsansfont{Offered Late}\n\\begin{document}");
  check(
    wait_for(
      [&] { return state(w).startsWith("Waiting") && bar->isVisibleTo(&w) && said->text().contains("Offered Late"); },
      300),
    std::format("a font named later: the build waits, saying so ({}; {})", said->text().toStdString(),
                state(w).toStdString()));
  check(again->isVisibleTo(&w) && again->text() == "Download" && without->isVisibleTo(&w),
        "Download and Build Without Them offered");
  look_at(&w, "fonts-held");
  check(downloaded.empty(), "nothing downloaded unasked");
  without->click();
  check(wait_for([&] { return !state(w).startsWith("Waiting") && !state(w).startsWith("Building"); }, 300),
        std::format("built without it ({})", state(w).toStdString()));
  // The build stops on the missing font and the bar offers it, as after any
  // build, but nothing waits on it any more.
  check(!without->isVisibleTo(&w), "not held again once built without");
}

/// A build that stops on a font the system can download: the fonts bar
/// offers it, and downloading it builds the deck again. Needs XeLaTeX and
/// fontspec; the system's font calls are stood in for.
void run_fonts_build()
{
  deck::engine::ToolSearch tools;
  if (!deck::engine::find_program("xelatex") || !deck::engine::find_tex_file(tools, "fontspec.sty"))
  {
    std::println("fonts, from the build: XeLaTeX or fontspec not installed, skipped");
    return;
  }
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "talk.tex";
  std::ofstream{root, std::ios::binary}
    << "% !TEX program = xelatex\n\\documentclass{beamer}\n\\usepackage{fontspec}\n"
       "\\setsansfont{Offered Serif}\n\\begin{document}\n\\begin{frame}{A}x\\end{frame}\n\\end{document}\n";
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  // Asked from the session's thread too, before each build.
  std::atomic<bool> here{false};
  options.font_downloadable = [&](const std::string& name) { return name == "Offered Serif" && !here; };
  // Not now, when the deck opens: the build finds it missing.
  options.confirm_fonts = [](const QStringList&) { return false; };
  std::vector<std::string> downloaded;
  std::function<void(std::string)> finish;
  options.download_fonts = [&](const std::vector<std::string>& names, std::function<void(double)>,
                               std::function<void(std::string)> done) {
    downloaded = names;
    finish = std::move(done);
  };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* bar = w.findChild<QWidget*>("fontsBar");
  auto* said = w.findChild<QLabel*>("fontsLabel");
  auto* download = w.findChild<QPushButton*>("fontsFix1");
  check(wait_for([&] { return bar->isVisibleTo(&w); }, 300) && said->text().contains("Offered Serif"),
        std::format("fonts, from the build: offered ({}; {})", said->text().toStdString(), state(w).toStdString()));
  check(download->text().contains("Offered Serif"), "fonts, from the build: a button to download it");
  look_at(&w, "fonts-from-build");
  download->click();
  check(downloaded == std::vector<std::string>{"Offered Serif"}, "fonts, from the build: asked for");
  here = true;
  std::thread{[&] { finish(""); }}.join();
  check(wait_for([&] { return w.statusBar()->currentMessage().contains("downloaded"); }, 10),
        std::format("fonts, from the build: said downloaded ({})", w.statusBar()->currentMessage().toStdString()));
  check(wait_for([&] { return !bar->isVisibleTo(&w); }, 300),
        "fonts, from the build: the deck built again, and the bar gone");
}

/// Opening what a person picks: a frame's file opens its deck, a folder
/// the deck in it, and Open Recent names decks by their titles.
void run_opening()
{
  const Scratch s;
  const fs::path deck_dir = s.dir / "quarterly";
  fs::create_directories(deck_dir / "frames");
  const fs::path root = deck_dir / "main.tex";
  {
    std::ofstream{root, std::ios::binary} << "\\documentclass{beamer}\n\\title{Quarterly Review}\n\\begin{document}\n"
                                             "\\input{frames/01-intro}\n\\input{frames/02-results}\n\\end{document}\n";
    std::ofstream{deck_dir / "frames" / "01-intro.tex", std::ios::binary}
      << "\\begin{frame}{Intro}\n  Hello\n\\end{frame}\n";
    std::ofstream{deck_dir / "frames" / "02-results.tex", std::ios::binary}
      << "\\begin{frame}{Results}\n  Numbers\n\\end{frame}\n";
  }
  fs::create_directories(s.dir / "empty");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  QStringList offered;
  options.choose_root = [&](const QStringList& choices) {
    offered = choices;
    return choices.isEmpty() ? QString{} : choices.back();
  };
  QString folder_chosen;
  options.choose_deck_folder = [&] { return folder_chosen; };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  auto* slide = w.findChild<QWidget*>("slide");

  // A frame's file: its deck opened, and that frame shown.
  w.open(QString::fromStdString((deck_dir / "frames" / "02-results.tex").string()));
  check(w.statusBar()->currentMessage().contains("part of a deck"),
        std::format("says it opened the deck: {}", w.statusBar()->currentMessage().toStdString()));
  check(fs::path{w.windowFilePath().toStdString()}.filename() == "main.tex",
        std::format("the deck's root is open: {}", w.windowFilePath().toStdString()));
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), std::format("built: {}", state(w).toStdString()));
  check(wait_for([&] { return slide->property("page").toInt() == 2; }, 30),
        std::format("the file's frame shown: page {}", slide->property("page").toInt()));
  check(slide->property("selection").toString() == "frame",
        std::format("and selected: {}", slide->property("selection").toString().toStdString()));

  // Open Recent: the deck by its title and folder, not "main.tex"; the
  // title read off the window's thread, so a moment after.
  auto* recent = w.findChild<QMenu*>("recent");
  const auto titled = [&] {
    return recent != nullptr && !recent->actions().isEmpty() &&
           recent->actions().front()->text() == QString::fromUtf8("Quarterly Review \u2014 quarterly");
  };
  check(wait_for(titled, 10),
        std::format("Open Recent names it: '{}'",
                    recent && !recent->actions().isEmpty() ? recent->actions().front()->text().toStdString() : ""));

  // File ▸ Open Folder opens the deck in the folder. With two decks the
  // person chooses, and canceling opens nothing.
  std::ofstream{deck_dir / "handout.tex", std::ios::binary}
    << "\\documentclass{beamer}\n\\title{Handout}\n\\begin{document}\n\\input{frames/01-intro}\n\\end{document}\n";
  auto* open_folder = w.findChild<QAction*>("openFolder");
  check(open_folder != nullptr, "File ▸ Open Folder exists");
  if (open_folder == nullptr)
    return;
  open_folder->trigger();
  check(offered.isEmpty(), std::format("canceled, nothing offered: {}", offered.size()));
  folder_chosen = QString::fromStdString(deck_dir.string());
  open_folder->trigger();
  check(offered.size() == 2, std::format("two decks in the folder, offered: {}", offered.size()));
  check(fs::path{w.windowFilePath().toStdString()}.filename() == "main.tex",
        std::format("the one chosen opened: {}", w.windowFilePath().toStdString()));
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "built");
  // A folder with no deck: said, and nothing else opened.
  w.open(QString::fromStdString((s.dir / "empty").string()));
  check(w.statusBar()->currentMessage().startsWith("No deck in"),
        std::format("an empty folder: {}", w.statusBar()->currentMessage().toStdString()));
  check(fs::path{w.windowFilePath().toStdString()}.filename() == "main.tex", "the deck stays open");
}

/// A deck whose files are slow to read, like a cloud drive's still
/// downloading. The window keeps working and says what it waits for; a deck
/// asked for meanwhile wins, and closing the window while it waits is clean.
void run_slow_open()
{
  const Scratch s;
  auto deck = [&](const char* name) {
    const fs::path root = s.dir / name / "talk.tex";
    fs::create_directories(root.parent_path());
    std::ofstream{root, std::ios::binary} << "\\documentclass{beamer}\n\\begin{document}\n"
                                             "\\begin{frame}{One}\n  Hello\n\\end{frame}\n\\end{document}\n";
    return root;
  };
  const fs::path slow = deck("slow");
  const fs::path quick = deck("quick");
  // Shared with the reading thread, which may outlive this function.
  struct Gate
  {
    std::mutex m;
    std::condition_variable cv;
    bool open{false};
    int stalled{0};
  };
  auto gate = std::make_shared<Gate>();
  auto release = [gate] {
    const std::scoped_lock lock{gate->m};
    gate->open = true;
    gate->cv.notify_all();
  };
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  // The first reading stalls until released; any after it does not.
  options.before_finding = [gate] {
    std::unique_lock lock{gate->m};
    if (gate->stalled++ == 0)
      gate->cv.wait(lock, [&] { return gate->open; });
  };
  auto w = std::make_unique<deck::app::Window>(options);
  w->show();
  w->open(QString::fromStdString(slow.string()));
  check(w->statusBar()->currentMessage().startsWith("Waiting for talk.tex"),
        std::format("says what it waits for: {}", w->statusBar()->currentMessage().toStdString()));
  bool ticked = false;
  QTimer::singleShot(50, w.get(), [&] { ticked = true; });
  check(wait_for([&] { return ticked; }, 5), "the window keeps working meanwhile");
  release();
  check(wait_for([&] { return fs::path{w->windowFilePath().toStdString()} == slow; }, 30),
        std::format("then opens it: {}", w->windowFilePath().toStdString()));
  check(wait_for([&] { return state(*w).startsWith("Ready"); }, 300),
        std::format("built: {}", state(*w).toStdString()));

  // Another deck asked for while the first waits: the other opens, and
  // the first, read at last, is not opened over it.
  {
    const std::scoped_lock lock{gate->m};
    gate->open = false;
    gate->stalled = 0;
  }
  w->open(QString::fromStdString(slow.string()));
  w->open(QString::fromStdString(quick.string()));
  check(fs::path{w->windowFilePath().toStdString()} == quick, "the deck asked for since opens");
  release();
  QTest::qWait(300);
  check(fs::path{w->windowFilePath().toStdString()} == quick,
        std::format("and stays: {}", w->windowFilePath().toStdString()));

  // Closed while it waits: the window goes, the reading ends after it.
  {
    const std::scoped_lock lock{gate->m};
    gate->open = false;
    gate->stalled = 0;
  }
  w->open(QString::fromStdString(slow.string()));
  w.reset();
  release();
  QTest::qWait(300);
  check(true, "a window closed while it waited went cleanly");
}

/// Install the beambu Command, on macOS, makes the link in the folder given,
/// replaces a stale one of ours and leaves anything else alone. A copy with
/// no beambu beside it says so. Other systems have no such item.
void run_command_tool()
{
  const Scratch s;
  const fs::path program = s.dir / "Beamer Builder.app" / "Contents" / "MacOS" / "beambu";
  fs::create_directories(program.parent_path());
  std::ofstream{program, std::ios::binary} << "#!/bin/sh\n";
  fs::create_directories(s.dir / "bin");
  const fs::path link = s.dir / "bin" / "beambu";
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  options.beambu_program = QString::fromStdString(program.string());
  options.command_folder = QString::fromStdString((s.dir / "bin").string());
  deck::app::Window w{options};
  w.show();
  auto* install = w.findChild<QAction*>("installCommand");
#if !defined(__APPLE__)
  check(install == nullptr, "no Install the beambu Command outside macOS");
#else
  check(install != nullptr, "Install the beambu Command exists");
  if (install == nullptr)
    return;
  const auto said = [&] { return w.statusBar()->currentMessage().toStdString(); };
  install->trigger();
  check(fs::is_symlink(link) && fs::read_symlink(link) == program, std::format("the link made: {}", said()));
  check(said().starts_with("Installed"), std::format("and said: {}", said()));
  install->trigger();
  check(said().starts_with("beambu is installed already"), std::format("a second time: {}", said()));
  // A link of ours to a copy of the app since moved: replaced.
  fs::remove(link);
  fs::create_symlink(s.dir / "gone" / "Beamer Builder.app" / "Contents" / "MacOS" / "beambu", link);
  install->trigger();
  check(fs::is_symlink(link) && fs::read_symlink(link) == program, std::format("a stale link replaced: {}", said()));
  // Anything else: left as it is.
  fs::remove(link);
  std::ofstream{link, std::ios::binary} << "someone else's\n";
  install->trigger();
  check(!fs::is_symlink(link) && said().find("left as it is") != std::string::npos,
        std::format("another file kept: {}", said()));
  // A copy with no beambu beside it.
  options.beambu_program = QString::fromStdString((s.dir / "none" / "beambu").string());
  deck::app::Window bare{options};
  auto* bare_install = bare.findChild<QAction*>("installCommand");
  check(bare_install != nullptr, "the item in a second window");
  if (bare_install == nullptr)
    return;
  bare_install->trigger();
  check(bare.statusBar()->currentMessage().startsWith("This copy of the app has no beambu"),
        std::format("no beambu: {}", bare.statusBar()->currentMessage().toStdString()));
#endif
}

/// A deck with its own look for the slide's editor: dark, in typewriter
/// type, with one centered paragraph. Returns its root file.
fs::path editor_look_deck(const fs::path& dir)
{
  fs::create_directories(dir / "deck");
  const fs::path root = dir / "deck" / "look.tex";
  std::ofstream out{root, std::ios::binary};
  out << "\\documentclass{beamer}\n"
         "\\setbeamercolor{background canvas}{bg=black!85}\n"
         "\\setbeamercolor{normal text}{fg=green!80!black}\n"
         "\\renewcommand{\\familydefault}{\\ttdefault}\n"
         "\\begin{document}\n"
         "\\begin{frame}{Look}\n"
         "  Plain words at the left.\n"
         "\n"
         "  \\begin{center}\n"
         "    Centred words\n"
         "  \\end{center}\n"
         "\\end{frame}\n"
         "\\end{document}\n";
  return root;
}

/// Centered words, double-clicked at `at` on `slide`, edited centered, in
/// a box about the page's middle.
void check_centred_edit(QWidget& w, QWidget* slide, QTextEdit* editor, QPoint at)
{
  QTest::mouseDClick(slide, Qt::LeftButton, {}, at);
  check(editor->isVisible() && editor->toPlainText().startsWith("Centred"),
        std::format("the centered words edited: '{}'", editor->toPlainText().toStdString()));
  check(editor->document()->begin().blockFormat().alignment().testFlag(Qt::AlignHCenter), "centered, as drawn");
  const QRect box = editor->geometry();
  check(std::abs(box.center().x() - slide->width() / 2) < slide->width() / 20,
        std::format("in a box about the page's middle ({} of {})", box.center().x(), slide->width()));
  look_at(&w, "editor-look-centred");
  QTest::keyClick(editor, Qt::Key_Escape);
}

/// The slide's editor takes the slide's look: the font TeX used, here Latin
/// Modern Mono, the slide's colors, and centered text kept centered.
void run_editor_look()
{
  const Scratch s;
  const fs::path root = editor_look_deck(s.dir);
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* slide = w.findChild<QWidget*>("slide");
  auto* editor = w.findChild<QTextEdit*>("inPlace");
  check(
    wait_for([&] { return state(w).startsWith("Ready") && !slide->property("words").toStringList().isEmpty(); }, 300),
    std::format("the look deck builds: {}", state(w).toStdString()));
  if (editor == nullptr)
    return;
  auto at = [&](const QString& name) -> std::optional<QPoint> {
    const double scale = slide->property("pageScale").toDouble();
    for (const QString& line : slide->property("words").toStringList())
      if (const QStringList parts = line.split(' '); parts.size() == 3 && parts[0] == name)
        return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + parts[1].toDouble() * scale),
                      static_cast<int>(slide->property("pageOriginY").toDouble() + parts[2].toDouble() * scale)};
    return std::nullopt;
  };
  const auto plain = at("Plain");
  const auto centred = at("Centred");
  check(plain && centred, "its words are drawn");
  if (!plain || !centred)
    return;
  QTest::mouseDClick(slide, Qt::LeftButton, {}, *plain);
  check(editor->isVisible() && editor->toPlainText().startsWith("Plain"),
        std::format("a double-click edits the words: '{}'", editor->toPlainText().toStdString()));
  const QString family = QFontInfo{editor->font()}.family();
  check(family.contains("Mono"), std::format("in the slide's typewriter type: {}", family.toStdString()));
  const QColor ground{editor->property("ground").toString()};
  const QColor ink{editor->property("ink").toString()};
  check(ground.lightness() < 80 && ink.green() > ink.red() + 40,
        std::format("on the slide's dark ground ({}), its text green ({})", ground.name().toStdString(),
                    ink.name().toStdString()));
  check(editor->document()->begin().blockFormat().alignment().testFlag(Qt::AlignLeft), "left words edited left");
  look_at(&w, "editor-look-plain");
  QTest::keyClick(editor, Qt::Key_Escape);
  check_centred_edit(w, slide, editor, *centred);
}

/// Closes a window on `root` while the widget `focus` finds has the focus
/// and an edit under way. Its hooks run as Qt takes it down, and ASan stops
/// the run if one reaches what is gone; blocking signals does not stop them.
void close_with_focus(const fs::path& dir, const fs::path& root, std::string_view target,
                      const std::function<QWidget*(deck::app::Window&)>& focus)
{
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((dir / "builds").string());
  options.settings_folder = QString::fromStdString((dir / "settings").string());
  auto w = std::make_unique<deck::app::Window>(options);
  w->resize(1200, 900);
  w->show();
  w->open(QString::fromStdString(root.string()));
  check(wait_for([&] { return state(*w).startsWith("Ready"); }, 300),
        std::format("{}: the deck builds ({})", target, state(*w).toStdString()));
  // Its frame shown in the pane and the sidebar, as when it is worked on.
  if (auto* frames = w->findChild<QTreeWidget*>("frames"); frames != nullptr && frames->topLevelItemCount() > 0)
    frames->setCurrentItem(frames->topLevelItem(0));
  QWidget* field = focus(*w);
  check(field != nullptr && field->isVisible(), std::format("{}: found, and shown", target));
  if (field != nullptr)
  {
    field->setFocus(Qt::OtherFocusReason);
    QTest::keyClicks(field, "x");
  }
  w.reset();
  check(true, std::format("{}: the window closed with focus there", target));
}

/// The window closed with focus in each of the places an edit is typed.
void run_teardown()
{
  const Scratch s;
  const fs::path root = editor_look_deck(s.dir);
  auto named = [](const char* name) { return [name](deck::app::Window& w) { return w.findChild<QWidget*>(name); }; };
  close_with_focus(s.dir, root, "the source pane", named("source"));
  close_with_focus(s.dir, root, "the frames list", named("frames"));
  close_with_focus(s.dir, root, "the sidebar's title", named("format:frame.title:frametitle"));
  close_with_focus(s.dir, root, "the pane's title field", [](deck::app::Window& w) -> QWidget* {
    auto* row = w.findChild<QWidget*>("frameHeadRow");
    const auto fields = row != nullptr ? row->findChildren<QLineEdit*>() : QList<QLineEdit*>{};
    return fields.isEmpty() ? nullptr : fields.front();
  });
  close_with_focus(s.dir, root, "the find field", [](deck::app::Window& w) -> QWidget* {
    w.findChild<QAction*>("find")->trigger();
    return w.findChild<QWidget*>("findField");
  });
  close_with_focus(s.dir, root, "the slide's editor", [](deck::app::Window& w) -> QWidget* {
    auto* slide = w.findChild<QWidget*>("slide");
    // The slide's words come a moment after the build: with none there is
    // nothing to double-click, and no editor.
    check(wait_for([&] { return !slide->property("words").toStringList().isEmpty(); }, 60),
          "the slide's editor: the slide's words are drawn");
    const double scale = slide->property("pageScale").toDouble();
    for (const QString& line : slide->property("words").toStringList())
      if (const QStringList parts = line.split(' '); parts.size() == 3 && parts[0] == "Plain")
        QTest::mouseDClick(
          slide, Qt::LeftButton, {},
          QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + parts[1].toDouble() * scale),
                 static_cast<int>(slide->property("pageOriginY").toDouble() + parts[2].toDouble() * scale)});
    return w.findChild<QWidget*>("inPlace");
  });
}

/// Blocks on the slide: a `\frame{…}` frame, which SyncTeX puts all on its
/// closing brace; a block's title edited in place; and an item's outline,
/// which must not cover the next block's title or cut its line.
void run_blocks()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "blocks.tex";
  {
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass{beamer}\n"
           "\\usetheme{Madrid}\n"
           "\\usepackage{listings}\n"
           "\\newtheorem{thm}{Theorem}\n"
           "\\begin{document}\n"
           "\\frame{\n"
           "  \\frametitle{Conclusions}\n"
           "  \\begin{block}{Helpful hints}\n"
           "    An environment inside the block\n"
           "    \\begin{itemize}\n"
           "    \\item Apples\n"
           "    \\item Pears\n"
           "    \\item Conclusions drawn\n"
           "    \\end{itemize}\n"
           "  \\end{block}\n"
           "}\n"
           "\\begin{frame}\n"
           "  \\frametitle{Second}\n"
           "  \\begin{alertblock}{Help!}\n"
           "    text here\n"
           "    \\begin{itemize}\n"
           "    \\item point one\n"
           "    \\end{itemize}\n"
           "  \\end{alertblock}\n"
           "\n"
           "  \\begin{example}\n"
           "    \\begin{itemize}\n"
           "    \\item three\n"
           "    \\end{itemize}\n"
           "  \\end{example}\n"
           "\\end{frame}\n"
           "\\frame{\n"
           "  \\frametitle{Third}\n"
           "  \\begin{enumerate}\n"
           "  \\item 1\n"
           "  \\item 2\n"
           "  \\end{enumerate}\n"
           "}\n"
           "\\begin{frame}{Fourth}\n"
           "  \\begin{theorem}[Mass--energy equivalence]\n"
           "    $E = mc^2$\n"
           "  \\end{theorem}\n"
           "  \\begin{block}{Noted\\footnote{Footed words}}\n"
           "    Body\n"
           "  \\end{block}\n"
           "\\end{frame}\n"
           "\\begin{frame}{Fifth}\n"
           "  $V = \\frac{4}{3}\\pi r^3$\n"
           "\n"
           "  \\begin{equation}\n"
           "    V = \\frac{4}{3}\\pi r^3\n"
           "  \\end{equation}\n"
           "\\end{frame}\n"
           "\\begin{frame}[fragile]{Sixth}\n"
           "\\begin{lstlisting}\n"
           "alpha = 1\n"
           "  beta = 2\n"
           "\\end{lstlisting}\n"
           "\\end{frame}\n"
           "\\begin{frame}[fragile]{Seventh}\n"
           "\\begin{thm}[Pythagoras]\n"
           "  Squares add up.\n"
           "\\end{thm}\n"
           "\\begin{verbatim}    zeta = 9\\end{verbatim}\n"
           "\\end{frame}\n"
           "\\begin{frame}{Eighth}\n"
           "  \\begin{multline}\n"
           "    A = \\frac{\\partial^{2} u}{\\partial x^{2}} + \\frac{\\partial^{2} u}{\\partial y^{2}} + "
           "\\frac{\\partial^{2} u}{\\partial z^{2}} + \\frac{\\partial^{2} u}{\\partial t^{2}} \\\\\n"
           "    + \\left(u^{2} + v^{2}\\right) \\\\\n"
           "    = 1\n"
           "  \\end{multline}\n"
           "\\end{frame}\n"
           "\\begin{frame}[fragile]{Ninth}\n"
           "  \\begin{minipage}{0.5\\linewidth}\n"
           "\\begin{lstlisting}\n"
           "x = 1\n"
           "\\end{lstlisting}\n"
           "  \\end{minipage}\n"
           "  \\begin{minipage}{0.3\\linewidth}\n"
           "    \\begin{itemize}\n"
           "      \\item Kiwi\n"
           "      \\item Mango\n"
           "    \\end{itemize}\n"
           "  \\end{minipage}\n"
           "\\end{frame}\n"
           "\\end{document}\n";
  }
  // A dark source pane: the box an equation is edited in takes its colors
  // (below), and its text must not be left black on it.
  deck::engine::Settings dark;
  dark.appearance.mode = "dark";
  dark.appearance.theme = "solarized";
  check(deck::engine::save_settings(s.dir / "settings", dark).has_value(), "blocks: settings written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* slide = w.findChild<QWidget*>("slide");
  check(
    wait_for([&] { return state(w).startsWith("Ready") && !slide->property("words").toStringList().isEmpty(); }, 300),
    std::format("the blocks deck builds: {}", state(w).toStdString()));
  auto word = [&](const QString& name) -> std::optional<QPointF> {
    for (const QString& line : slide->property("words").toStringList())
    {
      const QStringList parts = line.split(' ');
      if (parts.size() == 3 && parts[0] == name)
        return QPointF{parts[1].toDouble(), parts[2].toDouble()};
    }
    return std::nullopt;
  };
  auto pixel = [&](QPointF p) {
    const double scale = slide->property("pageScale").toDouble();
    return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + p.x() * scale),
                  static_cast<int>(slide->property("pageOriginY").toDouble() + p.y() * scale)};
  };
  auto selected = [&] { return slide->property("selection").toString().toStdString(); };
  auto* editor = w.findChild<QTextEdit*>("inPlace");
  if (editor == nullptr)
    return;

  // In a \frame{…} frame, a click selects the block whose words it lands on,
  // and a double-click edits it. A title's word inside an item is not the
  // title.
  check(slide->property("titles").toInt() == 1,
        std::format("the title found once, not in an item too: {}", slide->property("titles").toInt()));
  const auto environment = word("environment");
  const auto apples = word("Apples");
  check(environment && apples, "the \\frame{…} frame's words are drawn");
  if (!environment || !apples)
    return;
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*apples));
  check(selected() == "block 1.2.1", std::format("a click on an item selects it: {}", selected()));
  check(slide->property("selectionBoxes").toInt() >= 1, "and outlines it");
  QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*environment));
  check(editor->isVisible() && editor->toPlainText() == "An environment inside the block",
        std::format("a double-click edits its paragraph: '{}' ({})", editor->toPlainText().toStdString(), selected()));
  QTest::keyClick(editor, Qt::Key_Escape);

  // The block's title, drawn by the theme: edited in place.
  const auto helpful = word("Helpful");
  if (!helpful)
    return;
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*helpful));
  check(selected() == "block 1", std::format("a click on a block's title selects the block: {}", selected()));
  QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*helpful));
  check(editor->isVisible() && editor->toPlainText() == "Helpful hints",
        std::format("a double-click on it edits the title: '{}' ({})", editor->toPlainText().toStdString(),
                    w.statusBar()->currentMessage().toStdString()));
  look_at(&w, "block-title-on-slide");
  editor->selectAll();
  QTest::keyClicks(editor, "Good hints");
  QTest::keyClick(editor, Qt::Key_Return);
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return deck::test::read_file(root).contains("\\begin{block}{Good hints}\n"); }, 30),
        "written as the block's title");
  check(wait_for([&] { return state(w).startsWith("Ready") && word("Good").has_value(); }, 300), "and built");

  // The second frame: an alertblock's title, and an item's outline.
  w.show_page(2);
  check(wait_for([&] { return slide->property("page").toInt() == 2 && word("Help!").has_value(); }, 30),
        "the second slide");
  const auto help = word("Help!");
  const auto point = word("point");
  const auto example = word("Example");
  check(help && point && example, "its words are drawn");
  if (!help || !point || !example)
    return;
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*help));
  QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*help));
  check(editor->isVisible() && editor->toPlainText() == "Help!",
        std::format("an alertblock's title edits: '{}' ({})", editor->toPlainText().toStdString(),
                    w.statusBar()->currentMessage().toStdString()));
  QTest::keyClick(editor, Qt::Key_Escape);
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*point));
  check(selected() == "block 1.2.1", std::format("the item selected: {}", selected()));
  const double top = slide->property("selectionTop").toDouble();
  const double bottom = slide->property("selectionBottom").toDouble();
  check(
    bottom < example->y() - 3,
    std::format("its outline stops before the next block's title: {:.1f}, Example at {:.1f}", bottom, example->y()));
  check(top < point->y() - 3 && bottom > point->y() + 3,
        std::format("and goes round its line, not through it: {:.1f} to {:.1f}, the line at {:.1f}", top, bottom,
                    point->y()));
  // As tall as another item's outline; a descender ("p")
  // makes its words a little taller.
  const double point_height = bottom - top;
  const auto three = word("three");
  if (!three)
    return;
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*three));
  const double three_height =
    slide->property("selectionBottom").toDouble() - slide->property("selectionTop").toDouble();
  check(selected() == "block 2.1.1" && point_height < three_height * 1.5,
        std::format("an item's outline as tall as another's: {:.1f} to {:.1f}, and {:.1f} to {:.1f} ({})", top, bottom,
                    slide->property("selectionTop").toDouble(), slide->property("selectionBottom").toDouble(),
                    selected()));
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*help));
  check(slide->property("selectionBottom").toDouble() < example->y() - 3,
        std::format("nor the alertblock's: {:.1f}", slide->property("selectionBottom").toDouble()));
  look_at(&w, "block-outline");
  // A click on the next block's title bar, which SyncTeX gives to the line
  // above it, selects that block.
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*example));
  check(selected() == "block 2", std::format("a click on \"Example\" selects its block: {}", selected()));

  // \frame{…} with items that are their numbers: the item's text, not the
  // number drawn before it.
  w.show_page(3);
  check(wait_for([&] { return slide->property("page").toInt() == 3 && word("Third").has_value(); }, 30),
        "the third slide");
  std::vector<QPointF> twos;
  for (const QString& line : slide->property("words").toStringList())
  {
    const QStringList parts = line.split(' ');
    if (parts.size() == 3 && parts[0] == "2")
      twos.emplace_back(parts[1].toDouble(), parts[2].toDouble());
  }
  check(twos.size() == 2, std::format("the number 2 and the item 2 drawn: {}", twos.size()));
  if (twos.size() != 2)
    return;
  const QPointF item_two = twos[0].x() > twos[1].x() ? twos[0] : twos[1];
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(item_two));
  check(selected() == "block 1.2" && slide->property("selectionRight").toDouble() > item_two.x(),
        std::format("the item's text outlined: {}, to {:.1f}, the text at {:.1f}", selected(),
                    slide->property("selectionRight").toDouble(), item_two.x()));
  look_at(&w, "numbered-items");

  // A theorem's title with a dash TeX draws as "–": found as drawn, and
  // edited in place.
  w.show_page(4);
  check(wait_for([&] { return slide->property("page").toInt() == 4 && word("Fourth").has_value(); }, 30),
        "the fourth slide");
  const auto equivalence = word("equivalence)");
  check(equivalence.has_value(), "the theorem's title drawn");
  if (!equivalence)
    return;
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*equivalence));
  QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*equivalence));
  check(editor->isVisible() && editor->toPlainText() == "Mass--energy equivalence",
        std::format("a theorem's title with a dash edits: '{}' ({}; {})", editor->toPlainText().toStdString(),
                    selected(), w.statusBar()->currentMessage().toStdString()));
  look_at(&w, "theorem-title");
  QTest::keyClick(editor, Qt::Key_Escape);

  // A block title with a footnote: a double-click on the title or on the
  // footnote's text at the foot edits the title, footnote and all.
  auto drawn_like = [&](auto&& fits) -> std::optional<QPointF> {
    for (const QString& line : slide->property("words").toStringList())
    {
      const QStringList parts = line.split(' ');
      if (parts.size() == 3 && fits(parts[0]))
        return QPointF{parts[1].toDouble(), parts[2].toDouble()};
    }
    return std::nullopt;
  };
  const auto noted = drawn_like([](const QString& t) { return t.startsWith("Noted"); });
  const auto footed = drawn_like([](const QString& t) { return t.endsWith("Footed"); });
  check(noted && footed, std::format("the noted title and its footnote drawn: {}",
                                     slide->property("words").toStringList().join(" | ").left(400).toStdString()));
  for (const auto& [where, what] :
       {std::pair{noted, "the title marked by its footnote"}, std::pair{footed, "the footnote"}})
  {
    if (!where)
      continue;
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*where));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*where));
    check(editor->isVisible() && editor->toPlainText() == "Noted\\footnote{Footed words}",
          std::format("{} edits the title: '{}' ({}; {})", what, editor->toPlainText().toStdString(), selected(),
                      w.statusBar()->currentMessage().toStdString()));
    QTest::keyClick(editor, Qt::Key_Escape);
  }

  // Math is edited as its source, in the source pane's fixed-width font,
  // with every line in sight rather than squeezed into the formula's box.
  w.show_page(5);
  check(wait_for([&] { return slide->property("page").toInt() == 5 && word("Fifth").has_value(); }, 30),
        "the fifth slide");
  auto shows_all = [&](std::string_view what) {
    const QFontMetrics m{editor->font()};
    int widest = 0;
    const QStringList lines = editor->toPlainText().split('\n');
    for (const QString& l : lines)
      widest = std::max(widest, m.horizontalAdvance(l));
    const QFont pane = w.findChild<QPlainTextEdit*>("source")->font();
    // At least the pane's size: larger where the slide's text is.
    const int at_least = QFontInfo{pane}.pixelSize();
    check(editor->isVisible() && editor->property("asSource").toBool() && editor->font().family() == pane.family() &&
            QFontInfo{editor->font()}.pixelSize() >= at_least,
          std::format("{}: edited as its source, in the source pane's font ({}, {} {} px, the pane's {})", what,
                      editor->property("asSource").toBool(), editor->font().family().toStdString(),
                      QFontInfo{editor->font()}.pixelSize(), at_least));
    check(editor->width() >= widest && editor->height() >= m.lineSpacing() * static_cast<int>(lines.size()),
          std::format("{}: every line whole and apart ({}x{} for {} lines {} wide)", what, editor->width(),
                      editor->height(), lines.size(), widest));
  };
  // The inline formula: its first word, V, is the topmost.
  std::optional<QPointF> inline_v;
  for (const QString& line : slide->property("words").toStringList())
  {
    const QStringList parts = line.split(' ');
    if (parts.size() == 3 && parts[0] == "V" && (!inline_v || parts[2].toDouble() < inline_v->y()))
      inline_v = QPointF{parts[1].toDouble(), parts[2].toDouble()};
  }
  check(inline_v.has_value(), "the inline formula drawn");
  if (inline_v)
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*inline_v));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*inline_v));
    check(editor->toPlainText().contains("\\frac{4}{3}"),
          std::format("the inline formula's source: '{}'", editor->toPlainText().toStdString()));
    shows_all("inline math");
    look_at(&w, "math-in-place");
    QTest::keyClick(editor, Qt::Key_Escape);
  }
  // The equation, by its number.
  const auto number = word("(1)");
  check(number.has_value(), "the equation's number drawn");
  if (number)
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*number));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*number));
    check(editor->toPlainText().contains("\\frac{4}{3}"),
          std::format("the equation's source: '{}' ({})", editor->toPlainText().toStdString(), selected()));
    shows_all("an equation");
    look_at(&w, "equation-in-place");
    QTest::keyClick(editor, Qt::Key_Escape);
  }

  // A listing is edited as code: Return adds a line, Cmd+Return ends the
  // edit, and the text is written back exactly.
  w.show_page(6);
  // listings sets code in columns: its words come out a letter at a time,
  // so the first line's "=" is clicked.
  check(wait_for([&] { return slide->property("page").toInt() == 6 && word("=").has_value(); }, 30),
        std::format("the listing drawn (page {}, {}; words: {})", slide->property("page").toInt(),
                    state(w).toStdString(),
                    slide->property("words").toStringList().join(" | ").left(300).toStdString()));
  if (const auto alpha = word("="))
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*alpha));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*alpha));
    check(editor->isVisible() && editor->property("code").toBool() && editor->toPlainText() == "alpha = 1\n  beta = 2",
          std::format("a listing edits as code, its lines as written: '{}' ({}; {})",
                      editor->toPlainText().toStdString(), selected(), w.statusBar()->currentMessage().toStdString()));
    shows_all("a listing");
    look_at(&w, "listing-in-place");
    editor->moveCursor(QTextCursor::End);
    QTest::keyClick(editor, Qt::Key_Return);
    QTest::keyClicks(editor, "    gamma = 3");
    check(editor->isVisible() && editor->toPlainText() == "alpha = 1\n  beta = 2\n    gamma = 3",
          "Return in a listing is a new line, its indent typed kept");
    QTest::keyClick(w.windowHandle(), Qt::Key_Return,
                    Qt::ControlModifier); // to the focus: its releases reach the slide once the editor is gone
    check(!editor->isVisible(), "Cmd+Return ends the edit");
    check(!w.statusBar()->currentMessage().startsWith("Return starts a new line"),
          std::format("and its hint goes with it: {}", w.statusBar()->currentMessage().toStdString()));
    // Cmd+Return is also Present ▸ From Here, which must not start while the
    // editor holds the keyboard, or the talk would lock the window.
    check(w.centralWidget()->isEnabled() && !w.property("editingLocked").toBool(),
          "Cmd+Return in the editor starts no talk");
    w.findChild<QAction*>("save")->trigger();
    check(wait_for(
            [&] {
              return deck::test::read_file(root).contains(
                "\\begin{lstlisting}\nalpha = 1\n  beta = 2\n    gamma = 3\n\\end{lstlisting}\n");
            },
            30),
          std::format("written back exactly, \\end on its line: {}", deck::test::read_file(root)));
  }

  // A theorem the deck declares itself (\newtheorem{thm}), edited as
  // beamer's own theorem is; then a verbatim written on one line, which
  // stays on one line.
  check(built(w, 120), "built again after the listing's change");
  w.show_page(7);
  check(wait_for([&] { return slide->property("page").toInt() == 7 && word("Squares").has_value(); }, 60),
        std::format("the theorem drawn (page {}, {})", slide->property("page").toInt(), state(w).toStdString()));
  if (const auto squares = word("Squares"))
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*squares));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*squares));
    check(editor->isVisible() && !editor->property("code").toBool() && editor->toPlainText() == "Squares add up.",
          std::format("a declared theorem's text edits on the slide: '{}' ({}; {})",
                      editor->toPlainText().toStdString(), selected(),
                      slide->property("located").toString().toStdString()));
    editor->selectAll();
    QTest::keyClicks(editor, "Squares sum up.");
    QTest::keyClick(editor, Qt::Key_Return);
    check(!editor->isVisible(), "Return ends a theorem's edit");
    w.findChild<QAction*>("save")->trigger();
    check(wait_for(
            [&] { return deck::test::read_file(root).contains("\\begin{thm}[Pythagoras]\n  Squares sum up.\n"); }, 30),
          std::format("the theorem written back: {}", deck::test::read_file(root)));
    check(wait_for([&] { return slide->property("page").toInt() == 7 && word("sum").has_value(); }, 120),
          std::format("built again with the change ({})", state(w).toStdString()));
  }
  check(built(w, 120), "built and located again after the theorem's change");
  if (const auto zeta = word("zeta"))
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*zeta));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*zeta));
    check(editor->isVisible() && editor->property("code").toBool() && editor->toPlainText() == "    zeta = 9",
          std::format("a one-line verbatim edits as code, its spaces kept: '{}' ({})",
                      editor->toPlainText().toStdString(), selected()));
    editor->selectAll();
    QTest::keyClicks(editor, "    zeta = 10");
    QTest::keyClick(w.windowHandle(), Qt::Key_Return,
                    Qt::ControlModifier); // to the focus: its releases reach the slide once the editor is gone
    w.findChild<QAction*>("save")->trigger();
    check(
      wait_for([&] { return deck::test::read_file(root).contains("\\begin{verbatim}    zeta = 10\\end{verbatim}\n"); },
               30),
      std::format("still on one line: {}", deck::test::read_file(root)));
  }
  else
  {
    check(false, std::format("the verbatim's word drawn: {}",
                             slide->property("words").toStringList().join(" | ").left(400).toStdString()));
  }

  // An equation of long, indented lines stays on the page, its long line
  // wrapped, nothing selected, and its indent written back as it was.
  check(built(w, 120), "built again for the long equation");
  w.show_page(8);
  check(wait_for([&] { return slide->property("page").toInt() == 8 && word("(2)").has_value(); }, 60) && built(w, 120),
        std::format("the long equation drawn (page {}, {})", slide->property("page").toInt(), state(w).toStdString()));
  if (const auto second = word("(2)"))
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*second));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*second));
    const QString first = "A = \\frac{\\partial^{2} u}{\\partial x^{2}} + \\frac{\\partial^{2} u}{\\partial y^{2}} + "
                          "\\frac{\\partial^{2} u}{\\partial z^{2}} + \\frac{\\partial^{2} u}{\\partial t^{2}} \\\\";
    check(editor->isVisible() && editor->property("asSource").toBool() &&
            editor->toPlainText() == first + "\n+ \\left(u^{2} + v^{2}\\right) \\\\\n= 1",
          std::format("its lines lined up, the file's indent off the lines after the first: '{}' ({}; {})",
                      editor->toPlainText().toStdString(), selected(),
                      slide->property("located").toString().toStdString()));
    check(!editor->textCursor().hasSelection() && editor->textCursor().atEnd(),
          "nothing selected: the cursor at the end");
    const double scale = slide->property("pageScale").toDouble();
    const double page_left = slide->property("pageOriginX").toDouble();
    // A 16:10 page, Beamer's default: 128mm wide, 363.68 points.
    const double page_right = page_left + 363.68 * scale;
    const QRect box = editor->geometry();
    check(box.left() >= page_left - 1 && box.right() <= page_right + 1,
          std::format("on the page: {}..{} within {:.0f}..{:.0f}", box.left(), box.right(), page_left, page_right));
    const QFont pane = w.findChild<QPlainTextEdit*>("source")->font();
    check(QFontInfo{editor->font()}.pixelSize() >= QFontInfo{pane}.pixelSize() &&
            QFontMetrics{editor->font()}.horizontalAdvance(first) > box.width() &&
            editor->lineWrapMode() != QTextEdit::NoWrap,
          std::format("at least the source pane's size ({} px), its long line wrapped",
                      QFontInfo{editor->font()}.pixelSize()));
    // Room round its text, and its lines apart.
    check(editor->document()->documentMargin() >= 4 &&
            editor->document()->begin().blockFormat().lineHeightType() == QTextBlockFormat::ProportionalHeight,
          std::format("room round its text ({}) and between its lines", editor->document()->documentMargin()));
    // In the source pane's colors, its ground and text, not a white box
    // whatever the theme.
    const QString pane_ground = w.findChild<QPlainTextEdit*>("source")->palette().color(QPalette::Base).name();
    check(editor->property("ground").toString() == pane_ground,
          std::format("in the source pane's ground ({} and {})", editor->property("ground").toString().toStdString(),
                      pane_ground.toStdString()));
    // Its text readable on that ground: none left black from an edit of
    // the slide's words before it.
    {
      const QColor ground{editor->property("ground").toString()};
      int worst = 255;
      for (QTextBlock b = editor->document()->begin(); b.isValid(); b = b.next())
        for (auto f = b.begin(); !f.atEnd(); ++f)
        {
          const QBrush brush = f.fragment().charFormat().foreground();
          const QColor ink = brush.style() == Qt::NoBrush ? editor->palette().color(QPalette::Text) : brush.color();
          worst = std::min(worst, std::abs(ink.lightness() - ground.lightness()));
        }
      check(worst > 100, std::format("its text stands out from its ground (lightness apart by {})", worst));
    }
    look_at(&w, "long-equation-in-place");
    QTest::keyClicks(editor, " + 0");
    QTest::keyClick(editor, Qt::Key_Return);
    check(!editor->isVisible(), "Return ends the equation's edit");
    w.findChild<QAction*>("save")->trigger();
    check(wait_for(
            [&] {
              return deck::test::read_file(root).contains("t^{2}} \\\\\n    + \\left(u^{2} + v^{2}\\right) \\\\\n"
                                                          "    = 1 + 0\n  \\end{multline}\n");
            },
            30),
          std::format("written back with its indent: {}", deck::test::read_file(root)));
  }

  // A listing clicked while another frame's edit builds is still edited,
  // since its frame is unchanged. While its own frame's edit builds, a click
  // waits and the double-click edits nothing.
  check(built(w, 120), "built again for the listing beside a list");
  w.show_page(9);
  check(wait_for([&] { return slide->property("page").toInt() == 9 && word("Mango").has_value() && word("="); }, 60) &&
          built(w, 120),
        std::format("the listing and the list drawn (page {}, {})", slide->property("page").toInt(),
                    state(w).toStdString()));
  auto building_after = [&](std::string_view from, std::string_view to) {
    std::string bytes = deck::test::read_file(root);
    const std::size_t at = bytes.find(from);
    if (at == std::string::npos)
      return false;
    bytes.replace(at, from.size(), to);
    return deck::engine::write_file(root, bytes).has_value() &&
           wait_for([&] { return state(w).startsWith("Building"); }, 30);
  };
  const auto code = word("=");
  const auto mango = word("Mango");
  check(code && mango && building_after("= 1 + 0\n", "= 1 + 1\n"),
        std::format("another frame's edit building ({})", state(w).toStdString()));
  if (code && mango)
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*code));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*code));
    check(editor->isVisible() && editor->property("code").toBool(),
          std::format("the listing edited ({}; located {}; {}; {})", selected(),
                      slide->property("located").toString().toStdString(), state(w).toStdString(),
                      w.statusBar()->currentMessage().toStdString()));
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*mango));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*mango));
    check(editor->isVisible() && editor->toPlainText() == "Mango",
          std::format("the item clicked at once after the listing's edit is edited: '{}' ({}; {})",
                      editor->isVisible() ? editor->toPlainText().toStdString() : "no editor", selected(),
                      w.statusBar()->currentMessage().toStdString()));
    QTest::keyClick(editor, Qt::Key_Escape);
  }
  check(built(w, 120), "built again for an edit of the frame clicked");
  check(building_after("\\item Kiwi", "\\item Kiwis"),
        std::format("its own edit building ({})", state(w).toStdString()));
  if (mango)
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*mango));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*mango));
    check(!editor->isVisible() && selected() == "frame" &&
            w.statusBar()->currentMessage().contains("once the current build is done"),
          std::format("its frame's own edit building: the click waits, nothing edited ({}; {}; {})",
                      editor->isVisible() ? editor->toPlainText().toStdString() : "no editor", selected(),
                      w.statusBar()->currentMessage().toStdString()));
  }
  // An editor still open as the window closes must not end its edit on the
  // window's freed parts.
  check(built(w, 120) && wait_for([&] { return word("Mango").has_value(); }, 30), "built with Kiwis");
  if (const auto again = word("Mango"))
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*again));
    QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*again));
  }
  check(editor->isVisible() && editor->toPlainText() == "Mango",
        std::format("built, the item edited: an editor open as the window goes ({}; {})", selected(),
                    w.statusBar()->currentMessage().toStdString()));
}

void run_table()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "table.tex";
  {
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass{beamer}\n"
           "\\begin{document}\n"
           "\\begin{frame}\n"
           "  \\centering\\Huge\n"
           "  \\begin{tabular}{cc}\n"
           "    \\hline\n"
           "    Alpha & Beta \\\\\n"
           "    \\multicolumn{2}{c}{Gamma} \\\\\n"
           "    Zeta & \\\\ \\hline\n"
           "  \\end{tabular}\n"
           "\\end{frame}\n"
           "\\end{document}\n";
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  const bool ready = wait_for([&] { return state(w).startsWith("Ready"); }, 300);
  check(ready, std::format("the table deck builds: {}", state(w).toStdString()));
  if (!ready)
    return;
  auto* slide = w.findChild<QWidget*>("slide");
  check(wait_for([&] { return slide->property("page").toInt() == 1; }, 30), "its slide is drawn");
  // The cursor in the table's text, in the pane, selects it. It is block 2,
  // after the \centering line.
  auto* source = w.findChild<QPlainTextEdit*>("source");
  QTextCursor cursor = source->document()->find("Alpha");
  check(!cursor.isNull(), "the table is in the pane");
  source->setTextCursor(cursor);
  check(slide->property("selection").toString() == "block 2",
        std::format("the cursor in the table selects it: {}", slide->property("selection").toString().toStdString()));
  QTableWidget* grid = nullptr;
  check(wait_for([&] { return (grid = w.findChild<QTableWidget*>("format:table")) != nullptr; }, 10),
        "the sidebar shows its cells");
  if (grid == nullptr)
    return;
  check(grid->rowCount() == 3 && grid->columnCount() == 2 && grid->item(0, 0)->text() == "Alpha" &&
          grid->item(0, 1)->text() == "Beta" && grid->item(1, 0)->text() == "Gamma" && grid->columnSpan(1, 0) == 2,
        "three rows of two, the \\multicolumn across both");
  grid->item(0, 1)->setText("Delta");
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return deck::test::read_file(root).contains("Alpha & Delta \\\\\n"); }, 30),
        "a cell typed in is written to the source");
  check(wait_for(
          [&] {
            auto* again = w.findChild<QTableWidget*>("format:table");
            return again != nullptr && again != grid && again->item(0, 1)->text() == "Delta";
          },
          30),
        "and the grid read again shows it");
  auto* now = w.findChild<QTableWidget*>("format:table");
  if (now == nullptr)
    return;
  now->item(0, 0)->setText("a & b");
  check(w.statusBar()->currentMessage().contains("rows or columns"),
        std::format("an & refused, said why: {}", w.statusBar()->currentMessage().toStdString()));
  check(wait_for(
          [&] {
            auto* g = w.findChild<QTableWidget*>("format:table");
            return g != nullptr && g->item(0, 0)->text() == "Alpha";
          },
          10),
        "and the cell shows what is written");

  // A cell edited on the slide: a double-click on it opens its text there.
  const double scale = slide->property("pageScale").toDouble();
  auto word = [&](const QString& name) -> std::optional<QPointF> {
    for (const QString& line : slide->property("words").toStringList())
    {
      const QStringList parts = line.split(' ');
      if (parts.size() == 3 && parts[0] == name)
        return QPointF{parts[1].toDouble(), parts[2].toDouble()};
    }
    return std::nullopt;
  };
  auto pixel = [&](QPointF p) {
    return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + p.x() * scale),
                  static_cast<int>(slide->property("pageOriginY").toDouble() + p.y() * scale)};
  };
  check(wait_for([&] { return word("Delta").has_value() && word("Zeta").has_value(); }, 60),
        "the slide shows the cell typed in");
  const auto delta = word("Delta");
  const auto zeta = word("Zeta");
  if (!delta || !zeta)
    return;
  auto* editor = w.findChild<QTextEdit*>("inPlace");
  if (editor == nullptr)
    return;
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*delta));
  check(slide->property("selection").toString() == "block 2",
        std::format("a click on a cell selects the table: {}", slide->property("selection").toString().toStdString()));
  QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*delta));
  check(editor->isVisible() && editor->toPlainText() == "Delta",
        std::format("a double-click opens the cell's text: '{}'", editor->toPlainText().toStdString()));
  int cell_height = 0;
  {
    const QRect r = editor->geometry();
    check(r.contains(pixel(*delta)) && !r.contains(pixel(*zeta)), "over the cell, not the rest of the table");
    look_at(&w, "table-cell-on-slide");
    cell_height = r.height();
  }
  editor->selectAll();
  QTest::keyClicks(editor, "Epsilon");
  QTest::keyClick(editor, Qt::Key_Return);
  check(!editor->isVisible(), "Return makes the edit");
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return deck::test::read_file(root).contains("Alpha & Epsilon \\\\\n"); }, 30),
        std::format("written into its cell: {}", deck::test::read_file(root)));
  check(wait_for([&] { return state(w).startsWith("Ready") && word("Epsilon").has_value(); }, 300), "and built");

  // The empty cell beside Zeta: placed by its row and the column above it.
  const auto epsilon = word("Epsilon");
  const auto zeta_now = word("Zeta");
  if (!epsilon || !zeta_now)
    return;
  const QPoint blank = pixel(QPointF{epsilon->x(), zeta_now->y()});
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*zeta_now));
  QTest::mouseDClick(slide, Qt::LeftButton, {}, blank);
  check(editor->isVisible() && editor->toPlainText().isEmpty() && editor->geometry().contains(blank),
        std::format("the empty cell opens, empty, where it is: '{}'", editor->toPlainText().toStdString()));
  check(editor->height() <= cell_height * 13 / 10,
        std::format("one line tall, as a filled cell's: {} for {}", editor->height(), cell_height));
  look_at(&w, "table-empty-cell-on-slide");
  QTest::keyClicks(editor, "Eta");
  QTest::keyClick(editor, Qt::Key_Return);
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return deck::test::read_file(root).contains("Zeta & Eta \\\\"); }, 30),
        std::format("an empty cell filled: {}", deck::test::read_file(root)));
  check(wait_for([&] { return state(w).startsWith("Ready") && word("Eta").has_value(); }, 300), "and built");

  // The \multicolumn: its own text, across both columns; Escape leaves it.
  const auto gamma = word("Gamma");
  const auto alpha = word("Alpha");
  if (!gamma || !alpha)
    return;
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*gamma));
  QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*gamma));
  check(editor->isVisible() && editor->toPlainText() == "Gamma",
        std::format("the \\multicolumn's text opens: '{}'", editor->toPlainText().toStdString()));
  QTest::keyClick(editor, Qt::Key_Escape);
  check(!editor->isVisible(), "Escape leaves it");

  // An & typed in a cell: refused, said why, nothing written.
  QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*alpha));
  check(editor->isVisible() && editor->toPlainText() == "Alpha",
        std::format("the first cell opens: '{}'", editor->toPlainText().toStdString()));
  editor->selectAll();
  QTest::keyClicks(editor, "a & b");
  QTest::keyClick(editor, Qt::Key_Return);
  check(w.statusBar()->currentMessage().contains("rows or columns"),
        std::format("an & refused, said why: {}", w.statusBar()->currentMessage().toStdString()));
  w.findChild<QAction*>("save")->trigger();
  check(!w.isWindowModified() && deck::test::read_file(root).contains("Alpha & Epsilon"), "and the cell kept");
}


/// The newest PDF named `stem`.pdf under `folder`.
fs::path newest_pdf(const fs::path& folder, std::string_view stem)
{
  fs::path best;
  fs::file_time_type when{};
  std::error_code ec;
  for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator{};
       it.increment(ec))
    if (it->path().filename() == std::format("{}.pdf", stem) && (best.empty() || it->last_write_time() > when))
    {
      best = it->path();
      when = it->last_write_time();
    }
  return best;
}

void run_look_from_pdf()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  fs::create_directories(s.dir / "theirs");
  const fs::path root = s.dir / "deck" / "mine.tex";
  {
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass[aspectratio=169]{beamer}\n\\title{Mine}\n\\begin{document}\n"
           "\\begin{frame}{One}\\begin{itemize}\\item a\\end{itemize}\\end{frame}\n\\end{document}\n";
  }
  // Two compiled decks to take a look from: Madrid recolored, and metropolis.
  auto frames = [](std::string_view preamble) {
    std::string out = std::format("\\documentclass[aspectratio=169]{{beamer}}\n{}\\title{{Theirs}}\\author{{Someone}}\n"
                                  "\\begin{{document}}\n\\begin{{frame}}\\titlepage\\end{{frame}}\n",
                                  preamble);
    for (const char* t : {"Motivation", "A longer frame title here", "Results", "Next"})
      out += std::format("\\begin{{frame}}{{{}}}\n\\begin{{itemize}}\\item one\\item two\\end{{itemize}}\n"
                         "\\begin{{block}}{{Note}}text\\end{{block}}\n\\end{{frame}}\n",
                         t);
    return out + "\\end{document}\n";
  };
  {
    std::ofstream{s.dir / "theirs" / "madrid.tex", std::ios::binary}
      << frames("\\usetheme{Madrid}\n\\definecolor{forest}{RGB}{20,110,60}\n"
                "\\setbeamercolor{structure}{fg=forest}\n");
    std::ofstream{s.dir / "theirs" / "metro.tex", std::ios::binary} << frames("\\usetheme{metropolis}\n");
  }
  fs::path chosen_pdf;
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  options.choose_pdf = [&] { return QString::fromStdString(chosen_pdf.string()); };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  auto ready = [&] { return built(w, 300); };
  // Metropolis is not in every TeX (TinyTeX, which CI's Windows and macOS
  // jobs use, has neither it nor pgfopts).
  const std::vector<std::string> no_metro = tex_lacks({"beamerthememetropolis.sty", "pgfopts.sty"});
  if (!no_metro.empty())
    std::println("pdflook: metropolis's PDF not tried: this TeX lacks {}", deck::test::font_names(no_metro));
  std::map<std::string, fs::path> pdfs;
  for (const char* stem : {"madrid", "metro"})
  {
    if (stem == std::string_view{"metro"} && !no_metro.empty())
      continue;
    w.open(QString::fromStdString((s.dir / "theirs" / std::format("{}.tex", stem)).string()));
    // Its PDF first: "Ready" may still be the deck before's.
    wait_for([&] { return !newest_pdf(s.dir / "builds", stem).empty() || state(w).startsWith("Build failed"); }, 300);
    check(!newest_pdf(s.dir / "builds", stem).empty() && ready(),
          std::format("{} builds: {}", stem, state(w).toStdString()));
    pdfs[stem] = newest_pdf(s.dir / "builds", stem);
  }
  w.open(QString::fromStdString(root.string()));
  // Its own reading, not the last deck's "Ready": one frame.
  check(
    wait_for([&] { return state(w).startsWith("Ready, 1 slide") && w.findChild<QGroupBox*>("themeGroup") != nullptr; },
             300),
    std::format("the deck builds: {}", state(w).toStdString()));
  auto saved = [&](std::string_view wanted) {
    w.findChild<QAction*>("save")->trigger();
    return wait_for(
      [&] {
        const auto bytes = deck::test::read_file_if_there(root);
        return bytes && bytes->contains(wanted);
      },
      30);
  };
  // Prints what each PDF is nearest, ranked.
  auto candidates = [&](const fs::path& pdf) {
    chosen_pdf = pdf;
    w.findChild<QAction*>("importFromPdf")->trigger();
    QStringList out;
    if (!wait_for([&] { return w.findChild<QDialog*>("pdfMatch") != nullptr; }, 30))
      return out;
    auto* list = w.findChild<QDialog*>("pdfMatch")->findChild<QListWidget*>("pdfCandidates");
    for (int k = 0; k < list->count(); ++k)
      out << list->item(k)->data(Qt::UserRole).toString();
    std::println("from {}: {}", pdf.filename().string(), [&] {
      QStringList shown;
      for (int k = 0; k < list->count(); ++k)
        shown << list->item(k)->text();
      return shown.join(", ").toStdString();
    }());
    return out;
  };
  // DECK_APP_PDFS=a.pdf:b.pdf: what other PDFs are nearest, printed only.
  for (const QString& extra : qEnvironmentVariable("DECK_APP_PDFS").split(':', Qt::SkipEmptyParts))
  {
    candidates(fs::path{extra.toStdString()});
    if (auto* d = w.findChild<QDialog*>("pdfMatch"))
      d->reject();
    wait_for([&] { return w.findChild<QDialog*>("pdfMatch") == nullptr; }, 10);
  }
  if (pdfs.contains("metro"))
  {
    const QStringList metro = candidates(pdfs["metro"]);
    check(!metro.isEmpty() && (metro[0] == "metropolis" || metro[0] == "moloch"),
          std::format("metropolis's PDF: metropolis or moloch first: {}", metro.join(", ").toStdString()));
    if (auto* d = w.findChild<QDialog*>("pdfMatch"))
      d->reject();
    wait_for([&] { return w.findChild<QDialog*>("pdfMatch") == nullptr; }, 10);
  }

  const QStringList madrid = candidates(pdfs["madrid"]);
  check(madrid.mid(0, 3).contains("Madrid"),
        std::format("Madrid's PDF: Madrid among the first three: {}", madrid.join(", ").toStdString()));
  auto* match = w.findChild<QDialog*>("pdfMatch");
  if (match != nullptr)
    lint_layout(match, "pdf-match");
  if (match == nullptr)
    return;
  auto* list = match->findChild<QListWidget*>("pdfCandidates");
  for (int k = 0; k < list->count(); ++k)
    if (list->item(k)->data(Qt::UserRole).toString() == "Madrid")
      list->setCurrentRow(k);
  match->findChild<QPushButton*>("usePdfMatch")->click();
  check(wait_for([&] { return w.findChild<QDialog*>("lookReview") != nullptr; }, 120),
        std::format("Madrid's colors worked out, then the review: {}", w.statusBar()->currentMessage().toStdString()));
  auto* review = w.findChild<QDialog*>("lookReview");
  if (review != nullptr)
    lint_layout(review, "look-review-from-pdf");
  if (review == nullptr)
    return;
  auto* lines = review->findChild<QListWidget*>("lookLines");
  QStringList listed;
  for (int k = 0; k < lines->count(); ++k)
    listed << lines->item(k)->text();
  std::println("Madrid recolored: {}", listed.join(" / ").toStdString());
  // forest (20,110,60) and what Beamer mixes from it fill the bars.
  check(!listed.isEmpty() && listed[0] == "\\usetheme{Madrid}" && listed.filter("palette").size() >= 2 &&
          listed.filter("red,20;green,110;blue,60").size() >= 1,
        std::format("the theme, and its bars in the PDF's colors: {}", listed.join(" / ").toStdString()));
  QStringList said;
  QObject::connect(w.statusBar(), &QStatusBar::messageChanged, &w, [&said](const QString& m) {
    if (!m.isEmpty())
      said << m;
  });
  review->findChild<QPushButton*>("applyLook")->click();
  check(saved("\\usetheme{Madrid}\n"),
        std::format("applied: {} / {}", said.join(" | ").toStdString(), deck::test::read_file(root)));
  check(wait_for([&] { return state(w).startsWith("Ready") && deck::test::read_file(root).contains("Madrid"); }, 300) &&
          ready(),
        std::format("and it builds: {}", state(w).toStdString()));
}
void run_theme_group()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "look.tex";
  {
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass[aspectratio=169]{beamer}\n"
           "\\title{Look}\n"
           "\\begin{document}\n"
           "\\begin{frame}{Only}\n  \\begin{itemize}\\item one\\end{itemize}\n\\end{frame}\n"
           "\\end{document}\n";
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto ready = [&] { return wait_for([&] { return state(w).startsWith("Ready"); }, 300); };
  check(ready(), std::format("the deck builds: {}", state(w).toStdString()));
  auto saved = [&](std::string_view wanted) {
    w.findChild<QAction*>("save")->trigger();
    return wait_for(
      [&] {
        const auto bytes = deck::test::read_file_if_there(root);
        return bytes && bytes->contains(wanted);
      },
      30);
  };
  QStringList said; // every status message, for a failure's report
  QObject::connect(w.statusBar(), &QStatusBar::messageChanged, &w, [&said](const QString& m) {
    if (!m.isEmpty())
      said << m;
  });
  // Just opened: the frame on show is selected, and the Slide tab has its
  // settings, not "click a frame".
  check(wait_for(
          [&] {
            for (auto* g : w.findChildren<QGroupBox*>())
              if (g->title() == "Frame 1")
                return true;
            return false;
          },
          10),
        "the first frame's settings, before any click");
  // The theme's own colors, as TeX resolves them, before any is set:
  // Beamer's default text black, its accent (structure) blue.
  check(wait_for(
          [&] {
            auto* text = w.findChild<QPushButton*>("colour:normal text:fg");
            auto* accent = w.findChild<QPushButton*>("colour:structure:fg");
            return text != nullptr && accent != nullptr && text->property("shown").toString() == "#000000" &&
                   text->property("fromTheme").toBool() && accent->property("shown").toString() == "#3333b2";
          },
          60),
        "the theme's colors shown, worked out by TeX");
  auto* group = w.findChild<QGroupBox*>("themeGroup");
  check(group != nullptr, "the Format sidebar has the deck's Theme group");
  if (group == nullptr)
    return;
  check(w.findChild<QLabel*>("themeName")->text() == "Beamer's default", "no theme yet: the default");

  // The Theme tab, scrolled down: a rebuild keeps both.
  auto* tabs = w.findChild<QTabWidget*>("formatTabs");
  check(tabs != nullptr && tabs->count() == 3 && tabs->tabText(0) == "Slide" && tabs->tabText(1) == "Deck" &&
          tabs->tabText(2) == "Theme",
        "the sidebar in three tabs");
  if (tabs == nullptr)
    return;
  auto* theme_button = w.findChild<QPushButton*>("formatTab:Theme");
  auto* slide_button = w.findChild<QPushButton*>("formatTab:Slide");
  check(theme_button != nullptr && slide_button != nullptr &&
          std::abs(theme_button->width() - slide_button->width()) <= 1,
        "three equal buttons for the tabs");
  if (theme_button == nullptr)
    return;
  theme_button->click();
  check(tabs->currentIndex() == 2 && theme_button->isChecked(), "a click shows its tab");
  auto* theme_scroll = w.findChild<QScrollArea*>("formatTheme");
  wait_for([&] { return theme_scroll->verticalScrollBar()->maximum() > 0; }, 5);
  const int down = theme_scroll->verticalScrollBar()->maximum() / 2;
  theme_scroll->verticalScrollBar()->setValue(down);

  // Navigation symbols off, then on.
  auto* navigation = w.findChild<QCheckBox*>("themeNavigation");
  check(navigation != nullptr && navigation->isChecked(), "navigation symbols shown");
  if (navigation == nullptr)
    return;
  navigation->setChecked(false);
  check(saved("\\setbeamertemplate{navigation symbols}{}\n"), "off: the line that hides them");
  check(wait_for(
          [&] {
            auto* now_tabs = w.findChild<QTabWidget*>("formatTabs");
            auto* now_scroll = w.findChild<QScrollArea*>("formatTheme");
            return now_tabs != nullptr && now_tabs != tabs && now_tabs->currentIndex() == 2 &&
                   now_scroll->verticalScrollBar()->value() == down;
          },
          10),
        std::format("rebuilt: still the Theme tab, scrolled where it was ({}): tab {}, at {} of {}", down,
                    w.findChild<QTabWidget*>("formatTabs")->currentIndex(),
                    w.findChild<QScrollArea*>("formatTheme")->verticalScrollBar()->value(),
                    w.findChild<QScrollArea*>("formatTheme")->verticalScrollBar()->maximum()));
  check(ready(), "built");
  w.findChild<QCheckBox*>("themeNavigation")->setChecked(true);
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return !deck::test::read_file(root).contains("navigation symbols"); }, 30),
        "on again: the line goes");
  check(ready(), "built again");

  // A color theme, from Beamer's own.
  auto* colours = w.findChild<QComboBox*>("themeColour");
  const int whale = colours->findData(QString{"whale"});
  check(whale > 0, "Beamer's color themes are offered");
  colours->setCurrentIndex(whale);
  emit colours->activated(whale);
  check(saved("\\usecolortheme{whale}\n"), "choosing one writes \\usecolortheme");
  // Whale fills the bars with the accent: shown as TeX now resolves it,
  // though the save that came straight after stopped the first try.
  check(wait_for(
          [&] {
            auto* bars = w.findChild<QPushButton*>("colour:palette primary:bg");
            return bars != nullptr && bars->property("shown").toString() == "#3333b2";
          },
          60),
        "the colors worked out again for the new color theme");

  // The accent color, through the color dialog.
  check(ready(), "built again");
  auto* accent = w.findChild<QPushButton*>("colour:structure:fg");
  check(accent != nullptr, "a swatch for the accent");
  if (accent == nullptr)
    return;
  accent->click();
  auto* picker = w.findChild<QColorDialog*>("colourDialog");
  check(picker != nullptr, "it opens the color dialog");
  if (picker == nullptr)
    return;
  picker->setCurrentColor(QColor{200, 30, 40});
  picker->accept();
  check(saved("\\setbeamercolor{structure}{fg={rgb,255:red,200;green,30;blue,40}}\n"),
        std::format("the color chosen is written as one \\setbeamercolor line: {} | {}", said.join(" / ").toStdString(),
                    deck::test::read_file(root)));
  check(ready(), "and built");
  // Waited for: "Ready" can still be the build before, the sidebar not yet
  // given the reading with the line.
  QPushButton* reset = nullptr;
  check(wait_for(
          [&] {
            reset = w.findChild<QPushButton*>("colour:structure:reset");
            return reset != nullptr && reset->isEnabled();
          },
          60),
        "the color can go back to the theme's");
  if (reset != nullptr)
    reset->click();
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return !deck::test::read_file(root).contains("setbeamercolor"); }, 30),
        "back to the theme's: the line goes");

  // Layout: the foot shows the frame number.
  auto* foot = w.findChild<QComboBox*>("template:footline");
  check(foot != nullptr && (foot->itemText(0).startsWith("Theme's own") || foot->itemText(0).endsWith("(theme)")),
        "a choice for the foot");
  // What the default theme chose, as TeX worked it out.
  check(wait_for(
          [&] {
            auto* bullets = w.findChild<QComboBox*>("template:itemize items");
            auto* f = w.findChild<QComboBox*>("template:footline");
            auto* size = w.findChild<QComboBox*>("font:title:size");
            return bullets != nullptr && f != nullptr && size != nullptr &&
                   bullets->itemText(0) == "Triangle (theme)" && f->itemText(0) == "Nothing (theme)" &&
                   size->itemText(0) == "Larger (theme)";
          },
          60),
        "the theme's own choices named: its bullets, its foot, its title's size");
  foot = w.findChild<QComboBox*>("template:footline");
  if (foot == nullptr)
    return;
  const int frame_number = foot->findData(QString{"frame number"});
  foot->setCurrentIndex(frame_number);
  emit foot->activated(frame_number);
  check(saved("\\setbeamertemplate{footline}[frame number]\n"), "the foot's choice written");
  check(ready(), "built");

  // Fonts: the title huge and bold, as one line.
  auto* title_size = w.findChild<QComboBox*>("font:title:size");
  check(title_size != nullptr, "a size for the title");
  if (title_size == nullptr)
    return;
  const int huge = title_size->findData(QString{"\\Huge"});
  title_size->setCurrentIndex(huge);
  emit title_size->activated(huge);
  check(saved("\\setbeamerfont{title}{size=\\Huge}\n"), "the title's size written");
  check(ready(), "built");
  check(wait_for(
          [&] {
            auto* now = w.findChild<QComboBox*>("font:title:size");
            return now != nullptr && now != title_size && now->currentData().toString() == "\\Huge";
          },
          10),
        "the sidebar rebuilt shows the size");
  auto* title_style = w.findChild<QComboBox*>("font:title:style");
  if (title_style == nullptr)
    return;
  title_style->setCurrentIndex(1); // Bold
  emit title_style->activated(1);
  check(saved("\\setbeamerfont{title}{size=\\Huge, series=\\bfseries}\n"), "the style written with the size kept");
  check(ready(), "built");

  // Every other template and font, from what Beamer defines.
  check(wait_for(
          [&] {
            auto* more = w.findChild<QComboBox*>("moreTemplates");
            return more != nullptr && more->findData(QString{"blocks"}) > 0;
          },
          30),
        "Another template… lists Beamer's blocks");
  {
    auto* more = w.findChild<QComboBox*>("moreTemplates");
    const int blocks = more->findData(QString{"blocks"});
    more->setCurrentIndex(blocks);
    emit more->activated(blocks);
    auto* row = w.findChild<QComboBox*>("template:blocks");
    check(row != nullptr && row->findData(QString{"rounded"}) > 0, "a row for it, with its choices");
    if (row == nullptr)
      return;
    const int rounded = row->findData(QString{"rounded"});
    row->setCurrentIndex(rounded);
    emit row->activated(rounded);
    check(saved("\\setbeamertemplate{blocks}[rounded]\n"), "a choice for it written");
    check(ready(), "built with rounded blocks");
    check(wait_for(
            [&] {
              auto* now = w.findChild<QComboBox*>("template:blocks");
              return now != nullptr && now != row && now->currentData().toString() == "rounded";
            },
            10),
          "rebuilt: the deck's line has its row");
  }
  check(wait_for([&] { return w.findChild<QComboBox*>("moreFonts") != nullptr; }, 30), "Another font…");
  {
    auto* more = w.findChild<QComboBox*>("moreFonts");
    const int subtitle = more->findData(QString{"framesubtitle"});
    check(subtitle > 0, "it lists the frame subtitle");
    more->setCurrentIndex(subtitle);
    emit more->activated(subtitle);
    auto* size = w.findChild<QComboBox*>("font:framesubtitle:size");
    check(size != nullptr, "a row for it");
    if (size == nullptr)
      return;
    const int small = size->findData(QString{"\\small"});
    size->setCurrentIndex(small);
    emit size->activated(small);
    check(saved("\\setbeamerfont{framesubtitle}{size=\\small}\n"), "its size written");
    check(ready(), "built with it");
  }
  // The colors catch up with edits that came faster than they are worked
  // out: the accent went back to the theme's (whale keeps Beamer's blue).
  check(wait_for(
          [&] {
            auto* again = w.findChild<QPushButton*>("colour:structure:fg");
            return again != nullptr && again->property("shown").toString() == "#3333b2" &&
                   again->property("fromTheme").toBool();
          },
          60),
        std::format("the colors worked out again after quick edits: accent {}",
                    w.findChild<QPushButton*>("colour:structure:fg")
                      ? w.findChild<QPushButton*>("colour:structure:fg")->property("shown").toString().toStdString()
                      : ""));

  // Change…: the grid of themes; Madrid used.
  check(ready(), "built again");
  QElapsedTimer opened;
  opened.start();
  w.findChild<QPushButton*>("themeChange")->click();
  auto* chooser = w.findChild<QDialog*>("themePicker");
  check(chooser != nullptr, "Change… shows every theme");
  if (chooser == nullptr)
    return;
  auto* grid = chooser->findChild<QListWidget*>("themeGrid");
  // Themes the TeX can load come after the starters, their tiles built with
  // it. AnnArbor is one of Beamer's own that is not a starter.
  auto row_of = [&](const char* name) {
    for (int k = 0; k < grid->count(); ++k)
      if (grid->item(k)->data(Qt::UserRole).toString() == name)
        return k;
    return -1;
  };
  check(wait_for([&] { return row_of("AnnArbor") > 12; }, 30),
        std::format("installed themes listed after the starters: {} tiles", grid->count()));
  check(row_of("default") < 0, "Beamer's default once, as the first tile");
  if (const int annarbor = row_of("AnnArbor"); annarbor >= 0)
  {
    grid->setCurrentRow(annarbor);
    check(wait_for([&] { return grid->item(annarbor)->data(Qt::UserRole + 1).toBool(); }, 120),
          "and an installed one chosen has its tile built with TeX");
  }
  for (int k = 0; k < grid->count(); ++k)
    if (grid->item(k)->data(Qt::UserRole).toString() == "Madrid")
      grid->setCurrentRow(k);
  check(wait_for([&] { return grid->currentItem()->data(Qt::UserRole + 1).toBool(); }, 120), "Madrid's tile is drawn");
  lint_layout(chooser, "theme-picker");
  if (auto* side = w.findChild<QWidget*>("format"))
    lint_layout(side, "format-sidebar");
  if (const QString shots = qEnvironmentVariable("DECK_APP_SHOTS"); !shots.isEmpty())
  {
    wait_for(
      [&] {
        for (int k = 0; k < grid->count(); ++k)
          if (!grid->item(k)->data(Qt::UserRole + 1).toBool() && grid->item(k)->toolTip().contains("building"))
            return false;
        return true;
      },
      240);
    std::println("theme grid: every tile in {:.1f} s", static_cast<double>(opened.elapsed()) / 1000);
    {
      int drawn = 0;
      QStringList failed;
      for (int k = 0; k < grid->count(); ++k)
      {
        if (grid->item(k)->data(Qt::UserRole + 1).toBool())
          ++drawn;
        if (grid->item(k)->data(Qt::UserRole + 2).toBool())
          failed << grid->item(k)->text();
      }
      std::println("theme grid: {} tiles, {} drawn, {} without a preview: {}", grid->count(), drawn, failed.size(),
                   failed.join(", ").toStdString());
    }
    chooser->grab().save(shots + "/theme-picker.png");
    // Found again: each edit rebuilds the sidebar, and the group with it.
    if (auto* now = w.findChild<QGroupBox*>("themeGroup"))
      now->grab().save(shots + "/theme-group.png");
    if (auto* side = w.findChild<QWidget*>("format"))
      side->grab().save(shots + "/format.png");
    if (auto* page = w.findChild<QScrollArea*>("formatTheme"))
      page->widget()->grab().save(shots + "/theme-page.png");
    if (auto* page = w.findChild<QScrollArea*>("formatTheme"))
      std::println("theme page: viewport {} wide, contents need {}", page->viewport()->width(),
                   page->widget()->minimumSizeHint().width());
  }
  chooser->findChild<QPushButton*>("useTheme")->click();
  check(saved("\\usetheme{Madrid}\n"), "Use This Theme writes \\usetheme");
  check(wait_for(
          [&] {
            auto* now = w.findChild<QLabel*>("themeName");
            return now != nullptr && now->text() == "Madrid";
          },
          30),
        "and the group names it");

  // Madrid's own option, read from its file: a switch.
  check(wait_for([&] { return w.findChild<QCheckBox*>("option:usetheme:secheader") != nullptr; }, 30),
        "Madrid's option, from its theme file");
  check(ready(), "built in Madrid");
  w.findChild<QCheckBox*>("option:usetheme:secheader")->setChecked(true);
  check(saved("\\usetheme[secheader]{Madrid}\n"), "ticked: written in the theme line's options");
  // The sidebar outer theme: its options, a value among them.
  check(ready(), "built with the option");
  auto* outer = w.findChild<QComboBox*>("themeOuter");
  const int sidebar = outer->findData(QString{"sidebar"});
  outer->setCurrentIndex(sidebar);
  emit outer->activated(sidebar);
  check(saved("\\useoutertheme{sidebar}\n"), "the sidebar outer theme");
  check(wait_for([&] { return w.findChild<QLineEdit*>("option:useoutertheme:width") != nullptr; }, 30),
        "the sidebar's options, under it");
  check(ready(), "built with the sidebar");
  auto* width = w.findChild<QLineEdit*>("option:useoutertheme:width");
  width->setText("2cm");
  emit width->editingFinished();
  check(saved("\\useoutertheme[width=2cm]{sidebar}\n"), "a value typed in");
  check(ready(), "built with its width");
  check(wait_for(
          [&] {
            auto* raw = w.findChild<QLineEdit*>("options:useoutertheme");
            return raw != nullptr && raw->text() == "width=2cm";
          },
          30),
        "the options as written");
  auto* raw = w.findChild<QLineEdit*>("options:useoutertheme");
  raw->setText("");
  emit raw->editingFinished();
  check(saved("\\useoutertheme{sidebar}\n"), "the options as written cleared: no brackets");
}

void run_look()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  fs::create_directories(s.dir / "other");
  fs::create_directories(s.dir / "kit");
  const fs::path root = s.dir / "deck" / "mine.tex";
  const fs::path other = s.dir / "other" / "other.tex";
  {
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass{beamer}\n\\title{Mine}\n\\begin{document}\n"
           "\\begin{frame}{One}\\begin{itemize}\\item a\\end{itemize}\\end{frame}\n\\end{document}\n";
  }
  {
    std::ofstream out{other, std::ios::binary};
    out << "\\documentclass{beamer}\n\\usetheme{Copenhagen}\n"
           "\\definecolor{ruby}{RGB}{125,25,34}\n"
           "\\setbeamercolor{palette primary}{bg=ruby,fg=white}\n"
           "\\setbeamerfont{title}{size=\\Huge}\n"
           "\\begin{document}\n\\end{document}\n";
  }
  {
    // A color theme's file, to be copied in.
    std::ofstream out{s.dir / "kit" / "beamercolorthemeKit.sty", std::ios::binary};
    out << "\\mode<presentation>\n\\setbeamercolor{structure}{fg=green!50!black}\n\\mode<all>\n";
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  fs::path chosen_deck = other;
  options.choose_deck = [&] { return QString::fromStdString(chosen_deck.string()); };
  options.choose_theme_files = [&] {
    return QStringList{QString::fromStdString((s.dir / "kit" / "beamercolorthemeKit.sty").string())};
  };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto ready = [&] { return wait_for([&] { return state(w).startsWith("Ready"); }, 300); };
  check(ready(), std::format("the deck builds: {}", state(w).toStdString()));
  auto saved = [&](std::string_view wanted) {
    w.findChild<QAction*>("save")->trigger();
    return wait_for(
      [&] {
        const auto bytes = deck::test::read_file_if_there(root);
        return bytes && bytes->contains(wanted);
      },
      30);
  };

  // From another deck: reviewed, its font left out, applied.
  w.findChild<QAction*>("importFromDeck")->trigger();
  auto* review = w.findChild<QDialog*>("lookReview");
  if (review != nullptr)
    lint_layout(review, "look-review");
  check(review != nullptr, "bringing in another deck's look asks first");
  if (review == nullptr)
    return;
  auto* lines = review->findChild<QListWidget*>("lookLines");
  QStringList listed;
  for (int k = 0; k < lines->count(); ++k)
    listed << lines->item(k)->text();
  check(listed.size() == 4 && listed[0] == "\\usetheme{Copenhagen}" &&
          listed[1] == "\\definecolor{ruby}{RGB}{125,25,34}" && listed[3] == "\\setbeamerfont{title}{size=\\Huge}",
        std::format("its lines, each to keep or leave: {}", listed.join(" / ").toStdString()));
  lines->item(3)->setCheckState(Qt::Unchecked);
  review->findChild<QPushButton*>("applyLook")->click();
  check(saved("\\usetheme{Copenhagen}\n\\definecolor{ruby}{RGB}{125,25,34}\n"
              "\\setbeamercolor{palette primary}{bg=ruby,fg=white}\n\\title{Mine}"),
        "applied: the lines kept, after \\documentclass");
  check(!deck::test::read_file(root).contains("setbeamerfont"), "the line left out is not there");
  check(ready(), std::format("and it builds: {}", state(w).toStdString()));
  // The reading with the look in it has reached the window: "Ready" alone
  // can be the state from before the edit.
  check(wait_for(
          [&] {
            auto* named = w.findChild<QLabel*>("themeName");
            return named != nullptr && named->text() == "Copenhagen";
          },
          30),
        "the Theme tab names the theme brought in");

  // Saved as a preset; the Import menu lists it.
  w.findChild<QAction*>("saveAsPreset")->trigger();
  auto* name = w.findChild<QDialog*>("nameDialog");
  if (name != nullptr)
    lint_layout(name, "name-dialog");
  check(name != nullptr, std::format("a preset is named: {}", w.statusBar()->currentMessage().toStdString()));
  if (name == nullptr)
    return;
  name->findChild<QLineEdit*>("nameField")->setText("Academy");
  name->findChild<QPushButton*>("nameOk")->click();
  const fs::path preset = s.dir / "settings" / "themes" / "academy.toml";
  check(fs::exists(preset) && deck::test::read_file(preset).contains("Copenhagen"),
        "the preset is written in the presets folder");
  check(wait_for([&] { return w.findChild<QAction*>("importPreset:Academy") != nullptr; }, 10),
        "and offered under Import");
  // New Deck lists the preset first among My Themes, its tile built by TeX.
  // A deck made there would open over this one, so the dialog is canceled;
  // session_tests makes one.
  wait_for([&] { return w.findChild<QDialog*>("nameDialog") == nullptr; }, 10);
  w.findChild<QAction*>("newDeck")->trigger();
  if (auto* made = w.findChild<QDialog*>("newDeckDialog"))
  {
    const QString key = "preset:" + QString::fromStdString(preset.string());
    check(made->findChild<QLabel*>("newDeckNoPresets") == nullptr, "a preset saved: no word on how to make one");
    check(made->findChild<QListWidget*>("newDeckSections")->item(1)->text() == "My Themes",
          "My Themes first in the sidebar");
    QListWidgetItem* tile = new_deck_tile(made, key);
    check(tile != nullptr && tile->text() == "Academy" &&
            tile->data(Qt::UserRole + 5).toString() == "Based on Copenhagen",
          "its tile, named, and what it is based on");
    if (tile != nullptr)
    {
      choose_new_deck_tile(made, key);
      check(
        wait_for([&] { return tile->data(Qt::UserRole + 1).toBool() || tile->data(Qt::UserRole + 2).toBool(); }, 120) &&
          tile->data(Qt::UserRole + 1).toBool(),
        std::format("and its picture built: {}", tile->toolTip().toStdString()));
      check(made->findChild<QPushButton*>("createDeck")->isEnabled(), "it can be made");
      look_at(made, "new-deck-presets");
    }
    made->reject();
    wait_for([&] { return w.findChild<QDialog*>("newDeckDialog") == nullptr; }, 10);
  }

  // Saved as a theme file, which the deck loads and builds with. The
  // preset's dialog is deleted late, so the wait for it comes first.
  wait_for([&] { return w.findChild<QDialog*>("nameDialog") == nullptr; }, 10);
  w.findChild<QAction*>("saveAsThemeFile")->trigger();
  name = w.findChild<QDialog*>("nameDialog");
  if (name == nullptr)
    return;
  name->findChild<QLineEdit*>("nameField")->setText("Academy");
  name->findChild<QPushButton*>("nameOk")->click();
  const fs::path sty = s.dir / "deck" / "beamerthemeAcademy.sty";
  check(fs::exists(sty) && deck::test::read_file(sty).contains("\\usetheme{Copenhagen}"),
        "the theme file beside the deck holds the look");
  check(saved("\\usetheme{Academy}\n") && !deck::test::read_file(root).contains("setbeamercolor"),
        "the deck's look is now the one line");
  check(deck::test::read_file(root).contains("\\definecolor{ruby}"), "its color definition stays in the deck too");
  check(ready(), std::format("it builds with the theme file: {}", state(w).toStdString()));

  // A color theme's file copied in and used.
  w.findChild<QAction*>("importThemeFiles")->trigger();
  check(fs::exists(s.dir / "deck" / "beamercolorthemeKit.sty"), "the theme's file copied beside the deck");
  check(saved("\\usecolortheme{Kit}\n"), "and used");
  check(ready(), std::format("and it builds: {}", state(w).toStdString()));

  // A theme the app carries, chosen in the picker, has its files and license
  // copied beside the deck, which builds with it. kmbeamer loads svgcolor,
  // which TinyTeX, used by CI's Windows and macOS jobs, lacks.
  if (const auto lacks = tex_lacks({"svgcolor.sty"}); !lacks.empty())
  {
    std::println("look: Blackboard not tried: this TeX lacks {}", deck::test::font_names(lacks));
  }
  else
  {
    wait_for([&] { return w.findChild<QDialog*>("nameDialog") == nullptr; }, 10);
    w.findChild<QPushButton*>("themeChange")->click();
    auto* chooser = w.findChild<QDialog*>("themePicker");
    check(chooser != nullptr, "the picker opens");
    if (chooser == nullptr)
      return;
    auto* grid = chooser->findChild<QListWidget*>("themeGrid");
    for (int k = 0; k < grid->count(); ++k)
      if (grid->item(k)->data(Qt::UserRole).toString() == "Blackboard")
        grid->setCurrentRow(k);
    check(grid->currentItem() != nullptr && grid->currentItem()->data(Qt::UserRole).toString() == "Blackboard",
          "Blackboard is offered");
    check(grid->currentItem() != nullptr && grid->currentItem()->data(Qt::UserRole + 1).toBool(),
          "with its picture, at once");
    chooser->findChild<QPushButton*>("useTheme")->click();
    for (const char* f :
         {"beamerthemeBlackboard.sty", "kmbeamer_common.sty", "kmbeamer_bg_Blackboard.pdf", "LICENSE-kmbeamer.txt"})
      check(fs::exists(s.dir / "deck" / f), std::format("{} copied beside the deck", f));
    check(saved("\\usetheme{Blackboard}\n"), "and the deck uses it");
    check(wait_for([&] { return state(w).startsWith("Ready") && deck::test::read_file(root).contains("Blackboard"); },
                   300) &&
            ready(),
          std::format("and builds with it: {}", state(w).toStdString()));
  }

  // Another deck with its own theme beside it: the theme's files, and what
  // they load and draw from there, come with the look.
  fs::create_directories(s.dir / "local");
  {
    std::ofstream{s.dir / "local" / "talk.tex", std::ios::binary}
      << "\\documentclass{beamer}\n\\usetheme{Local}\n\\begin{document}\n\\end{document}\n";
    std::ofstream{s.dir / "local" / "beamerthemeLocal.sty", std::ios::binary}
      << "\\RequirePackage{localhelper}\n\\usecolortheme{LocalColour}\n"
         "\\pgfdeclareimage[width=1cm]{logo}{logo}\n\\logo{\\pgfuseimage{logo}}\n";
    std::ofstream{s.dir / "local" / "beamercolorthemeLocalColour.sty", std::ios::binary}
      << "\\setbeamercolor{structure}{fg=teal}\n";
    std::ofstream{s.dir / "local" / "localhelper.sty", std::ios::binary} << "\\ProvidesPackage{localhelper}\n";
    std::ofstream{s.dir / "local" / "unrelated.sty", std::ios::binary} << "% not used\n";
    QImage logo{8, 8, QImage::Format_RGB32};
    logo.fill(Qt::darkCyan);
    logo.save(QString::fromStdString((s.dir / "local" / "logo.png").string()));
  }
  chosen_deck = s.dir / "local" / "talk.tex";
  check(ready(), "built before the second import");
  w.findChild<QAction*>("importFromDeck")->trigger();
  auto* local_review = w.findChild<QDialog*>("lookReview");
  check(local_review != nullptr, "the review again");
  if (local_review == nullptr)
    return;
  auto* local_files = local_review->findChild<QListWidget*>("lookFiles");
  QStringList named;
  if (local_files != nullptr)
    for (int k = 0; k < local_files->count(); ++k)
      named << local_files->item(k)->text();
  check(named == QStringList{"beamerthemeLocal.sty", "beamercolorthemeLocalColour.sty", "localhelper.sty", "logo.png"},
        std::format("the files its theme uses, listed: {}", named.join(" / ").toStdString()));
  local_review->findChild<QPushButton*>("applyLook")->click();
  for (const char* f : {"beamerthemeLocal.sty", "beamercolorthemeLocalColour.sty", "localhelper.sty", "logo.png"})
    check(fs::exists(s.dir / "deck" / f), std::format("{} copied beside the deck", f));
  check(!fs::exists(s.dir / "deck" / "unrelated.sty"), "a file it does not use is left");
  check(saved("\\usetheme{Local}\n"), "and the deck uses the theme");
  check(wait_for([&] { return state(w).startsWith("Ready") && deck::test::read_file(root).contains("Local"); }, 300) &&
          ready(),
        std::format("and builds with it: {}", state(w).toStdString()));
}

void run_new_from_template()
{
  const Scratch s;
  fs::create_directories(s.dir / "decks");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.findChild<QAction*>("newDeck")->trigger();
  auto* dialog = w.findChild<QDialog*>("newDeckDialog");
  check(dialog != nullptr, "New Deck asks");
  if (dialog == nullptr)
    return;
  dialog->findChild<QLineEdit*>("newDeckTitle")->setText("Group Meeting");
  dialog->findChild<QLineEdit*>("newDeckAuthor")->setText("A. Person");
  check(new_deck_tile(dialog, "template:michaillat") != nullptr && new_deck_tile(dialog, "template:klb2") != nullptr,
        "two whole decks to start from, among the themes");
  dialog->resize(1240, 860);
  QApplication::processEvents();
  check(choose_new_deck_tile(dialog, "template:klb2"), "one chosen");
  QApplication::processEvents();
  check(dialog->findChild<QListWidget*>("newDeckSections")->currentItem()->text() == "Whole Decks",
        "the page scrolled to it, and the sidebar with it");
  check(!dialog->findChild<QComboBox*>("newDeckLayout")->isEnabled(),
        "a whole deck brings its own files: no layout to choose");
  check(!new_deck_tile(dialog, "template:klb2")->icon().isNull(), "its own first page shown, at once");
  look_at(dialog, "new-from-template");
  dialog->findChild<QLineEdit*>("newDeckPlace")->setText(QString::fromStdString((s.dir / "decks").string()));
  check(
    dialog->findChild<QLabel*>("newDeckPreview")->text().endsWith(QDir::toNativeSeparators("group-meeting/main.tex")),
    "it makes main.tex in a folder named from the title");
  dialog->findChild<QPushButton*>("createDeck")->click();
  const fs::path folder = s.dir / "decks" / "group-meeting";
  for (const char* f : {"main.tex", "setup-beamer.tex", "example-content.tex", "logo.png", "LICENSE-klb2.txt"})
    check(fs::exists(folder / f), std::format("{} written", f));
  const std::string root = deck::test::read_file(folder / "main.tex");
  check(root.contains("\\title{Group Meeting}") && root.contains("\\author{A. Person}") &&
          root.contains("aspectratio=169"),
        "the title and author in the template's own commands");
  // Its packages are not in every TeX: TinyTeX, which CI's Windows and
  // macOS jobs use, lacks four.
  if (const auto lacks = tex_lacks({"isodate.sty", "dsfont.sty", "FiraMono.sty", "pgfplots.sty"}); !lacks.empty())
  {
    std::println("template: its build not tried: this TeX lacks {}", deck::test::font_names(lacks));
    return;
  }
  check(built(w, 300), std::format("the new deck opens and builds: {}", state(w).toStdString()));
}

void run_licenses()
{
  const Scratch s;
  deck::app::WindowOptions options;
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.show();
  w.findChild<QAction*>("showLicenses")->trigger();
  auto* dialog = w.findChild<QDialog*>("licensesDialog");
  if (dialog != nullptr)
    lint_layout(dialog, "licenses");
  check(dialog != nullptr, "Help ▸ Third-Party Licenses opens");
  if (dialog == nullptr)
    return;
  auto* list = dialog->findChild<QListWidget*>("licenseFiles");
  auto* text = dialog->findChild<QTextBrowser*>("licenseText");
  check(list->count() > 50 && list->item(0)->text() == "Overview",
        std::format("the overview, then every text: {}", list->count()));
  check(text->toPlainText().contains("Third-party notices") && text->toPlainText().contains("PDFium") &&
          text->toPlainText().contains("OpenSSL"),
        "the overview names what is in the app");
  for (const char* wanted : {"qt/LICENSES/LGPL-3.0-only.txt", "pdfium/licenses/pdfium.txt", "openssl/LICENSE.txt",
                             "llvm/LICENSE.TXT", "glaze/LICENSE", "boost/LICENSE_1_0.txt"})
  {
    const auto found = list->findItems(wanted, Qt::MatchExactly);
    check(found.size() == 1, std::format("{} is listed", wanted));
    if (found.size() != 1)
      continue;
    list->setCurrentItem(found[0]);
    check(text->toPlainText().size() > 500, std::format("{} is shown", wanted));
  }
  dialog->reject();
  w.findChild<QAction*>("about")->trigger();
  auto* about = w.findChild<QMessageBox*>("aboutBox");
  check(about != nullptr && about->text().contains("Beamer Builder") &&
          about->findChild<QPushButton*>("aboutLicenses") != nullptr,
        "About names the app and leads to the licenses");
  if (about != nullptr)
    about->close();
}

void run_new_deck()
{
  const Scratch s;
  fs::create_directories(s.dir / "decks");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  // A logo from outside the deck, for the title graphic's Picture… button.
  fs::create_directories(s.dir / "pictures");
  {
    QImage logo{64, 32, QImage::Format_RGB32};
    logo.fill(Qt::darkBlue);
    logo.save(QString::fromStdString((s.dir / "pictures" / "logo.png").string()));
  }
  options.choose_image = [&] { return QString::fromStdString((s.dir / "pictures" / "logo.png").string()); };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  auto open_dialog = [&]() -> QDialog* {
    w.findChild<QAction*>("newDeck")->trigger();
    return w.findChild<QDialog*>("newDeckDialog");
  };
  auto* add = w.findChild<QToolButton*>("addFrame");
  check(add != nullptr && !add->isEnabled(), "no deck open: the + is off");
  auto* welcome = w.findChild<QWidget*>("welcome");
  check(welcome != nullptr && welcome->isVisible(), "no deck open: New Deck and Open on the slide");
  if (welcome != nullptr)
  {
    const QRect r = welcome->geometry();
    const QWidget* slide = w.findChild<QWidget*>("slide");
    check(slide->rect().contains(r), "inside the slide's area");
    if (const QString shots = qEnvironmentVariable("DECK_APP_SHOTS"); !shots.isEmpty())
      const_cast<QWidget*>(slide)->grab().save(shots + "/welcome.png");
    welcome->findChild<QPushButton*>("welcomeNewDeck")->click();
  }
  QDialog* dialog = w.findChild<QDialog*>("newDeckDialog");
  check(dialog != nullptr, "its New Deck… asks for the deck");
  if (dialog == nullptr)
    dialog = open_dialog();
  check(dialog != nullptr && dialog->isVisible(), "File ▸ New Deck asks");
  if (dialog == nullptr)
    return;
  auto* title = dialog->findChild<QLineEdit*>("newDeckTitle");
  auto* folder = dialog->findChild<QLineEdit*>("newDeckFolder");
  auto* place = dialog->findChild<QLineEdit*>("newDeckPlace");
  auto* create = dialog->findChild<QPushButton*>("createDeck");
  title->setText("Quarterly Review");
  check(folder->text() == "quarterly-review",
        std::format("the folder is named from the title: {}", folder->text().toStdString()));
  title->setText("Bad }");
  check(!create->isEnabled(), "a title TeX would misread: Create is off");
  title->setText("Quarterly Review");
  auto* layout = dialog->findChild<QComboBox*>("newDeckLayout");
  layout->setCurrentIndex(layout->findText("A file per section"));
  std::size_t tiles = 0;
  for (auto* grid : dialog->findChildren<QListWidget*>("newDeckTheme"))
    tiles += static_cast<std::size_t>(grid->count());
  check(tiles == 18 + 2 && dialog->findChildren<QListWidget*>("newDeckTheme").size() == 4,
        std::format("every theme and whole deck as a tile, in four sections: {}", tiles));
  check(choose_new_deck_tile(dialog, "Madrid"), "Madrid chosen");
  auto tile_drawn = [&](const char* name) {
    const QListWidgetItem* item = new_deck_tile(dialog, name);
    return item != nullptr && item->data(Qt::UserRole + 1).toBool();
  };
  check(wait_for([&] { return tile_drawn("Madrid") && tile_drawn("Boadilla") && tile_drawn("Notebook"); }, 180),
        "every tile drawn");
  check(new_deck_tile(dialog, "Madrid")->data(Qt::UserRole + 4).value<QPixmap>().isNull() == false,
        "and a frame of it to show when hovered");
  // No presets yet: My Themes, last, says how to make one.
  auto* sections = dialog->findChild<QListWidget*>("newDeckSections");
  check(sections->item(sections->count() - 1)->text() == "My Themes" &&
          dialog->findChild<QLabel*>("newDeckNoPresets") != nullptr &&
          dialog->findChild<QLabel*>("newDeckNoPresets")->text().contains("As a Preset"),
        "no presets: My Themes says how to make one");
  dialog->resize(1240, 860);
  QApplication::processEvents();
  look_at(dialog, "new-deck");
  place->setText(QString::fromStdString((s.dir / "decks").string()));
  check(dialog->findChild<QLabel*>("newDeckPreview")
          ->text()
          .endsWith(QDir::toNativeSeparators("quarterly-review/main.tex")),
        "it says the file it makes");
  create->click();
  const fs::path root = s.dir / "decks" / "quarterly-review" / "main.tex";
  check(fs::exists(root) && fs::exists(s.dir / "decks" / "quarterly-review" / "sections") &&
          fs::exists(s.dir / "decks" / "quarterly-review" / "images"),
        "Create writes the sections layout");
  check(deck::test::read_file(root).contains("\\usetheme{Madrid}"), "with the theme chosen");
  check(wait_for([&] { return w.findChild<QDialog*>("newDeckDialog") == nullptr; }, 5), "the dialog closes");
  const bool ready = wait_for([&] { return state(w).startsWith("Ready"); }, 300);
  check(ready, std::format("and the new deck opens and builds: {}", state(w).toStdString()));
  auto* frames = w.findChild<QTreeWidget*>("frames");
  check(frames->property("frameCount").toInt() == 3, "three frames");
  check(welcome != nullptr && !welcome->isVisible(), "a deck open: the buttons go");

  // The title page's date, unset and so \today, is edited in place. The
  // title's editor is as wide as the page and centered, as Madrid sets it.
  {
    auto* slide = w.findChild<QWidget*>("slide");
    auto word_at = [&](const QString& wanted) {
      for (const QString& word : slide->property("words").toStringList())
      {
        const QStringList parts = word.split(' ');
        if (parts.size() == 3 && parts[0] == wanted)
        {
          const double scale = slide->property("pageScale").toDouble();
          return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + parts[1].toDouble() * scale),
                        static_cast<int>(slide->property("pageOriginY").toDouble() + parts[2].toDouble() * scale)};
        }
      }
      return QPoint{};
    };
    w.show_page(1);
    wait_for([&] { return slide->property("page").toInt() == 1; }, 30);
    const QString month = QLocale{QLocale::English}.toString(QDate::currentDate(), "MMMM");
    const QPoint date_at = word_at(month);
    check(!date_at.isNull(), std::format("today's date is on the title page ({})", month.toStdString()));
    auto* editor = w.findChild<QTextEdit*>("inPlace");
    if (!date_at.isNull() && editor != nullptr)
    {
      QTest::mouseClick(slide, Qt::LeftButton, {}, date_at);
      QTest::mouseDClick(slide, Qt::LeftButton, {}, date_at);
      const QString today = QLocale{QLocale::English}.toString(QDate::currentDate(), "MMMM d, yyyy");
      check(editor->isVisible() && editor->toPlainText() == today,
            std::format("the date opens as the page shows it: '{}'", editor->toPlainText().toStdString()));
      QTest::keyClick(editor, Qt::Key_Return);
      QTest::qWait(300);
      check(!w.isWindowModified() && deck::test::read_file(root).contains("\\date{\\today}"),
            "left as it was: nothing written, the date still today's");
      QTest::mouseDClick(slide, Qt::LeftButton, {}, date_at);
      if (editor->isVisible())
      {
        editor->selectAll();
        QTest::keyClicks(editor, "Spring 2027");
        QTest::keyClick(editor, Qt::Key_Return);
        check(wait_for([&] { return w.isWindowModified(); }, 30), "a date typed: the deck changes");
        w.findChild<QAction*>("save")->trigger();
        check(wait_for([&] { return deck::test::read_file(root).contains("\\date{Spring 2027}"); }, 30),
              "and its \\date is written");
        check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "and built");
      }
    }
    const QPoint title_at = word_at("Quarterly");
    if (!title_at.isNull() && editor != nullptr)
    {
      QTest::mouseClick(slide, Qt::LeftButton, {}, title_at);
      QTest::mouseDClick(slide, Qt::LeftButton, {}, title_at);
      check(editor->isVisible() && editor->width() > slide->property("pageScale").toDouble() * 300,
            std::format("the title's editor reaches across the page: {} px", editor->width()));
      check(editor->document()->begin().blockFormat().alignment() & Qt::AlignHCenter,
            "its text centered, as the page sets it");
      QTest::keyClick(editor, Qt::Key_Escape);
    }
  }

  // The title graphic: a picture chosen, copied into the deck, written as
  // TeX; the deck builds with it.
  {
    auto* pick = w.findChild<QPushButton*>("format:deck.titlegraphic:titlegraphic:picture");
    check(pick != nullptr, "the title graphic has a Picture… button");
    if (pick != nullptr)
    {
      pick->click();
      check(wait_for([&] { return w.isWindowModified(); }, 30), "a picture chosen: the deck changes");
      w.findChild<QAction*>("save")->trigger();
      const fs::path deck_folder = root.parent_path();
      check(wait_for(
              [&] {
                return deck::test::read_file(root).contains(
                  "\\titlegraphic{\\includegraphics[height=1.5cm]{images/logo.png}}");
              },
              30),
            "written as \\titlegraphic{\\includegraphics…}");
      check(fs::exists(deck_folder / "images" / "logo.png"), "the picture copied into the deck's images");
      check(wait_for([&] { return state(w).startsWith("Ready"); }, 300),
            std::format("and the deck builds with it: {}", state(w).toStdString()));
    }
  }

  // The same again: refused, said in the dialog, nothing written over.
  dialog = open_dialog();
  if (dialog == nullptr)
    return;
  dialog->findChild<QLineEdit*>("newDeckTitle")->setText("Quarterly Review");
  layout = dialog->findChild<QComboBox*>("newDeckLayout");
  layout->setCurrentIndex(layout->findText("A file per section"));
  dialog->findChild<QLineEdit*>("newDeckPlace")->setText(QString::fromStdString((s.dir / "decks").string()));
  const std::string before = deck::test::read_file(root);
  dialog->findChild<QPushButton*>("createDeck")->click();
  auto* error = dialog->findChild<QLabel*>("newDeckError");
  check(error->isVisible() && error->text().contains("already there") && dialog->isVisible(),
        std::format("a deck already there: said, the dialog stays: {}", error->text().toStdString()));
  check(deck::test::read_file(root) == before, "and its files are as they were");
  dialog->reject();
}

void run_frames_list()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "frames.tex";
  {
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass{beamer}\n"
           "\\begin{document}\n"
           "\\begin{frame}{One}\n  First.\n\\end{frame}\n\n"
           "\\begin{frame}{Two}\n  Second.\n\\end{frame}\n\n"
           "\\begin{frame}{Three}\n  Third.\n\\end{frame}\n"
           "\\end{document}\n";
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  const bool ready = wait_for([&] { return state(w).startsWith("Ready"); }, 300);
  check(ready, std::format("the three-frame deck builds: {}", state(w).toStdString()));
  if (!ready)
    return;
  check(w.windowTitle().contains("Beamer Builder") || w.windowFilePath().endsWith("frames.tex"),
        "the window is Beamer Builder's");
  auto* frames = w.findChild<QTreeWidget*>("frames");
  auto titles = [&] {
    QStringList out;
    for (int i = 0; i < frames->topLevelItemCount(); ++i)
      out << frames->topLevelItem(i)->text(0);
    return out.join(" / ").toStdString();
  };
  auto row_is = [&](int row, const char* text) {
    return frames->topLevelItemCount() > row && frames->topLevelItem(row)->text(0).startsWith(text);
  };

  // + with frame 2 selected: a new frame 3.
  frames->setCurrentItem(frames->topLevelItem(1));
  auto* add = w.findChild<QToolButton*>("addFrame");
  check(add != nullptr && add->isVisibleTo(&w), "a + under the Frames list");
  if (add != nullptr)
  {
    check(add->isEnabled() && add->popupMode() == QToolButton::DelayedPopup && add->sizeHint().width() <= 30,
          std::format("one small button, no arrow beside it: {} wide", add->sizeHint().width()));
    // DECK_APP_SHOTS=<folder>: a picture of the bar, to look at.
    if (const QString shots = qEnvironmentVariable("DECK_APP_SHOTS"); !shots.isEmpty())
      w.findChild<QWidget*>("framesBar")->grab().save(shots + "/frames-bar.png");
  }
  if (add == nullptr)
    return;
  // Every thumbnail drawn first, to see them kept.
  check(wait_for(
          [&] {
            for (int k = 0; k < frames->topLevelItemCount(); ++k)
              if (frames->topLevelItem(k)->icon(0).isNull())
                return false;
            return true;
          },
          60),
        "each frame's thumbnail drawn");
  add->click();
  check(wait_for([&] { return frames->topLevelItemCount() == 4 && row_is(2, "3  New frame"); }, 30),
        std::format("+ adds a frame after the selected one: {}", titles()));
  // Listed before it is built: the frames not changed keep their pictures
  // meanwhile, rather than the list going blank until TeX is done.
  if (frames->topLevelItemCount() == 4 && !state(w).startsWith("Ready"))
    check(!frames->topLevelItem(0)->icon(0).isNull() && !frames->topLevelItem(1)->icon(0).isNull() &&
            !frames->topLevelItem(3)->icon(0).isNull(),
          "while it builds, the other frames keep their thumbnails");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300), "and it builds");

  // Right-click on frame 1: New Frame Before.
  auto menu_on = [&](int row) -> QMenu* {
    const QPoint at = frames->visualItemRect(frames->topLevelItem(row)).center();
    emit frames->customContextMenuRequested(at);
    return w.findChild<QMenu*>("framesMenu");
  };
  QMenu* menu = menu_on(0);
  check(menu != nullptr, "a right-click on a frame opens its menu");
  if (menu == nullptr)
    return;
  QStringList items;
  for (QAction* a : menu->actions())
    if (!a->isSeparator())
      items << a->text();
  check(items.join(", ") ==
          "New Frame Before, New Frame After, New Section Before…, New Subsection Before…, Duplicate, Copy Frame, "
          "Paste Frame After, Move Up, Move Down, Delete…",
        std::format("its items: {}", items.join(", ").toStdString()));
  for (QAction* a : menu->actions())
    if (a->objectName() == "menuNewFrameBefore")
      a->trigger();
  menu->close();
  check(
    wait_for([&] { return frames->topLevelItemCount() == 5 && row_is(0, "1  New frame") && row_is(1, "2  One"); }, 30),
    std::format("a frame before the first: {}", titles()));

  // Duplicate (Edit menu) the selected frame, now the new frame 1.
  w.findChild<QAction*>("duplicateFrame")->trigger();
  check(wait_for([&] { return frames->topLevelItemCount() == 6 && row_is(1, "2  New frame"); }, 30),
        std::format("duplicated, just after it: {}", titles()));

  // Delete asks; Cancel keeps it, Delete takes it out.
  w.findChild<QAction*>("deleteFrameAction")->trigger();
  auto* question = w.findChild<QMessageBox*>("deleteFrameQuestion");
  check(question != nullptr && question->text().contains("Delete frame 2"),
        std::format("Delete asks first: {}", question ? question->text().toStdString() : ""));
  if (question == nullptr)
    return;
  check(question->defaultButton() == question->findChild<QPushButton*>("keepFrame"), "Cancel is the default");
  question->findChild<QPushButton*>("keepFrame")->click();
  QApplication::processEvents();
  check(frames->topLevelItemCount() == 6, "Cancel: nothing deleted");
  w.findChild<QAction*>("deleteFrameAction")->trigger();
  question = nullptr;
  check(wait_for([&] { return (question = w.findChild<QMessageBox*>("deleteFrameQuestion")) != nullptr; }, 5),
        "asked again");
  if (question == nullptr)
    return;
  question->findChild<QPushButton*>("deleteFrame")->click();
  check(wait_for([&] { return frames->topLevelItemCount() == 5; }, 30),
        std::format("Delete: the frame is gone: {}", titles()));
  w.findChild<QAction*>("save")->trigger();
  check(wait_for(
          [&] {
            const std::string b = deck::test::read_file(root);
            std::size_t n = 0;
            for (std::size_t at = b.find("\\begin{frame}"); at != std::string::npos;
                 at = b.find("\\begin{frame}", at + 1))
              ++n;
            return n == 5 && b.find("{New frame}") < b.find("{One}");
          },
          30),
        "saved: five frames, the new one first");
}

/// Sections in a one-file deck: Insert ▸ New Section… named in place, a
/// subsection from a frame's menu, renaming by double-click, and deleting by
/// key or menu, the slide's menu included.
void run_sections_one_file(const Scratch& s)
{
  const fs::path root = s.dir / "one" / "talk.tex";
  fs::create_directories(root.parent_path());
  std::ofstream{root, std::ios::binary} << "\\documentclass{beamer}\n\\begin{document}\n\\section{Intro}\n"
                                           "\\begin{frame}{One}\n  First.\n\\end{frame}\n\n"
                                           "\\begin{frame}{Two}\n  Second.\n\\end{frame}\n\\end{document}\n";
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 800);
  w.show();
  w.activateWindow();
  w.open(QString::fromStdString(root.string()));
  auto* frames = w.findChild<QTreeWidget*>("frames");
  check(built(w, 300), std::format("the sections deck builds: {}", state(w).toStdString()));
  check(frame_rows(frames) == "§ Intro / 1  One / 2  Two" && row_named(frames, "§ Intro")->font(0).bold(),
        std::format("a section's row before its frames, bold: {}", frame_rows(frames)));
  auto saved = [&](const std::string& want) {
    w.findChild<QAction*>("save")->trigger();
    return wait_for(
      [&] {
        const auto bytes = deck::test::read_file_if_there(root);
        return bytes && bytes->contains(want);
      },
      30);
  };

  // Insert ▸ New Section… with frame 2 selected: named in place at once.
  frames->setCurrentItem(row_named(frames, "2  Two"));
  w.findChild<QAction*>("insertSection")->trigger();
  QLineEdit* editor = row_editor(frames);
  check(editor != nullptr && editor->text() == "New section" && editor->selectedText() == "New section" &&
          frames->currentItem() == row_named(frames, "§ New section"),
        std::format("the new section's row, its title selected to type over: {}", frame_rows(frames)));
  look_at(&w, "sections-rename");
  if (editor == nullptr)
    return;
  QTest::keyClicks(editor, "Results");
  QTest::keyClick(editor, Qt::Key_Return);
  const bool renamed = wait_for([&] { return row_named(frames, "§ Results") != nullptr; }, 30) &&
                       saved("\\end{frame}\n\n\\section{Results}\n\n\\begin{frame}{Two}");
  check(renamed, std::format("typed and Return: renamed, before frame 2: {}", frame_rows(frames)));
  look_at(&w, "sections-renamed");
  check(built(w, 300), "and it builds");

  // A frame's menu: New Subsection Before…, Escape keeps its first title.
  emit frames->customContextMenuRequested(frames->visualItemRect(row_named(frames, "1  One")).center());
  QMenu* menu = frames->findChild<QMenu*>("framesMenu");
  QAction* sub = menu != nullptr ? menu->findChild<QAction*>("menuNewSubsectionBefore") : nullptr;
  check(sub != nullptr && menu->findChild<QAction*>("menuNewSectionBefore") != nullptr,
        "a frame's menu: New Section Before…, New Subsection Before…");
  if (menu == nullptr || sub == nullptr)
    return;
  look_at(menu, "sections-frame-menu");
  settle_under_menu();
  menu->close();
  sub->trigger();
  editor = row_editor(frames);
  if (editor != nullptr)
    QTest::keyClick(editor, Qt::Key_Escape);
  const bool kept = editor != nullptr &&
                    wait_for([&] { return row_named(frames, "    § New subsection") != nullptr; }, 30) &&
                    saved("\\section{Intro}\n\\subsection{New subsection}\n\n\\begin{frame}{One}");
  check(kept, std::format("Escape: the subsection as first written, indented: {}", frame_rows(frames)));
  w.findChild<QAction*>("undo")->trigger();
  check(wait_for([&] { return row_named(frames, "    § New subsection") == nullptr; }, 30),
        std::format("undone in one step: {}", frame_rows(frames)));

  // A double-click on a section's row renames it; Escape leaves it.
  check(built(w, 300), "built again");
  const QPoint at = frames->visualItemRect(row_named(frames, "§ Results")).center();
  // A press and a release, then the double-click: QTest sends the
  // double-click alone, which a tree takes for a first press.
  QTest::mouseClick(frames->viewport(), Qt::LeftButton, {}, at);
  QTest::mouseDClick(frames->viewport(), Qt::LeftButton, {}, at);
  editor = row_editor(frames);
  check(editor != nullptr && editor->text() == "Results",
        std::format("a double-click opens the section's title ({}; current '{}')",
                    editor != nullptr ? editor->text().toStdString() : "no editor",
                    frames->currentItem() != nullptr ? frames->currentItem()->text(0).toStdString() : ""));
  if (editor != nullptr)
    QTest::keyClick(editor, Qt::Key_Escape);

  // Its menu: Rename Section, Delete Section; then the Delete key.
  emit frames->customContextMenuRequested(at);
  menu = frames->findChild<QMenu*>("framesMenu");
  QAction* del = menu != nullptr ? menu->findChild<QAction*>("menuDeleteSection") : nullptr;
  check(del != nullptr && menu->findChild<QAction*>("menuRenameSection") != nullptr &&
          menu->findChild<QAction*>("menuNewFrameBefore") == nullptr,
        "a section's menu: Rename Section and Delete Section, nothing of a frame's");
  if (menu != nullptr)
    menu->close();
  if (del != nullptr)
    del->trigger();
  check(wait_for([&] { return row_named(frames, "§ Results") == nullptr; }, 30) &&
          saved("\\end{frame}\n\n\\begin{frame}{Two}"),
        std::format("Delete Section: its line gone: {}", frame_rows(frames)));
  // Built first: a build landing puts the slide's frame row current.
  check(built(w, 300), "built after the delete");
  w.activateWindow();
  wait_for([&] { return w.isActiveWindow(); }, 5);
  frames->setFocus();
  frames->setCurrentItem(row_named(frames, "§ Intro"));
  check(QApplication::focusWidget() == frames, "the Frames list takes the keyboard");
  QTest::keyClick(frames, Qt::Key_Delete);
  check(wait_for([&] { return row_named(frames, "§ Intro") == nullptr; }, 30) &&
          saved("\\begin{document}\n\\begin{frame}{One}"),
        std::format("the Delete key on a section's row: its line gone, no question: {}", frame_rows(frames)));

  // The slide's menu has them too.
  check(built(w, 300), "built again");
  auto* slide = w.findChild<QWidget*>("slide");
  w.show_page(1);
  QContextMenuEvent e{QContextMenuEvent::Mouse, QPoint{5, 5}, slide->mapToGlobal(QPoint{5, 5})};
  QApplication::sendEvent(slide, &e);
  QMenu* on_slide = nullptr;
  wait_for(
    [&] {
      for (auto* m : slide->findChildren<QMenu*>("slideMenu"))
        if (m->isVisible())
          on_slide = m;
      return on_slide != nullptr;
    },
    5);
  check(on_slide != nullptr && on_slide->findChild<QAction*>("slideMenuNewSection") != nullptr &&
          on_slide->findChild<QAction*>("slideMenuNewSubsection") != nullptr,
        "the slide's menu: New Section Before…, New Subsection Before…");
  if (on_slide != nullptr)
    on_slide->close();
}

/// Delete Section from a section row's menu in the Frames list.
void delete_section_row(QTreeWidget* frames, const QString& name)
{
  QTreeWidgetItem* row = row_named(frames, name);
  if (row == nullptr)
    return;
  emit frames->customContextMenuRequested(frames->visualItemRect(row).center());
  QMenu* menu = frames->findChild<QMenu*>("framesMenu");
  QAction* del = menu != nullptr ? menu->findChild<QAction*>("menuDeleteSection") : nullptr;
  if (menu != nullptr)
    menu->close();
  if (del != nullptr)
    del->trigger();
}

/// Sections in a deck of a file per section. A new section is one line in
/// the root, before the section file's include; Delete Section removes only
/// that line and keeps the frames.
void run_sections_files(const Scratch& s)
{
  const fs::path dir = s.dir / "split";
  fs::create_directories(dir / "sections");
  std::ofstream{dir / "main.tex", std::ios::binary}
    << "\\documentclass{beamer}\n\\usepackage{import}\n\\begin{document}\n\\import{sections/}{01-intro}\n"
       "\\end{document}\n";
  const fs::path intro = dir / "sections" / "01-intro.tex";
  std::ofstream{intro, std::ios::binary} << "\\section{Intro}\n\n\\begin{frame}{One}\n  First.\n\\end{frame}\n";
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds-split").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 800);
  w.show();
  w.activateWindow();
  w.open(QString::fromStdString((dir / "main.tex").string()));
  auto* frames = w.findChild<QTreeWidget*>("frames");
  check(built(w, 300), std::format("the deck of section files builds: {}", state(w).toStdString()));
  frames->setCurrentItem(row_named(frames, "1  One"));
  w.findChild<QAction*>("insertSection")->trigger();
  QLineEdit* editor = row_editor(frames);
  check(editor != nullptr && frames->currentItem() == row_named(frames, "§ New section") &&
          frame_rows(frames) == "§ New section / § Intro / 1  One" &&
          std::distance(fs::directory_iterator{dir / "sections"}, fs::directory_iterator{}) == 1,
        std::format("the new section's row selected, before the section file's, no file made: {}", frame_rows(frames)));
  if (editor != nullptr)
  {
    QTest::keyClicks(editor, "Method");
    QTest::keyClick(editor, Qt::Key_Return);
  }
  check(wait_for([&] { return row_named(frames, "§ Method") != nullptr; }, 30), "renamed in place");
  look_at(&w, "sections-file");
  w.findChild<QAction*>("save")->trigger();
  check(wait_for(
          [&] {
            return deck::test::read_file(dir / "main.tex")
              .contains("\\begin{document}\n\\section{Method}\n\\import{sections/}{01-intro}\n");
          },
          30) &&
          deck::test::read_file(intro) == "\\section{Intro}\n\n\\begin{frame}{One}\n  First.\n\\end{frame}\n",
        "saved: the line in the root, before the section file's include");
  check(built(w, 300), "built with the new section");
  delete_section_row(frames, "§ Intro");
  check(wait_for([&] { return frame_rows(frames) == "§ Method / 1  One"; }, 30) &&
          w.statusBar()->currentMessage().startsWith("The section is removed."),
        std::format("Delete Section on the section file's: its line gone, its frame in the section before: {} ('{}')",
                    frame_rows(frames), w.statusBar()->currentMessage().toStdString()));
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return deck::test::read_file(intro) == "\n\\begin{frame}{One}\n  First.\n\\end{frame}\n"; }, 30),
        "saved: only the \\section line taken out of the section file");
}

void run_sections()
{
  const Scratch s;
  run_sections_one_file(s);
  run_sections_files(s);
}

/// Frames made by \AtBeginSection and its relatives are listed in place,
/// grayed, and a click on one shows the hook. The written frames keep their
/// own slides.
void run_hooks(const fs::path& corpus)
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  fs::copy(corpus / "section-hooks" / "section-hooks.tex", s.dir / "deck");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  options.choose_image = [&] { return QString::fromStdString((s.dir / "deck" / "figures" / "pic.png").string()); };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString((s.dir / "deck" / "section-hooks.tex").string()));
  auto* slide = w.findChild<QWidget*>("slide");
  auto* frames = w.findChild<QTreeWidget*>("frames");
  auto* source = w.findChild<QPlainTextEdit*>("source");
  const bool ready = wait_for([&] { return state(w).startsWith("Ready"); }, 300);
  check(ready, std::format("the hooks deck builds: {}", state(w).toStdString()));
  if (!ready)
    return;

  // Each \part, \section and \subsection a row of its own, before the
  // frames its hook makes.
  check(frames->topLevelItemCount() == 16,
        std::format("ten frames listed, five written, five made, and six sections: {}", frame_rows(frames)));
  const QString part = frames->topLevelItem(2)->text(0);
  const QString contents = frames->topLevelItem(4)->text(0);
  check(frames->topLevelItem(1)->text(0) == "§ First part" && part.contains("AtBeginPart") &&
          frames->topLevelItem(3)->text(0) == "§ Square roots" && contents.contains("Contents") &&
          contents.contains("AtBeginSection") && frames->topLevelItem(8)->text(0) == "    § Before the hook",
        std::format("the made frames name their hook, after their section: {}", frame_rows(frames)));
  check(frames->topLevelItem(5)->text(0).startsWith("2  Roots"), "written frames keep their numbers");
  check(frames->topLevelItem(13)->text(0).contains("\n     Slides ") &&
          frames->topLevelItem(15)->text(0).startsWith("5  Tau\n     Slides "),
        "and each has its own slides");

  // A click on a made frame: the hook, in the pane; nothing selected.
  w.show_page(3);
  check(wait_for([&] { return slide->property("page").toInt() == 3; }, 30), "slide 3 is drawn");
  QTest::mouseClick(slide, Qt::LeftButton, {}, slide->rect().center());
  check(slide->property("located").toString() == "section-hooks.tex:6",
        std::format("a made frame points at its hook: {}", slide->property("located").toString().toStdString()));
  check(slide->property("selection").toString().isEmpty(), "and selects no frame");
  check(source->textCursor().selectedText().startsWith("\\AtBeginSection"), "the hook is selected in the pane");

  // The written frame after it is frame 2, not frame 3.
  w.show_page(4);
  check(wait_for([&] { return slide->property("page").toInt() == 4; }, 30), "slide 4 is drawn");
  check(slide->property("selection").toString() == "frame" && source->toPlainText().contains("square root of two"),
        "slide 4 is frame 2's, Roots");

  // Insert: a frame after frame 2, selected, and shown
  // once it is built; then text and an image in it.
  w.findChild<QAction*>("insertFrame")->trigger();
  check(wait_for([&] { return frames->topLevelItemCount() == 17; }, 30), "a frame is added");
  check(frames->topLevelItem(6)->text(0).startsWith("3  New frame"),
        std::format("after Roots, as frame 3: {}", frames->topLevelItem(6)->text(0).toStdString()));
  check(
    wait_for([&] { return slide->property("page").toInt() == 5 && slide->property("selection").toString() == "frame"; },
             300),
    "and shown, selected, once it has a slide");
  check(w.isWindowModified() && !deck::test::read_file(s.dir / "deck" / "section-hooks.tex").contains("New frame"),
        "unsaved");
  w.findChild<QAction*>("insertText")->trigger();
  check(wait_for([&] { return source->toPlainText().contains("New text."); }, 30), "text in the new frame");
  check(wait_for([&] { return slide->property("selection").toString() == "block 1"; }, 30), "and selected");
  w.findChild<QAction*>("insertImage")->trigger();
  check(
    wait_for([&] { return source->toPlainText().contains("\\includegraphics[width=0.8\\textwidth]{figures/pic.png}"); },
             30),
    "an image, its file named from the deck's folder");
  // All three undone.
  auto* undo = w.findChild<QAction*>("undo");
  for (int k = 0; k < 3; ++k)
    undo->trigger();
  check(wait_for([&] { return frames->topLevelItemCount() == 16 && !w.isWindowModified(); }, 60),
        "undone: the deck as it was");
}

/// Find and Replace across a deck of several files. Whole Deck goes on into
/// the next file and This File stays in one; Replace All is one step to undo.
void run_find_deck()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "main.tex";
  const fs::path one = s.dir / "deck" / "one.tex";
  const fs::path two = s.dir / "deck" / "two.tex";
  check(deck::engine::write_file(root, "\\documentclass{beamer}\n"
                                       "\\begin{document}\n"
                                       "\\input{one}\n"
                                       "\\input{two}\n"
                                       "\\end{document}\n")
            .has_value() &&
          deck::engine::write_file(one, "\\begin{frame}{Results}\n"
                                        "  Apples here.\n"
                                        "\\end{frame}\n"
                                        "\n"
                                        "\\begin{frame}{Second}\n"
                                        "  Pears here.\n"
                                        "\\end{frame}\n")
            .has_value() &&
          deck::engine::write_file(two, "\\begin{frame}{Third}\n"
                                        "  More apples and Results.\n"
                                        "\\end{frame}\n")
            .has_value(),
        "the deck of three files is written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* slide = w.findChild<QWidget*>("slide");
  auto* source = w.findChild<QPlainTextEdit*>("source");
  auto action = [&](const char* name) { return w.findChild<QAction*>(name); };
  check(built(w, 300), std::format("the deck builds: {}", state(w).toStdString()));
  auto on = [&](int p) { return wait_for([&] { return slide->property("page").toInt() == p; }, 30); };
  w.show_page(1);
  on(1);
  check(wait_for([&] { return source->toPlainText().contains("Apples here."); }, 30), "the first frame in the pane");

  action("find")->trigger();
  auto* field = w.findChild<QLineEdit*>("findField");
  auto* count = w.findChild<QLabel*>("findCount");
  auto* scope = w.findChild<QComboBox*>("findScope");
  check(scope != nullptr && scope->isEnabled() && scope->currentIndex() == 0, "Whole Deck, offered for three files");
  QTest::keyClicks(field, "apples");
  check(count->text() == "Matches: 2", std::format("counted in the deck: {}", count->text().toStdString()));
  scope->setCurrentIndex(1);
  check(count->text() == "Matches: 1", std::format("This File: {}", count->text().toStdString()));
  scope->setCurrentIndex(0);

  // Only in the frames' heads and feet: on from frame to frame, and into
  // the next file.
  field->setText("frame");
  action("findNext")->trigger();
  check(on(2) && source->toPlainText().contains("Pears here."),
        std::format("Find Next: past this frame's \\end{{frame}} to the second (page {})",
                    slide->property("page").toInt()));
  action("findNext")->trigger();
  check(on(3) && source->toPlainText().contains("More apples"),
        std::format("then into two.tex (page {})", slide->property("page").toInt()));
  scope->setCurrentIndex(1);
  action("findNext")->trigger();
  check(source->toPlainText().contains("More apples"), "This File: round within two.tex");
  scope->setCurrentIndex(0);

  // Back past a frame's own title, then on into the file before.
  w.show_page(2);
  on(2);
  field->setText("Results");
  action("findPrevious")->trigger();
  check(on(1) && source->toPlainText().contains("Apples here."), "Find Previous: the first frame's title");
  action("findPrevious")->trigger();
  check(on(3) && source->toPlainText().contains("More apples"),
        std::format("then not that title again, but round to two.tex (page {})", slide->property("page").toInt()));

  // Replace All through the deck: both files, one step to undo.
  action("findReplace")->trigger();
  field->setText("apples");
  w.findChild<QLineEdit*>("replaceField")->setText("plums");
  w.findChild<QPushButton*>("replaceAllButton")->click();
  check(w.statusBar()->currentMessage() == "Replaced 2 in 2 files.",
        std::format("Replace All: said {}", w.statusBar()->currentMessage().toStdString()));
  action("save")->trigger();
  check(wait_for(
          [&] {
            return deck::test::read_file(one).contains("plums here.") &&
                   deck::test::read_file(two).contains("More plums");
          },
          60),
        "saved: both files have them");
  check(wait_for([&] { return action("undo")->isEnabled(); }, 30), "Undo offered");
  action("undo")->trigger();
  action("save")->trigger();
  check(wait_for(
          [&] {
            return deck::test::read_file(one).contains("Apples here.") &&
                   deck::test::read_file(two).contains("More apples");
          },
          60),
        "one Undo: both as they were");
}

/// Moving: an item dragged on the slide, items and frames moved up and down,
/// a frame dropped in the Frames list, and an image resized by its handle.
void run_moves()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "moves.tex";
  check(deck::engine::write_file(root, "\\documentclass{beamer}\n"
                                       "\\begin{document}\n"
                                       "\\begin{frame}{Items}\n"
                                       "  \\begin{itemize}\n"
                                       "    \\item Alpha\n"
                                       "    \\item Beta\n"
                                       "    \\item Gamma\n"
                                       "  \\end{itemize}\n"
                                       "\\end{frame}\n"
                                       "\n"
                                       "\\begin{frame}{Picture}\n"
                                       "  \\includegraphics[width=0.4\\textwidth]{picture}\n"
                                       "\\end{frame}\n"
                                       "\n"
                                       "\\begin{frame}{Last}\n"
                                       "  End.\n"
                                       "\\end{frame}\n"
                                       "\n"
                                       "\\begin{frame}{Blocks}\n"
                                       "  Opening words\n"
                                       "\n"
                                       "  \\[ x^2 + y^2 \\]\n"
                                       "\n"
                                       "  Closing words\n"
                                       "\n"
                                       "  \\begin{columns}\n"
                                       "    \\begin{column}{0.45\\textwidth}\n"
                                       "      Leftside\n"
                                       "    \\end{column}\n"
                                       "    \\begin{column}{0.45\\textwidth}\n"
                                       "      Rightside\n"
                                       "    \\end{column}\n"
                                       "  \\end{columns}\n"
                                       "\\end{frame}\n"
                                       "\\end{document}\n")
          .has_value(),
        "the moves deck is written");
  // The picture the deck shows, made here: mwe's example-image is not in
  // every TeX (TinyTeX, which CI's Windows and macOS jobs use).
  {
    QImage picture{400, 300, QImage::Format_RGB32};
    picture.fill(QColor{70, 110, 160});
    check(picture.save(QString::fromStdString((s.dir / "deck" / "picture.png").string()), "PNG"),
          "the deck's picture is written");
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* slide = w.findChild<QWidget*>("slide");
  auto* frames = w.findChild<QTreeWidget*>("frames");
  auto* source = w.findChild<QPlainTextEdit*>("source");
  auto ready = [&] { return built(w, 300); };
  check(ready(), std::format("the moves deck builds: {}", state(w).toStdString()));

  // Where a word is drawn, in the slide widget's pixels.
  auto word_at = [&](const QString& word) -> std::optional<QPoint> {
    const double scale = slide->property("pageScale").toDouble();
    for (const QString& line : slide->property("words").toStringList())
    {
      const QStringList parts = line.split(' ');
      if (parts.size() == 3 && parts[0] == word)
        return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + parts[1].toDouble() * scale),
                      static_cast<int>(slide->property("pageOriginY").toDouble() + parts[2].toDouble() * scale)};
    }
    return std::nullopt;
  };
  auto drag = [&](QPoint from, QPoint to) {
    QTest::mousePress(slide, Qt::LeftButton, {}, from);
    for (int k = 1; k <= 4; ++k)
    {
      const QPointF at = QPointF{from} + (QPointF{to} - QPointF{from}) * (k / 4.0);
      QMouseEvent move{QEvent::MouseMove, at, slide->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, Qt::NoModifier};
      QApplication::sendEvent(slide, &move);
    }
    QTest::mouseRelease(slide, Qt::LeftButton, {}, to);
  };
  auto in_order = [&](std::initializer_list<const char*> words) {
    const QString text = source->toPlainText();
    qsizetype at = 0;
    for (const char* word : words)
    {
      at = text.indexOf(word, at);
      if (at < 0)
        return false;
    }
    return true;
  };

  // An item dragged below the last.
  check(wait_for([&] { return word_at("Alpha").has_value(); }, 30), "Alpha is drawn");
  const auto alpha = word_at("Alpha");
  const auto gamma = word_at("Gamma");
  if (!alpha || !gamma)
    return;
  QTest::mouseClick(slide, Qt::LeftButton, {}, *alpha);
  check(slide->property("selection").toString() == "block 1.1", "Alpha selected");
  drag(*alpha, *gamma + QPoint{0, 12});
  check(wait_for([&] { return in_order({"\\item Beta", "\\item Gamma", "\\item Alpha"}); }, 30),
        "Alpha dragged below Gamma");
  check(wait_for([&] { return slide->property("selection").toString() == "block 1.3"; }, 30), "and still selected");
  check(ready(), "built");

  // Up one, from the menu.
  w.findChild<QAction*>("moveUp")->trigger();
  check(wait_for([&] { return in_order({"\\item Beta", "\\item Alpha", "\\item Gamma"}); }, 30),
        "Move Up: Alpha above Gamma");
  check(ready(), "built");

  // Frames: the last up one, then Picture dropped at the top of the list.
  w.show_page(3);
  check(slide->property("selection").toString() == "frame", "frame 3 selected");
  w.findChild<QAction*>("moveUp")->trigger();
  check(wait_for([&] { return frames->topLevelItem(1)->text(0).startsWith("2  Last"); }, 30),
        "Move Up: Last is frame 2");
  check(ready(), "built");
  // Something dropped on the list from elsewhere, such as a file, moves
  // nothing. A drag within the list cannot be made offscreen, since Qt takes
  // only a drag the list itself started.
  frames->setCurrentItem(frames->topLevelItem(2));
  check(frames->topLevelItem(2)->text(0).startsWith("3  Picture"), "Picture is frame 3");
  {
    QMimeData data;
    const QRect first = frames->visualItemRect(frames->topLevelItem(0));
    QDropEvent drop{QPointF{first.center().x() * 1.0, first.top() + 2.0}, Qt::MoveAction, &data, Qt::LeftButton,
                    Qt::NoModifier};
    QApplication::sendEvent(frames->viewport(), &drop);
    check(
      !wait_for([&] { return w.isWindowModified() && frames->topLevelItem(0)->text(0).startsWith("1  Picture"); }, 2),
      "a drop from elsewhere moves no frame");
  }
  // Picture up twice, to the top.
  w.show_page(3);
  check(slide->property("selection").toString() == "frame", "Picture selected");
  w.findChild<QAction*>("moveUp")->trigger();
  check(wait_for([&] { return frames->topLevelItem(1)->text(0).startsWith("2  Picture"); }, 30),
        "Move Up: Picture is frame 2");
  check(ready(), "built");
  w.findChild<QAction*>("moveUp")->trigger();
  check(wait_for([&] { return frames->topLevelItem(0)->text(0).startsWith("1  Picture"); }, 30), "and then frame 1");
  check(ready(), "built");

  // The image's width, by its handle: half as wide again.
  w.show_page(1);
  check(wait_for([&] { return slide->property("page").toInt() == 1; }, 30), "slide 1 is drawn");
  QTest::mouseClick(slide, Qt::LeftButton, {}, slide->rect().center());
  check(slide->property("selection").toString() == "block 1" && slide->property("handle").toBool(),
        std::format("the image selected, with its handle: {}", slide->property("selection").toString().toStdString()));
  // The Format sidebar names it for what it is.
  check(wait_for(
          [&] {
            for (auto* g : w.findChildren<QGroupBox*>())
              if (g->title() == "Picture 1")
                return true;
            return false;
          },
          10),
        "the sidebar's heading for it: Picture 1");
  // DECK_APP_SCREENSHOT_MOVE=<file.png>: the image selected, with its handle.
  if (const QString shot = qEnvironmentVariable("DECK_APP_SCREENSHOT_MOVE"); !shot.isEmpty())
    check(w.grab().save(shot), "screenshot saved");
  const double scale = slide->property("pageScale").toDouble();
  const double ox = slide->property("pageOriginX").toDouble();
  const double oy = slide->property("pageOriginY").toDouble();
  const double left = slide->property("selectionLeft").toDouble();
  const double right = slide->property("selectionRight").toDouble();
  const double bottom = slide->property("selectionBottom").toDouble();
  const QPoint corner{static_cast<int>(ox + right * scale), static_cast<int>(oy + bottom * scale)};
  const QPoint wider{static_cast<int>(ox + (left + (right - left) * 1.5) * scale), corner.y()};
  drag(corner, wider);
  check(wait_for([&] { return !source->toPlainText().contains("width=0.4\\textwidth"); }, 30), "the width changed");
  const QString text = source->toPlainText();
  const qsizetype at = text.indexOf("width=");
  const double fraction = at < 0 ? 0 : text.mid(at + 6, text.indexOf(QChar{0x5c}, at) - at - 6).toDouble();
  check(fraction > 0.55 && fraction < 0.65 && text.contains("\\textwidth]{picture}"),
        std::format("still a fraction of the text's width, half as much again: {}", text.mid(at, 30).toStdString()));
  check(ready(), "built");

  // Blocks other than items: a paragraph dragged past an equation and
  // another paragraph, then up one; a column dragged across the other.
  w.show_page(4);
  check(wait_for([&] { return slide->property("page").toInt() == 4 && word_at("Opening").has_value(); }, 30),
        "the blocks frame is drawn");
  const auto opening = word_at("Opening");
  const auto closing = word_at("Closing");
  if (!opening || !closing)
    return;
  QTest::mouseClick(slide, Qt::LeftButton, {}, *opening);
  check(slide->property("selection").toString() == "block 1" && slide->property("draggable").toBool(),
        std::format("the first paragraph selected, and it can be dragged: {}",
                    slide->property("selection").toString().toStdString()));
  drag(*opening, *closing + QPoint{0, 12});
  check(wait_for([&] { return in_order({"\\[ x^2", "Closing words", "Opening words", "\\begin{columns}"}); }, 30),
        "Opening dragged below Closing");
  check(wait_for([&] { return slide->property("selection").toString() == "block 3"; }, 30), "and still selected");
  check(ready(), "built");
  w.findChild<QAction*>("moveUp")->trigger();
  check(wait_for([&] { return in_order({"\\[ x^2", "Opening words", "Closing words"}); }, 30),
        "Move Up: Opening above Closing");
  check(ready(), "built");
  // The slide's menu: a paragraph between others moves either way.
  auto slide_menu = [&](QPoint where) -> QMenu* {
    QContextMenuEvent e{QContextMenuEvent::Mouse, where, slide->mapToGlobal(where)};
    QApplication::sendEvent(slide, &e);
    QMenu* menu = nullptr;
    wait_for(
      [&] {
        for (auto* m : slide->findChildren<QMenu*>("slideMenu"))
          if (m->isVisible())
            menu = m;
        return menu != nullptr;
      },
      5);
    return menu;
  };
  check(wait_for([&] { return word_at("Closing").has_value(); }, 30), "Closing is drawn again");
  if (const auto closing_now = word_at("Closing"))
  {
    QMenu* menu = slide_menu(*closing_now);
    const QAction* up = menu != nullptr ? menu->findChild<QAction*>("slideMenuMoveUp") : nullptr;
    const QAction* down = menu != nullptr ? menu->findChild<QAction*>("slideMenuMoveDown") : nullptr;
    check(slide->property("selection").toString() == "block 3" && up != nullptr && up->isEnabled() && down != nullptr &&
            down->isEnabled(),
          std::format("a paragraph between blocks: Move Up and Move Down, both offered ({})",
                      slide->property("selection").toString().toStdString()));
    if (menu != nullptr)
      menu->close();
  }
  check(wait_for([&] { return word_at("Rightside").has_value(); }, 30), "the columns are drawn");
  const auto left_word = word_at("Leftside");
  const auto right_word = word_at("Rightside");
  if (!left_word || !right_word)
    return;
  QTest::mouseClick(slide, Qt::LeftButton, {}, *right_word);
  check(!slide->property("draggable").toBool(), "a column's only paragraph has nowhere to go");
  if (QMenu* menu = slide_menu(*right_word))
  {
    check(menu->findChild<QAction*>("slideMenuMoveUp") == nullptr, "nor does its menu offer to move it");
    menu->close();
  }
  QTest::keyClick(slide, Qt::Key_Escape);
  check(
    slide->property("selection").toString() == "block 4.2" && slide->property("draggable").toBool(),
    std::format("Escape: the column, which can be dragged: {}", slide->property("selection").toString().toStdString()));
  drag(*right_word, *left_word - QPoint{20, 0});
  check(wait_for([&] { return in_order({"Rightside", "Leftside"}); }, 30), "the right column dragged to the left");
  check(ready(), "built");

  // Undone, all nine.
  auto* undo = w.findChild<QAction*>("undo");
  for (int k = 0; k < 9; ++k)
    undo->trigger();
  check(wait_for([&] { return !w.isWindowModified(); }, 60), "undone: nothing unsaved");
}

/// Items as a user's deck had them: one after an item over two lines,
/// and one shown in two steps.
void run_parts()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "parts.tex";
  check(deck::engine::write_file(root,
                                 "\\documentclass{beamer}\n"
                                 "\\begin{document}\n"
                                 "\\begin{frame}{Parts}\n"
                                 "  \\begin{itemize}\n"
                                 "    \\item Zeta is a first item long enough that it wraps onto a second line of"
                                 " the slide and ends with Omega\n"
                                 "    \\item Kappa is the second\n"
                                 "    \\uncover<1->{\\item Hit commutativity:}\n"
                                 "    \\uncover<1->{a \\emph{division} ring falls out!}\n"
                                 "    \\item $x + y = y + x$\n"
                                 "    \\item $p q = q p$\n"
                                 "    \\uncover<1->{\\item Quaternions with component-wise addition and a distributive"
                                 " multiplication form a non-commutative ring with a two-sided identity}\n"
                                 "    \\uncover<1->{\\item Polynomials follow}\n"
                                 "  \\end{itemize}\n"
                                 "  Closing words that run on for a while here\\\\ Lastword.\n"
                                 "\\end{frame}\n"
                                 "\\end{document}\n")
          .has_value(),
        "the parts deck is written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* slide = w.findChild<QWidget*>("slide");
  check(
    wait_for([&] { return state(w).startsWith("Ready") && !slide->property("words").toStringList().isEmpty(); }, 300),
    std::format("the parts deck builds: {}", state(w).toStdString()));
  const double scale = slide->property("pageScale").toDouble();
  // A word's middle: on the page (points), and in the widget (pixels).
  auto word = [&](const QString& name) -> std::optional<QPointF> {
    for (const QString& line : slide->property("words").toStringList())
    {
      const QStringList parts = line.split(' ');
      if (parts.size() == 3 && parts[0] == name)
        return QPointF{parts[1].toDouble(), parts[2].toDouble()};
    }
    return std::nullopt;
  };
  auto pixel = [&](QPointF p) {
    return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + p.x() * scale),
                  static_cast<int>(slide->property("pageOriginY").toDouble() + p.y() * scale)};
  };
  const auto omega = word("Omega");
  const auto kappa = word("Kappa");
  const auto falls = word("falls");
  check(omega && kappa && falls, "the words are found");
  if (!omega || !kappa || !falls)
    return;

  // A two-line item is outlined down to its last line, though SyncTeX
  // gives that line to the next item.
  const auto zeta = word("Zeta");
  check(zeta.has_value(), "Zeta is found");
  if (zeta)
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*zeta));
    check(slide->property("selection").toString() == "block 1.1", "the first item selected");
    const double bottom = slide->property("selectionBottom").toDouble();
    check(bottom > omega->y(),
          std::format("outlined down to its last line: bottom {:.1f}, Omega at {:.1f}", bottom, omega->y()));
    check(bottom < kappa->y(),
          std::format("and not into the next item: bottom {:.1f}, Kappa at {:.1f}", bottom, kappa->y()));
    check(slide->property("selectionBoxes").toInt() == 1,
          std::format("in one box, not two stacked: {}", slide->property("selectionBoxes").toInt()));
  }

  // The same with each item in \uncover{…}, as a user's deck has them.
  const auto quaternions = word("Quaternions");
  const auto identity = word("identity");
  const auto polynomials = word("Polynomials");
  check(
    quaternions && identity && polynomials,
    std::format("the quaternion item is found: {}", slide->property("words").toStringList().join(" | ").toStdString()));
  if (quaternions && identity && polynomials)
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*quaternions));
    check(slide->property("selection").toString() == "block 1.6",
          std::format("the quaternion item selected: {}", slide->property("selection").toString().toStdString()));
    const double bottom = slide->property("selectionBottom").toDouble();
    check(bottom > identity->y(),
          std::format("outlined down to its last word: bottom {:.1f}, 'identity' at {:.1f}", bottom, identity->y()));
    check(bottom < polynomials->y(),
          std::format("and not into the next item: bottom {:.1f}, the next at {:.1f}", bottom, polynomials->y()));
    check(slide->property("selectionBoxes").toInt() == 1,
          std::format("the quaternion item in one box: {}", slide->property("selectionBoxes").toInt()));
  }

  // The item after a two-line one is outlined from its own first line:
  // not from the other's last, which SyncTeX gives to it.
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*kappa));
  check(slide->property("selection").toString() == "block 1.2", "the second item selected");
  const double top = slide->property("selectionTop").toDouble();
  check(top > omega->y(),
        std::format("outlined from its own line: top {:.1f}, the line before at {:.1f}", top, omega->y()));

  // An item in two steps is one bullet: a click on its second part
  // selects the item.
  QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*falls));
  check(slide->property("selection").toString() == "block 1.3",
        std::format("its second part selects the item: {}", slide->property("selection").toString().toStdString()));
  // A double-click edits the part under it, over where it is drawn.
  QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*falls));
  auto* editor = w.findChild<QTextEdit*>("inPlace");
  // \emph{…} shows as italic text, not as TeX.
  check(
    editor != nullptr && editor->isVisible() && editor->toPlainText() == "a division ring falls out!",
    std::format("the part's text opens, styled: '{}'", editor ? editor->toPlainText().toStdString() : std::string{}));
  if (editor != nullptr)
  {
    check(editor->geometry().contains(pixel(*falls)),
          std::format("over the part: editor {},{} {}x{}, the word at {},{}", editor->x(), editor->y(), editor->width(),
                      editor->height(), pixel(*falls).x(), pixel(*falls).y()));
    QTextCursor c{editor->document()};
    c.setPosition(4); // inside "division"
    check(c.charFormat().fontItalic(), "\\emph's text in italic");
    c.setPosition(13); // inside "ring"
    check(!c.charFormat().fontItalic(), "the rest not");
    QTest::keyClick(editor, Qt::Key_Escape);
  }
  // Untouched, Return makes no edit: the styles come back as written.
  QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*falls));
  if (editor != nullptr && editor->isVisible())
  {
    QTest::keyClick(editor, Qt::Key_Return);
    QTest::qWait(300);
    check(!w.isWindowModified(), "an untouched styled text makes no edit");
  }
  // "ring" made bold with ⌘B: written as \textbf{ring}.
  QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*falls));
  if (editor != nullptr && editor->isVisible())
  {
    const int ring = static_cast<int>(editor->toPlainText().indexOf("ring"));
    QTextCursor c{editor->document()};
    c.setPosition(ring);
    c.setPosition(ring + 4, QTextCursor::KeepAnchor);
    editor->setTextCursor(c);
    QTest::keyClick(editor, Qt::Key_B, Qt::ControlModifier);
    c.setPosition(ring + 1);
    check(c.charFormat().fontWeight() == QFont::Bold, "⌘B makes it bold");
    QTest::keyClick(editor, Qt::Key_Return);
    auto* pane = w.findChild<QPlainTextEdit*>("source");
    check(wait_for([&] { return pane->toPlainText().contains("a \\emph{division} \\textbf{ring} falls out!"); }, 60),
          std::format("written as TeX: {}", pane->toPlainText().toStdString()));
    check(wait_for([&] { return state(w).startsWith("Ready"); }, 120), "and built");
    w.findChild<QAction*>("undo")->trigger();
    check(wait_for([&] { return !w.isWindowModified(); }, 60), "undone");
    check(
      wait_for([&] { return state(w).startsWith("Ready") && !slide->property("words").toStringList().isEmpty(); }, 120),
      "built again");
  }

  // An item all of math after another: outlined from its own line, with
  // no words to find it by; SyncTeX's marks alone must place it.
  const auto px_word = word("pq");
  const auto x_word = word("x");
  check(px_word && x_word,
        std::format("the math is found: {}", slide->property("words").toStringList().join(" | ").toStdString()));
  if (px_word && x_word)
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*px_word));
    check(slide->property("selection").toString() == "block 1.5",
          std::format("the math item selected: {}", slide->property("selection").toString().toStdString()));
    check(slide->property("selectionTop").toDouble() > x_word->y(),
          std::format("outlined from its own line: top {:.1f}, the item before at {:.1f}",
                      slide->property("selectionTop").toDouble(), x_word->y()));
  }

  // A paragraph whose last word is alone on its line: that line is the
  // paragraph's, though only the glue that ends it is marked on it.
  const auto closing = word("Closing");
  const auto last_word = word("Lastword.");
  check(closing && last_word, "the closing words are found");
  if (closing && last_word)
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*closing));
    check(slide->property("selectionBottom").toDouble() > last_word->y(),
          std::format("outlined down to its last word: bottom {:.1f}, the word at {:.1f}",
                      slide->property("selectionBottom").toDouble(), last_word->y()));
    check(slide->property("selectionBoxes").toInt() == 1,
          std::format("the paragraph in one box: {}", slide->property("selectionBoxes").toInt()));
  }
}

/// The subtitle edited on the slide, the pane's cursor selecting what it is
/// in, and text typed in the pane built as it goes.
void run_pane()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "pane.tex";
  const std::string written = "\\documentclass{beamer}\n"
                              "\\begin{document}\n"
                              "\\begin{frame}{Heading words}{Subheading words}\n"
                              "  Alpha paragraph here.\n"
                              "\n"
                              "  Beta paragraph there.\n"
                              "\\end{frame}\n"
                              "\\begin{frame}{Second}\n"
                              "  Gamma words.\n"
                              "\\end{frame}\n"
                              "\\end{document}\n";
  check(deck::engine::write_file(root, written).has_value(), "the pane deck is written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  options.pane_send_ms = 200;
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* slide = w.findChild<QWidget*>("slide");
  auto* source = w.findChild<QPlainTextEdit*>("source");
  auto words_ready = [&] { return state(w).startsWith("Ready") && !slide->property("words").toStringList().isEmpty(); };
  check(wait_for(words_ready, 300), std::format("the pane deck builds: {}", state(w).toStdString()));
  const double scale = slide->property("pageScale").toDouble();
  auto pixel = [&](double x, double y) {
    return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + x * scale),
                  static_cast<int>(slide->property("pageOriginY").toDouble() + y * scale)};
  };

  // The subtitle: found by its words, selected, and edited in place.
  check(slide->property("subtitleX").isValid(), "the subtitle is found on the slide");
  const QPoint sub = pixel(slide->property("subtitleX").toDouble(), slide->property("subtitleY").toDouble());
  QTest::mouseClick(slide, Qt::LeftButton, {}, sub);
  check(slide->property("selection").toString() == "subtitle",
        std::format("a click on it selects the subtitle: {}", slide->property("selection").toString().toStdString()));
  QTest::mouseDClick(slide, Qt::LeftButton, {}, sub);
  auto* editor = w.findChild<QTextEdit*>("inPlace");
  check(editor != nullptr && editor->isVisible() && editor->toPlainText() == "Subheading words",
        std::format("its text opens: '{}'", editor ? editor->toPlainText().toStdString() : ""));
  if (editor != nullptr && editor->isVisible())
  {
    editor->selectAll();
    QTest::keyClicks(editor, "Lower words");
    QTest::keyClick(editor, Qt::Key_Return);
    check(wait_for([&] { return w.isWindowModified(); }, 60), "the subtitle edited, unsaved");
    check(wait_for(
            [&] {
              for (const QString& l : slide->property("words").toStringList())
                if (l.startsWith("Lower "))
                  return true;
              return false;
            },
            60),
          "the new subtitle drawn");
    w.findChild<QAction*>("undo")->trigger();
    check(wait_for([&] { return !w.isWindowModified(); }, 60), "undone");
    check(wait_for(words_ready, 120), "built again");
  }

  // The pane's cursor selects what it is in, as a click on the slide would.
  auto put_cursor = [&](const QString& before) {
    const qsizetype at = source->toPlainText().indexOf(before);
    check(at >= 0, std::format("'{}' in the pane", before.toStdString()));
    QTextCursor c{source->document()};
    c.setPosition(static_cast<int>(at) + 1);
    source->setTextCursor(c);
  };
  put_cursor("Beta");
  check(slide->property("selection").toString() == "block 2",
        std::format("the cursor in the second paragraph selects it: {}",
                    slide->property("selection").toString().toStdString()));
  put_cursor("Alpha");
  check(slide->property("selection").toString() == "block 1", "and in the first, the first");
  // In the whole file, another frame's text: that frame's slide.
  auto* whole = w.findChild<QCheckBox*>("wholeFile");
  check(whole != nullptr, "the Whole file box");
  if (whole != nullptr)
  {
    whole->setChecked(true);
    put_cursor("Gamma");
    check(slide->property("selection").toString() == "block 1" &&
            wait_for([&] { return slide->property("page").toInt() == 2; }, 30),
          std::format("the cursor in frame 2 shows its slide: page {}, {}", slide->property("page").toInt(),
                      slide->property("selection").toString().toStdString()));
    put_cursor("{Heading");
    check(slide->property("selection").toString() == "title" &&
            wait_for([&] { return slide->property("page").toInt() == 1; }, 30),
          "in frame 1's title: the title, on its slide");
    whole->setChecked(false);
  }

  // Typed in the pane: sent as an edit once typing stops, and built; the
  // pane keeps what is typed and where the cursor is; ⌘S writes it.
  put_cursor("here.");
  QTextCursor c = source->textCursor();
  c.setPosition(static_cast<int>(source->toPlainText().indexOf("here.")) + 5);
  source->setTextCursor(c);
  QTest::keyClicks(source, " Extra");
  const int cursor_at = source->textCursor().position();
  check(wait_for(
          [&] {
            for (const QString& l : slide->property("words").toStringList())
              if (l.startsWith("Extra "))
                return true;
            return false;
          },
          120),
        "built from what was typed, without a save");
  check(!source->document()->isModified() && w.isWindowModified(), "the pane's text is the session's, unsaved");
  check(source->textCursor().position() == cursor_at && source->toPlainText().contains("here. Extra"),
        "the pane kept its text and its cursor");
  check(!deck::test::read_file(root).contains("Extra"), "not written yet");
  // Typing goes on; ⌘S at once writes all of it.
  QTest::keyClicks(source, " More");
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return deck::test::read_file(root).contains("here. Extra More\n"); }, 60),
        std::format("⌘S writes all that was typed: {}", deck::test::read_file(root)));
  check(wait_for([&] { return !w.isWindowModified(); }, 60), "nothing unsaved");
}

/// The bibliography: the .bib files and their entries in the Files list, an
/// entry shown narrowed in the pane, a click on a reference finding its
/// entry with biblatex and BibTeX, and an edit there built.
void run_bibliography()
{
  const std::vector<std::string> lacks = tex_lacks({"biblatex.sty", "plain.bst"});
  if (!lacks.empty())
  {
    std::println("bibliography: skipped, the TeX lacks {}", lacks);
    return;
  }
  const std::string bib = "@article{knuth1984,\n"
                          "  author = {Donald E. Knuth},\n"
                          "  title = {Literate Programming},\n"
                          "  journal = {The Computer Journal},\n"
                          "  year = {1984},\n"
                          "}\n"
                          "@book{lamport1994,\n"
                          "  author = {Leslie Lamport},\n"
                          "  title = {A Document Preparation System},\n"
                          "  publisher = {Addison-Wesley},\n"
                          "  year = 1994\n"
                          "}\n";
  for (const bool biber : {true, false})
  {
    const Scratch s;
    const fs::path deck_dir = s.dir / "deck";
    fs::create_directories(deck_dir);
    const fs::path root = deck_dir / "talk.tex";
    {
      std::ofstream out{deck_dir / "refs.bib", std::ios::binary};
      out << bib;
    }
    {
      std::ofstream out{root, std::ios::binary};
      out << "\\documentclass{beamer}\n"
          << (biber ? "\\usepackage[backend=biber]{biblatex}\n\\addbibresource{refs.bib}\n" : "")
          << "\\begin{document}\n"
             "\\begin{frame}{Cites}\nSee \\cite{knuth1984} and \\cite{lamport1994}.\n\\end{frame}\n"
             "\\begin{frame}{References}\n"
          << (biber ? "\\printbibliography\n" : "\\bibliographystyle{plain}\n\\bibliography{refs}\n")
          << "\\end{frame}\n\\end{document}\n";
    }
    const std::string kind = biber ? "biblatex" : "BibTeX";
    deck::app::WindowOptions options;
    options.build_folder = QString::fromStdString((s.dir / "builds").string());
    options.settings_folder = QString::fromStdString((s.dir / "settings").string());
    deck::app::Window w{options};
    w.resize(1200, 900);
    w.show();
    w.open(QString::fromStdString(root.string()));
    auto* slide = w.findChild<QWidget*>("slide");
    auto* files = w.findChild<QTreeWidget*>("files");
    auto* frames = w.findChild<QTreeWidget*>("frames");
    auto* source = w.findChild<QPlainTextEdit*>("source");
    auto* label = w.findChild<QLabel*>("sourceLabel");
    check(slide && files && frames && source && label, "the panes exist");
    if (!slide || !files || !frames || !source || !label)
      return;
    check(built(w, 300), std::format("{}: the deck builds: {}", kind, state(w).toStdString()));
    auto word = [&](const QString& name) -> std::optional<QPointF> {
      for (const QString& line : slide->property("words").toStringList())
      {
        const QStringList parts = line.split(' ');
        if (parts.size() == 3 && parts[0] == name)
          return QPointF{parts[1].toDouble(), parts[2].toDouble()};
      }
      return std::nullopt;
    };
    auto pixel = [&](QPointF p) {
      const double scale = slide->property("pageScale").toDouble();
      return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + p.x() * scale),
                    static_cast<int>(slide->property("pageOriginY").toDouble() + p.y() * scale)};
    };

    // The Files list has the .bib after talk.tex with its two entries; the
    // Frames list has only the two frames.
    check(files->property("bibliographies").toInt() == 1 && files->topLevelItemCount() == 2,
          std::format("{}: the .bib listed in Files ({} rows)", kind, files->topLevelItemCount()));
    check(frames->property("frameCount").toInt() == 2, std::format("{}: the Frames list holds the frames only", kind));
    QTreeWidgetItem* bib_row = files->topLevelItemCount() == 2 ? files->topLevelItem(1) : nullptr;
    check(bib_row != nullptr && bib_row->text(0).endsWith("refs.bib") && bib_row->childCount() == 2 &&
            bib_row->child(0)->text(0) == QString::fromUtf8("knuth1984  Knuth 1984 \u00b7 Literate Programming"),
          std::format("{}: its entries, named: '{}'", kind,
                      bib_row && bib_row->childCount() > 0 ? bib_row->child(0)->text(0).toStdString() : ""));
    if (auto* tabs = w.findChild<QTabWidget*>("sidebarTabs"))
      tabs->setCurrentWidget(files);
    if (bib_row != nullptr && bib_row->childCount() == 2)
    {
      bib_row->setExpanded(true);
      files->setCurrentItem(bib_row->child(1));
      check(source->toPlainText().startsWith("@book{lamport1994,") && source->toPlainText().trimmed().endsWith("}") &&
              !source->toPlainText().contains("knuth") && label->text().contains("refs.bib, lines 7"),
            std::format("{}: an entry shown in the pane, narrowed to it: '{}' ({})", kind,
                        source->toPlainText().left(60).toStdString(), label->text().toStdString()));
      look_at(&w, biber ? "bibliography-files" : "bibliography-files-bibtex");
    }

    // A click on a reference on the slide: its entry in the pane.
    w.show_page(2);
    check(wait_for([&] { return slide->property("page").toInt() == 2 && word("Knuth.").has_value(); }, 60),
          std::format("{}: the bibliography drawn: {}", kind,
                      slide->property("words").toStringList().join(" | ").left(300).toStdString()));
    if (const auto knuth = word("Knuth."))
    {
      QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*knuth));
      check(source->toPlainText().startsWith("@article{knuth1984,") &&
              slide->property("located").toString() == "refs.bib:1" &&
              w.statusBar()->currentMessage().contains("knuth1984"),
            std::format("{}: a click on a reference shows its entry: '{}' ({}; {})", kind,
                        source->toPlainText().left(40).toStdString(),
                        slide->property("located").toString().toStdString(),
                        w.statusBar()->currentMessage().toStdString()));
      QTest::mouseDClick(slide, Qt::LeftButton, {}, pixel(*knuth));
      check(source->hasFocus(), std::format("{}: a double-click puts the keyboard in the pane", kind));
      look_at(&w, biber ? "bibliography-click" : "bibliography-click-bibtex");
      // Edited there, saved, and built: the bibliography program runs
      // again on the changed .bib.
      if (biber)
      {
        QTextCursor c = source->textCursor();
        c.setPosition(static_cast<int>(source->toPlainText().indexOf("Programming")) + 11);
        source->setTextCursor(c);
        QTest::keyClicks(source, " Revisited");
        w.findChild<QAction*>("save")->trigger();
        check(
          wait_for(
            [&] { return deck::test::read_file(deck_dir / "refs.bib").contains("{Literate Programming Revisited}"); },
            60),
          std::format("the .bib written: {}", deck::test::read_file(deck_dir / "refs.bib")));
        auto revisited = [&] {
          for (const QString& l : slide->property("words").toStringList())
            if (l.startsWith("Revisited"))
              return true;
          return false;
        };
        check(wait_for([&] { return slide->property("page").toInt() == 2 && revisited(); }, 180),
              std::format("built again with the entry changed ({}): {}", state(w).toStdString(),
                          slide->property("words").toStringList().join(" | ").left(300).toStdString()));
        check(frames->property("frameCount").toInt() == 2, "still two frames");
        // Edit ▸ Undo takes the .bib's change back, as any other.
        w.findChild<QAction*>("undo")->trigger();
        w.findChild<QAction*>("save")->trigger();
        check(
          wait_for([&] { return deck::test::read_file(deck_dir / "refs.bib").contains("{Literate Programming}"); }, 60),
          std::format("undone, the .bib as it was: {}", deck::test::read_file(deck_dir / "refs.bib")));
      }
    }
  }
}

/// The menu bar: its menus in order, Find and Replace, Go To, Edit ▸ Copy,
/// the save key in Settings, and closing with edits unsaved.
void run_menu_bar()
{
  const Scratch s;
  const fs::path settings_dir = s.dir / "settings";
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "talk.tex";
  check(deck::engine::write_file(root, "\\documentclass{beamer}\n\\begin{document}\n"
                                       "\\begin{frame}{One}\n  Apples and pears.\n\\end{frame}\n"
                                       "\\begin{frame}{Two}\n  No fruit here.\n\\end{frame}\n"
                                       "\\begin{frame}{Three}\n  \\begin{itemize}\n    \\item<1-> Apples\n"
                                       "    \\item<2-> More apples\n  \\end{itemize}\n\\end{frame}\n"
                                       "\\end{document}\n")
          .has_value(),
        "menu_bar: the deck written");
  // Saved only by a save: closing with an edit then asks.
  deck::engine::Settings start;
  start.editing.autosave_seconds = 0;
  check(deck::engine::save_settings(settings_dir, start).has_value(), "menu_bar: settings written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString(settings_dir.string());
  int close_answer = QMessageBox::Cancel;
  int asked = 0;
  QUrl opened;
  options.open_url = [&](const QUrl& url) { opened = url; };
  options.confirm_close = [&](const QString& deck) {
    ++asked;
    check(deck == "talk.tex", std::format("the close asks about the deck by name: {}", deck.toStdString()));
    return close_answer;
  };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* slide = w.findChild<QWidget*>("slide");
  auto* source = w.findChild<QPlainTextEdit*>("source");
  auto action = [&](const char* name) { return w.findChild<QAction*>(name); };
  const bool ready = wait_for([&] { return state(w).startsWith("Ready"); }, 300) && built(w, 120);
  check(ready, std::format("menu_bar: the deck builds: {}", state(w).toStdString()));
  if (!ready)
    return;

  // The bar: Frame after Insert, where Go was; Window on macOS.
  QStringList bar;
  for (QAction* a : w.menuBar()->actions())
    bar << a->text();
#ifdef Q_OS_MACOS
  const QStringList want{"&File", "&Edit", "&Insert", "F&rame", "&View", "&Present", "&Window", "&Help"};
#else
  const QStringList want{"&File", "&Edit", "&Insert", "F&rame", "&View", "&Present", "&Help"};
#endif
  check(bar == want, std::format("the menu bar: {}", bar.join(", ").toStdString()));
  // No two items share a key: Qt would run neither.
  {
    std::map<QString, QStringList> by_key;
    std::function<void(const QMenu*)> walk = [&](const QMenu* menu) {
      for (QAction* a : menu->actions())
      {
        if (a->menu() != nullptr)
        {
          walk(a->menu());
          continue;
        }
        const QString name = a->objectName().isEmpty() ? a->text() : a->objectName();
        for (const QKeySequence& k : a->shortcuts())
          if (!k.isEmpty() && !by_key[k.toString()].contains(name))
            by_key[k.toString()] << name;
      }
    };
    for (QAction* top : w.menuBar()->actions())
      if (top->menu() != nullptr)
        walk(top->menu());
    QStringList clashes;
    for (const auto& [key, names] : by_key)
      if (names.size() > 1)
        clashes << key + ": " + names.join(", ");
    check(clashes.isEmpty(), std::format("no two menu items share a key: {}", clashes.join("; ").toStdString()));
  }
  auto names = [](const QMenu* menu) {
    QStringList out;
    for (QAction* a : menu->actions())
      if (!a->isSeparator())
        out << (a->menu() != nullptr ? a->menu()->objectName() : a->objectName());
    return out;
  };
  if (auto* frame_menu = w.findChild<QMenu*>("frameMenu"))
  {
    check(names(frame_menu) ==
            QStringList{"insertFrame", "insertFrameBefore", "duplicateFrame", "deleteFrameAction", "goTo"},
          std::format("the Frame menu: {}", names(frame_menu).join(", ").toStdString()));
    check(names(w.findChild<QMenu*>("goTo")) == QStringList{"previousPage", "nextPage", "previousFrame", "nextFrame",
                                                            "firstPage", "lastPage", "goToSlide", "nextProblem",
                                                            "previousProblem"},
          std::format("its Go To: {}", names(w.findChild<QMenu*>("goTo")).join(", ").toStdString()));
  }
  else
  {
    check(false, "a Frame menu");
  }
  check(action("closeWindow") != nullptr && action("closeWindow")->shortcut() == QKeySequence{QKeySequence::Close} &&
          action("revealDeck") != nullptr,
        "File has Close and the deck in the file manager");

  // Find: the first match from the first frame, then on to the third
  // frame and its slide, within it, and round to the first again.
  w.show_page(1);
  wait_for([&] { return slide->property("page").toInt() == 1; }, 30);
  action("find")->trigger();
  auto* bar_widget = w.findChild<QWidget*>("findBar");
  auto* field = w.findChild<QLineEdit*>("findField");
  auto* count = w.findChild<QLabel*>("findCount");
  check(bar_widget->isVisible() && !w.findChild<QLineEdit*>("replaceField")->isVisible(),
        "Find shows the find bar, without its Replace row");
  QTest::keyClicks(field, "apples");
  check(source->textCursor().selectedText() == "Apples" && source->toPlainText().contains("Apples and pears"),
        std::format("typed: the first match, in the first frame ('{}')",
                    source->textCursor().selectedText().toStdString()));
  check(count->text() == "Matches: 3", std::format("counted in the file: {}", count->text().toStdString()));
  look_at(&w, "menu-bar-find");
  action("findNext")->trigger();
  check(wait_for([&] { return slide->property("page").toInt() == 3; }, 30) &&
          source->toPlainText().contains("\\item<1-> Apples") && source->textCursor().selectedText() == "Apples",
        std::format("Find Next: the third frame, its slide shown (page {}, '{}')", slide->property("page").toInt(),
                    source->textCursor().selectedText().toStdString()));
  action("findNext")->trigger();
  check(source->textCursor().selectedText() == "apples" && source->textCursor().block().text().contains("More"),
        "then the next in the same frame");
  action("findNext")->trigger();
  check(source->toPlainText().contains("Apples and pears") && source->textCursor().selectedText() == "Apples",
        "then round to the first frame");
  action("findPrevious")->trigger();
  check(source->toPlainText().contains("More apples") && source->textCursor().selectedText() == "apples",
        "Find Previous: back round to the last");
  field->setText("Apples");
  w.findChild<QCheckBox*>("findCase")->setChecked(true);
  check(count->text() == "Matches: 2", std::format("Match Case: {}", count->text().toStdString()));

  // Edit ▸ Copy: what has the keyboard copies, here the find field.
  field->setFocus();
  field->selectAll();
  QGuiApplication::clipboard()->clear();
  if (QApplication::focusWidget() == field)
  {
    action("copy")->trigger();
    check(QGuiApplication::clipboard()->text() == "Apples",
          std::format("Edit ▸ Copy, from the find field: '{}'", QGuiApplication::clipboard()->text().toStdString()));
  }

  // Replace All: the whole file, case kept to; saved by a save.
  action("findReplace")->trigger();
  auto* replace = w.findChild<QLineEdit*>("replaceField");
  check(replace->isVisible(), "Find and Replace shows the Replace row");
  replace->setText("Plums");
  w.findChild<QPushButton*>("replaceAllButton")->click();
  check(w.findChild<QCheckBox*>("wholeFile")->isChecked() && source->toPlainText().contains("Plums and pears") &&
          source->toPlainText().contains("\\item<1-> Plums") && source->toPlainText().contains("More apples"),
        "Replace All: in the whole file, the case kept to");
  check(w.statusBar()->currentMessage() == "Replaced 2 in talk.tex.",
        std::format("and said: {}", w.statusBar()->currentMessage().toStdString()));
  action("save")->trigger();
  check(wait_for(
          [&] {
            const std::string now = deck::test::read_file(root);
            return now.find("Plums and pears") != std::string::npos && now.find("More apples") != std::string::npos;
          },
          60),
        "saved: the file has them");
  w.findChild<QPushButton*>("findDone")->click();
  check(!bar_widget->isVisible(), "Done hides the find bar");
  w.findChild<QCheckBox*>("wholeFile")->setChecked(false);
  wait_for([&] { return state(w).startsWith("Ready") && built(w, 1); }, 120);

  // Go To: by frame, first and last, a slide by its number.
  auto on = [&](int p) { return wait_for([&] { return slide->property("page").toInt() == p; }, 30); };
  w.show_page(1);
  on(1);
  action("nextFrame")->trigger();
  check(on(2), "Next Frame: the second frame's slide");
  action("nextFrame")->trigger();
  check(on(3), "then the third's first");
  action("nextFrame")->trigger();
  check(on(3), "the last frame: stays");
  w.show_page(4);
  on(4);
  action("previousFrame")->trigger();
  check(on(2),
        std::format("Previous Frame from its second slide: the frame before ({})", slide->property("page").toInt()));
  action("lastPage")->trigger();
  check(on(4), "Last Slide");
  action("firstPage")->trigger();
  check(on(1), "First Slide");
  action("goToSlide")->trigger();
  auto* number = w.findChild<QLineEdit*>("goToSlideField");
  check(number != nullptr && number->isVisible() && number->text() == "1" &&
          w.findChild<QLabel*>("goToSlideOf")->text() == "of 4",
        "Slide…: a field on the slide for its number, the slide's own in it");
  if (number != nullptr)
  {
    look_at(&w, "menu-bar-go-to-slide");
    number->setText("3");
    emit number->returnPressed();
    check(on(3) && !w.findChild<QWidget*>("goToSlideBox")->isVisible(), "a number, then Return: that slide");
  }
  action("nextProblem")->trigger();
  check(w.statusBar()->currentMessage() == "No problems.",
        std::format("Next Problem with none: {}", w.statusBar()->currentMessage().toStdString()));

  // The save key, as this system writes it.
  action("showSettings")->trigger();
  if (auto* dialog = w.findChild<QDialog*>("settings"))
  {
    const QString off = "Off: only " + QKeySequence{QKeySequence::Save}.toString(QKeySequence::NativeText);
    check(dialog->findChild<QSpinBox*>("autosave")->specialValueText() == off &&
            dialog->findChild<QSpinBox*>("paneDelay")->specialValueText() == off,
          std::format("Settings: {}", dialog->findChild<QSpinBox*>("autosave")->specialValueText().toStdString()));
    dialog->reject();
  }

  // The toolbar: where the slide is, its arrows; glyphs that say on hover
  // what they do.
  w.show_page(1);
  on(1);
  auto* counter = w.findChild<QToolButton*>("toolSlideNumber");
  check(counter != nullptr && counter->text() == "1 of 4",
        std::format("the toolbar says where the slide is: {}", counter ? counter->text().toStdString() : ""));
  w.findChild<QToolButton*>("toolNextSlide")->click();
  check(on(2) && counter->text() == "2 of 4", "its next arrow, and the count with it");
  for (const char* name :
       {"toolNewFrame", "toolPreviousSlide", "toolNextSlide", "toolPresent", "toolInsertText", "toolInsertEquation",
        "toolInsertTable", "toolInsertCode", "toolInsertShape", "toolInsertImage"})
  {
    const auto* b = w.findChild<QToolButton*>(name);
    check(b != nullptr && !b->icon().isNull() && !b->toolTip().isEmpty(),
          std::format("toolbar: {} has a glyph and a tooltip", name));
  }
  check(w.findChild<QToolButton*>("toolNewFrame")->toolTip() ==
          "New Frame (" + QKeySequence{Qt::CTRL | Qt::SHIFT | Qt::Key_N}.toString(QKeySequence::NativeText) + ")",
        std::format("a tooltip with its key: {}", w.findChild<QToolButton*>("toolNewFrame")->toolTip().toStdString()));
  // In a line: one size, no menu's arrow beside any, centered alike.
  {
    QStringList off;
    const auto* first = w.findChild<QToolButton*>("toolNewFrame");
    for (const char* name :
         {"toolNewFrame", "toolPreviousSlide", "toolSlideNumber", "toolNextSlide", "toolPresent", "toolInsertText",
          "toolInsertEquation", "toolInsertTable", "toolInsertCode", "toolInsertShape", "toolInsertImage"})
    {
      const auto* b = w.findChild<QToolButton*>(name);
      if (b->menu() != nullptr || b->height() != first->height() ||
          b->geometry().center().y() != first->geometry().center().y() ||
          (std::string_view{name} != "toolSlideNumber" && b->width() != first->width()))
        off << QString{"%1 %2x%3 at %4"}.arg(name).arg(b->width()).arg(b->height()).arg(b->geometry().center().y());
    }
    check(off.isEmpty(), std::format("the toolbar's buttons in a line: {}", off.join("; ").toStdString()));
  }
  look_at(&w, "menu-bar-toolbar");

  // Insert ▸ Table from the toolbar: at the end of the second frame.
  w.findChild<QToolButton*>("toolInsertTable")->click();
  check(wait_for(
          [&] {
            return source->toPlainText().contains("\\begin{tabular}{lll}") &&
                   source->toPlainText().contains("Heading & Heading & Heading");
          },
          30),
        std::format("Insert Table: a table in the frame ({})", source->toPlainText().toStdString()));
  check(wait_for([&] { return state(w).startsWith("Ready") && built(w, 1); }, 120),
        std::format("and it builds: {}", state(w).toStdString()));
  // Shapes: the deck loads TikZ, once.
  action("insertCircle")->trigger();
  check(wait_for([&] { return source->toPlainText().contains("circle (1)"); }, 30), "Insert ▸ Shape ▸ Circle");
  action("insertDiagram")->trigger();
  check(wait_for([&] { return source->toPlainText().contains("\\node[box] (a)"); }, 30), "Insert ▸ Shape ▸ Diagram");
  action("save")->trigger();
  check(wait_for(
          [&] {
            const std::string now = deck::test::read_file(root);
            return now.find("\\usepackage{tikz}") != std::string::npos && now.find("circle (1)") != std::string::npos &&
                   now.find("(c) at (6,0) {Third}") != std::string::npos;
          },
          60),
        "saved: the shapes, and \\usepackage{tikz}");
  {
    const std::string now = deck::test::read_file(root);
    std::size_t loads = 0;
    for (std::size_t at = now.find("\\usepackage{tikz}"); at != std::string::npos;
         at = now.find("\\usepackage{tikz}", at + 1))
      ++loads;
    check(loads == 1, std::format("TikZ loaded once, for two shapes ({})", loads));
  }
  check(wait_for([&] { return state(w).startsWith("Ready") && built(w, 1); }, 120),
        std::format("the shapes build: {}", state(w).toStdString()));
  look_at(&w, "menu-bar-shapes");

  // Insert ▸ Code adds a listing, loads listings and makes the frame fragile
  // in one step. The Format sidebar sets its language and line numbers.
  w.findChild<QToolButton*>("toolInsertCode")->click();
  check(wait_for([&] { return source->toPlainText().contains("\\begin{lstlisting}"); }, 30),
        "Insert Code: a listing in the frame");
  // The sidebar is rebuilt with each reading, so wait for the insert's build.
  wait_for([&] { return state(w).startsWith("Ready") && built(w, 1); }, 120);
  QTest::qWait(300);
  auto* language = static_cast<QComboBox*>(nullptr);
  check(wait_for(
          [&] {
            language = w.findChild<QComboBox*>("format:listing.language:language");
            return language != nullptr && language->isVisible();
          },
          30),
        "the Format sidebar has the listing's language");
  if (language != nullptr)
  {
    check(language->currentText() == "Plain text" && language->findText("Python") >= 0,
          std::format("not set: plain text ({})", language->currentText().toStdString()));
    const int python = language->findText("Python");
    language->setCurrentIndex(python);
    emit language->activated(python);
    QApplication::processEvents();
    const std::string said = w.statusBar()->currentMessage().toStdString();
    check(said.empty(), std::format("the language sent, no complaint: {}", said));
    check(wait_for([&] { return source->toPlainText().contains("\\begin{lstlisting}[language=Python]"); }, 30),
          std::format("its language set ({}; {}): pane:\n{}\nfile:\n{}", state(w).toStdString(),
                      w.statusBar()->currentMessage().toStdString(), source->toPlainText().toStdString(),
                      deck::test::read_file(root)));
  }
  wait_for([&] { return state(w).startsWith("Ready") && built(w, 1); }, 120);
  QTest::qWait(300);
  auto* numbers = static_cast<QComboBox*>(nullptr);
  check(wait_for(
          [&] {
            numbers = w.findChild<QComboBox*>("format:listing.numbers:numbers");
            return numbers != nullptr && numbers->isVisible();
          },
          30),
        "and its line numbers");
  if (numbers != nullptr)
  {
    const int left = numbers->findText("On the left");
    check(numbers->currentText() == "Off" && left >= 0, "line numbers: off, and on the left offered");
    numbers->setCurrentIndex(left);
    emit numbers->activated(left);
    check(wait_for([&] { return source->toPlainText().contains("[language=Python, numbers=left]"); }, 30),
          std::format("line numbers set: {}", source->toPlainText().toStdString()));
  }
  action("save")->trigger();
  check(wait_for(
          [&] {
            const std::string now = deck::test::read_file(root);
            return now.find("\\usepackage{listings}") != std::string::npos &&
                   now.find("\\begin{frame}[fragile]{Two}") != std::string::npos &&
                   now.find("\\begin{lstlisting}[language=Python, numbers=left]") != std::string::npos;
          },
          60),
        std::format("saved: listings loaded, the frame fragile:\n{}", deck::test::read_file(root)));
  check(wait_for([&] { return state(w).startsWith("Ready") && built(w, 1); }, 120),
        std::format("the listing builds: {}", state(w).toStdString()));
  look_at(&w, "menu-bar-code");
  // A language written by hand is matched in any case, as listings takes it;
  // one not among the choices shows as written, not as "Plain text".
  {
    const std::string saved = deck::test::read_file(root);
    for (const auto& [written, shown] : {std::pair{"python", "Python"}, std::pair{"Perl", "Perl"}})
    {
      std::string now = saved;
      now.replace(now.find("language=Python"), 15, std::string{"language="} + written);
      check(deck::engine::write_file(root, now).has_value(), "the language written by hand");
      check(wait_for(
              [&] {
                auto* by_hand = w.findChild<QComboBox*>("format:listing.language:language");
                return by_hand != nullptr && by_hand->currentText() == shown;
              },
              60),
            std::format("language={}: shown as {}", written, shown));
    }
    check(deck::engine::write_file(root, saved).has_value(), "and back");
    check(wait_for([&] { return source->toPlainText().contains("[language=Python, numbers=left]"); }, 60) &&
            wait_for([&] { return state(w).startsWith("Ready") && built(w, 1); }, 120),
          "the deck as it was");
  }

  // Insert ▸ Bulleted List and Numbered List; a list's kind in words.
  action("insertBullets")->trigger();
  check(wait_for([&] { return source->toPlainText().contains("\\begin{itemize}\n    \\item New item\n"); }, 30),
        std::format("Insert ▸ Bulleted List: an itemize of two items ({})", source->toPlainText().toStdString()));
  wait_for([&] { return state(w).startsWith("Ready") && built(w, 1); }, 120);
  QTest::qWait(300);
  if (auto* kind = w.findChild<QComboBox*>("format:list.kind:"))
  {
    QStringList shown;
    for (int k = 0; k < kind->count(); ++k)
      shown << kind->itemText(k);
    check(shown == QStringList{"Bullets", "Numbers", "Descriptions"} && kind->currentText() == "Bullets",
          std::format("its kind in words: {} ({})", shown.join(", ").toStdString(), kind->currentText().toStdString()));
    emit kind->activated(1);
    check(wait_for([&] { return source->toPlainText().contains("\\begin{enumerate}\n    \\item New item\n"); }, 30),
          "Numbers: an enumerate");
  }
  else
  {
    check(false, "the Format sidebar has the list's kind");
  }
  action("insertNumbers")->trigger();
  check(wait_for([&] { return source->toPlainText().count("\\begin{enumerate}") == 2; }, 30),
        "Insert ▸ Numbered List: an enumerate");
  action("save")->trigger();
  wait_for([&] { return deck::test::read_file(root).find("\\begin{enumerate}") != std::string::npos; }, 60);
  check(wait_for([&] { return state(w).startsWith("Ready") && built(w, 1); }, 120),
        std::format("the lists build: {}", state(w).toStdString()));

  // A frame copied and pasted: by Edit ▸ Copy and Paste with the frames
  // list's keyboard, by its keys, and in its menu.
  auto* frames_tree = w.findChild<QTreeWidget*>("frames");
  w.activateWindow();
  wait_for([&] { return w.isActiveWindow(); }, 5);
  frames_tree->setFocus();
  frames_tree->setCurrentItem(frames_tree->topLevelItem(0));
  wait_for([&] { return slide->property("page").toInt() == 1; }, 30);
  if (QApplication::focusWidget() == frames_tree)
  {
    QGuiApplication::clipboard()->clear();
    action("copy")->trigger();
    const QString copied = QGuiApplication::clipboard()->text();
    check(copied.startsWith("\\begin{frame}{One}") && copied.endsWith("\\end{frame}\n"),
          std::format("Edit ▸ Copy in the frames list: the frame's source ('{}')", copied.toStdString()));
    QGuiApplication::clipboard()->clear();
    QTest::keyClick(frames_tree, Qt::Key_C, Qt::ControlModifier);
    check(QGuiApplication::clipboard()->text() == copied,
          std::format("and by its key ('{}')", QGuiApplication::clipboard()->text().toStdString()));
    QGuiApplication::clipboard()->setText(copied);
    frames_tree->setCurrentItem(frames_tree->topLevelItem(2));
    wait_for([&] { return slide->property("page").toInt() == 3; }, 30);
    action("paste")->trigger();
    check(wait_for([&] { return frames_tree->topLevelItemCount() == 4; }, 60) &&
            frames_tree->topLevelItem(3)->text(0).contains("One"),
          std::format("Edit ▸ Paste: the frame after the one selected ({} rows)", frames_tree->topLevelItemCount()));
  }
  else
  {
    check(false, "the frames list takes the keyboard");
  }
  emit frames_tree->customContextMenuRequested(frames_tree->visualItemRect(frames_tree->topLevelItem(1)).center());
  if (auto* frames_menu = frames_tree->findChild<QMenu*>("framesMenu"))
  {
    QAction* copy_frame = frames_menu->findChild<QAction*>("menuCopyFrame");
    QAction* paste_frame = frames_menu->findChild<QAction*>("menuPasteFrame");
    check(copy_frame != nullptr && paste_frame != nullptr && paste_frame->isEnabled(),
          "the frames list's menu: Copy Frame, Paste Frame After");
    frames_menu->close();
  }
  else
  {
    check(false, "the frames list has its menu");
  }

  // The Help menu: the app's docs site first, then the Beamer User Guide
  // from TeX or CTAN, then the list of keys.
  action("beamerBuilderHelp")->trigger();
  check(opened == QUrl{"https://mathphysics-academy.github.io/beamer-builder/"} &&
          action("beamerBuilderHelp")->shortcut() == QKeySequence{QKeySequence::HelpContents},
        std::format("Help ▸ Beamer Builder Help opens the docs site, with the Help key: {}",
                    opened.toString().toStdString()));
  opened = QUrl{};
  action("beamerGuide")->trigger();
  check(wait_for([&] { return opened.isValid(); }, 30) && opened.toString().endsWith(".pdf"),
        std::format("Help ▸ Beamer User Guide opens the manual: {}", opened.toString().toStdString()));
  action("keyboardShortcuts")->trigger();
  if (auto* keys = w.findChild<QDialog*>("shortcutsWindow"))
  {
    auto* rows = keys->findChild<QTreeWidget*>("shortcutsList");
    bool find_listed = false;
    for (int i = 0; i < rows->topLevelItemCount(); ++i)
      find_listed =
        find_listed ||
        (rows->topLevelItem(i)->text(0) == QString::fromUtf8("Edit \u25b8 Find \u25b8 Find\u2026") &&
         rows->topLevelItem(i)->text(1) == QKeySequence{QKeySequence::Find}.toString(QKeySequence::NativeText));
    check(find_listed,
          std::format("Help ▸ Keyboard Shortcuts lists Edit ▸ Find ▸ Find… ({} rows)", rows->topLevelItemCount()));
    look_at(keys, "menu-bar-shortcuts");
    keys->close();
  }
  else
  {
    check(false, "Help ▸ Keyboard Shortcuts opens its window");
  }

#ifdef Q_OS_MACOS
  check(action("minimize") != nullptr && action("zoom") != nullptr && action("bringAllToFront") != nullptr,
        "Window: Minimize, Zoom, Bring All to Front");
#endif

  // Closing with an edit not saved: asked; Cancel keeps the window, Save
  // writes it and then closes.
  w.show_page(1);
  on(1);
  w.activateWindow();
  wait_for([&] { return w.isActiveWindow(); }, 5);
  source->setFocus();
  source->moveCursor(QTextCursor::End);
  QTest::keyClicks(source, " Figs.");
  check(source->toPlainText().endsWith(" Figs."),
        std::format("typed in the pane (read-only {}, focus {}, active {}, modal {}, popup {})", source->isReadOnly(),
                    QApplication::focusWidget() ? QApplication::focusWidget()->objectName().toStdString() : "none",
                    w.isActiveWindow(),
                    QApplication::activeModalWidget() ? QApplication::activeModalWidget()->objectName().toStdString()
                                                      : "none",
                    QApplication::activePopupWidget() ? QApplication::activePopupWidget()->objectName().toStdString() +
                                                          QApplication::activePopupWidget()->metaObject()->className()
                                                      : "none"));
  close_answer = QMessageBox::Cancel;
  w.close();
  check(asked == 1 && w.isVisible(), std::format("asked ({} times); Cancel keeps the window open", asked));
  // A failed save keeps the window open and says why, and a later save that
  // works does not close it. Skipped where a read-only folder can be written
  // to anyway, as on Windows or as root.
  {
    const fs::path folder = root.parent_path();
    fs::permissions(folder, fs::perms::owner_read | fs::perms::owner_exec, fs::perm_options::replace);
    const bool locked = !std::ofstream{folder / "probe"};
    if (locked)
    {
      close_answer = QMessageBox::Save;
      w.close();
      check(wait_for([&] { return w.statusBar()->currentMessage().startsWith("talk.tex could not be saved"); }, 60) &&
              w.isVisible(),
            std::format("a save that fails: the window stays open, and says so: {}",
                        w.statusBar()->currentMessage().toStdString()));
    }
    fs::permissions(folder, fs::perms::owner_all, fs::perm_options::replace);
    fs::remove(folder / "probe");
    if (locked)
    {
      action("save")->trigger();
      check(wait_for([&] { return deck::test::read_file(root).find("Figs.") != std::string::npos; }, 60),
            "saved by a save, once it can be");
      check(!wait_for([&] { return !w.isVisible(); }, 3), "and the window is not closed by it");
    }
  }
  close_answer = QMessageBox::Save;
  w.close();
  check(wait_for([&] { return !w.isVisible(); }, 60), "Save: written, then closed");
  check(deck::test::read_file(root).find("Figs.") != std::string::npos,
        std::format("the edit is in the file ({} asked; the pane had '{}'):\n{}", asked,
                    source->toPlainText().toStdString(), deck::test::read_file(root)));
}

/// Opening another deck saves this one's unwritten edits or asks first, as
/// on closing, since Session::open_root forgets them. With timed saving off,
/// Cancel keeps the deck, Save writes and opens, and Discard opens at once;
/// with it on, the edits are saved and the deck opens without asking.
void run_keep_edits_on_open()
{
  const Scratch s;
  auto deck = [&](const char* name) {
    const fs::path root = s.dir / name / "talk.tex";
    fs::create_directories(root.parent_path());
    std::ofstream{root, std::ios::binary} << "\\documentclass{beamer}\n\\begin{document}\n"
                                             "\\begin{frame}{One}\n  Apples.\n\\end{frame}\n\\end{document}\n";
    return root;
  };
  const fs::path a = deck("a");
  const fs::path b = deck("b");
  auto window_with = [&](const fs::path& settings_dir, int autosave, int* answer, int* asked) {
    deck::engine::Settings start;
    start.editing.autosave_seconds = autosave;
    check(deck::engine::save_settings(settings_dir, start).has_value(), "keep_edits_on_open: settings written");
    deck::app::WindowOptions options;
    options.build_folder = QString::fromStdString((s.dir / "builds").string());
    options.settings_folder = QString::fromStdString(settings_dir.string());
    options.confirm_close = [answer, asked](const QString&) {
      ++*asked;
      return *answer;
    };
    return std::make_unique<deck::app::Window>(options);
  };
  int answer = QMessageBox::Cancel;
  int asked = 0;
  auto w = window_with(s.dir / "settings-off", 0, &answer, &asked);
  w->show();
  const auto open_now = [&](const fs::path& root) {
    w->open(QString::fromStdString(root.string()));
    return wait_for([&] { return state(*w).startsWith("Ready"); }, 300);
  };
  const auto showing = [&] { return fs::path{w->windowFilePath().toStdString()}; };
  const auto type = [&](const char* words) {
    auto* source = w->findChild<QPlainTextEdit*>("source");
    source->setFocus();
    source->moveCursor(QTextCursor::End);
    QTest::keyClicks(source, words);
  };
  check(open_now(a), "keep_edits_on_open: the first deck builds");
  type(" Figs.");
  w->open(QString::fromStdString(b.string()));
  check(asked == 1 && showing() == a, std::format("asked ({}); Cancel keeps the deck: {}", asked, showing().string()));
  answer = QMessageBox::Save;
  w->open(QString::fromStdString(b.string()));
  check(wait_for([&] { return showing() == b; }, 60),
        std::format("Save: then the other opens: {}", showing().string()));
  check(deck::test::read_file(a).contains("Figs."), "and the edit was written first");
  check(wait_for([&] { return state(*w).startsWith("Ready"); }, 300), "the second deck builds");
  type(" Kiwis.");
  answer = QMessageBox::Discard;
  w->open(QString::fromStdString(a.string()));
  check(showing() == a && !deck::test::read_file(b).contains("Kiwis."),
        "Discard: opened at once, the edit not written");
  w.reset();

  // Saving after a time on: saved, then opened, not asked.
  int asked_on = 0;
  w = window_with(s.dir / "settings-on", 30, &answer, &asked_on);
  w->show();
  check(open_now(b), "keep_edits_on_open: with autosave, the deck builds");
  type(" Pears.");
  w->open(QString::fromStdString(a.string()));
  check(wait_for([&] { return showing() == a; }, 60) && asked_on == 0,
        std::format("autosave on: saved, then opened, unasked ({} asked): {}", asked_on, showing().string()));
  check(deck::test::read_file(b).contains("Pears."), "and the edit was written");
}

/// A deck in Open Recent that is no longer where it was. The window says so;
/// Cancel keeps it in the menu, Remove from Menu drops it, and Locate… opens
/// it where it is now and remembers that.
void run_missing_recent()
{
  const Scratch s;
  const fs::path settings_dir = s.dir / "settings";
  fs::create_directories(s.dir / "moved");
  const fs::path gone = s.dir / "was" / "talk.tex";
  const fs::path moved = s.dir / "moved" / "talk.tex";
  check(deck::engine::write_file(moved, "\\documentclass{beamer}\n\\title{Talk}\n\\begin{document}\n"
                                        "\\begin{frame}{One}\nHello.\n\\end{frame}\n\\end{document}\n")
          .has_value(),
        "missing_recent: the deck written where it is now");
  deck::engine::Settings start;
  start.window.recent_decks = {gone.string()};
  check(deck::engine::save_settings(settings_dir, start).has_value(), "missing_recent: settings written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString(settings_dir.string());
  options.search_for_tex = false;
  QString chosen;
  options.choose_deck = [&] { return chosen; };
  deck::app::Window w{options};
  w.show();
  QApplication::processEvents();
  auto recents = [&] { return deck::engine::load_settings(settings_dir).settings.window.recent_decks; };
  auto ask = [&]() -> QMessageBox* {
    auto* recent = w.findChild<QMenu*>("recent");
    if (recent == nullptr || recent->actions().isEmpty())
      return nullptr;
    recent->actions().front()->trigger();
    QApplication::processEvents();
    return w.findChild<QMessageBox*>("missingRecent");
  };

  QMessageBox* box = ask();
  check(box != nullptr && box->isVisible(), "a deck not there: a message on the window");
  if (box == nullptr)
    return;
  check(box->text().contains(QString::fromUtf8("\u201ctalk.tex\u201d")) && box->informativeText().contains("was"),
        std::format("it names the file and where it was: {} / {}", box->text().toStdString(),
                    box->informativeText().toStdString()));
  look_at(box, "missing-recent");
  box->button(QMessageBox::Cancel)->click();
  QApplication::processEvents();
  check(recents() == std::vector<std::string>{gone.string()}, "Cancel: still in the menu");

  box = ask();
  check(box != nullptr, "asked again");
  if (box == nullptr)
    return;
  box->findChild<QPushButton*>("removeRecent")->click();
  QApplication::processEvents();
  check(recents().empty() && w.findChild<QMenu*>("recent")->actions().size() == 1,
        "Remove from Menu: gone from the menu and the settings (Clear Menu alone left)");

  start.window.recent_decks = {gone.string()};
  check(deck::engine::save_settings(settings_dir, start).has_value(), "missing_recent: settings again");
  deck::app::Window again{options};
  again.show();
  QApplication::processEvents();
  auto* recent = again.findChild<QMenu*>("recent");
  recent->actions().front()->trigger();
  QApplication::processEvents();
  box = again.findChild<QMessageBox*>("missingRecent");
  check(box != nullptr, "and in a window opened again");
  if (box == nullptr)
    return;
  chosen = QString::fromStdString(moved.string());
  box->findChild<QPushButton*>("locateDeck")->click();
  check(wait_for([&] { return fs::path{again.windowFilePath().toStdString()} == moved; }, 30),
        std::format("Locate…: the deck opened where it is now ({})", again.windowFilePath().toStdString()));
  const auto kept = recents();
  check(!std::ranges::contains(kept, gone.string()) && !kept.empty() &&
          fs::path{kept.front()}.filename() == "talk.tex" && fs::path{kept.front()}.parent_path().filename() == "moved",
        std::format("and remembered there, not where it was ({})", kept.empty() ? "" : kept.front()));
}

/// A block's alignment, from the Format sidebar and the slide's Align
/// menu, and Insert Before from the slide's menu: each one edit, written
/// as the library writes it, undone.
void run_align()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "align.tex";
  const std::string original = "\\documentclass{beamer}\n"
                               "\\begin{document}\n"
                               "\\begin{frame}{Align}\n"
                               "  Lonely words here.\n"
                               "\n"
                               "  \\begin{center}\n"
                               "    Twin one.\n"
                               "\n"
                               "    Twin two.\n"
                               "  \\end{center}\n"
                               "  \\begin{itemize}\n"
                               "    \\item Apples\n"
                               "  \\end{itemize}\n"
                               "\\end{frame}\n"
                               "\\end{document}\n";
  check(deck::engine::write_file(root, original).has_value(), "align: the deck is written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* slide = w.findChild<QWidget*>("slide");
  check(built(w, 300) && wait_for([&] { return !slide->property("words").toStringList().isEmpty(); }, 60),
        std::format("the align deck builds: {}", state(w).toStdString()));
  auto word = [&](const QString& name) -> std::optional<QPoint> {
    const double scale = slide->property("pageScale").toDouble();
    for (const QString& line : slide->property("words").toStringList())
      if (const QStringList parts = line.split(' '); parts.size() == 3 && parts[0] == name)
        return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + parts[1].toDouble() * scale),
                      static_cast<int>(slide->property("pageOriginY").toDouble() + parts[2].toDouble() * scale)};
    return std::nullopt;
  };
  auto saved = [&](const std::string& want, bool present) {
    w.findChild<QAction*>("save")->trigger();
    return wait_for(
      [&] {
        const auto bytes = deck::test::read_file_if_there(root);
        return bytes && bytes->contains(want) == present;
      },
      30);
  };
  auto undo = [&] {
    auto* a = w.findChild<QAction*>("undo");
    wait_for([&] { return a->isEnabled(); }, 10);
    a->trigger();
  };
  // Clicked once saved, built and located, the words drawn again: an edit
  // made against a reading the session has moved past is refused.
  QStringList messages;
  QObject::connect(w.statusBar(), &QStatusBar::messageChanged, w.statusBar(), [&](const QString& m) {
    if (!m.isEmpty())
      messages << m;
  });
  auto ready_at = [&](const QString& name) {
    std::optional<QPoint> at;
    auto ready = [&] {
      at = word(name);
      return !w.isWindowModified() && state(w).startsWith("Ready") && slide->property("locatable").toBool() &&
             at.has_value();
    };
    // Ready twice, half a second apart: the first may be the reading from
    // before an undo just asked for, which the window has yet to hear of.
    for (int tries = 0; tries < 20; ++tries)
    {
      wait_for(ready, 120);
      QTest::qWait(500);
      if (ready())
        break;
    }
    return at;
  };
  auto right_click = [&](QPoint at) -> QMenu* {
    QContextMenuEvent e{QContextMenuEvent::Mouse, at, slide->mapToGlobal(at)};
    QApplication::sendEvent(slide, &e);
    QMenu* menu = nullptr;
    wait_for(
      [&] {
        for (auto* m : slide->findChildren<QMenu*>("slideMenu"))
          if (m->isVisible())
            menu = m;
        return menu != nullptr;
      },
      5);
    return menu;
  };
  auto listed = [](const QMenu* m) {
    QStringList out;
    if (m != nullptr)
      for (QAction* a : m->actions())
        if (!a->isSeparator())
          out << (a->menu() != nullptr ? a->menu()->objectName() : a->objectName()) + (a->isChecked() ? "*" : "");
    return out;
  };
  auto choose = [](QMenu* menu, const QString& name) {
    QAction* a = menu != nullptr ? menu->findChild<QAction*>(name) : nullptr;
    if (menu != nullptr)
      menu->close();
    if (a != nullptr)
      a->trigger();
    return a != nullptr;
  };
  auto align_box = [&]() -> QComboBox* {
    QComboBox* found = nullptr;
    wait_for(
      [&] {
        found = w.findChild<QComboBox*>("format:block.align:");
        return found != nullptr && found->isVisible();
      },
      30);
    return found;
  };

  // The sidebar: a paragraph with no alignment of its own, centered.
  if (const auto lonely = ready_at("Lonely"))
  {
    QTest::mouseClick(slide, Qt::LeftButton, {}, *lonely);
    check(wait_for([&] { return slide->property("selection").toString() == "block 1"; }, 10),
          std::format("the paragraph selected: {}", slide->property("selection").toString().toStdString()));
    QComboBox* box = align_box();
    QStringList offered;
    if (box != nullptr)
      for (int k = 0; k < box->count(); ++k)
        offered << box->itemText(k);
    check(box != nullptr && box->currentText() == "Default" &&
            offered == QStringList{"Default", "Left", "Center", "Right"},
          std::format("the sidebar's Alignment: Default of {}", offered.join(", ").toStdString()));
    look_at(&w, "align-sidebar-default");
    // Chosen again if the sidebar was drawn anew under the first choice,
    // which the window then ignores.
    for (int tries = 0; tries < 5 && !w.isWindowModified(); ++tries)
    {
      if (box = align_box(); box != nullptr)
      {
        const int centre = box->findData(QString{"center"});
        box->setCurrentIndex(centre);
        emit box->activated(centre);
      }
      wait_for([&] { return w.isWindowModified(); }, 2);
    }
    check(saved("  \\begin{center}\n    Lonely words here.\n  \\end{center}\n", true),
          std::format("centered from the sidebar ({}): {}", messages.join(" | ").toStdString(),
                      deck::test::read_file(root)));
    check(wait_for([&] { return slide->property("selection").toString() == "block 1.1"; }, 30),
          std::format("the paragraph still selected, inside its environment: {}",
                      slide->property("selection").toString().toStdString()));
    box = align_box();
    check(box != nullptr && box->currentText() == "Center", "the sidebar shows Center");
    look_at(&w, "align-sidebar-centre");
  }

  // The slide's menu: Align after Change To's place, its choice checked;
  // Right renames the environment, Default takes it away.
  if (const auto lonely = ready_at("Lonely"))
  {
    QMenu* menu = right_click(*lonely);
    QMenu* align = menu != nullptr ? menu->findChild<QMenu*>("slideMenuAlign") : nullptr;
    const QStringList got = listed(menu);
    check(got.size() > 2 && got[0] == "slideMenuEdit" && got[1] == "slideMenuAppear" && got[2] == "slideMenuAlign",
          std::format("Align in the menu's first group: {}", got.join(", ").toStdString()));
    check(listed(align) == QStringList{"slideMenuAlign:default", "slideMenuAlign:flushleft", "slideMenuAlign:center*",
                                       "slideMenuAlign:flushright"},
          std::format("its choices, Centre checked: {}", listed(align).join(", ").toStdString()));
    if (menu != nullptr && align != nullptr)
    {
      look_at(menu, "align-menu");
      align->adjustSize();
      look_at(align, "align-menu-choices");
    }
    check(choose(menu, "slideMenuAlign:flushright") &&
            saved("  \\begin{flushright}\n    Lonely words here.\n  \\end{flushright}\n", true) &&
            !deck::test::read_file(root).contains("\\begin{center}\n    \\begin"),
          std::format("Right renames it, nothing nested: {}", deck::test::read_file(root)));
  }
  if (const auto lonely = ready_at("Lonely"))
  {
    QMenu* menu = right_click(*lonely);
    check(choose(menu, "slideMenuAlign:default") && saved("  Lonely words here.\n\n  \\begin{center}", true) &&
            deck::test::read_file(root) == original,
          std::format("Default takes it away: the original bytes again ({}; said {}): {}",
                      slide->property("selection").toString().toStdString(), messages.join(" | ").toStdString(),
                      deck::test::read_file(root)));
  }

  // An environment holding two blocks: both change, and the status bar says so.
  if (const auto twin = ready_at("Twin"))
  {
    QMenu* menu = right_click(*twin);
    check(choose(menu, "slideMenuAlign:flushleft"), "Left chosen for one of two");
    check(
      wait_for([&] { return w.statusBar()->currentMessage().contains("other blocks"); }, 10),
      std::format("the status bar says the others change too: '{}'", w.statusBar()->currentMessage().toStdString()));
    check(saved("  \\begin{flushleft}\n    Twin one.\n\n    Twin two.\n  \\end{flushleft}\n", true),
          std::format("one environment, renamed, for both ({}; said {}): {}",
                      slide->property("selection").toString().toStdString(), messages.join(" | ").toStdString(),
                      deck::test::read_file(root)));
    look_at(&w, "align-two-blocks");
    undo();
    check(saved(original, true), "undone");
  }

  // Insert Before: the Insert menu's entries; an item before Apples, text
  // before the paragraph.
  if (const auto apples = ready_at("Apples"))
  {
    QMenu* menu = right_click(*apples);
    const QStringList got = listed(menu);
    const auto before_at = got.indexOf("slideMenuInsertBefore");
    check(before_at >= 0 && before_at + 1 < got.size() && got[before_at + 1] == "slideMenuInsert",
          std::format("Insert Before just above Insert After: {}", got.join(", ").toStdString()));
    QMenu* before = menu != nullptr ? menu->findChild<QMenu*>("slideMenuInsertBefore") : nullptr;
    check(listed(before) ==
            QStringList{"slideMenuBefore:insertItem", "slideMenuBefore:insertBullets", "slideMenuBefore:insertNumbers",
                        "slideMenuBefore:insertText", "slideMenuBefore:insertBlock", "slideMenuBefore:insertEquation",
                        "slideMenuBefore:insertColumns", "slideMenuBefore:insertTable", "slideMenuBefore:insertCode",
                        "slideMenuBeforeShape", "slideMenuBefore:insertImage"},
          std::format("Insert Before's entries: {}", listed(before).join(", ").toStdString()));
    const QMenu* shapes = menu != nullptr ? menu->findChild<QMenu*>("slideMenuBeforeShape") : nullptr;
    check(listed(shapes).size() == 6, std::format("and its shapes: {}", listed(shapes).join(", ").toStdString()));
    if (menu != nullptr && before != nullptr)
    {
      look_at(menu, "align-insert-before");
      before->adjustSize();
      look_at(before, "align-insert-before-choices");
    }
    check(choose(menu, "slideMenuBefore:insertItem") && saved("    \\item New item\n    \\item Apples\n", true),
          std::format("an item before Apples: {}", deck::test::read_file(root)));
    undo();
    check(saved(original, true), "undone");
  }
  if (const auto lonely = ready_at("Lonely"))
  {
    QMenu* menu = right_click(*lonely);
    check(choose(menu, "slideMenuBefore:insertText") && saved("  New text.\n\n  Lonely words here.\n", true),
          std::format("text before the paragraph: {}", deck::test::read_file(root)));
    check(wait_for([&] { return slide->property("selection").toString() == "block 1"; }, 30),
          "the new text selected, where the paragraph was");
    undo();
    check(saved(original, true) && wait_for([&] { return !w.isWindowModified(); }, 30), "undone: nothing unsaved");
  }
}

/// The slide's menu for what is clicked, such as a block's kind or an
/// image's file and size; Show on Slide from the pane's menu; and Show in
/// Finder from the Files list.
void run_menus_by_kind()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "kinds.tex";
  {
    QImage picture{40, 30, QImage::Format_RGB32};
    picture.fill(Qt::darkCyan);
    picture.save(QString::fromStdString((s.dir / "deck" / "pic.png").string()));
    picture.fill(Qt::darkRed);
    picture.save(QString::fromStdString((s.dir / "other.png").string()));
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass{beamer}\n"
           "\\begin{document}\n"
           "\\begin{frame}{Kinds}\n"
           "  \\begin{block}{Note}\n"
           "    Written down.\n"
           "  \\end{block}\n"
           "  \\includegraphics[width=3cm,height=2cm]{pic}\n"
           "\\end{frame}\n"
           "\\begin{frame}{Steps}\n"
           "  Always here.\n"
           "  \\only<2>{Only later.}\n"
           "\\end{frame}\n"
           "\\end{document}\n";
  }
  QStringList revealed;
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  // The path as the system writes it: backslashes on Windows.
  options.reveal = [&](const QString& path) { revealed << path; };
  options.choose_image = [&] { return QString::fromStdString((s.dir / "other.png").string()); };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* slide = w.findChild<QWidget*>("slide");
  auto* source = w.findChild<QPlainTextEdit*>("source");
  check(built(w, 300) && wait_for([&] { return !slide->property("words").toStringList().isEmpty(); }, 60),
        std::format("the kinds deck builds: {}", state(w).toStdString()));
  auto word = [&](const QString& name) -> std::optional<QPointF> {
    for (const QString& line : slide->property("words").toStringList())
    {
      const QStringList parts = line.split(' ');
      if (parts.size() == 3 && parts[0] == name)
        return QPointF{parts[1].toDouble(), parts[2].toDouble()};
    }
    return std::nullopt;
  };
  auto pixel = [&](QPointF p) {
    const double scale = slide->property("pageScale").toDouble();
    return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + p.x() * scale),
                  static_cast<int>(slide->property("pageOriginY").toDouble() + p.y() * scale)};
  };
  auto saved = [&](const std::string& want, bool present) {
    w.findChild<QAction*>("save")->trigger();
    return wait_for(
      [&] {
        const auto bytes = deck::test::read_file_if_there(root);
        return bytes && bytes->contains(want) == present;
      },
      30);
  };
  auto undo = [&] {
    auto* a = w.findChild<QAction*>("undo");
    wait_for([&] { return a->isEnabled(); }, 10);
    a->trigger();
  };
  auto open_menu = [&](QWidget* on, QPoint at, const QString& name) -> QMenu* {
    QContextMenuEvent e{QContextMenuEvent::Mouse, at, on->mapToGlobal(at)};
    QApplication::sendEvent(on, &e);
    QMenu* menu = nullptr;
    wait_for(
      [&] {
        for (auto* m : w.findChildren<QMenu*>(name))
          if (m->isVisible())
            menu = m;
        return menu != nullptr;
      },
      5);
    return menu;
  };
  // The menu's action named `name`, the menu closed first, as a click does.
  auto choose = [](QMenu* menu, const QString& name) {
    QAction* a = menu != nullptr ? menu->findChild<QAction*>(name) : nullptr;
    if (menu != nullptr)
      menu->close();
    if (a != nullptr && a->isEnabled())
      a->trigger();
    return a != nullptr && a->isEnabled();
  };
  // The cursor put on the source's line holding `words`: the pane selects
  // what is there, on the slide too.
  auto cursor_on = [&](const QString& words) {
    const auto at = static_cast<int>(source->toPlainText().indexOf(words));
    QTextCursor c{source->document()};
    c.setPosition(std::max(at, 0));
    source->setTextCursor(c);
    return at >= 0;
  };
  auto selection_middle = [&] {
    return pixel(
      QPointF{(slide->property("selectionLeft").toDouble() + slide->property("selectionRight").toDouble()) / 2,
              (slide->property("selectionTop").toDouble() + slide->property("selectionBottom").toDouble()) / 2});
  };

  // A block: Change To, its kinds; one chosen, written, undone.
  w.show_page(1);
  if (const auto note = word("Written"))
  {
    QMenu* menu = open_menu(slide, pixel(*note), "slideMenu");
    QMenu* kinds = menu != nullptr ? menu->findChild<QMenu*>("slideMenuKind") : nullptr;
    QStringList got;
    if (kinds != nullptr)
      for (QAction* a : kinds->actions())
        got << a->objectName() + (a->isChecked() ? "*" : "");
    check(slide->property("selection").toString() == "block 1.1" &&
            got == QStringList{"slideMenuKind:block*", "slideMenuKind:alertblock", "slideMenuKind:exampleblock"},
          std::format("Change To lists the kinds, this one checked ({}): {}",
                      slide->property("selection").toString().toStdString(), got.join(", ").toStdString()));
    if (kinds != nullptr)
      look_at(menu, "slide-menu-kinds");
    check(choose(menu, "slideMenuKind:alertblock") && saved("\\begin{alertblock}{Note}", true) &&
            deck::test::read_file(root).contains("\\end{alertblock}"),
          std::format("an alert block now: {}", deck::test::read_file(root)));
    undo();
    check(saved("\\begin{block}{Note}", true), std::format("undone: {}", deck::test::read_file(root)));
  }
  else
    check(false, "the block's words drawn");

  // An image, selected from the source: its menu has Replace Image…,
  // Reset Size and Show in Finder.
  check(built(w, 120), "built again after the undo");
  w.show_page(1);
  check(wait_for([&] { return cursor_on("\\includegraphics"); }, 30) &&
          wait_for([&] { return slide->property("selection").toString() == "block 2"; }, 10),
        std::format("the image selected from the source: {}", slide->property("selection").toString().toStdString()));
  {
    QMenu* menu = open_menu(slide, selection_middle(), "slideMenu");
    QStringList listed;
    if (menu != nullptr)
      for (QAction* a : menu->actions())
        if (!a->isSeparator())
          listed << a->objectName() + (a->isEnabled() ? "" : "(off)");
    check(menu != nullptr && slide->property("selection").toString() == "block 2" &&
            listed.contains("slideMenuReplaceImage") && listed.contains("slideMenuResetSize") &&
            listed.contains("slideMenuRevealImage"),
          std::format("the image's menu: {}", listed.join(", ").toStdString()));
    check(choose(menu, "slideMenuRevealImage") && revealed.size() == 1 &&
            QDir::fromNativeSeparators(revealed.back()).endsWith("/deck/pic.png"),
          std::format("Show in Finder finds pic.png for {{pic}}: {}", revealed.join(", ").toStdString()));
    menu = open_menu(slide, selection_middle(), "slideMenu");
    check(choose(menu, "slideMenuResetSize") && saved("\\includegraphics{pic}", true),
          std::format("Reset Size takes width and height away, as one edit: {}", deck::test::read_file(root)));
    undo();
    check(saved("\\includegraphics[width=3cm,height=2cm]{pic}", true),
          std::format("one Undo puts both back: {}", deck::test::read_file(root)));
  }
  check(built(w, 120), "built again after that undo");
  w.show_page(1);
  check(wait_for([&] { return cursor_on("\\includegraphics"); }, 30) &&
          wait_for([&] { return slide->property("selection").toString() == "block 2"; }, 10),
        "the image selected again");
  {
    QMenu* menu = open_menu(slide, selection_middle(), "slideMenu");
    check(choose(menu, "slideMenuReplaceImage") && saved("other.png}", true) &&
            deck::test::read_file(root).contains("\\includegraphics[width=3cm,height=2cm]{"),
          std::format("Replace Image… writes the new picture, the size kept (the window says '{}'; selection {}): {}",
                      w.statusBar()->currentMessage().toStdString(),
                      slide->property("selection").toString().toStdString(), deck::test::read_file(root)));
    undo();
    check(saved("{pic}\n", true), std::format("undone: {}", deck::test::read_file(root)));
  }

  // Show on Slide: the line of \only<2> is drawn on the frame's second
  // page only, which is where it goes, the line marked there.
  check(built(w, 120), "built again for Show on Slide");
  w.show_page(2);
  check(wait_for([&] { return source->toPlainText().contains("Only later."); }, 30) && cursor_on("Only later."),
        "the pane on the frame with steps");
  wait_for([&] { return slide->property("page").toInt() == 2; }, 10);
  {
    const QRect line = source->cursorRect();
    QMenu* menu = open_menu(source->viewport(), line.center(), "sourceMenu");
    check(menu != nullptr && menu->findChild<QAction*>("sourceMenuShow") != nullptr,
          "the source pane's menu has Show on Slide");
    choose(menu, "sourceMenuShow");
    check(wait_for([&] { return slide->property("page").toInt() == 3; }, 10) &&
            slide->property("shownLine").toInt() == 11 && slide->property("highlights").toInt() > 0,
          std::format("on page 3, where it is drawn, line 11 marked: page {}, line {}, {} marks",
                      slide->property("page").toInt(), slide->property("shownLine").toInt(),
                      slide->property("highlights").toInt()));
    look_at(&w, "show-on-slide");
  }

  // The Files list: Show in Finder on a file's row.
  auto* files = w.findChild<QTreeWidget*>("files");
  QTreeWidgetItem* row = files != nullptr && files->topLevelItemCount() > 0 ? files->topLevelItem(0) : nullptr;
  check(row != nullptr, "the Files list has the deck's file");
  if (row != nullptr)
  {
    if (auto* tabs = w.findChild<QTabWidget*>("sidebarTabs"))
      tabs->setCurrentWidget(files);
    files->scrollToItem(row);
    QMenu* menu = open_menu(files->viewport(), files->visualItemRect(row).center(), "filesMenu");
    check(choose(menu, "filesMenuReveal") && revealed.size() == 2 &&
            QDir::fromNativeSeparators(revealed.back()).endsWith("/deck/kinds.tex"),
          std::format("Show in Finder on the file's row: {}", revealed.join(", ").toStdString()));
  }
}

/// The slide's right-click menu, Delete on the slide, the title edited in
/// the pane's opening line, and the pane following onto a section hook's
/// slide; each edit undone.
void run_slide_menu()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "menu.tex";
  {
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass{beamer}\n"
           "\\AtBeginSection[]{\\begin{frame}\\tableofcontents[currentsection]\\end{frame}}\n"
           "\\begin{document}\n"
           "\\begin{frame}{Fruit}\n"
           "  \\begin{itemize}\n"
           "  \\item Apples\n"
           "  \\item Pears\n"
           "  \\end{itemize}\n"
           "\\end{frame}\n"
           "\\section{Later}\n"
           "\\begin{frame}{Second}\n"
           "  Plain words.\n"
           "\\end{frame}\n"
           "\\end{document}\n";
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* slide = w.findChild<QWidget*>("slide");
  auto* source = w.findChild<QPlainTextEdit*>("source");
  check(built(w, 300) && wait_for([&] { return !slide->property("words").toStringList().isEmpty(); }, 60),
        std::format("the menu deck builds: {}", state(w).toStdString()));
  auto word = [&](const QString& name) -> std::optional<QPointF> {
    for (const QString& line : slide->property("words").toStringList())
    {
      const QStringList parts = line.split(' ');
      if (parts.size() == 3 && parts[0] == name)
        return QPointF{parts[1].toDouble(), parts[2].toDouble()};
    }
    return std::nullopt;
  };
  auto pixel = [&](QPointF p) {
    const double scale = slide->property("pageScale").toDouble();
    return QPoint{static_cast<int>(slide->property("pageOriginX").toDouble() + p.x() * scale),
                  static_cast<int>(slide->property("pageOriginY").toDouble() + p.y() * scale)};
  };
  auto saved = [&](const std::string& want, bool present) {
    w.findChild<QAction*>("save")->trigger();
    return wait_for(
      [&] {
        const auto bytes = deck::test::read_file_if_there(root);
        return bytes && bytes->contains(want) == present;
      },
      30);
  };
  // Once the edit is in the history the window shows.
  auto undo = [&] {
    auto* a = w.findChild<QAction*>("undo");
    wait_for([&] { return a->isEnabled(); }, 10);
    a->trigger();
  };
  check(w.findChild<QAction*>("quit") != nullptr && w.findChild<QAction*>("quit")->menuRole() == QAction::QuitRole,
        "File has Quit (Exit on Windows), the application menu's on macOS");

  // The title, in the pane's locked opening line: edited there, undone.
  w.show_page(1);
  auto* title = w.findChild<QLineEdit*>("frameTitleField");
  auto* head = w.findChild<QLabel*>("frameHead");
  auto* tail = w.findChild<QLabel*>("frameHeadTail");
  check(wait_for([&] { return title != nullptr && title->isVisible() && title->text() == "Fruit"; }, 30) && head &&
          head->property("plainText").toString() == "\\begin{frame}{" && tail &&
          tail->property("plainText").toString() == "}",
        std::format("the title editable in the opening line: '{}' '{}' '{}'",
                    head ? head->property("plainText").toString().toStdString() : "",
                    title ? title->text().toStdString() : "",
                    tail ? tail->property("plainText").toString().toStdString() : ""));
  if (title != nullptr)
  {
    look_at(&w, "slide-menu-title-field");
    // Focus moves only in the active window: offscreen, none may be, and
    // the Esc check below would find the keyboard nowhere.
    w.activateWindow();
    wait_for([&] { return w.isActiveWindow(); }, 5);
    title->setFocus();
    title->selectAll();
    QTest::keyClicks(title, "Fruit bowl");
    QTest::keyClick(title, Qt::Key_Return);
    check(saved("\\begin{frame}{Fruit bowl}\n", true),
          std::format("the title written: {}", deck::test::read_file(root)));
    check(wait_for([&] { return title->isVisible() && title->text() == "Fruit bowl"; }, 30),
          "the field shows it, read back");
    undo();
    check(saved("\\begin{frame}{Fruit}\n", true), std::format("undone: {}", deck::test::read_file(root)));
    // Esc throws a change away. The field must show the undone title before
    // typing, or it keeps what it had.
    check(wait_for([&] { return title->text() == "Fruit"; }, 30), "the field shows the undone title");
    title->setFocus();
    title->selectAll();
    QTest::keyClicks(title, "Nothing");
    QTest::keyClick(title, Qt::Key_Escape);
    check(title->text() == "Fruit" && source->hasFocus(),
          std::format("Esc puts the title back, the keyboard in the pane ('{}'; focus on {}; active {})",
                      title->text().toStdString(),
                      QApplication::focusWidget() ? QApplication::focusWidget()->objectName().toStdString() : "nothing",
                      w.isActiveWindow()));

    // The title field and the slide stay in step: the field with the keyboard
    // selects the title on the slide, and a click on the slide's title
    // selects it in the field, with nothing selected in the text below.
    check(built(w, 120) && wait_for([&] { return word("Pears").has_value(); }, 60), "title: built again");
    {
      QTextCursor c = source->textCursor();
      c.setPosition(static_cast<int>(source->toPlainText().indexOf("Pears")));
      source->setTextCursor(c);
    }
    check(wait_for([&] { return slide->property("selection").toString() == "block 1.2"; }, 10),
          std::format("title: the pane's cursor on Pears selects it ({})",
                      slide->property("selection").toString().toStdString()));
    title->setFocus();
    // Its boxes are waited for too: they are drawn after the selection is set.
    check(
      wait_for(
        [&] {
          return slide->property("selection").toString() == "title" && slide->property("selectionBoxes").toInt() > 0;
        },
        10),
      std::format("the title's field given the keyboard: the title selected on the slide ({}, {} boxes)",
                  slide->property("selection").toString().toStdString(), slide->property("selectionBoxes").toInt()));
    look_at(&w, "slide-menu-title-from-field");
    source->setFocus();
    {
      QTextCursor c = source->textCursor();
      c.setPosition(static_cast<int>(source->toPlainText().indexOf("Pears")));
      source->setTextCursor(c);
    }
    wait_for([&] { return slide->property("selection").toString() == "block 1.2"; }, 10);
    if (const auto fruit = word("Fruit"))
    {
      QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*fruit));
      check(wait_for([&] { return slide->property("selection").toString() == "title"; }, 10) &&
              title->selectedText() == "Fruit" && !source->textCursor().hasSelection(),
            std::format("the title clicked on the slide: selected in its field ('{}'), none in the text below ({})",
                        title->selectedText().toStdString(), slide->property("selection").toString().toStdString()));
      look_at(&w, "slide-menu-title-from-slide");
      check(!slide->property("draggable").toBool(), "the title is not dragged: it does not move");
      if (const auto pears = word("Pears"))
      {
        QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*pears));
        check(wait_for([&] { return slide->property("selection").toString() == "block 1.2"; }, 10) &&
                !title->hasSelectedText(),
              "another thing clicked: the title's field no longer selected");
      }
    }
    else
    {
      check(false, "title: Fruit drawn on the slide");
    }
  }

  // Right-click on an item: it is selected and the menu is the item's
  // and the frame's.
  check(built(w, 120) && wait_for([&] { return word("Pears").has_value(); }, 60), "built again; Pears drawn");
  auto right_click = [&](QPoint at) -> QMenu* {
    QContextMenuEvent e{QContextMenuEvent::Mouse, at, slide->mapToGlobal(at)};
    QApplication::sendEvent(slide, &e);
    QMenu* menu = nullptr;
    wait_for(
      [&] {
        for (auto* m : slide->findChildren<QMenu*>("slideMenu"))
          if (m->isVisible())
            menu = m;
        return menu != nullptr;
      },
      5);
    return menu;
  };
  auto names = [](QMenu* m) {
    QStringList out;
    for (QAction* a : m->actions())
      if (!a->isSeparator())
        out << (a->objectName().isEmpty() && a->menu() ? a->menu()->objectName() : a->objectName());
    return out;
  };
  if (const auto pears = word("Pears"))
  {
    QMenu* menu = right_click(pixel(*pears));
    const QStringList got = menu ? names(menu) : QStringList{};
    check(menu != nullptr && slide->property("selection").toString() == "block 1.2" &&
            // In groups: edit, arrange, insert, copy and show, the frame.
            // An item's Align is its list's.
            got == QStringList{"slideMenuEdit", "slideMenuAppear", "slideMenuAlign", "slideMenuMoveUp",
                               "slideMenuMoveDown", "slideMenuDuplicate", "slideMenuDelete", "slideMenuInsertBefore",
                               "slideMenuInsert", "slideMenuCopy", "slideMenuCopyImage", "slideMenuSource",
                               "slideMenuFrame", "presentFromHere"},
          std::format("the item's menu ({}): {}", slide->property("selection").toString().toStdString(),
                      got.join(", ").toStdString()));
    if (menu != nullptr)
    {
      look_at(menu, "slide-menu");
      // The frame's own in their submenu; the item's moves as its list
      // allows; and it can be dragged.
      QMenu* frame_part = menu->findChild<QMenu*>("slideMenuFrame");
      check(frame_part != nullptr &&
              names(frame_part) == QStringList{"slideMenuFrameSource", "insertFrame", "slideMenuNewSection",
                                               "slideMenuNewSubsection", "duplicateFrame", "deleteFrameAction"},
            std::format("the frame's in a submenu: {}", frame_part ? names(frame_part).join(", ").toStdString() : ""));
      check(menu->findChild<QAction*>("slideMenuMoveUp")->isEnabled() &&
              !menu->findChild<QAction*>("slideMenuMoveDown")->isEnabled() && slide->property("draggable").toBool(),
            "the list's last item: up, not down (dimmed), and dragged");
      menu->findChild<QAction*>("slideMenuCopy")->trigger();
      menu->close();
      check(QGuiApplication::clipboard()->text() == "\\item Pears",
            std::format("Copy as LaTeX: '{}'", QGuiApplication::clipboard()->text().toStdString()));
    }
    menu = right_click(pixel(*pears));
    if (menu != nullptr)
    {
      QAction* duplicate = menu->findChild<QAction*>("slideMenuDuplicate");
      menu->close();
      if (duplicate != nullptr)
        duplicate->trigger();
      check(saved("  \\item Pears\n  \\item Pears\n", true), std::format("Duplicate: {}", deck::test::read_file(root)));
      undo();
      check(saved("  \\item Pears\n  \\item Pears\n", false), std::format("undone: {}", deck::test::read_file(root)));
    }
  }
  // Delete on the slide removes the selected item, then is undone. The click
  // waits until the undone build is shown, since before that a click selects
  // the frame and waits for the build.
  auto pears_drawn = [&] {
    const QStringList words = slide->property("words").toStringList();
    return std::ranges::count_if(words, [](const QString& line) { return line.startsWith("Pears "); });
  };
  check(built(w, 120) && wait_for([&] { return pears_drawn() == 1 && slide->property("locatable").toBool(); }, 60),
        std::format("built again; Pears drawn once ({}), and clicks located", pears_drawn()));
  if (const auto pears = word("Pears"))
  {
    // Offscreen, a menu closed leaves no window active, as a desktop does.
    w.activateWindow();
    wait_for([&] { return w.isActiveWindow(); }, 5);
    QTest::mouseClick(slide, Qt::LeftButton, {}, pixel(*pears));
    check(
      slide->property("selection").toString() == "block 1.2" && slide->hasFocus(),
      std::format("the item selected ({}; focus on {})", slide->property("selection").toString().toStdString(),
                  QApplication::focusWidget() ? QApplication::focusWidget()->objectName().toStdString() : "nothing"));
    QTest::keyClick(slide, Qt::Key_Backspace);
    check(saved("Pears", false), std::format("Backspace deletes it: {}", deck::test::read_file(root)));
    undo();
    check(saved("  \\item Pears\n", true), std::format("undone: {}", deck::test::read_file(root)));
  }

  // The slide the section hook makes: the pane goes to the hook, not
  // staying on the frame moved from.
  check(built(w, 120), "built again after the undo");
  w.show_page(2);
  check(wait_for([&] { return slide->property("page").toInt() == 2; }, 30) &&
          slide->property("located").toString() == "menu.tex:2" &&
          source->textCursor().selectedText().startsWith("\\AtBeginSection"),
        std::format("the pane on the section hook: {} '{}'", slide->property("located").toString().toStdString(),
                    source->textCursor().selectedText().left(30).toStdString()));
  if (QMenu* menu = right_click(QPoint{slide->width() / 2, slide->height() / 2}))
  {
    const QStringList got = names(menu);
    check(got == QStringList{"slideMenuSource", "presentFromHere", "slideMenuCopyImage"},
          std::format("the hook's slide's menu: {}", got.join(", ").toStdString()));
    menu->close();
  }
  // The pane shows the whole file, and says so; the cursor moved in it to
  // a frame selects that frame and shows its slide, the file staying.
  auto* whole = w.findChild<QCheckBox*>("wholeFile");
  check(whole != nullptr && whole->isChecked() && source->toPlainText().contains("\\documentclass"),
        "the hook's file shown whole, Whole file ticked");
  if (const qsizetype at = source->toPlainText().indexOf("Plain words."); at >= 0)
  {
    QTextCursor c = source->textCursor();
    c.setPosition(static_cast<int>(at));
    source->setTextCursor(c);
    check(
      wait_for([&] { return slide->property("page").toInt() == 3; }, 30) &&
        source->toPlainText().contains("\\documentclass"),
      std::format("the cursor in the next frame: its slide ({}), the file staying", slide->property("page").toInt()));
  }
  w.show_page(3);
  check(wait_for([&] { return source->toPlainText().contains("Plain words."); }, 30) &&
          !source->toPlainText().contains("\\documentclass") && whole != nullptr && !whole->isChecked() &&
          title != nullptr && title->text() == "Second",
        "and on to the next frame: its own source and title, Whole file off again");
}

/// The window on the user's settings. Read at start, a broken
/// file left alone, decks remembered, the settings window changing what
/// builds, and no TeX found opening it.
void run_settings()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "plain.tex";
  check(deck::engine::write_file(root, "\\documentclass{beamer}\n\\begin{document}\n"
                                       "\\begin{frame}{Plain}\nWords.\n\\end{frame}\n\\end{document}\n")
          .has_value(),
        "the settings deck is written");
  const fs::path settings_dir = s.dir / "settings";
  const fs::path settings_file = settings_dir / "settings.toml";

  // A broken file: the window runs on the defaults, says so, and leaves it.
  fs::create_directories(settings_dir);
  check(deck::engine::write_file(settings_file, "[compile\n").has_value(), "a broken file");
  {
    deck::app::WindowOptions options;
    options.build_folder = QString::fromStdString((s.dir / "builds").string());
    options.settings_folder = QString::fromStdString(settings_dir.string());
    deck::app::Window w{options};
    w.show();
    check(w.statusBar()->currentMessage().contains("was not read"),
          std::format("the broken file is named: {}", w.statusBar()->currentMessage().toStdString()));
    check(deck::test::read_file(settings_file) == "[compile\n", "and left as it was");
    // Nor written over by a deck opened (the recent list) or the window
    // closed (its layout).
    w.open(QString::fromStdString(root.string()));
    w.close();
    check(deck::test::read_file(settings_file) == "[compile\n",
          std::format("not written over on open or close: {}", deck::test::read_file(settings_file)));
  }

  // A good one, read; an opened deck remembered.
  check(deck::engine::write_file(settings_file, "[editing]\nautosave_seconds = 7\n").has_value(), "a settings file");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString(settings_dir.string());
  const fs::path extra = s.dir / "extra bin";
  fs::create_directories(extra);
  options.choose_folder = [&] { return QString::fromStdString(extra.string()); };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300),
        std::format("the deck builds: {}", state(w).toStdString()));
  const auto written = deck::engine::read_settings(deck::test::read_file(settings_file));
  check(written && written->editing.autosave_seconds == 7 && written->window.recent_decks.size() == 1 &&
          written->window.recent_decks[0].ends_with("plain.tex"),
        std::format("the file kept its value and the deck: {}", deck::test::read_file(settings_file)));
  auto* recent = w.findChild<QMenu*>("recent");
  check(recent != nullptr && !recent->actions().isEmpty() &&
          recent->actions().front()->text().startsWith("plain.tex \u2014 "),
        "File ▸ Open Recent lists it");

  // The source pane's text size: View ▸ Bigger twice, kept, then back.
  {
    auto* pane = w.findChild<QPlainTextEdit*>("source");
    auto* pane_foot = w.findChild<QLabel*>("frameFoot");
    const int usual = QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSize();
    check(pane != nullptr && pane->font().pointSize() == usual, "the source pane at the system's size");
    w.findChild<QAction*>("biggerSourceText")->trigger();
    w.findChild<QAction*>("biggerSourceText")->trigger();
    const auto bigger = deck::engine::read_settings(deck::test::read_file(settings_file));
    check(pane != nullptr && pane->font().pointSize() == usual + 2 && pane_foot != nullptr &&
            pane_foot->font().pointSize() == usual + 2 && bigger && bigger->editing.source_font_size == usual + 2,
          std::format("two steps bigger, its locked lines too, and kept: {}", deck::test::read_file(settings_file)));
    w.findChild<QAction*>("smallerSourceText")->trigger();
    check(pane != nullptr && pane->font().pointSize() == usual + 1, "a step smaller");
    w.findChild<QAction*>("usualSourceText")->trigger();
    const auto back = deck::engine::read_settings(deck::test::read_file(settings_file));
    check(pane != nullptr && pane->font().pointSize() == usual && back && back->editing.source_font_size == 0,
          "back to the usual size");
  }

  // The settings window: what it shows, a folder added, the engine changed.
  w.findChild<QAction*>("showSettings")->trigger();
  auto* dialog = w.findChild<QDialog*>("settings");
  check(dialog != nullptr && dialog->isVisible(), "the settings window opens");
  if (dialog == nullptr)
    return;
  auto* found = dialog->findChild<QLabel*>("texFound");
  // Checked off the window's thread: the window answers meanwhile.
  check(found != nullptr && found->property("checking").toBool(), "TeX looked for in the background");
  check(found != nullptr && wait_for([&] { return !found->property("checking").toBool(); }, 30) &&
          found->property("anyFound").toBool() && found->text().contains("pdflatex"),
        std::format("TeX found, with its version: {}", found ? found->text().toStdString() : ""));
  // Laid out again with the answer in, as a person would see it.
  if (found != nullptr)
    lint_layout(dialog, "settings");
  // All of the answer shown, though it came after the window was laid
  // out.
  if (found != nullptr)
  {
    check(wait_for([&] { return found->height() >= found->sizeHint().height(); }, 2),
          std::format("the answer is not cut off: {} of {} px", found->height(), found->sizeHint().height()));
    // Nor drawn over by the button under it.
    auto* again = dialog->findChild<QPushButton*>("checkTex");
    check(again != nullptr && wait_for([&] { return found->geometry().bottom() < again->geometry().top(); }, 2),
          std::format("Check Again is below the answer: answer ends at {}, button starts at {}",
                      found->geometry().bottom(), again ? again->geometry().top() : -1));
  }
  // Each number box wide enough for its longest text.
  for (const char* name : {"timeout", "autosave", "paneDelay", "sourceFontSize"})
  {
    auto* box = dialog->findChild<QSpinBox*>(name);
    if (box == nullptr)
      continue;
    QStyleOptionSpinBox o;
    o.initFrom(box);
    o.subControls = QStyle::SC_SpinBoxEditField;
    const QRect field = box->style()->subControlRect(QStyle::CC_SpinBox, &o, QStyle::SC_SpinBoxEditField, box);
    int longest = box->fontMetrics().horizontalAdvance(box->specialValueText());
    longest = std::max(
      longest, box->fontMetrics().horizontalAdvance(box->prefix() + QString::number(box->maximum()) + box->suffix()));
    check(field.width() >= longest,
          std::format("the {} box shows all its text: {} of {} px", name, field.width(), longest));
  }
  dialog->findChild<QPushButton*>("addTexFolder")->click();
  auto* folders = dialog->findChild<QListWidget*>("texFolders");
  check(folders->count() == 1 && folders->item(0)->text().contains("extra bin"), "a folder added");
  dialog->findChild<QComboBox*>("engine")->setCurrentText("lualatex");
  dialog->findChild<QSpinBox*>("autosave")->setValue(0);
  dialog->findChild<QSpinBox*>("sourceFontSize")->setValue(20);
  check(dialog->findChild<QCheckBox*>("slidePanes") != nullptr &&
          dialog->findChild<QCheckBox*>("slidePanes")->isChecked(),
        "the panes slide, by default");
  dialog->findChild<QCheckBox*>("slidePanes")->setChecked(false);
  dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
  const auto changed = deck::engine::read_settings(deck::test::read_file(settings_file));
  check(w.findChild<QPlainTextEdit*>("source")->font().pointSize() == 20 && changed &&
          changed->editing.source_font_size == 20,
        "the text size set in Settings");
  check(changed && changed->compile.engine == "lualatex" && changed->editing.autosave_seconds == 0 &&
          changed->tools.tex_folders.size() == 1 && changed->tools.tex_folders[0].ends_with("extra bin") &&
          !changed->window.slide_panes,
        std::format("OK writes them: {}", deck::test::read_file(settings_file)));
  // Built again, with LuaLaTeX now: its log says so.
  auto lua_log = [&] {
    std::error_code ec;
    for (const auto& e : fs::recursive_directory_iterator(s.dir / "builds", ec))
      if (e.path().extension() == ".log" && deck::test::read_file(e.path()).contains("LuaHBTeX"))
        return true;
    return false;
  };
  check(wait_for(lua_log, 300) && wait_for([&] { return state(w).startsWith("Ready"); }, 300),
        std::format("built again on the new settings, with LuaTeX: {}", state(w).toStdString()));

  // No TeX anywhere: the settings window opens by itself, and says so.
  {
    deck::app::WindowOptions bare;
    bare.build_folder = QString::fromStdString((s.dir / "builds2").string());
    bare.settings_folder = QString::fromStdString((s.dir / "settings2").string());
    bare.search_for_tex = false;
    deck::app::Window none{bare};
    none.show();
    QDialog* asked = nullptr;
    check(wait_for([&] { return (asked = none.findChild<QDialog*>("settings")) != nullptr; }, 10),
          "no TeX: the settings window opens");
    if (asked != nullptr)
    {
      auto* why = asked->findChild<QLabel*>("texFound");
      check(why != nullptr && wait_for([&] { return why->text().contains("No TeX found"); }, 30),
            "and says no TeX was found");
      asked->reject();
    }
  }

  // With no TeX, the app downloads its own. A stand-in for the download puts
  // links to this machine's programs where TinyTeX's would go; then a deck
  // builds, and one needing a missing package is offered it.
#if defined(_WIN32)
  // Not on Windows, where a link needs an administrator or Developer Mode,
  // and TeX's programs find their files from where the link is.
  std::println("skipped: TeX downloaded for the app, by links to this machine's programs");
#else
  {
    const auto real = deck::engine::find_program("pdflatex");
    check(real.has_value(), "this machine's pdflatex");
    if (!real)
      return;
    std::atomic<int> installs{0};
    std::atomic<int> packages{0};
    std::string asked_file;
    std::mutex asked_mutex;
    deck::app::WindowOptions bare;
    bare.build_folder = QString::fromStdString((s.dir / "builds3").string());
    bare.settings_folder = QString::fromStdString((s.dir / "settings3").string());
    bare.search_for_tex = false;
    bare.install_tex = [&](const QString& into, const std::function<void(int)>& percent) {
      ++installs;
      percent(50);
      const fs::path bin = fs::path{into.toStdString()} / "TinyTeX-vfake" / "TinyTeX" / "bin" / "x";
      fs::create_directories(bin);
      for (const char* name : {"pdflatex", "xelatex", "lualatex"})
        if (const auto p = deck::engine::find_program(name))
        {
          std::error_code ec;
          fs::create_symlink(fs::canonical(p->program), bin / name, ec);
        }
      percent(100);
      return deck::app::TexJobResult{QString::fromStdString(bin.string()), {}};
    };
    bare.install_package = [&](const QString&, const QString& file) {
      ++packages;
      const std::scoped_lock lock{asked_mutex};
      asked_file = file.toStdString();
      return deck::app::TexJobResult{"nosuchpkgdeck", {}};
    };
    deck::app::Window none{bare};
    none.resize(1200, 900);
    none.show();
    QDialog* asked = nullptr;
    check(wait_for([&] { return (asked = none.findChild<QDialog*>("settings")) != nullptr; }, 10),
          "no TeX: the settings window opens");
    if (asked == nullptr)
      return;
    auto* download = asked->findChild<QPushButton*>("downloadTex");
    check(download != nullptr && download->isEnabled(), "Download TeX for Me is offered");
    download->click();
    auto* found_now = asked->findChild<QLabel*>("texFound");
    check(wait_for([&] { return installs == 1 && found_now->property("anyFound").toBool(); }, 30),
          std::format("downloaded, and found: {}", found_now->text().toStdString()));
    const auto kept = deck::engine::read_settings(deck::test::read_file(s.dir / "settings3" / "settings.toml"));
    check(
      kept && !kept->tools.tex_folders.empty() && kept->tools.tex_folders[0].ends_with("TinyTeX/bin/x"),
      std::format("the settings look there first: {}", deck::test::read_file(s.dir / "settings3" / "settings.toml")));
    asked->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    none.open(QString::fromStdString(root.string()));
    check(wait_for([&] { return state(none).startsWith("Ready"); }, 300),
          std::format("with no TeX of its own, a deck builds: {}", state(none).toStdString()));

    // A package the downloaded TeX lacks: offered, installed on the click,
    // built again.
    const fs::path needy = s.dir / "deck" / "needy.tex";
    check(deck::engine::write_file(needy, "\\documentclass{beamer}\n\\usepackage{nosuchpkgdeck}\n\\begin{document}\n"
                                          "\\begin{frame}{N}\nWords.\n\\end{frame}\n\\end{document}\n")
            .has_value(),
          "a deck needing a package");
    none.open(QString::fromStdString(needy.string()));
    auto* bar = none.findChild<QWidget*>("packageBar");
    check(wait_for([&] { return bar->isVisible(); }, 300),
          std::format("the missing package is offered: {}", state(none).toStdString()));
    check(packages == 0, "and not installed without the click");
    none.findChild<QPushButton*>("installPackage")->click();
    check(wait_for([&] { return packages == 1; }, 30), "installed on the click");
    {
      const std::scoped_lock lock{asked_mutex};
      check(asked_file == "nosuchpkgdeck.sty", std::format("for the file it missed: {}", asked_file));
    }
    check(wait_for([&] { return none.statusBar()->currentMessage().contains("Installed nosuchpkgdeck"); }, 10),
          "said so, and built again");

    // A Japanese deck needs upLaTeX, which the stand-in TeX lacks: the engine
    // and its fonts are offered together and installed on the click.
    const fs::path japanese = s.dir / "deck" / "japanese.tex";
    check(deck::engine::write_file(japanese, "\\documentclass[uplatex,dvipdfmx]{beamer}\n\\begin{document}\n"
                                             "\\begin{frame}{T}\n  新しいスライド\n\\end{frame}\n\\end{document}\n")
            .has_value(),
          "a deck for upLaTeX");
    none.open(QString::fromStdString(japanese.string()));
    auto* offer = none.findChild<QLabel*>("packageLabel");
    check(wait_for([&] { return bar->isVisible() && offer != nullptr && offer->text().contains("upLaTeX"); }, 60),
          std::format("upLaTeX and its fonts are offered: {} ({})", offer ? offer->text().toStdString() : "",
                      state(none).toStdString()));
    check(packages == 1, "and not installed without the click");
    none.findChild<QPushButton*>("installPackage")->click();
    check(wait_for([&] { return packages == 2; }, 30), "installed on the click");
    {
      const std::scoped_lock lock{asked_mutex};
      check(asked_file == "uplatex", std::format("upLaTeX is what is asked for: {}", asked_file));
    }
  }
#endif
}

/// Appearance: a theme and a mode from the settings color the source and the
/// slide's surround. The Settings page previews and keeps them, and with the
/// system's mode the colors follow a change from light to dark.
void run_appearance()
{
  const Scratch s;
  const fs::path settings_dir = s.dir / "settings";
  deck::engine::Settings start;
  start.appearance.mode = "dark";
  start.appearance.theme = "solarized";
  start.editing.source_font_size = 18;
  check(deck::engine::save_settings(settings_dir, start).has_value(), "appearance: settings written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString(settings_dir.string());
  options.search_for_tex = false;
  auto base = [](QWidget* w) { return w->palette().color(QPalette::Base).name(); };
  {
    deck::app::Window w{options};
    w.show();
    QApplication::processEvents();
    auto* source = w.findChild<QPlainTextEdit*>("source");
    auto* slide = w.findChild<QWidget*>("slide");
    check(base(source) == "#002b36" && slide->property("canvas").toString() == "#073642",
          std::format("Solarized, dark: the source and the surround ({}, {})", base(source).toStdString(),
                      slide->property("canvas").toString().toStdString()));
    // The whole window's colors, not the source's alone: its own ground,
    // lists and fields, selections.
    auto app_colour = [](QPalette::ColorRole r) { return QApplication::palette().color(r).name().toStdString(); };
    check(app_colour(QPalette::Window) == "#002b36" && app_colour(QPalette::Base) == "#002b36" &&
            app_colour(QPalette::Highlight) == "#268bd2" && app_colour(QPalette::Text) == "#93a1a1",
          std::format("Solarized, dark, on the whole window ({}, {})", app_colour(QPalette::Window),
                      app_colour(QPalette::Base)));
    // The toolbar's glyphs drawn again, light on the dark ground.
    if (auto* glyph = w.findChild<QToolButton*>("toolInsertTable"))
    {
      const QImage img = glyph->icon().pixmap(QSize{20, 20}).toImage();
      int lightest = 0;
      for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
          if (img.pixelColor(x, y).alpha() > 128)
            lightest = std::max(lightest, img.pixelColor(x, y).lightness());
      check(lightest > 128, std::format("the toolbar's glyphs light on the dark theme ({})", lightest));
    }
    // A deck in it, to be looked at.
    fs::create_directories(s.dir / "deck");
    const fs::path talk = s.dir / "deck" / "talk.tex";
    check(deck::engine::write_file(talk, "\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{Results}\n"
                                         "  % the main finding\n  \\begin{itemize}\n    \\item<2-> Growth as $x^2$\n"
                                         "  \\end{itemize}\n\\end{frame}\n\\end{document}\n")
            .has_value(),
          "appearance: a deck written");
    w.open(QString::fromStdString(talk.string()));
    wait_for([&] { return source->toPlainText().contains("itemize"); }, 30);
    look_at(&w, "appearance-solarized-dark");

    // The Settings page: its preview follows the choices; OK keeps them.
    w.findChild<QAction*>("showSettings")->trigger();
    auto* dialog = w.findChild<QDialog*>("settings");
    check(dialog != nullptr, "appearance: the settings window opens");
    if (dialog == nullptr)
      return;
    auto* mode = dialog->findChild<QComboBox*>("appearanceMode");
    auto* theme = dialog->findChild<QComboBox*>("paneTheme");
    auto* syntax = dialog->findChild<QComboBox*>("syntaxColors");
    auto* preview = dialog->findChild<QPlainTextEdit*>("themePreview");
    check(mode != nullptr && theme != nullptr && syntax != nullptr && preview != nullptr &&
            mode->currentData().toString() == "dark" && theme->currentData().toString() == "solarized" &&
            syntax->currentData().toString().isEmpty(),
          "appearance: the page shows the settings");
    if (mode == nullptr || theme == nullptr || syntax == nullptr || preview == nullptr)
      return;
    check(theme->count() == 6 && syntax->count() == 7 && theme->itemText(4).contains("Dracula") &&
            theme->itemText(4) != "Dracula",
          std::format("six themes, the dark-only ones said so ({}); the TeX colors of each, or the theme's",
                      theme->itemText(4).toStdString()));
    check(preview->property("background").toString() == "#002b36" &&
            dialog->findChild<QWidget*>("themeSketch") != nullptr &&
            dialog->findChild<QWidget*>("themeSketch")->property("window").toString() == "#002b36",
          "the preview in the theme's colors: the window sketched, its source pane too");
    // In the source's font at its size, following the General page's box.
    auto* font_size = dialog->findChild<QSpinBox*>("sourceFontSize");
    check(preview->font().pointSize() == 18 && preview->font() == source->font(),
          std::format("the preview at the source's size ({})", preview->font().pointSize()));
    if (font_size != nullptr)
      font_size->setValue(14);
    check(preview->font().pointSize() == 14, "and following the size as it is changed");
    theme->setCurrentIndex(theme->findData(QStringLiteral("github")));
    mode->setCurrentIndex(mode->findData(QStringLiteral("light")));
    syntax->setCurrentIndex(syntax->findData(QStringLiteral("dracula")));
    check(
      preview->property("background").toString() == "#ffffff",
      std::format("the preview follows: GitHub, light ({})", preview->property("background").toString().toStdString()));
    if (auto* tabs = dialog->findChild<QTabWidget*>("settingsTabs"))
      tabs->setCurrentIndex(tabs->count() - 1);
    look_at(dialog, "settings-appearance");
    dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    QApplication::processEvents();
    check(base(source) == "#ffffff" && slide->property("canvas").toString() == "#d0d7de",
          std::format("applied: GitHub, light ({}, {})", base(source).toStdString(),
                      slide->property("canvas").toString().toStdString()));
    check(QApplication::palette().color(QPalette::Window).name() == "#f6f8fa", "and on the whole window");
    // The panes bar and the sidebars' switches as well: their style
    // sheets' palette(…) is read when set, and was Solarized's still.
    if (auto* bar = w.findChild<QWidget*>("panesBar"))
    {
      // On its empty stretch, not a button's glyph or the slide's count.
      const QWidget* spread = bar->findChild<QWidget*>("panesBarSpread");
      const QPoint in = spread != nullptr ? spread->geometry().center() : QPoint{bar->width() / 2, bar->height() / 2};
      const QColor at = bar->grab().toImage().pixelColor(in);
      check(at.name() == "#f6f8fa", std::format("the panes bar in GitHub's color ({})", at.name().toStdString()));
    }
    const deck::engine::Loaded kept = deck::engine::load_settings(settings_dir);
    check(kept.settings.appearance.mode == "light" && kept.settings.appearance.theme == "github" &&
            kept.settings.appearance.syntax == "dracula",
          std::format("and kept: {}", deck::test::read_file(settings_dir / "settings.toml")));

    // View ▸ Appearance offers the same choices, applied at once and kept;
    // the TeX colors of another theme stay as they were. Its ticks follow the
    // settings each time it opens.
    auto* view_menu = w.findChild<QMenu*>("viewAppearance");
    check(view_menu != nullptr, "View ▸ Appearance is there");
    if (view_menu == nullptr)
      return;
    auto ticked = [&](const char* name) {
      auto* a = w.findChild<QAction*>(name);
      return a != nullptr && a->isChecked();
    };
    QMetaObject::invokeMethod(view_menu, "aboutToShow");
    check(ticked("appearance:light") && ticked("theme:github") && !ticked("appearance:dark"),
          "View ▸ Appearance ticks Light and GitHub, as Settings left them");
    w.findChild<QAction*>("appearance:dark")->trigger();
    w.findChild<QAction*>("theme:solarized")->trigger();
    QApplication::processEvents();
    check(base(source) == "#002b36" && QApplication::palette().color(QPalette::Window).name() == "#002b36",
          std::format("chosen from View: Solarized, dark ({})", base(source).toStdString()));
    const deck::engine::Loaded from_menu = deck::engine::load_settings(settings_dir);
    check(from_menu.settings.appearance.mode == "dark" && from_menu.settings.appearance.theme == "solarized" &&
            from_menu.settings.appearance.syntax == "dracula",
          "and kept, the TeX colors as they were");
    QMetaObject::invokeMethod(view_menu, "aboutToShow");
    check(ticked("appearance:dark") && ticked("theme:solarized") && !ticked("theme:github"),
          "and ticked so when the menu opens again");
    w.findChild<QAction*>("appearance:")->trigger();
    check(deck::engine::load_settings(settings_dir).settings.appearance.mode.empty(),
          "Same as the System clears the mode");
  }

  // With the system's mode, a change of the system's palette from light to
  // dark recolors the source while the window is open. A theme with only a
  // dark form stays dark on Light, window and controls too.
  start.appearance = {"light", "dracula", ""};
  check(deck::engine::save_settings(settings_dir, start).has_value(), "appearance: Dracula on Light");
  {
    deck::app::Window w{options};
    w.show();
    QApplication::processEvents();
    check(QApplication::palette().color(QPalette::Window).name() == "#21222c" &&
            w.findChild<QWidget*>("slide")->property("canvas").toString() == "#21222c",
          std::format("a dark-only theme on Light stays dark ({})",
                      QApplication::palette().color(QPalette::Window).name().toStdString()));
  }

  // Every theme, light and dark: the window and the Settings window read,
  // each label's text against what is behind it (lint_layout).
  for (const char* id : {"", "solarized", "github", "one", "dracula", "nord"})
    for (const char* mode : {"light", "dark"})
    {
      start.appearance = {mode, id, ""};
      check(deck::engine::save_settings(settings_dir, start).has_value(), "appearance: a theme written");
      deck::app::Window w{options};
      w.show();
      QApplication::processEvents();
      const std::string name = std::format("theme-{}-{}", *id != '\0' ? id : "own", mode);
      lint_layout(&w, name);
      w.findChild<QAction*>("showSettings")->trigger();
      if (auto* dialog = w.findChild<QDialog*>("settings"); dialog != nullptr)
      {
        if (auto* tabs = dialog->findChild<QTabWidget*>("settingsTabs"))
          tabs->setCurrentIndex(tabs->count() - 1);
        look_at(dialog, QString::fromStdString(name + "-settings"));
        dialog->reject();
      }
    }

  start.appearance = {};
  check(deck::engine::save_settings(settings_dir, start).has_value(), "appearance: back to the system's");
  {
    deck::app::Window w{options};
    w.show();
    QApplication::processEvents();
    const QPalette before = QApplication::palette();
    auto* source = w.findChild<QPlainTextEdit*>("source");
    const QString light = base(source);
    check(QApplication::palette().color(QPalette::Window).name() != "#21222c",
          "the app's own theme: the system's palette again");
    QPalette dark = before;
    dark.setColor(QPalette::Window, QColor{"#1e1e1e"});
    dark.setColor(QPalette::Base, QColor{"#262626"});
    dark.setColor(QPalette::Text, QColor{"#eeeeee"});
    QApplication::setPalette(dark);
    QApplication::processEvents();
    check(base(source) == "#262626" && light != "#262626",
          std::format("the system turned dark: the source follows ({} to {})", light.toStdString(),
                      base(source).toStdString()));
    QApplication::setPalette(before);
    QApplication::processEvents();
    check(base(source) == light, "and back");
  }
}

/// The window's place and dividers are kept in the settings when it closes
/// and put back when it opens, never off every screen.
void run_layout()
{
  const Scratch s;
  const fs::path settings_dir = s.dir / "settings";
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString(settings_dir.string());
  options.search_for_tex = false;
  QList<int> columns;
  QList<int> rows;
  {
    deck::app::Window w{options};
    w.setGeometry(30, 40, 1000, 700);
    w.show();
    auto* split = w.findChild<QSplitter*>("columns");
    check(split != nullptr && split->count() == 3, "the three columns");
    if (split == nullptr)
      return;
    split->setSizes({300, 450, 250});
    w.findChild<QSplitter*>("rows")->setSizes({420, 230});
    QApplication::processEvents();
    columns = split->sizes();
    rows = w.findChild<QSplitter*>("rows")->sizes();
    w.close();
  }
  const deck::engine::Loaded saved = deck::engine::load_settings(settings_dir);
  const auto& l = saved.settings.window;
  check(l.geometry == std::vector<int>{30, 40, 1000, 700} && !l.maximized,
        std::format("its place kept: {}", deck::test::read_file(settings_dir / "settings.toml")));
  check(l.columns == std::vector<int>{columns.begin(), columns.end()} &&
          l.rows == std::vector<int>{rows.begin(), rows.end()} && l.source.size() == 2,
        "its dividers kept");
  {
    deck::app::Window w{options};
    w.show();
    QApplication::processEvents();
    check(w.geometry() == QRect(30, 40, 1000, 700),
          std::format("put back: {} {} {} {}", w.geometry().x(), w.geometry().y(), w.geometry().width(),
                      w.geometry().height()));
    check(w.findChild<QSplitter*>("columns")->sizes() == columns && w.findChild<QSplitter*>("rows")->sizes() == rows,
          "the dividers put back");
    w.close();
  }
  // A place on a screen no longer there: the size is kept, the place is not.
  // The size is above the narrowest the window can be, 940 on Windows.
  deck::engine::Settings far = saved.settings;
  far.window.geometry = {50000, 50000, 1060, 720};
  check(deck::engine::save_settings(settings_dir, far).has_value(), "a place off every screen");
  {
    deck::app::Window w{options};
    w.show();
    QApplication::processEvents();
    const QRect screen = w.screen() ? w.screen()->availableGeometry() : QRect{};
    check(w.size() == QSize(1060, 720) && w.x() < 50000,
          std::format("kept on a screen, at its size ({}x{} at {},{}; screen {}x{} at {},{})", w.width(), w.height(),
                      w.x(), w.y(), screen.width(), screen.height(), screen.x(), screen.y()));
  }
}

/// The data folder moved from the settings window: the app runs from the
/// new place at once, removes the old copy on request, and moves back.
void run_data_move()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "plain.tex";
  check(deck::engine::write_file(root, "\\documentclass{beamer}\n\\begin{document}\n"
                                       "\\begin{frame}{Plain}\nWords.\n\\end{frame}\n\\end{document}\n")
          .has_value(),
        "the move deck is written");
  // The stand-in for the platform's folders, holding settings, a theme, a
  // downloaded TeX's folder and a file of the user's.
  const fs::path home = s.dir / "home";
  const deck::engine::Folders usual = deck::engine::folders_under(home);
  const fs::path tinytex = usual.presets / "tex" / "TinyTeX-1" / "bin" / "x";
  fs::create_directories(tinytex);
  check(deck::engine::write_file(usual.presets / "tex" / "TinyTeX-1" / "README", "fake\n").has_value(), "a TeX");
  fs::create_directories(usual.presets / "themes");
  check(deck::engine::write_file(usual.presets / "themes" / "mine.toml", "name = 1\n").has_value(), "a theme");
  deck::engine::Settings start;
  start.editing.autosave_seconds = 9;
  start.tools.tex_folders = {deck::engine::to_utf8(tinytex)};
  check(deck::engine::save_settings(usual.settings, start).has_value(), "settings");
  check(deck::engine::write_file(usual.settings / "notes.txt", "mine\n").has_value(), "a file of the user's");

  const fs::path elsewhere = s.dir / "elsewhere";
  fs::create_directories(elsewhere);
  const fs::path moved_to = elsewhere / "beamer-builder";
  deck::app::WindowOptions options;
  options.data_home = QString::fromStdString(home.string());
  options.choose_folder = [&] { return QString::fromStdString(elsewhere.string()); };
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 300),
        std::format("the deck builds: {}", state(w).toStdString()));
  check(fs::exists(usual.cache / "builds"), "its build in the usual cache");

  // A box answered closes, and goes once the events are run.
  auto gone = [&](const char* name) {
    return wait_for([&] { return w.findChild<QMessageBox*>(name) == nullptr; }, 10);
  };
  w.findChild<QAction*>("showSettings")->trigger();
  auto* dialog = w.findChild<QDialog*>("settings");
  check(dialog != nullptr, "the settings window opens");
  if (dialog == nullptr)
    return;
  check(dialog->findChild<QLabel*>("settingsFolder")->text() == QString::fromStdString(usual.settings.string()),
        "it shows the settings folder");
  check(!dialog->findChild<QPushButton*>("moveDataBack")
           ->isVisibleTo(dialog->findChild<QPushButton*>("moveDataBack")->parentWidget()),
        "nothing to move back to");

  // Asked, moved, and running from there.
  dialog->findChild<QPushButton*>("moveData")->click();
  auto* question = w.findChild<QMessageBox*>("moveDataQuestion");
  check(question != nullptr && question->informativeText().contains("notes.txt: not this app's"),
        std::format("asked, with what is there: {}", question ? question->informativeText().toStdString() : ""));
  if (question == nullptr)
    return;
  check(question->findChild<QPushButton*>("useExisting") == nullptr, "nothing there to use");
  question->findChild<QPushButton*>("moveIt")->click();
  QMessageBox* remove = nullptr;
  check(wait_for([&] { return (remove = w.findChild<QMessageBox*>("removeOldData")) != nullptr; }, 60),
        std::format("moved, and asked about the old copy: {}", w.statusBar()->currentMessage().toStdString()));
  const deck::engine::Folders now = deck::engine::folders_under(moved_to);
  check(deck::engine::resolve_folders(usual) == now, "the pointer names the new place");
  const deck::engine::Loaded there = deck::engine::load_settings(now.settings);
  check(there.settings.editing.autosave_seconds == 9 && there.settings.tools.tex_folders.size() == 1 &&
          there.settings.tools.tex_folders[0] == deck::engine::to_utf8(now.presets / "tex" / "TinyTeX-1" / "bin" / "x"),
        std::format("the settings copied, the TeX folder with them: {}",
                    deck::test::read_file(now.settings / "settings.toml")));
  check(deck::test::read_file(now.presets / "themes" / "mine.toml") == "name = 1\n", "the theme copied");
  check(!fs::exists(now.settings / "notes.txt"), "the user's own file not copied");
  dialog = w.findChild<QDialog*>("settings");
  check(dialog != nullptr &&
          dialog->findChild<QLabel*>("settingsFolder")->text() == QString::fromStdString(now.settings.string()),
        "the settings window shows the new place");
  check(dialog != nullptr && dialog->findChild<QPushButton*>("moveDataBack")
                               ->isVisibleTo(dialog->findChild<QPushButton*>("moveDataBack")->parentWidget()),
        "and offers to move back");
  check(wait_for([&] { return fs::exists(now.cache / "builds") && state(w).startsWith("Ready"); }, 300),
        std::format("the deck built again in the new cache: {}", state(w).toStdString()));

  // The old copy removed; the user's file and the pointer stay.
  check(remove != nullptr && remove->informativeText().contains("settings.toml"), "the old copy listed");
  if (remove == nullptr)
    return;
  remove->findChild<QPushButton*>("removeOld")->click();
  check(gone("removeOldData") && gone("moveDataQuestion"), "the boxes answered close");
  check(!fs::exists(usual.settings / "settings.toml") && !fs::exists(usual.presets / "themes") &&
          !fs::exists(usual.presets / "tex") && !fs::exists(usual.cache),
        "the old copy removed, the old cache with it");
  check(fs::exists(usual.settings / "notes.txt") && fs::exists(deck::engine::pointer_file(usual)),
        "the user's file and the pointer stay");
  check(w.statusBar()->currentMessage().contains("notes.txt"),
        std::format("what stayed is said: {}", w.statusBar()->currentMessage().toStdString()));

  // Back to the usual place; this time the copy there is kept.
  if (dialog == nullptr)
    return;
  dialog->findChild<QPushButton*>("moveDataBack")->click();
  question = w.findChild<QMessageBox*>("moveDataQuestion");
  check(question != nullptr && question->findChild<QPushButton*>("moveIt") != nullptr, "asked again");
  if (question == nullptr)
    return;
  question->findChild<QPushButton*>("moveIt")->click();
  check(wait_for([&] { return (remove = w.findChild<QMessageBox*>("removeOldData")) != nullptr; }, 60), "moved back");
  check(!fs::exists(deck::engine::pointer_file(usual)) && deck::engine::resolve_folders(usual) == usual,
        "the pointer gone");
  check(deck::engine::load_settings(usual.settings).settings.tools.tex_folders ==
          std::vector<std::string>{deck::engine::to_utf8(tinytex)},
        "the TeX folder back where it was");
  if (remove != nullptr)
    remove->findChild<QPushButton*>("keepOld")->click();
  check(gone("removeOldData") && gone("moveDataQuestion"), "the boxes close");
  check(fs::exists(now.settings / "settings.toml"), "the copy there kept, as asked");

  // Moving there again: what is there can be used, not written over.
  dialog = w.findChild<QDialog*>("settings");
  if (dialog == nullptr)
    return;
  dialog->findChild<QPushButton*>("moveData")->click();
  question = w.findChild<QMessageBox*>("moveDataQuestion");
  check(question != nullptr && question->findChild<QPushButton*>("useExisting") != nullptr &&
          question->findChild<QPushButton*>("moveIt") == nullptr,
        "settings there: offered for use, not to be written over");
  if (question != nullptr)
    question->findChild<QPushButton*>("cancelMove")->click();
  check(deck::engine::resolve_folders(usual) == usual, "canceled: nothing changed");
}

/// Presenting: a talk stepped with the keys through an overlay frame, the
/// presenter view with notes, next slide and timer, Beamer's typeset notes,
/// editing locked unless allowed, Refresh keeping the place, and Esc back.
void run_present()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "talk.tex";
  check(deck::engine::write_file(root, "\\documentclass{beamer}\n"
                                       "\\begin{document}\n"
                                       "\\begin{frame}{One}\n  Plain.\n  \\note{Note for one.}\n\\end{frame}\n"
                                       "\\begin{frame}{Steps}\n  \\only<1>{a}\\only<2>{b}\\only<3>{c}\n"
                                       "  \\note{Note for steps.}\n\\end{frame}\n"
                                       "\\begin{frame}{Quiet}\n  Nothing to say.\n\\end{frame}\n"
                                       "\\begin{frame}{Last}\n  \\only<1>{A}\\only<2>{B}\n\\end{frame}\n"
                                       "\\end{document}\n")
          .has_value(),
        "present: the deck written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1100, 750);
  w.show();
  w.open(QString::fromStdString(root.string()));
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 120), "present: the deck is built");
  auto* slide = w.findChild<QWidget*>("slide");
  w.show_page(3);
  check(wait_for([&] { return slide->property("page").toInt() == 3; }, 30), "present: on page 3");

  // The talk's windows are its own, not the main window's children.
  auto talk_window = [](const char* name) -> QWidget* {
    for (QWidget* top : QApplication::topLevelWidgets())
      if (top->objectName() == QLatin1String{name})
        return top;
    return nullptr;
  };
  auto* from_here = w.findChild<QAction*>("presentFromHere");
  check(from_here != nullptr, "present: Present ▸ Start from This Slide");
  if (from_here == nullptr)
    return;
  from_here->trigger();
  auto* audience = talk_window("presentAudience");
  auto* presenter = talk_window("presentPresenter");
  check(audience != nullptr && presenter != nullptr, "present: the talk's two views");
  if (audience == nullptr || presenter == nullptr)
    return;
  auto* shown = audience->findChild<QWidget*>("presentSlide");
  check(audience->isVisible() && audience->isFullScreen(), "present: the slides full screen");
  check(wait_for([&] { return shown->property("page").toInt() == 3; }, 30), "present: page 3 drawn");
  check(w.property("editingLocked").toBool() && !w.centralWidget()->isEnabled(),
        "present: the deck cannot be edited while presenting");

  auto at = [&] { return audience->property("page").toInt(); };
  QTest::keyClick(audience, Qt::Key_Right);
  check(at() == 4, "present: → the next step");
  QTest::keyClick(audience, Qt::Key_PageUp);
  check(at() == 3, "present: Page Up back (a clicker's key)");
  QTest::keyClick(audience, Qt::Key_End);
  check(at() == 7, "present: End, the last page");
  QTest::keyClick(audience, Qt::Key_Space);
  check(at() == 7, "present: no page after the last");
  QTest::keyClick(audience, Qt::Key_Home);
  check(at() == 1, "present: Home, the first");
  QTest::keyClicks(audience, "5");
  QTest::keyClick(audience, Qt::Key_Return);
  check(at() == 5, "present: 5 then Return");
  check(wait_for([&] { return shown->property("page").toInt() == 5; }, 30), "present: page 5 drawn");
  QTest::keyClick(audience, Qt::Key_B);
  check(shown->property("cover").toString() == "black", "present: B covers the slides black");
  QTest::keyClick(audience, Qt::Key_Right);
  check(shown->property("cover").toString().isEmpty() && at() == 5, "present: a key uncovers, the page stays");

  auto* allow = w.findChild<QAction*>("presentAllowEditing");
  allow->trigger();
  check(!w.property("editingLocked").toBool() && w.centralWidget()->isEnabled(),
        "present: editing allowed while presenting");
  allow->trigger();
  check(w.property("editingLocked").toBool(), "present: and locked again");

  // One screen here: Tab shows the presenter view in place of the slides.
  QTest::keyClick(audience, Qt::Key_Tab);
  check(wait_for([&] { return presenter->isVisible() && !audience->isVisible(); }, 10),
        "present: Tab, the presenter view");
  QTest::keyClicks(presenter, "3");
  QTest::keyClick(presenter, Qt::Key_Return);
  auto* where = presenter->findChild<QLabel*>("presentWhere");
  auto* frame = presenter->findChild<QLabel*>("presentFrame");
  auto* notes = presenter->findChild<QTextBrowser*>("presentNotes");
  auto* next = presenter->findChild<QWidget*>("presentNext");
  check(where->text() == "3 / 7", std::format("present: where, {}", where->text().toStdString()));
  check(frame->text() == "Frame 2 · Steps · step 2 of 3",
        std::format("present: the frame and step, {}", frame->text().toStdString()));
  check(notes->toPlainText() == "Note for steps.", "present: the frame's notes");
  check(wait_for([&] { return next->property("page").toInt() == 4; }, 30), "present: the next slide drawn");
  check(wait_for([&] { return presenter->property("elapsedSeconds").toInt() >= 1; }, 5), "present: the timer runs");
  look_at(presenter, "presenter");

  // Beamer's typeset notes, built beside the talk, then offered.
  auto* as_text = presenter->findChild<QPushButton*>("presentNotesText");
  auto* typeset = presenter->findChild<QPushButton*>("presentNotesTypeset");
  auto* typeset_view = presenter->findChild<QWidget*>("presentNotesTypesetView");
  auto* notes_status = presenter->findChild<QLabel*>("presentNotesStatus");
  check(as_text->isChecked(), "present: the notes' text first");
  check(wait_for([&] { return typeset->isEnabled(); }, 120),
        std::format("present: the typeset notes built: {} {}", notes_status->text().toStdString(),
                    notes_status->toolTip().toStdString()));
  check(notes_status->text().isEmpty(), "present: nothing said once they are");
  typeset->click();
  check(typeset->isChecked() && typeset_view->isVisible() && !notes->isVisible(),
        "present: Typeset shows them in place of the text");
  check(wait_for([&] { return typeset_view->property("page").toInt() == 3; }, 30),
        "present: the typeset notes of page 3 drawn");
  check(deck::engine::load_settings(s.dir / "settings").settings.present.typeset_notes,
        "present: the choice remembered");
  look_at(presenter, "presenter-typeset");

  // The deck changes on disk: a frame before Steps. Refresh keeps Steps,
  // step 2, now page 4.
  edit_on_disk(root, "\\begin{frame}{Steps}", "\\begin{frame}{Added}\n  New.\n\\end{frame}\n\\begin{frame}{Steps}");
  auto* frames_tree = w.findChild<QTreeWidget*>("frames");
  check(wait_for([&] { return frames_tree->topLevelItemCount() == 5 && state(w).startsWith("Ready"); }, 120),
        "present: the changed deck is built");
  check(presenter->property("page").toInt() == 3, "present: the talk keeps its build until asked");
  w.findChild<QAction*>("presentRefresh")->trigger();
  check(presenter->property("page").toInt() == 4 && notes->toPlainText() == "Note for steps." &&
          where->text() == "4 / 8",
        std::format("present: refreshed, still Steps step 2: {}", where->text().toStdString()));
  // The typeset notes were of the build before: the text until the new
  // build's are typeset, then those, as chosen.
  check(!typeset->isEnabled() && notes->isVisible() && notes_status->text() == "Typesetting…",
        "present: refreshed, the notes typeset again");
  check(wait_for([&] { return typeset->isChecked() && typeset_view->property("page").toInt() == 4; }, 120),
        "present: and shown once they are");
  check(deck::engine::load_settings(s.dir / "settings").settings.present.typeset_notes,
        "present: the choice kept through the fall back");

  QTest::keyClick(presenter, Qt::Key_Escape);
  check(wait_for([&] { return talk_window("presentAudience") == nullptr; }, 10), "present: Esc ends the talk");
  check(!w.property("editingLocked").toBool() && w.centralWidget()->isEnabled(), "present: editing again");
  check(wait_for([&] { return slide->property("page").toInt() == 4; }, 30),
        "present: the window shows where the talk ended");

  w.findChild<QAction*>("presentFromStart")->trigger();
  auto* again = talk_window("presentAudience");
  check(again != nullptr && again->property("page").toInt() == 1, "present: Start from Beginning");
  if (again != nullptr)
    QTest::keyClick(again, Qt::Key_Escape);
  check(wait_for([&] { return talk_window("presentAudience") == nullptr; }, 10), "present: ended");
  const auto saved = deck::engine::load_settings(s.dir / "settings");
  check(!saved.settings.present.allow_editing, "present: editing while presenting left off");
}

/// File ▸ Export: the slides, handouts of 1, 2 and 4 a sheet, notes pages,
/// pictures of every slide and of each frame's last step, a canceled export,
/// and one that could not be written.
void run_export()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  fs::create_directories(s.dir / "out");
  const fs::path root = s.dir / "deck" / "talk.tex";
  check(deck::engine::write_file(root, "\\documentclass{beamer}\n"
                                       "\\begin{document}\n"
                                       "\\begin{frame}{One}\n  Plain.\n  \\note{Note for one.}\n\\end{frame}\n"
                                       "\\begin{frame}{Steps}\n  \\only<1>{a}\\only<2>{b}\\only<3>{c}\n\\end{frame}\n"
                                       "\\begin{frame}{Last}\n  Done.\n\\end{frame}\n"
                                       "\\end{document}\n")
          .has_value(),
        "export: the deck written");
  const fs::path out = s.dir / "out";
  fs::path save_to;
  fs::path folder_to;
  QString offered;
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  options.choose_save = [&](const QString& suggested) {
    offered = suggested;
    return QString::fromStdString(save_to.string());
  };
  options.choose_export_folder = [&] { return QString::fromStdString(folder_to.string()); };
  {
    deck::app::Window w{options};
    w.resize(1100, 750);
    w.show();
    w.open(QString::fromStdString(root.string()));
    check(wait_for([&] { return state(w).startsWith("Ready"); }, 120), "export: the deck is built");
    auto* bar = w.findChild<QWidget*>("exportBar");
    auto* label = w.findChild<QLabel*>("exportLabel");
    auto* button = w.findChild<QPushButton*>("exportButton");
    auto run = [&](const char* action) {
      auto* a = w.findChild<QAction*>(action);
      check(a != nullptr, std::format("export: {}", action));
      if (a != nullptr)
        a->trigger();
    };
    auto finished = [&] { return wait_for([&] { return !bar->isVisible(); }, 180); };

    save_to = out / "slides.pdf";
    run("exportSlides");
    check(QDir::fromNativeSeparators(offered).endsWith("deck/talk.pdf"),
          std::format("export: talk.pdf offered beside the deck, {}", offered.toStdString()));
    check(fs::is_regular_file(save_to) && w.statusBar()->currentMessage().startsWith("Exported the slides"),
          "export: the slides written at once");

    save_to = out / "handout.pdf";
    run("exportHandout1");
    check(offered.endsWith("talk-handout.pdf"), "export: talk-handout.pdf offered");
    check(bar->isVisible() && label->text() == "Building the handout…" && button->text() == "Cancel",
          std::format("export: the handout building, said: {}", label->text().toStdString()));
    look_at(&w, "export-building");
    check(finished() && fs::is_regular_file(save_to),
          std::format("export: the handout written: {}", label->text().toStdString()));
    check(w.statusBar()->currentMessage().startsWith("Exported the handout to"), "export: and said");

    save_to = out / "handout-2.pdf";
    run("exportHandout2");
    check(offered.endsWith("talk-handout-2-per-sheet.pdf"), "export: 2 per sheet's name offered");
    check(finished() && fs::is_regular_file(save_to), "export: 2 per sheet written");
    save_to = out / "handout-4.pdf";
    run("exportHandout4");
    check(finished() && fs::is_regular_file(save_to), "export: 4 per sheet written");
    save_to = out / "notes.pdf";
    run("exportNotes");
    check(offered.endsWith("talk-notes.pdf"), "export: talk-notes.pdf offered");
    check(finished() && fs::is_regular_file(save_to), "export: the notes written");

    folder_to = out / "every";
    fs::create_directories(folder_to);
    run("exportImages");
    check(bar->isVisible() && label->text().startsWith("Saving slide images…"), "export: images, said");
    check(finished() && w.statusBar()->currentMessage().startsWith("Saved 5 slide images"),
          std::format("export: every slide saved: {} / {}", w.statusBar()->currentMessage().toStdString(),
                      label->text().toStdString()));
    folder_to = out / "last";
    fs::create_directories(folder_to);
    run("exportLastSteps");
    check(finished() && w.statusBar()->currentMessage().startsWith("Saved 3 slide images"),
          "export: each frame's last step saved");

    // Canceled while it builds: nothing written.
    save_to = out / "cancelled.pdf";
    run("exportHandout4");
    check(bar->isVisible(), "export: building again");
    button->click();
    check(!bar->isVisible() && !fs::exists(save_to) && w.statusBar()->currentMessage() == "Export canceled.",
          "export: Cancel stops it, nothing written");

    // A place that cannot be written: said in the bar, which Close dismisses.
    save_to = out / "a-folder.pdf";
    fs::create_directories(save_to);
    run("exportSlides");
    check(bar->isVisible() && label->text().startsWith("The slides were not exported:") && button->text() == "Close",
          std::format("export: a failure said: {}", label->text().toStdString()));
    look_at(&w, "export-failed");
    button->click();
    check(!bar->isVisible(), "export: Close dismisses it");
  }

  // The window is gone, and with it the renderer: PDFium is free to use.
  auto pages = [](const fs::path& f) {
    auto doc = deck::pdf::Document::open(f);
    return doc ? doc->pages() : -1;
  };
  check(pages(out / "slides.pdf") == 5, "export: the slides, 5 pages");
  check(pages(out / "handout.pdf") == 3,
        std::format("export: the handout, a page a frame: {}", pages(out / "handout.pdf")));
  check(pages(out / "handout-2.pdf") == 2, "export: 2 per sheet, 2 sheets");
  check(pages(out / "handout-4.pdf") == 1, "export: 4 per sheet, 1 sheet");
  check(pages(out / "notes.pdf") > 5,
        std::format("export: notes pages among the slides: {}", pages(out / "notes.pdf")));
  auto pngs = [](const fs::path& dir) {
    std::vector<std::string> names;
    for (const auto& e : fs::directory_iterator{dir})
      names.push_back(e.path().filename().string());
    std::ranges::sort(names);
    return names;
  };
  check(pngs(out / "every") == std::vector<std::string>{"talk-slide-01.png", "talk-slide-02.png", "talk-slide-03.png",
                                                        "talk-slide-04.png", "talk-slide-05.png"},
        "export: every slide, numbered");
  check(pngs(out / "last").size() == 3, "export: a picture a frame");
  const QImage first{QString::fromStdString((out / "every" / "talk-slide-01.png").string())};
  check(first.width() == 1920 && first.height() > 1000,
        std::format("export: 1920 pixels wide, {}×{}", first.width(), first.height()));
  // The last step of Steps is its third page: "c", not "a".
  const QImage steps_last{QString::fromStdString((out / "last" / "talk-slide-02.png").string())};
  const QImage page_four{QString::fromStdString((out / "every" / "talk-slide-04.png").string())};
  check(!steps_last.isNull() && steps_last == page_four, "export: a frame's last step is its last page");
}

/// The app's language: the Settings window lists the system's and the
/// built-in languages, and the choice is kept for the next start. One set by
/// hand that is not built in stays chosen.
void run_language()
{
  const Scratch s;
  const fs::path settings_dir = s.dir / "settings";
  const fs::path settings_file = settings_dir / "settings.toml";
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString(settings_dir.string());
  auto open_settings = [](deck::app::Window& w) {
    w.findChild<QAction*>("showSettings")->trigger();
    return w.findChild<QDialog*>("settings");
  };
  {
    deck::app::Window w{options};
    w.show();
    auto* dialog = open_settings(w);
    auto* box = dialog != nullptr ? dialog->findChild<QComboBox*>("languageBox") : nullptr;
    auto* note = dialog != nullptr ? dialog->findChild<QLabel*>("languageNote") : nullptr;
    check(box != nullptr && note != nullptr, "language: the Settings window has a language");
    if (box == nullptr || note == nullptr)
      return;
    // In English, a library's plural reads as the library wrote it.
    const QString one = deck::app::translated_message("the list has 1 item");
    const QString three = deck::app::translated_message("the list has 3 items");
    check(one == "the list has 1 item" && three == "the list has 3 items",
          std::format("language: a library's plural in English ({}; {})", one.toStdString(), three.toStdString()));
    QStringList items;
    for (int i = 0; i < box->count(); ++i)
      items << box->itemText(i) + "=" + box->itemData(i).toString();
    check(box->currentIndex() == 0 && box->itemText(0) == "Same as the system" &&
            box->itemData(0).toString().isEmpty() && box->findData("en") > 0 && box->findData("pseudo") < 0 &&
            note->text().contains("starts again"),
          std::format("language: the system's chosen, English listed, the test language not: {}",
                      items.join(", ").toStdString()));
    // Qt's languages too, each by its own name, in order, marked as not yet
    // translated; Spanish, drafted by machine and unreviewed, says so. Only
    // the mark's form is checked, since one new undrafted word would make it
    // "99%". Latvian and Hungarian stand for languages not begun.
    const QString spanish = box->findData("es") > 0 ? box->itemText(box->findData("es")) : QString{};
    check(spanish.startsWith("Español — ") && spanish.contains("machine"),
          std::format("language: Spanish marked as drafts by machine: {}", items.join(", ").toStdString()));
    check(box->findData("lv") > 0 && box->itemText(box->findData("lv")) == "Latviešu — not yet translated" &&
            box->itemText(box->findData("hu")) == "Magyar — not yet translated" &&
            box->itemText(box->findData("en")) == "American English" && box->findData("en") < box->findData("es"),
          std::format("language: Qt's languages listed by name, marked: {}", items.join(", ").toStdString()));
    check(
      note->text().contains("machine translations") && note->text().contains("translating.md"),
      std::format("language: the note says what the marks mean, and where to help: {}", note->text().toStdString()));
    // How each kind of language is marked.
    using deck::app::language_entry;
    using deck::app::LanguageProgress;
    const std::vector<std::pair<QString, QString>> entries{
      {language_entry("de", std::nullopt), "Deutsch — not yet translated"},
      {language_entry("de", LanguageProgress{800, 0, 0}), "Deutsch — not yet translated"},
      {language_entry("de", LanguageProgress{800, 500, 500}), "Deutsch — 62% translated"},
      {language_entry("de", LanguageProgress{800, 500, 100}), "Deutsch — 62% translated, partly by machine"},
      {language_entry("de", LanguageProgress{800, 800, 100}), "Deutsch — machine-translated, not yet reviewed"},
      {language_entry("de", LanguageProgress{800, 799, 799}), "Deutsch — 99% translated"},
      {language_entry("de", LanguageProgress{800, 1, 1}), "Deutsch — 1% translated"},
      {language_entry("de", LanguageProgress{800, 800, 800}), "Deutsch"},
      {language_entry("en", std::nullopt), "American English"},
      {language_entry("ka", std::nullopt), "ქართული — not yet translated"},
    };
    for (const auto& [got, want] : entries)
      check(got == want, std::format("language: marked \"{}\", wanted \"{}\"", got.toStdString(), want.toStdString()));
    // Its page shown, for the picture.
    for (auto* tabs : dialog->findChildren<QTabWidget*>())
      for (int i = 0; i < tabs->count(); ++i)
        if (tabs->widget(i)->isAncestorOf(box))
          tabs->setCurrentIndex(i);
    look_at(dialog, "settings-language");
    box->setCurrentIndex(box->findData("en"));
    dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    const auto saved = deck::engine::read_settings(deck::test::read_file(settings_file));
    check(saved && saved->language.app == "en",
          std::format("language: the choice is saved: {}", deck::test::read_file(settings_file)));
  }
  // Set by hand to one not built in: it stays chosen, and is kept.
  check(deck::engine::write_file(settings_file, "[language]\napp = \"pseudo\"\n").has_value(), "language: set by hand");
  {
    deck::app::Window w{options};
    w.show();
    auto* dialog = open_settings(w);
    auto* box = dialog != nullptr ? dialog->findChild<QComboBox*>("languageBox") : nullptr;
    check(box != nullptr && box->currentData().toString() == "pseudo", "language: one set by hand stays chosen");
    if (dialog != nullptr)
      dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    const auto kept = deck::engine::read_settings(deck::test::read_file(settings_file));
    check(kept && kept->language.app == "pseudo", "language: and is kept");
  }
  // A language the app has no words for yet: Qt's words in it, the app's in
  // English. Hungarian stands for one, as no one translates it.
  {
    deck::app::WindowOptions hungarian = options;
    hungarian.language = "hu";
    deck::app::Window w{hungarian};
    w.show();
    auto* dialog = open_settings(w);
    auto* buttons = dialog != nullptr ? dialog->findChild<QDialogButtonBox*>() : nullptr;
    auto* box = dialog != nullptr ? dialog->findChild<QComboBox*>("languageBox") : nullptr;
    const QString cancel = buttons != nullptr ? buttons->button(QDialogButtonBox::Cancel)->text() : QString{};
    check(cancel == "Mégse" && box != nullptr && box->itemText(0) == "Same as the system",
          std::format("language: Hungarian gives Qt's words in Hungarian ({}), the app's in English",
                      cancel.toStdString()));
    if (buttons != nullptr)
      buttons->button(QDialogButtonBox::Cancel)->click();
  }
}


/// A build stopped on text pdfLaTeX cannot set, or on fonts ctex cannot
/// find under LuaLaTeX: the notice over the source pane says which, and
/// its button's edit makes the deck build. Only the cases this machine can
/// fix are run.
void run_fonts_bar()
{
  struct Case
  {
    std::string label;
    std::string source;
    /// TeX files the fix needs; its engine.
    std::vector<std::string_view> needs;
    std::string said;
    /// The button pressed; 0 when the notice offers none.
    int press;
    std::string written;
    /// What the fix adds to the preamble that names fonts: ctex, whose Mac
    /// fonts this Mac may not have installed.
    std::string loads{};
    /// The writing system the fix needs a font of the computer's for.
    QFontDatabase::WritingSystem system{QFontDatabase::Any};
  };
  const std::string body = "\\begin{document}\n\\begin{frame}{T}\n  WORDS\n\\end{frame}\n\\end{document}\n";
  auto deck = [&](std::string_view preamble, std::string_view words) {
    std::string out = std::format("{}\\documentclass{{beamer}}\n", preamble);
    std::string b = body;
    b.replace(b.find("WORDS"), 5, words);
    return out + b;
  };
  std::vector<Case> cases{
    {"Cyrillic", deck("", "Новый слайд"), {"t2aenc.def"}, "Cyrillic", 1, "\\usepackage[T2A]{fontenc}"},
    {"Vietnamese", deck("", "Trang chiếu mới"), {"t5enc.def"}, "Vietnamese", 1, "\\usepackage[T5]{fontenc}"},
    {"Chinese", deck("", "新的幻灯片"), {"ctex.sty"}, "Chinese", 1, "% !TEX program = xelatex", "\\usepackage{ctex}\n"},
    // Kanji first, but kana in the deck: Japanese, not Chinese.
    {"Japanese", deck("", "新しいスライド"), {"luatexja.sty"}, "Japanese", 1, "\\usepackage{luatexja}"},
    // A font the computer has with the script, whichever it is.
    {"Greek", deck("", "Νέα διαφάνεια"), {"fontspec.sty"}, "Greek", 1, "\\setmainfont{", "", QFontDatabase::Greek},
    // Korean: ko.TeX, on pdfLaTeX still; or a font the computer has.
    {"Korean", deck("", "새 슬라이드"), {"kotex.sty"}, "Korean", 1, "\\usepackage{kotex}"},
    {"Korean, a system font",
     deck("", "새 슬라이드"),
     {"fontspec.sty", "kotex.sty"},
     "Korean",
     2,
     "\\setmainfont{",
     "",
     QFontDatabase::Korean},
    {"Devanagari",
     deck("", "नई स्लाइड"),
     {"fontspec.sty"},
     "Devanagari",
     1,
     "[Script=Devanagari]",
     "",
     QFontDatabase::Devanagari},
    // Right to left: said, with no fix.
    {"Hebrew", deck("", "שקופית"), {}, "right to left", 0, ""},
  };
#if defined(__APPLE__)
  // ctex's Mac fonts, which LuaLaTeX does not find on macOS 15.
  {
    std::string ctex = deck("% !TEX program = lualatex\n", "新的幻灯片");
    ctex.replace(ctex.find("\\begin{document}"), 0, "\\usepackage{ctex}\n");
    cases.push_back({"ctex under LuaLaTeX",
                     ctex,
                     {"ctex.sty", "luatexja.sty", "FandolSong-Regular.otf"},
                     "LuaLaTeX can't find",
                     1,
                     "\\PassOptionsToPackage{fontset=fandol}{ctex}"});
  }
#endif
  deck::engine::ToolSearch tools;
  for (const Case& c : cases)
  {
    const auto missing =
      std::ranges::find_if(c.needs, [&](std::string_view f) { return !deck::engine::find_tex_file(tools, f); });
    if (missing != c.needs.end())
    {
      std::println("fonts bar, {}: {} not installed, skipped", c.label, *missing);
      continue;
    }
#if defined(_WIN32)
    // A font the computer has: Qt's offscreen platform has none of
    // Windows's, so these run on the real display only, in app_native.
    if (QGuiApplication::platformName() == "offscreen" &&
        (c.written.contains("\\setmainfont{") || c.written.contains("Script=")))
    {
      std::println("fonts bar, {}: no system fonts on this platform, skipped", c.label);
      continue;
    }
#endif
    if (c.system != QFontDatabase::Any && QFontDatabase::families(c.system).isEmpty())
    {
      std::println("fonts bar, {}: no font for it on this computer, skipped", c.label);
      continue;
    }
    // Skipped when its fix names fonts this Mac lacks: TeX would wait on the
    // system's offer to download them, as the window's own check is off here.
    if (!c.loads.empty())
    {
      const std::vector<std::string> absent = deck::test::fonts_not_installed(c.loads, {});
      if (!absent.empty())
      {
        std::println("fonts bar, {}: {} not installed on this Mac, skipped", c.label, deck::test::font_names(absent));
        continue;
      }
    }
    const Scratch s;
    fs::create_directories(s.dir / "deck");
    const fs::path root = s.dir / "deck" / "talk.tex";
    check(deck::engine::write_file(root, c.source).has_value(), "fonts bar: the deck written");
    deck::app::WindowOptions options;
    options.build_folder = QString::fromStdString((s.dir / "builds").string());
    options.settings_folder = QString::fromStdString((s.dir / "settings").string());
    deck::app::Window w{options};
    w.resize(1200, 900);
    w.show();
    w.open(QString::fromStdString(root.string()));
    auto* bar = w.findChild<QWidget*>("fontsBar");
    auto* label = w.findChild<QLabel*>("fontsLabel");
    const bool shown = wait_for([&] { return bar != nullptr && bar->isVisibleTo(&w); }, 300);
    check(shown && label->text().contains(QString::fromStdString(c.said)),
          std::format("fonts bar, {}: said ({}; {})", c.label, label ? label->text().toStdString() : "",
                      state(w).toStdString()));
    if (!shown)
      continue;
    auto* fix = w.findChild<QPushButton*>(QString{"fontsFix%1"}.arg(std::max(c.press, 1)));
    if (c.press == 0)
    {
      check(!fix->isVisibleTo(&w), std::format("fonts bar, {}: no fix offered", c.label));
      continue;
    }
    look_at(&w, QString::fromStdString(std::format("fonts-bar-{}-{}", c.label.substr(0, c.label.find(' ')), c.press)));
    fix->click();
    check(!bar->isVisibleTo(&w), std::format("fonts bar, {}: pressed, it goes", c.label));
    // ctex on a Windows without all of its Chinese fonts: the build stops
    // again, and TeX Live's fonts are offered.
    std::string also;
    // Done once it is built, has failed, or the notice is back. The failure
    // is the new build's, so the old one's words go first.
    auto fresh = [&] { return wait_for([&] { return !state(w).startsWith("Build failed"); }, 30); };
    fresh();
    auto settled = [&] {
      return bar->isVisibleTo(&w) || state(w).startsWith("Ready") || state(w).startsWith("Build failed");
    };
    if (wait_for(settled, 300) && bar->isVisibleTo(&w) && label->text().contains("Windows's Chinese fonts"))
    {
      if (!deck::engine::find_tex_file(tools, "FandolSong-Regular.otf"))
      {
        std::println("fonts bar, {}: Windows's fonts missing and Fandol not installed, the rest skipped", c.label);
        continue;
      }
      look_at(&w, "fonts-bar-Chinese-windows");
      fix->click();
      check(!bar->isVisibleTo(&w), std::format("fonts bar, {}: TeX Live's fonts taken, it goes", c.label));
      also = "\\PassOptionsToPackage{fontset=fandol}{ctex}";
      fresh();
    }
    const bool built = wait_for(settled, 300) && state(w).startsWith("Ready") && !bar->isVisibleTo(&w);
    check(built, std::format("fonts bar, {}: and builds ({}; {})", c.label, state(w).toStdString(), problems_said(w)));
    if (!built)
      continue;
    w.findChild<QAction*>("save")->trigger();
    check(wait_for([&] { return deck::test::read_file(root).contains(c.written); }, 30),
          std::format("fonts bar, {}: the deck has {}", c.label, c.written));
    check(deck::test::read_file(root).contains(also), std::format("fonts bar, {}: and {}", c.label, also));
  }
}
/// Pairs of items in one menu, or in the menu bar, that share a shortcut
/// letter. A translation can cause that, and no Qt tool checks for it.
QStringList shortcut_clashes(QMainWindow& w)
{
  QStringList clashes;
  auto letters = [&](const QString& where, const QList<QAction*>& actions) {
    std::map<QChar, QString> taken;
    for (QAction* a : actions)
    {
      const QString text = a->text();
      const qsizetype at = text.indexOf(QRegularExpression{"&[^&]"});
      if (at < 0)
        continue;
      const QChar letter = text[at + 1].toLower();
      if (const auto it = taken.find(letter); it != taken.end())
        clashes << QString{"%1: \"%2\" and \"%3\""}.arg(where, it->second, text);
      else
        taken.emplace(letter, text);
    }
  };
  letters("menu bar", w.menuBar()->actions());
  std::function<void(QMenu*)> menu = [&](QMenu* m) {
    letters(m->title(), m->actions());
    for (QAction* a : m->actions())
      if (a->menu() != nullptr)
        menu(a->menu());
  };
  for (QAction* a : w.menuBar()->actions())
    if (a->menu() != nullptr)
      menu(a->menu());
  return clashes;
}

/// One language the app has its own words in: the window, Settings and New
/// Deck show nothing cut short, Qt's own words appear where this Qt has
/// them, and no menu has two items sharing a shortcut letter. Spanish has
/// checks of its own besides.
void run_language_window(const QString& locale)
{
  const std::string label = std::format("languages, {}", locale.toStdString());
  const std::string name = std::format("language-{}", locale.toStdString());
  const bool spanish = locale == u"es";
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "talk.tex";
  check(deck::engine::write_file(root, "\\documentclass{beamer}\n\\begin{document}\n"
                                       "\\begin{frame}{First}\n  \\begin{itemize}\n    \\item One\n  \\end{itemize}\n"
                                       "\\end{frame}\n\\end{document}\n")
          .has_value(),
        label + ": the deck is written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  options.language = locale;
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  // Built, in whatever words: the status bar has the slide count and is
  // no longer busy ("…").
  check(wait_for([&] { return state(w).contains('1') && !state(w).contains(QChar{0x2026}); }, 300),
        std::format("{}: the deck builds ({})", label, state(w).toStdString()));
  if (spanish)
    check(state(w).startsWith("Lista, 1 diapositiva"),
          std::format("{}: the status bar speaks it ({})", label, state(w).toStdString()));
  w.show_page(1);
  QTest::qWait(200);
  look_at(&w, QString::fromStdString(name + "-window"));

  // Shortcut letters: within the menu bar, and within each menu.
  const QStringList clashes = shortcut_clashes(w);
  check(clashes.isEmpty(), std::format("{}: no two items of a menu share a shortcut letter:\n  {}", label,
                                       clashes.join("\n  ").toStdString()));

  if (spanish)
  {
    // The libraries' messages: a count picks the plural form, and the
    // engine's reason is the language's, with no English "it" in it.
    using deck::app::translated_message;
    const QString one = translated_message("the list has 1 item");
    const QString three = translated_message("the list has 3 items");
    check(one == "la lista tiene 1 elemento" && three == "la lista tiene 3 elementos",
          std::format("{}: a library message's plural ({}; {})", label, one.toStdString(), three.toStdString()));
    const QString reason = translated_message("it loads fontspec");
    check(reason == "carga fontspec", std::format("{}: the engine's reason ({})", label, reason.toStdString()));
  }

  // Qt's own words, where this Qt has them for the language.
  const bool qt_words = QFile::exists(QString{":/i18n/qtbase_%1.qm"}.arg(locale)) ||
                        QFile::exists(QString{":/i18n/qtbase_%1.qm"}.arg(locale.section('_', 0, 0)));
  w.findChild<QAction*>("showSettings")->trigger();
  if (auto* dialog = w.findChild<QDialog*>("settings"))
  {
    auto* cancel = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel);
    const QString said = cancel != nullptr ? cancel->text() : QString{};
    if (qt_words)
      check(!said.isEmpty() && said != "Cancel" && (!spanish || said == "Cancelar"),
            std::format("{}: Qt's own words in it too ({})", label, said.toStdString()));
    look_at(dialog, QString::fromStdString(name + "-settings"));
    dialog->reject();
  }
  w.findChild<QAction*>("newDeck")->trigger();
  if (auto* dialog = w.findChild<QDialog*>("newDeckDialog"))
  {
    dialog->resize(1240, 860);
    // The pictures the app carries are in English; TeX builds the title
    // pages again with the language's words, kept apart in the cache.
    const fs::path previews = s.dir / "builds" / "theme-previews";
    const QRegularExpression own_default{"^default-[0-9a-f]{16}-169$"};
    auto built = [&] {
      std::error_code ec;
      for (const auto& e : fs::directory_iterator(previews, ec))
        if (own_default.match(QString::fromStdString(e.path().filename().string())).hasMatch() &&
            fs::exists(e.path() / "preview.pdf", ec))
          return true;
      return false;
    };
    // Babel's Spanish, which TinyTeX comes without: the preview's build fails there.
    deck::engine::ToolSearch tools;
    if (spanish && deck::engine::find_program("pdflatex") && !deck::engine::find_tex_file(tools, "spanish.ldf"))
    {
      std::println("{}: spanish.ldf not installed, the previews in its words skipped", label);
    }
    else if (spanish && deck::engine::find_program("pdflatex"))
    {
      check(wait_for(built, 120), label + ": New Deck's previews built again in its words");
      QTest::qWait(1000);
    }
    QApplication::processEvents();
    look_at(dialog, QString::fromStdString(name + "-new-deck"));
    // A new deck in the language: set up for it, its words in it, and it
    // builds. Spanish, where the app has the words.
    auto* language = dialog->findChild<QComboBox*>("newDeckLanguage");
    auto* title = dialog->findChild<QLineEdit*>("newDeckTitle");
    const QString deck_language = language != nullptr ? language->currentData().toString() : QString{};
    check(deck_language == locale || deck_language == locale.section('_', 0, 0),
          std::format("{}: New Deck starts in the app's language ({})", label,
                      language ? language->currentData().toString().toStdString() : ""));
    if (spanish && title != nullptr)
    {
      check(title->text() == "Charla sin título",
            std::format("{}: the title in it ({})", label, title->text().toStdString()));
      dialog->findChild<QLineEdit*>("newDeckPlace")->setText(QString::fromStdString((s.dir / "decks").string()));
      dialog->findChild<QPushButton*>("createDeck")->click();
      const fs::path made = s.dir / "decks" / "charla-sin-titulo" / "charla-sin-titulo.tex";
      const std::string bytes = deck::test::read_file(made);
      check(bytes.contains("\\usepackage[spanish]{babel}") && bytes.contains("\\section{Introducción}") &&
              bytes.contains("\\title{Charla sin título}"),
            std::format("{}: the new deck set up for it, in its words", label));
      // Its babel needs spanish.ldf, as the previews do (above).
      if (deck::engine::find_tex_file(tools, "spanish.ldf"))
        check(wait_for([&] { return state(w).startsWith("Lista"); }, 300),
              std::format("{}: and it builds ({})", label, state(w).toStdString()));
      else
        std::println("{}: spanish.ldf not installed, the new deck's build not waited for", label);
    }
    else
    {
      dialog->reject();
    }
  }
}

/// Every language the app has its own words in: each built-in
/// `beamer-builder_<locale>.qm` but English's plurals and the test language,
/// so that an added language is tested with no change here.
void run_languages()
{
  QStringList locales;
  for (const QString& file : QDir{":/i18n"}.entryList({"beamer-builder_*.qm"}, QDir::Files))
  {
    const QString locale = file.mid(15, file.size() - 15 - 3);
    if (locale != u"en" && locale != u"pseudo")
      locales << locale;
  }
  if (locales.isEmpty())
  {
    std::println("languages: none built in, skipped");
    return;
  }
  check(locales.contains("es"), std::format("languages: Spanish among them ({})", locales.join(", ").toStdString()));
  // English too, whose letters the translations often take.
  {
    const Scratch s;
    deck::app::WindowOptions options;
    options.build_folder = QString::fromStdString((s.dir / "builds").string());
    options.settings_folder = QString::fromStdString((s.dir / "settings").string());
    options.language = "en";
    deck::app::Window w{options};
    const QStringList clashes = shortcut_clashes(w);
    check(clashes.isEmpty(), std::format("languages, en: no two items of a menu share a shortcut letter:\n  {}",
                                         clashes.join("\n  ").toStdString()));
  }
  for (const QString& locale : locales)
    run_language_window(locale);
}

/// Every built-in translation: the window speaks it, and the main window and
/// Settings are laid out at its lengths with nothing cut short or overlapping.
void run_drafted()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "talk.tex";
  check(deck::engine::write_file(root, "\\documentclass{beamer}\n\\begin{document}\n"
                                       "\\begin{frame}{First}\n  One\n\\end{frame}\n\\end{document}\n")
          .has_value(),
        "drafted: the deck is written");
  QStringList languages;
  for (const QString& file : QDir{":/i18n"}.entryList({"beamer-builder_*.qm"}, QDir::Files))
  {
    const QString name = file.mid(15, file.size() - 15 - 3);
    if (name != "pseudo" && name != "en" && !name.startsWith("en_"))
      languages << name;
  }
  check(!languages.isEmpty(), "drafted: the app has languages");
  for (const QString& language : languages)
  {
    const std::string lang = language.toStdString();
    deck::app::WindowOptions options;
    options.build_folder = QString::fromStdString((s.dir / ("builds-" + lang)).string());
    options.settings_folder = QString::fromStdString((s.dir / ("settings-" + lang)).string());
    options.language = language;
    deck::app::Window w{options};
    w.resize(1200, 900);
    w.show();
    w.open(QString::fromStdString(root.string()));
    // Its menu bar, not English's: a menu may keep its English name (the
    // File menu is "File" in Italian, as macOS has it), not every one.
    QStringList bar;
    for (QAction* a : w.menuBar()->actions())
      bar << a->text();
#ifdef Q_OS_MACOS
    const QStringList english{"&File", "&Edit", "&Insert", "F&rame", "&View", "&Present", "&Window", "&Help"};
#else
    const QStringList english{"&File", "&Edit", "&Insert", "F&rame", "&View", "&Present", "&Help"};
#endif
    check(bar.size() == english.size() && bar != english,
          std::format("drafted {}: the menu bar in it ({})", lang, bar.join(", ").toStdString()));
    wait_for([&] { return w.findChild<QTreeWidget*>("frames")->topLevelItemCount() == 1; }, 300);
    QTest::qWait(200);
    look_at(&w, "drafted-" + language);
    w.findChild<QAction*>("showSettings")->trigger();
    if (auto* dialog = w.findChild<QDialog*>("settings"))
    {
      look_at(dialog, "drafted-settings-" + language);
      dialog->reject();
    }
  }
}

/// The window in the test language, `pseudo`. Every word of its own is
/// bracketed, so one left unmarked shows plain, and a third longer, so a
/// label too narrow for a longer translation is cut short.
void run_pseudo()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "talk.tex";
  check(deck::engine::write_file(root, "\\documentclass{beamer}\n\\begin{document}\n"
                                       "\\begin{frame}{First}\n  \\begin{itemize}\n    \\item One\n  \\end{itemize}\n"
                                       "\\end{frame}\n\\end{document}\n")
          .has_value(),
        "pseudo: the deck is written");
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  options.language = "pseudo";
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  check(wait_for([&] { return state(w).startsWith("[Réádý"); }, 300),
        std::format("pseudo: the status bar speaks it ({})", state(w).toStdString()));
  w.show_page(1);
  QTest::qWait(200);

  // Names, the deck's own words and numbers are not ours to translate, nor
  // are the theme names Solarized and GitHub.
  const QStringList names{"pdflatex", "xelatex", "lualatex",  "Beamer Builder", "talk.tex",
                          "First",    "One",     "Solarized", "GitHub"};
  auto foreign = [&](QString text) {
    text = text.trimmed();
    text.remove('&');
    if (text.isEmpty() || text.startsWith('['))
      return false;
    if (!text.contains(QRegularExpression{"[A-Za-z]{2}"}))
      return false;
    for (const QString& n : names)
      if (text == n)
        return false;
    return true;
  };
  QStringList plain;
  auto look = [&](const QString& where, const QString& text) {
    if (foreign(text))
      plain << QString{"%1: \"%2\""}.arg(where, text);
  };
  // OK and Cancel are Qt's own words, from its translations: in the test
  // language too when this Qt has them (qttranslations), else English.
  const bool qt_words = QFile::exists(":/i18n/qtbase_pseudo.qm");
  auto look_in = [&](QWidget* top) {
    for (auto* b : top->findChildren<QAbstractButton*>())
    {
      auto* box = qobject_cast<QDialogButtonBox*>(b->parentWidget());
      if (!qt_words && box != nullptr && box->standardButton(b) != QDialogButtonBox::NoButton)
        continue;
      look(b->metaObject()->className(), b->text());
    }
    for (auto* g : top->findChildren<QGroupBox*>())
      look("group", g->title());
    for (auto* t : top->findChildren<QTabWidget*>())
      for (int i = 0; i < t->count(); ++i)
        look("tab", t->tabText(i));
    for (auto* e : top->findChildren<QLineEdit*>())
      look("placeholder", e->placeholderText());
    // A TeX key as a tooltip, beside its label in words ("fragile",
    // "8pt 9pt 10pt…"), is kept as TeX writes it.
    const QRegularExpression tex_keys{"^[a-z0-9 ]+$"};
    for (auto* x : top->findChildren<QWidget*>())
      if (!tex_keys.match(x->toolTip()).hasMatch())
        look(QString{"tooltip of %1"}.arg(x->objectName()), x->toolTip());
  };
  // The menus, every level, but what lists the user's own (recent decks,
  // screens, presets by name).
  std::function<void(QMenu*)> menu = [&](QMenu* m) {
    look("menu", m->title());
    if (m->objectName() == "recent")
      return;
    for (QAction* a : m->actions())
    {
      if (a->menu() != nullptr)
      {
        menu(a->menu());
        continue;
      }
      look(QString{"action %1"}.arg(a->objectName()), a->text());
    }
  };
  for (QAction* a : w.menuBar()->actions())
    if (a->menu() != nullptr)
      menu(a->menu());
  look_in(&w);
  look_at(&w, "pseudo-window");
  // The Settings window.
  w.findChild<QAction*>("showSettings")->trigger();
  if (auto* dialog = w.findChild<QDialog*>("settings"))
  {
    look_in(dialog);
    look_at(dialog, "pseudo-settings");
    if (qt_words)
    {
      auto* ok = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
      check(ok != nullptr && ok->text().startsWith('['),
            std::format("pseudo: Qt's own words follow, its OK button ({})", ok ? ok->text().toStdString() : ""));
    }
    dialog->reject();
  }
  if (qt_words)
  {
    // A text box's edit menu is Qt's: Undo, Cut, Copy, Paste, Select All.
    QLineEdit field;
    const std::unique_ptr<QMenu> edit_menu{field.createStandardContextMenu()};
    for (QAction* a : edit_menu->actions())
      if (!a->isSeparator())
        look("a text box's edit menu", a->text().section('\t', 0, 0));
  }
  check(plain.isEmpty(), std::format("pseudo: nothing of ours is left plain:\n  {}", plain.join("\n  ").toStdString()));

  // Library messages are matched to their form, translated, and given back
  // their values; a message wrapped with its file keeps the file.
  if (QFile::exists(":/i18n/messages.txt"))
  {
    using deck::app::translated_message;
    const QString alone = translated_message("select a list or one of its items");
    check(alone.startsWith("[sélé"), std::format("pseudo: a library's message ({})", alone.toStdString()));
    const QString valued = translated_message("`emph` is not another spelling of `textbf` (bold)");
    check(valued.startsWith('[') && valued.contains("`emph`") && valued.contains("`textbf`") &&
            valued.contains("(bold)") && !valued.contains("spelling"),
          std::format("pseudo: a message with values, the values as they were ({})", valued.toStdString()));
    const QString filed = translated_message("/decks/talk.tex: select a list or one of its items");
    check(filed.startsWith("/decks/talk.tex: [sélé"),
          std::format("pseudo: a message after its file ({})", filed.toStdString()));
    check(translated_message("something no form makes") == "something no form makes",
          "pseudo: text no form makes is left as it is");
    // And as the window shows one: a list item asked for with a frame
    // selected, not a list.
    w.show_page(1);
    if (auto* item = w.findChild<QAction*>("insertItem"); item != nullptr && item->isEnabled())
    {
      item->trigger();
      check(w.statusBar()->currentMessage().startsWith('['),
            std::format("pseudo: the window shows a library's message translated ({})",
                        w.statusBar()->currentMessage().toStdString()));
    }
  }
}

/// A build says how far it has gone: the page TeX is on in the status
/// bar, against the last build's pages once there is one, with a bar
/// beside it that goes when the build is done.
void run_progress()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "long.tex";
  constexpr int frames = 150;
  {
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass{beamer}\n\\begin{document}\n";
    for (int i = 1; i <= frames; ++i)
      out << std::format("\\begin{{frame}}{{Frame {}}}\n  Text {}.\n\\end{{frame}}\n", i, i);
    out << "\\end{document}\n";
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* bar = w.findChild<QProgressBar*>("buildProgress");
  check(bar != nullptr, "progress: the bar is there");
  if (bar == nullptr)
    return;

  // The pill on the slide says it too, shorter.
  auto* slide = w.findChild<QWidget*>("slide");
  auto pill = [&] { return slide->property("progressText").toString(); };
  auto pill_max = [&] { return slide->property("progressMaximum").toInt(); };
  auto pill_value = [&] { return slide->property("progressValue").toInt(); };

  // The first build has no pages to go by: the page alone, the bar busy.
  const QRegularExpression page_alone{"^Building… (pass \\d, )?page \\d+( ·.*)?$"};
  const QRegularExpression pill_alone{"^Building… page \\d+( \\(pass \\d\\))?$"};
  const bool alone = wait_for(
    [&] {
      return page_alone.match(state(w)).hasMatch() && bar->isVisibleTo(&w) && bar->maximum() == 0 &&
             pill_alone.match(pill()).hasMatch() && pill_max() == 0;
    },
    120);
  check(alone, std::format("progress: the first build says its page, the bars busy ({}; on the slide: {})",
                           state(w).toStdString(), pill().toStdString()));
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 120) && !bar->isVisibleTo(&w) && pill().isEmpty(),
        "progress: done, and the bar and the pill are gone");

  // Built again after a change: the page against the last build's pages.
  edit_on_disk(root, "Text 1.", "Text one.");
  const QString of = QString{" of %1"}.arg(frames);
  const QString pill_of = QString{" / %1"}.arg(frames);
  // Past the first pages, so the pill's bar shows in the picture.
  const bool counted = wait_for(
    [&] {
      return state(w).startsWith("Building… ") && state(w).contains(of) && bar->isVisibleTo(&w) &&
             bar->maximum() == frames && bar->value() > frames / 4 && bar->value() <= frames &&
             pill().startsWith("Building… ") && pill().contains(pill_of) && pill_max() == frames &&
             pill_value() == bar->value();
    },
    120);
  check(counted, std::format("progress: page n of {}, the bars filling ({}, {} of {}; on the slide: {})", frames,
                             state(w).toStdString(), bar->value(), bar->maximum(), pill().toStdString()));
  if (counted)
    look_at(&w, "build-progress");
  check(wait_for([&] { return state(w).startsWith("Ready"); }, 120) && !bar->isVisibleTo(&w) && pill().isEmpty(),
        "progress: built again, and the bar and the pill are gone");
}

/// A deck opened again in a new window: unchanged, ready without TeX;
/// changed, its slides from last time shown, and said, while it builds.
void run_reopen()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "long.tex";
  constexpr int frames = 150;
  {
    std::ofstream out{root, std::ios::binary};
    out << "\\documentclass{beamer}\n\\begin{document}\n";
    for (int i = 1; i <= frames; ++i)
      out << std::format("\\begin{{frame}}{{Frame {}}}\n  Text {}.\n\\end{{frame}}\n", i, i);
    out << "\\end{document}\n";
  }
  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  auto open_timed = [&](deck::app::Window& w) {
    w.resize(1200, 900);
    w.show();
    const auto start = std::chrono::steady_clock::now();
    w.open(QString::fromStdString(root.string()));
    const bool ready = wait_for([&] { return state(w).startsWith("Ready"); }, 180);
    return ready ? std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start)
                 : std::chrono::milliseconds{-1};
  };
  std::chrono::milliseconds first{};
  {
    deck::app::Window w{options};
    first = open_timed(w);
    check(first.count() > 0 && !state(w).contains("unchanged"), "reopen: the first open builds");
  }
  {
    deck::app::Window w{options};
    const auto again = open_timed(w);
    check(again.count() > 0 && state(w).contains("unchanged since the last build"),
          std::format("reopen: unchanged, ready without building ({})", state(w).toStdString()));
    check(again < first,
          std::format("reopen: sooner than building ({} ms, built in {} ms)", again.count(), first.count()));
    std::println("reopen: built in {} ms, opened unchanged in {} ms", first.count(), again.count());
  }
  edit_on_disk(root, "Text 1.", "Text one.");
  {
    deck::app::Window w{options};
    w.resize(1200, 900);
    w.show();
    w.open(QString::fromStdString(root.string()));
    auto* slide = w.findChild<QWidget*>("slide");
    const bool early = wait_for(
      [&] {
        return state(w).startsWith("Building") && state(w).contains("showing the slides from last time") &&
               slide->property("page").toInt() >= 1;
      },
      60);
    check(early,
          std::format("reopen: changed, the slides from last time shown while building ({})", state(w).toStdString()));
    if (early)
      look_at(&w, "reopen-from-last-time");
    check(wait_for([&] { return state(w).startsWith("Ready") && !state(w).contains("last"); }, 180),
          std::format("reopen: changed, then built ({})", state(w).toStdString()));
  }
}

/// Unsaved edits kept when the app last stopped unexpectedly are offered back
/// and restored as unsaved. A save whose write fails says so until saved, and
/// is not taken for an outside change.
void run_failures()
{
  const Scratch s;
  fs::create_directories(s.dir / "deck");
  const fs::path root = s.dir / "deck" / "talk.tex";
  const std::string as_saved =
    "\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{One}\n  Text.\n\\end{frame}\n\\end{document}\n";
  std::string as_kept = as_saved;
  as_kept.replace(as_kept.find("Text."), 5, "Kept text.");
  check(deck::engine::write_file(root, as_saved).has_value(), "failures: deck written");
  fs::path kept = root;
  kept += ".unsaved";
  check(deck::engine::write_file(kept, as_kept).has_value(), "failures: kept edits written");

  deck::app::WindowOptions options;
  options.build_folder = QString::fromStdString((s.dir / "builds").string());
  options.settings_folder = QString::fromStdString((s.dir / "settings").string());
  deck::app::Window w{options};
  w.resize(1200, 900);
  w.show();
  w.open(QString::fromStdString(root.string()));
  auto* bar = w.findChild<QWidget*>("rescuedBar");
  check(wait_for([&] { return bar->isVisible() && state(w).startsWith("Ready"); }, 180),
        std::format("failures: kept edits offered ({})", state(w).toStdString()));
  const QString said = w.findChild<QLabel*>("rescuedLabel")->text();
  check(said.contains("talk.tex") && said.contains("stopped unexpectedly"),
        "failures: the bar says why: " + said.toStdString());
  look_at(&w, "failures-rescued");
  w.findChild<QPushButton*>("rescuedRestore")->click();
  check(
    wait_for([&] { return !bar->isVisible() && state(w).contains("unsaved changes") && state(w).startsWith("Ready"); },
             180),
    std::format("failures: restored as unsaved edits ({})", state(w).toStdString()));
  check(!fs::exists(kept), "failures: the kept copy is removed");

  // Saved, the write failing: the edit is still unsaved, and said.
  deck::engine::fail(deck::engine::Fault::write, 1, root);
  w.findChild<QAction*>("save")->trigger();
  check(wait_for(
          [&] {
            return state(w).contains("could not save talk.tex: write failed") && state(w).contains("unsaved changes");
          },
          30),
        std::format("failures: a failed save said ({})", state(w).toStdString()));
  check(!w.findChild<QWidget*>("conflictBar")->isVisible(), "failures: not taken for a change made outside");
  look_at(&w, "failures-not-saved");
  check(deck::engine::read_file(root).value_or("") == as_saved, "failures: the file is as it was");
  w.findChild<QAction*>("save")->trigger();
  check(wait_for([&] { return !state(w).contains("could not save") && !state(w).contains("unsaved changes"); }, 30),
        std::format("failures: saved again, nothing said ({})", state(w).toStdString()));
  check(deck::engine::read_file(root).value_or("") == as_kept, "failures: the kept edits are written");
}


/// One part of the window's tests: its name, the most seconds it may take,
/// and what it runs. The limit is about three times what it took with four
/// parts running at once, and at least 90 s. CTest runs each part as the
/// test `app.<name>`.
struct Part
{
  std::string_view name;
  int seconds;
  std::function<void()> run;
  /// Whether it builds the sample deck, which needs packages beyond Beamer.
  /// Where they are missing, CTest lists the part but does not run it.
  bool sample{false};
};

int main(int argc, char** argv)
{
  // The corpus folder: given to the parts that read it.
  const std::string corpus = argc >= 2 ? argv[1] : "";
  const std::vector<Part> parts{
    {"main", 600, [&] { run(corpus); }, true},
    {"hooks", 90, [&] { run_hooks(corpus); }},
    {"theme", 90, [&] { run_theme_frames(corpus); }},
    {"panes", 90, [] { run_panes(); }},
    {"engine", 90, [] { run_engine_guess(); }},
    {"uplatex", 90, [] { run_uplatex_guess(); }},
    {"programs", 90, [] { run_programs(); }},
    {"present", 90, [] { run_present(); }},
    {"export", 90, [] { run_export(); }},
    {"progress", 150, [] { run_progress(); }},
    {"reopen", 150, [] { run_reopen(); }},
    {"failures", 90, [] { run_failures(); }},
    {"language", 90, [] { run_language(); }},
    {"pseudo", 90, [] { run_pseudo(); }},
    {"drafted", 390, [] { run_drafted(); }},
    {"languages", 420, [] { run_languages(); }},
    {"fonts-bar", 450, [] { run_fonts_bar(); }},
    {"table", 90, [] { run_table(); }},
    {"blocks", 90, [] { run_blocks(); }},
    {"editor_look", 90, [] { run_editor_look(); }},
    {"teardown", 180, [] { run_teardown(); }},
    {"bibliography", 120, [] { run_bibliography(); }},
    {"slide_menu", 120, [] { run_slide_menu(); }},
    {"align", 180, [] { run_align(); }},
    {"menus_by_kind", 180, [] { run_menus_by_kind(); }},
    {"missing_recent", 90, [] { run_missing_recent(); }},
    {"keep_edits_on_open", 150, [] { run_keep_edits_on_open(); }},
    {"menu_bar", 300, [] { run_menu_bar(); }},
    {"find_deck", 120, [] { run_find_deck(); }},
    {"opening", 90, [] { run_opening(); }},
    {"command_tool", 90, [] { run_command_tool(); }},
    {"slow_open", 90, [] { run_slow_open(); }},
    {"fonts", 90, [] { run_fonts(); }},
    {"fonts-build", 90, [] { run_fonts_build(); }},
    {"frames", 90, [] { run_frames_list(); }},
    {"sections", 150, [] { run_sections(); }},
    {"new", 90, [] { run_new_deck(); }},
    {"licenses", 90, [] { run_licenses(); }},
    {"look", 120, [] { run_look(); }},
    {"template", 120, [] { run_new_from_template(); }},
    {"themes", 240, [] { run_theme_group(); }},
    {"pdflook", 150, [] { run_look_from_pdf(); }},
    {"preambles", 90, [] { run_other_preambles(); }},
    {"moves", 120, [] { run_moves(); }},
    {"parts", 90, [] { run_parts(); }},
    {"pane", 90, [] { run_pane(); }},
    {"settings", 90, [] { run_settings(); }},
    {"appearance", 90, [] { run_appearance(); }},
    {"data", 90, [] { run_data_move(); }},
    {"layout", 90, [] { run_layout(); }},
  };
  // --list prints each part's name, limit, and "sample" or "-", one a line,
  // for CTest to make a test of each. It runs before Qt starts.
  if (argc >= 2 && std::string_view{argv[1]} == "--list")
  {
    for (const Part& part : parts)
      std::println("{} {} {}", part.name, part.seconds, part.sample ? "sample" : "-");
    return 0;
  }
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
    qputenv("QT_QPA_PLATFORM", "offscreen");
  // No window here asks the system about fonts (src/app/fonts.cpp).
  qputenv("DECK_APP_NO_SYSTEM_FONTS", "1");
  QApplication app{argc, argv};
  // Panes shown and hidden at once, not slid, except in run_panes.
  qputenv("DECK_APP_NO_SLIDING", "1");
  if (argc < 2)
  {
    std::println(std::cerr, "usage: deck_app_tests <tests/corpus> | --list");
    return 2;
  }
  // DECK_APP_ONLY=<names>, separated by commas, runs those parts alone. An
  // unknown name is an error, not a run of nothing.
  const QStringList only = qEnvironmentVariable("DECK_APP_ONLY").split(',', Qt::SkipEmptyParts);
  for (const QString& name : only)
    if (std::ranges::none_of(parts, [&](const Part& part) { return name == QString::fromUtf8(part.name); }))
    {
      std::println(std::cerr, "DECK_APP_ONLY: no part is named {}", name.toStdString());
      return 2;
    }
  for (const Part& part : parts)
    if (only.isEmpty() || only.contains(QString::fromUtf8(part.name)))
      part.run();
  return deck::test::finish();
}
