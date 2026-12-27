// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The find bar. See find-bar.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "find-bar.hpp"
#include "source-pane.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

namespace
{

/// Where `needle` is written in `bytes`, as byte spans, none overlapping.
std::vector<Span> matches_in(std::string_view bytes, const QString& needle, Qt::CaseSensitivity cs)
{
  std::vector<Span> out;
  if (needle.isEmpty())
    return out;
  const QString text = QString::fromUtf8(bytes.data(), static_cast<qsizetype>(bytes.size()));
  qsizetype counted = 0;
  std::size_t byte = 0;
  for (qsizetype at = text.indexOf(needle, 0, cs); at >= 0; at = text.indexOf(needle, at + needle.size(), cs))
  {
    byte += static_cast<std::size_t>(QStringView{text}.mid(counted, at - counted).toUtf8().size());
    counted = at;
    const auto length = static_cast<std::size_t>(QStringView{text}.mid(at, needle.size()).toUtf8().size());
    out.push_back(Span{byte, byte + length});
  }
  return out;
}

} // namespace

FindBar::FindBar(WindowCore& core, SourcePane& pane, QWidget* source_box) : core_{core}, pane_{pane}
{
  find_bar = new QWidget{source_box};
  find_bar->setObjectName("findBar");
  auto* find_rows = new QVBoxLayout{find_bar};
  find_rows->setContentsMargins(4, 2, 4, 2);
  find_rows->setSpacing(2);
  build_find_row(find_rows);
  build_replace_row(find_rows);
  find_bar->hide();
  {
    auto* esc = new QAction{find_bar};
    esc->setShortcut(QKeySequence{Qt::Key_Escape});
    esc->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    find_bar->addAction(esc);
    QObject::connect(esc, &QAction::triggered, find_bar, [this] { close(); });
  }
}

void FindBar::build_find_row(QVBoxLayout* find_rows)
{
  auto* find_row = new QHBoxLayout;
  find_field = new QLineEdit{find_bar};
  find_field->setObjectName("findField");
  find_field->setPlaceholderText(tr("Find"));
  find_field->setClearButtonEnabled(true);
  find_count = new QLabel{find_bar};
  find_count->setObjectName("findCount");
  auto* find_previous_button = new QToolButton{find_bar};
  find_previous_button->setObjectName("findPreviousButton");
  find_previous_button->setArrowType(Qt::UpArrow);
  find_previous_button->setToolTip(tr("Find Previous"));
  find_previous_button->setAutoRaise(true);
  auto* find_next_button = new QToolButton{find_bar};
  find_next_button->setObjectName("findNextButton");
  find_next_button->setArrowType(Qt::DownArrow);
  find_next_button->setToolTip(tr("Find Next"));
  find_next_button->setAutoRaise(true);
  find_case = new QCheckBox{tr("Match Case"), find_bar};
  find_case->setObjectName("findCase");
  find_scope = new QComboBox{find_bar};
  find_scope->setObjectName("findScope");
  //: The find bar: look through every file of the deck.
  find_scope->addItem(tr("Whole Deck"));
  //: The find bar: look only through the file the pane shows.
  find_scope->addItem(tr("This File"));
  auto* find_done = new QPushButton{tr("Done"), find_bar};
  find_done->setObjectName("findDone");
  find_row->addWidget(find_field, 1);
  find_row->addWidget(find_count);
  find_row->addWidget(find_previous_button);
  find_row->addWidget(find_next_button);
  find_row->addWidget(find_case);
  find_row->addWidget(find_scope);
  find_row->addWidget(find_done);
  find_rows->addLayout(find_row);
  // Typed: found from where the last match began, so it grows in place.
  QObject::connect(find_field, &QLineEdit::textEdited, find_field, [this](const QString&) {
    QTextCursor c = pane_.editor()->textCursor();
    c.setPosition(c.selectionStart());
    pane_.editor()->setTextCursor(c);
    if (!find_field->text().isEmpty())
      step(true);
    update_count();
  });
  QObject::connect(find_field, &QLineEdit::returnPressed, find_field,
                   [this] { step(!(QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)); });
  QObject::connect(find_previous_button, &QToolButton::clicked, find_previous_button, [this] { step(false); });
  QObject::connect(find_next_button, &QToolButton::clicked, find_next_button, [this] { step(true); });
  QObject::connect(find_case, &QCheckBox::toggled, find_case, [this](bool) { update_count(); });
  QObject::connect(find_scope, &QComboBox::currentIndexChanged, find_scope, [this](int) { update_count(); });
  QObject::connect(find_done, &QPushButton::clicked, find_done, [this] { close(); });
}

