// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The Problems pane. See problems-part.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "problems-part.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

ProblemsPart::ProblemsPart(WindowCore& core, QPushButton* button, QWidget* parent) : core_{core}, button_{button}
{
  list_ = new Hinted<QListWidget>{parent};
  list_->setObjectName("problems");
  // Long messages wrap so they can be read without scrolling sideways.
  list_->setWordWrap(true);
  list_->setTextElideMode(Qt::ElideNone);
  list_->setResizeMode(QListView::Adjust);
  list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  list_->setSpacing(2);
  QObject::connect(list_, &QListWidget::currentItemChanged, list_, [this](QListWidgetItem* item, QListWidgetItem*) {
    if (item == nullptr)
      return;
    const fs::path file = to_path(item->data(file_role).toString());
    const auto line = item->data(line_role).toULongLong();
    const auto frame = item->data(frame_role).toULongLong();
    if (file.empty())
      return;
    core_.show_in_source(file, line, frame);
  });
  // Copying goes through a menu, because clicking a message moves the focus
  // to the source, where Ctrl+C would copy.
  list_->setContextMenuPolicy(Qt::CustomContextMenu);
  QObject::connect(list_, &QWidget::customContextMenuRequested, list_, [this](const QPoint& at) { show_menu(at); });
}

QListWidget* ProblemsPart::list() const { return list_; }

void ProblemsPart::show_menu(const QPoint& at)
{
  if (list_->count() == 0)
    return;
  auto* menu = new QMenu{list_};
  menu->setObjectName("problemsMenu");
  menu->setAttribute(Qt::WA_DeleteOnClose);
  if (const QListWidgetItem* item = list_->itemAt(at))
  {
    const QString text = item->text();
    menu->addAction(tr("Copy Message"), list_, [text] { QGuiApplication::clipboard()->setText(text); })
      ->setObjectName("copyProblem");
  }
  const auto copy_all = [this] {
    QStringList all;
    for (int i = 0; i < list_->count(); ++i)
      all << list_->item(i)->text();
    QGuiApplication::clipboard()->setText(all.join('\n'));
  };
  menu->addAction(tr("Copy All Messages"), list_, copy_all)->setObjectName("copyProblems");
  menu->popup(list_->viewport()->mapToGlobal(at));
}

void ProblemsPart::set_show_action(QAction* show)
{
  show_ = show;
  // As wide as the wider of its two labels, so it keeps its width as it flips.
  const QString show_words = show_->property("showText").toString();
  const QString hide_words = show_->property("hideText").toString();
  button_->setProperty("fitTexts", QStringList{show_words, hide_words});
  button_->setText(show_->isChecked() ? hide_words : show_words);
  fit_row_button(button_);
  retip(button_, show_);
  QObject::connect(button_, &QPushButton::clicked, show_, &QAction::toggle);
  QObject::connect(show_, &QAction::toggled, button_, [this, show_words, hide_words](bool on) {
    button_->setText(on ? hide_words : show_words);
    retip(button_, show_);
  });
}

void ProblemsPart::set_go_actions(QAction* next, QAction* previous)
{
  QObject::connect(next, &QAction::triggered, next, [this] { go(1); });
  QObject::connect(previous, &QAction::triggered, previous, [this] { go(-1); });
}

void ProblemsPart::set_hint(const QString& hint) { list_->set_hint(hint); }

void ProblemsPart::set_error_colour(const QColor& colour)
{
  error_ = colour;
  for (int k = 0; k < list_->count(); ++k)
    if (list_->item(k)->data(error_role).toBool())
      list_->item(k)->setForeground(error_);
}

namespace
{

/// The Problems button's dot, in `colour`, drawn at `ratio`.
QPixmap dot_icon(const QColor& colour, qreal ratio)
{
  QPixmap dot{QSize{8, 8} * ratio};
  dot.setDevicePixelRatio(ratio);
  dot.fill(Qt::transparent);
  QPainter p{&dot};
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(Qt::NoPen);
  p.setBrush(colour);
  p.drawEllipse(QRectF{0, 0, 8, 8});
  p.end();
  return dot;
}

} // namespace

void ProblemsPart::rebuild()
{
  list_->clear();
  const auto& snap = core_.snapshot();
  const bool built = snap && snap->latest;
  const std::size_t errors = built ? snap->latest->truth->errors() : 0;
  const std::size_t reports = built ? snap->latest->truth->reports.size() : 0;
  // A red or yellow dot on the button, so problems show while the pane is
  // hidden.
  button_->setIcon(reports == 0 ? QIcon{}
                                : QIcon{dot_icon(errors > 0 ? QColor{0xe0, 0x3e, 0x32} : QColor{0xe8, 0xb0, 0x20},
                                                 core_.window().devicePixelRatioF())});
  fit_row_button(button_);
  button_->setProperty("dot", reports == 0 ? QString{} : QString{errors > 0 ? "error" : "warning"});
  button_->setProperty("counts", reports == 0 ? QString{}
                                              : tr("%n error(s)", nullptr, static_cast<int>(errors)) + QString{", "} +
                                                  tr("%n warning(s)", nullptr, static_cast<int>(reports - errors)));
  retip(button_, show_);
  if (!built)
    return;
  // Each build chooses once: an error shows the pane, a clean build hides it,
  // and warnings leave it as it was.
  if (build_ != snap->latest.get())
  {
    build_ = snap->latest.get();
    if (errors > 0)
      show_->setChecked(true);
    if (reports == 0)
      show_->setChecked(false);
  }
  for (const beamer::Report& r : snap->latest->truth->reports)
    add_row(r);
  list_->setProperty("errors", static_cast<int>(errors));
}

void ProblemsPart::add_row(const beamer::Report& r)
{
  const bool error = r.message.severity == beamer::Severity::error;
  QString where;
  if (!r.at.file.empty())
    where = QString{"%1:%2"}.arg(from_path(r.at.file.filename()), QString::number(r.at.line));
  else if (r.at.frame)
    where = tr("frame %1").arg(*r.at.frame);
  //: The kind of a problem in the Problems list, before where it is and
  //: TeX's own message.
  const QString kind = error ? tr("error") : tr("warning");
  QString line = QString{"%1  %2  %3"}.arg(kind, where, qstr(r.message.text));
  if (r.count > 1)
    line += QString{" (×%1)"}.arg(r.count);
  auto* item = new QListWidgetItem{line, list_};
  item->setData(file_role, from_path(r.at.file));
  item->setData(line_role, static_cast<qulonglong>(r.at.line));
  item->setData(frame_role, static_cast<qulonglong>(r.at.frame.value_or(0)));
  if (error)
  {
    item->setData(error_role, true);
    item->setForeground(error_);
  }
}

void ProblemsPart::go(int direction)
{
  const int n = list_->count();
  if (n == 0)
  {
    core_.say(tr("No problems."), 3000);
    return;
  }
  if (!show_->isChecked())
    show_->trigger();
  const int row = list_->currentRow();
  const int to = row < 0 ? (direction > 0 ? 0 : n - 1) : (row + direction + n) % n;
  // With one problem the row does not change, so it is reselected to show it.
  if (to == row)
    list_->setCurrentRow(-1);
  list_->setCurrentRow(to);
}

} // namespace deck::app