void FindBar::build_replace_row(QVBoxLayout* find_rows)
{
  replace_row = new QWidget{find_bar};
  auto* replace_layout = new QHBoxLayout{replace_row};
  replace_layout->setContentsMargins(0, 0, 0, 0);
  replace_field = new QLineEdit{replace_row};
  replace_field->setObjectName("replaceField");
  replace_field->setPlaceholderText(tr("Replace With"));
  auto* replace_button = new QPushButton{tr("Replace"), replace_row};
  replace_button->setObjectName("replaceButton");
  auto* replace_all_button = new QPushButton{tr("Replace All"), replace_row};
  replace_all_button->setObjectName("replaceAllButton");
  replace_layout->addWidget(replace_field, 1);
  replace_layout->addWidget(replace_button);
  replace_layout->addWidget(replace_all_button);
  find_rows->addWidget(replace_row);
  QObject::connect(replace_field, &QLineEdit::returnPressed, replace_field, [this] { replace_one(); });
  QObject::connect(replace_button, &QPushButton::clicked, replace_button, [this] { replace_one(); });
  QObject::connect(replace_all_button, &QPushButton::clicked, replace_all_button, [this] { replace_all(); });
}

QWidget* FindBar::bar() const { return find_bar; }

void FindBar::pane_read_back()
{
  if (std::exchange(replace_all_waiting, false))
    QTimer::singleShot(0, find_bar, [this] { replace_all(); });
}

void FindBar::pane_refused() { replace_all_waiting = false; }

void FindBar::again(bool forward)
{
  if (find_field->text().isEmpty())
    open(false);
  else
    step(forward);
}

void FindBar::open(bool replace)
{
  // A single line selected in the pane is what is looked for.
  if (pane_.editor()->hasFocus())
  {
    const QString selected = pane_.editor()->textCursor().selectedText();
    if (!selected.isEmpty() && !selected.contains(QChar::ParagraphSeparator))
      find_field->setText(selected);
  }
  replace_row->setVisible(replace);
  find_bar->show();
  find_field->setFocus(Qt::ShortcutFocusReason);
  find_field->selectAll();
  update_count();
}

void FindBar::close()
{
  find_bar->hide();
  pane_.editor()->setFocus(Qt::OtherFocusReason);
}

void FindBar::update_count()
{
  const std::optional<session::Narrowed>& pane = pane_.narrowed();
  const auto& snap = core_.snapshot();
  const QString needle = find_field->text();
  if (needle.isEmpty())
  {
    find_count->clear();
    return;
  }
  const Qt::CaseSensitivity cs = find_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
  find_scope->setEnabled(snap && snap->source && snap->source->deck.order.size() > 1);
  qsizetype n = 0;
  if (!snap || !snap->source)
  {
    n = pane ? pane_.editor()->toPlainText().count(needle, cs) : 0;
  }
  else
  {
    const fs::path here = pane ? pane->file : snap->source->deck.root;
    for (const fs::path& f : find_files(here))
    {
      const auto it = snap->source->deck.files.find(f);
      // What the pane holds, where its typing is not in the deck yet.
      if (it == snap->source->deck.files.end() || (f == here && pane_.pane_modified()))
        n += pane && f == here ? pane_.editor()->toPlainText().count(needle, cs) : 0;
      else
        n += static_cast<qsizetype>(matches_in(it->second.bytes, needle, cs).size());
    }
  }
  //: The find bar: how many times what is looked for is in the file, or
  //: in the deck.
  find_count->setText(n == 0 ? tr("Not found") : tr("Matches: %1").arg(n));
}

std::vector<fs::path> FindBar::find_files(const fs::path& here) const
{
  const auto& snap = core_.snapshot();
  if (find_scope->currentIndex() != 0 || !snap || !snap->source)
    return {here};
  const std::vector<fs::path>& order = snap->source->deck.order;
  const auto at = std::ranges::find(order, here);
  if (at == order.end())
    return {here};
  std::vector<fs::path> out{at, order.end()};
  out.insert(out.end(), order.begin(), at);
  return out;
}

bool FindBar::step(bool forward)
{
  const std::optional<session::Narrowed>& pane = pane_.narrowed();
  const auto& snap = core_.snapshot();
  const QString needle = find_field->text();
  if (needle.isEmpty())
    return false;
  const Qt::CaseSensitivity cs = find_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
  QTextDocument::FindFlags flags;
  if (cs == Qt::CaseSensitive)
    flags |= QTextDocument::FindCaseSensitively;
  if (!forward)
    flags |= QTextDocument::FindBackward;
  // In what the pane shows, on from the cursor.
  if (pane && pane_.editor()->find(needle, flags))
  {
    update_count();
    return true;
  }
  if (!snap || !snap->source)
    return not_found();
  const fs::path file = pane ? pane->file : snap->source->deck.root;
  const auto& deck_files = snap->source->deck.files;
  // The pane stands for its whole file: it shows all of it, or what is
  // typed in it is not in the deck yet, so the file's bytes are not read.
  const bool pane_is_file = pane && (pane_.pane_modified() || pane_.whole_file_box()->isChecked());
  const std::vector<fs::path> files = find_files(file);
  if (!deck_files.contains(file) || (pane_is_file && files.size() == 1))
    return round_in_pane(forward, needle, flags);
  const auto [after, before] = search_bounds(file, deck_files.at(file).bytes.size(), pane_is_file);
  std::optional<std::pair<fs::path, Span>> hit = next_match(files, file, after, before, forward, needle, cs);
  // Round to this file's other side: in the pane when it is the file.
  if (!hit)
  {
    if (pane_is_file)
      return round_in_pane(forward, needle, flags);
    const std::vector<Span> in = matches_in(deck_files.at(file).bytes, needle, cs);
    if (in.empty())
      return not_found();
    hit = {file, forward ? in.front() : in.back()};
  }
  find_last = hit;
  show_found(hit->first, hit->second);
  update_count();
  return true;
}

bool FindBar::not_found()
{
  find_count->setText(tr("Not found"));
  QApplication::beep();
  return false;
}

bool FindBar::round_in_pane(bool forward, const QString& needle, QTextDocument::FindFlags flags)
{
  // Round to the start (or end) of the pane and on from there.
  if (!pane_.narrowed())
    return not_found();
  QTextCursor c = pane_.editor()->textCursor();
  c.movePosition(forward ? QTextCursor::Start : QTextCursor::End);
  pane_.editor()->setTextCursor(c);
  if (!pane_.editor()->find(needle, flags))
    return not_found();
  update_count();
  return true;
}

std::pair<std::size_t, std::size_t> FindBar::search_bounds(const fs::path& file, std::size_t size,
                                                           bool pane_is_file) const
{
  // In the pane's file: after the whole frame shown, its \end{frame}
  // included, and before its body, or before the place last found in its
  // head.
  const std::optional<session::Narrowed>& pane = pane_.narrowed();
  std::size_t after = 0;
  std::size_t before = size;
  if (pane_is_file)
  {
    after = size;
    before = 0;
  }
  else if (pane)
  {
    Span whole = pane->span;
    for (const session::FrameItem& f : core_.deck_frames())
      if (f.entry->file != nullptr && *f.entry->file == file && f.entry->span.begin <= pane->span.begin &&
          pane->span.end <= f.entry->span.end)
        whole = f.entry->span;
    after = whole.end;
    before = pane->span.begin;
    if (find_last && find_last->first == file && whole.begin <= find_last->second.begin &&
        find_last->second.begin < pane->span.begin)
      before = find_last->second.begin;
  }
  return {after, before};
}

std::optional<std::pair<fs::path, Span>> FindBar::next_match(const std::vector<fs::path>& files, const fs::path& file,
                                                             std::size_t after, std::size_t before, bool forward,
                                                             const QString& needle, Qt::CaseSensitivity cs) const
{
  const auto& deck_files = core_.snapshot()->source->deck.files;
  const auto spans_of = [&](const fs::path& f) { return matches_in(deck_files.at(f).bytes, needle, cs); };
  std::optional<std::pair<fs::path, Span>> hit;
  if (forward)
  {
    for (std::size_t i = 0; i < files.size() && !hit; ++i)
      for (const Span& m : spans_of(files[i]))
        if (i > 0 || m.begin >= after)
        {
          hit = {files[i], m};
          break;
        }
  }
  else
  {
    for (const Span& m : spans_of(file) | std::views::reverse)
      if (m.end <= before)
      {
        hit = {file, m};
        break;
      }
    for (std::size_t i = files.size() - 1; i >= 1 && !hit; --i)
      if (const std::vector<Span> in = spans_of(files[i]); !in.empty())
        hit = {files[i], in.back()};
  }
  return hit;
}

void FindBar::show_found(const fs::path& found_file, Span found)
{
  // The frame it is in, shown with its slide; else the file.
  const session::FrameItem* in = nullptr;
  for (const session::FrameItem& f : core_.deck_frames())
    if (f.entry->file != nullptr && *f.entry->file == found_file && f.entry->span.begin <= found.begin &&
        found.end <= f.entry->span.end)
    {
      in = &f;
      break;
    }
  if (in != nullptr)
  {
    if (in->pages)
      core_.go_to_page(in->pages->first, false);
    pane_.load_pane_frame(in->number);
  }
  else
  {
    pane_.load_pane_file(found_file);
  }
  pane_.pane_select(found_file, found);
}

void FindBar::replace_one()
{
  const std::optional<session::Narrowed>& pane = pane_.narrowed();
  const QString needle = find_field->text();
  const Qt::CaseSensitivity cs = find_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
  if (pane && !pane_.editor()->isReadOnly() && !needle.isEmpty() &&
      pane_.editor()->textCursor().selectedText().compare(needle, cs) == 0)
  {
    QTextCursor c = pane_.editor()->textCursor();
    c.insertText(replace_field->text());
    pane_.editor()->setTextCursor(c);
  }
  step(true);
}

void FindBar::replace_all()
{
  const std::optional<session::Narrowed>& pane = pane_.narrowed();
  const auto& snap = core_.snapshot();
  session::Session* session = core_.deck_session();
  const QString needle = find_field->text();
  if (needle.isEmpty())
    return;
  // Whole Deck: every file at once, as one change, so one Undo takes it
  // all back. What is typed in the pane goes into the deck first.
  if (session && snap && snap->source && find_files(pane ? pane->file : snap->source->deck.root).size() > 1)
  {
    replace_through_deck(*session, *snap->source, needle);
    return;
  }
  if (!pane && !step(true))
    return;
  if (!pane || pane_.editor()->isReadOnly())
    return;
  replace_in_pane(needle, pane->file);
}

void FindBar::replace_through_deck(session::Session& session, const session::Source& source, const QString& needle)
{
  if (pane_.pane_modified() || pane_.sending())
  {
    pane_.send_pane();
    if (pane_.sending())
      replace_all_waiting = true;
    else
      core_.say(tr("What is typed in the pane is not in the deck yet: Replace All again."), 6000);
    return;
  }
  const Qt::CaseSensitivity cs = find_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
  const std::string with = replace_field->text().toStdString();
  deck::Change change;
  int n = 0;
  for (const fs::path& f : source.deck.order)
  {
    const std::vector<Span> in = matches_in(source.deck.files.at(f).bytes, needle, cs);
    if (in.empty())
      continue;
    FileChange one{f, {}};
    for (const Span& m : in)
      one.splices.push_back(Splice{m, with});
    n += static_cast<int>(in.size());
    change.push_back(std::move(one));
  }
  if (n == 0)
  {
    find_count->setText(tr("Not found"));
    return;
  }
  const int files_changed = static_cast<int>(change.size());
  session.edit(source.revision, std::move(change));
  //: %1 is how many were replaced; %n how many files they were in.
  core_.say(tr("Replaced %1 in %n file(s).", nullptr, files_changed).arg(n), 6000);
}

void FindBar::replace_in_pane(const QString& needle, fs::path file)
{
  // The whole file, when the pane can go to it: nothing typed waits.
  if (!pane_.whole_file_box()->isChecked() && !pane_.pane_modified())
    pane_.whole_file_box()->setChecked(true);
  QTextDocument::FindFlags flags;
  if (find_case->isChecked())
    flags |= QTextDocument::FindCaseSensitively;
  // One cursor, so that one Undo takes them all back.
  QTextCursor edit{pane_.editor()->document()};
  edit.beginEditBlock();
  int n = 0;
  int from = 0;
  for (QTextCursor at = pane_.editor()->document()->find(needle, from, flags); !at.isNull();
       at = pane_.editor()->document()->find(needle, from, flags))
  {
    edit.setPosition(at.selectionStart());
    edit.setPosition(at.selectionEnd(), QTextCursor::KeepAnchor);
    edit.insertText(replace_field->text());
    from = edit.position();
    ++n;
  }
  edit.endEditBlock();
  if (n == 0)
    find_count->setText(tr("Not found"));
  else if (pane_.whole_file_box()->isChecked())
    core_.say(tr("Replaced %1 in %2.").arg(n).arg(from_path(file.filename())), 6000);
  else
    core_.say(tr("Replaced %1 in this frame.").arg(n), 6000);
  update_count();
}

} // namespace deck::app
