// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The source pane. See source-pane.hpp.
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

SourcePane::SourcePane(WindowCore& core, QWidget* parent) : core_{core}
{
  source_box = new QWidget{parent};
  source_box->setObjectName("sourceBox");
  source_layout = new QVBoxLayout{source_box};
  source_layout->setContentsMargins(0, 0, 0, 0);
  auto* source_head = new QHBoxLayout;
  source_label = new QLabel{source_box};
  source_label->setObjectName("sourceLabel");
  whole_file = new QCheckBox{tr("Whole file"), source_box};
  whole_file->setObjectName("wholeFile");
  save_button = new QPushButton{tr("Save"), source_box};
  source_head->setContentsMargins(4, 0, 0, 0);
  source_head->addWidget(source_label, 1);
  source_head->addWidget(whole_file);
  source_head->addSpacing(16);
  source_head->addWidget(save_button);
  // The Problems pane's button at the end of the row, styled like Save, with
  // a dot while there are problems. build_menus wires it to the View menu.
  problems_button_ = new QPushButton{source_box};
  problems_button_->setObjectName("problemsButton");
  problems_button_->setFocusPolicy(Qt::NoFocus);
  problems_button_->setIconSize(QSize{8, 8});
  source_head->addSpacing(8);
  source_head->addWidget(problems_button_);
  source_layout->addLayout(source_head);
}

SourcePane::~SourcePane() = default;

QWidget* SourcePane::box() const { return source_box; }

QPushButton* SourcePane::problems_button() const { return problems_button_; }

void SourcePane::add_bar(QWidget* bar) { source_layout->addWidget(bar); }

QWidget* SourcePane::make_conflict_bar()
{
  const BarParts made = notice_bar(source_box, "conflictBar", nullptr);
  conflict_bar = made.bar;
  conflict_label = made.label;
  auto* reload_button = new QPushButton{tr("Reload from disk"), conflict_bar};
  reload_button->setObjectName("conflictReload");
  auto* keep_button = new QPushButton{tr("Keep mine"), conflict_bar};
  keep_button->setObjectName("conflictKeep");
  made.row->addWidget(reload_button);
  made.row->addWidget(keep_button);
  conflict_bar->hide();
  QObject::connect(reload_button, &QPushButton::clicked, reload_button, [this] { revert(); });
  QObject::connect(keep_button, &QPushButton::clicked, keep_button, [this] { keep_mine(); });
  return conflict_bar;
}

void SourcePane::build_sheet(bool dark)
{
  const engine::Settings& settings = core_.current_settings();
  // The frame's locked lines and its editable body share one sheet. The last
  // locked line sits right under the text, as in the file, so the frame is
  // never a short box with the sheet empty below.
  auto* sheet = new Sheet{source_box};
  sheet->setObjectName("sourceSheet");
  auto* sheet_layout = new QVBoxLayout{sheet};
  sheet_layout->setContentsMargins(0, 4, 0, 4);
  sheet_layout->setSpacing(0);
  source = new SourceEdit{sheet};
  source->on_menu = [this](QMenu* menu, int place) {
    menu->addSeparator();
    QAction* show = menu->addAction(tr("Show on Slide"), source, [this, place] { core_.show_pane_place(place); });
    show->setObjectName("sourceMenuShow");
    const auto& snap = core_.snapshot();
    show->setEnabled(pane.has_value() && snap && snap->source);
  };
  head_view = fence_label(sheet, source, "frameHead");
  foot_view = fence_label(source, source, "frameFoot");
  source_sheet = sheet;
  highlighter = new TexHighlighter{
    source->document(), pane_colors(settings.appearance.theme, settings.appearance.syntax, dark, source->palette())};
  QWidget* head_row = build_head_row(sheet);
  sheet_layout->addWidget(head_row);
  sheet_layout->addWidget(source, 1);
  head_view->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  foot_view->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  source_layout->setSpacing(2);
  // Edit ▸ Find: a bar over the source, as editors have it (find-bar.hpp).
  finder = std::make_unique<FindBar>(core_, *this, source_box);
  source_layout->addWidget(finder->bar());
  source_layout->addWidget(sheet, 1);
  // A click on the sheet below the frame's last line goes to the end of
  // the text, as it would in an editor.
  sheet->on_click = [this] {
    source->setFocus(Qt::MouseFocusReason);
    source->moveCursor(QTextCursor::End);
  };
  QObject::connect(source->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, source,
                   [this](const QSizeF&) { place_frame_foot(); });
  source->on_resize = [this] { place_frame_foot(); };
  QObject::connect(source->verticalScrollBar(), &QScrollBar::valueChanged, source, [this](int) { place_frame_foot(); });
  QObject::connect(source, &QPlainTextEdit::blockCountChanged, source, [this](int) { place_frame_foot(); });
  connect_editing();
}

QWidget* SourcePane::build_head_row(QWidget* sheet)
{
  // The opening line: its locked text, the title and subtitle fields in
  // it when they are written there, all on one row.
  auto* head_row = new QWidget{sheet};
  head_row->setObjectName("frameHeadRow");
  auto* head_layout = new QHBoxLayout{head_row};
  head_layout->setContentsMargins(0, 0, 0, 0);
  head_layout->setSpacing(0);
  title_field = new HeadField{head_row, "frameTitleField"};
  title_field->setToolTip(tr("The frame's title, as written. Return keeps a change, Esc throws it away."));
  subtitle_field = new HeadField{head_row, "frameSubtitleField"};
  subtitle_field->setToolTip(tr("The frame's subtitle, as written. Return keeps a change, Esc throws it away."));
  title_gap = fence_label(head_row, source, "frameHeadGap");
  head_tail = fence_label(head_row, source, "frameHeadTail");
  {
    // One line of text across the pieces: no margin between them, the
    // editor's indent before the first only.
    const QMargins m = head_view->contentsMargins();
    head_view->setContentsMargins(m.left(), m.top(), 0, m.bottom());
    title_gap->setContentsMargins(0, m.top(), 0, m.bottom());
    head_tail->setContentsMargins(0, m.top(), m.right(), m.bottom());
  }
  head_view->setParent(head_row);
  head_layout->addWidget(head_view, 0, Qt::AlignBottom);
  head_layout->addWidget(title_field, 0, Qt::AlignBottom);
  head_layout->addWidget(title_gap, 0, Qt::AlignBottom);
  head_layout->addWidget(subtitle_field, 0, Qt::AlignBottom);
  head_layout->addWidget(head_tail, 0, Qt::AlignBottom);
  head_layout->addStretch(1);
  for (HeadField* f : {title_field, subtitle_field})
  {
    f->setFont(source->font());
    const session::Level level = f == title_field ? session::Level::title : session::Level::subtitle;
    QObject::connect(f, &QLineEdit::editingFinished, f, [this, f, level] {
      if (f->isVisible() && f->text() != f->written())
        edit_head(level, f->text().toStdString());
    });
    f->on_escape = [this] { source->setFocus(Qt::OtherFocusReason); };
    // The title selected on the slide too, as a click in the pane's text
    // selects what is there.
    f->on_focus = [this, level] { head_field_focused(level); };
  }
  return head_row;
}

void SourcePane::head_field_focused(session::Level level)
{
  const auto& snap = core_.snapshot();
  if (pane_frame == 0 || !snap || !snap->source || pane_source != snap->source)
    return;
  const session::Selection s{pane_frame, level, {}};
  if (s == core_.current_selection())
    return;
  if (pane_frame != frame_shown())
    if (const session::FrameItem* item = frame_item(pane_frame); item != nullptr && item->pages)
    {
      const bool was = std::exchange(moving_pane, true);
      core_.go_to_page(item->pages->first, false);
      moving_pane = was;
    }
  core_.select(s, false);
}

void SourcePane::connect_editing()
{
  QObject::connect(whole_file, &QCheckBox::toggled, whole_file, [this](bool) { whole_file_toggled(); });
  QObject::connect(save_button, &QPushButton::clicked, save_button, [this] { save(); });
  QObject::connect(source->document(), &QTextDocument::modificationChanged, source,
                   [this](bool) { core_.show_status(); });
  // What is typed goes to the session once typing stops: built, undone
  // with the slide's edits, and written by autosave.
  pane_send_timer = new QTimer{source};
  pane_send_timer->setSingleShot(true);
  pane_send_timer->setInterval(pane_send_ms());
  QObject::connect(pane_send_timer, &QTimer::timeout, source, [this] { send_pane(); });
  QObject::connect(source->document(), &QTextDocument::contentsChanged, source, [this] {
    if (!loading && pane_send_ms() > 0 && pane_modified())
      pane_send_timer->start();
  });
  QObject::connect(source, &QPlainTextEdit::cursorPositionChanged, source, [this] { pane_cursor_moved(); });
}

void SourcePane::whole_file_toggled()
{
  whole_for_hook = false;
  if (!pane || pane_modified())
    return;
  if (whole_file->isChecked())
  {
    const int line = source->textCursor().blockNumber();
    const std::size_t file_line = pane->first_line + static_cast<std::size_t>(line);
    const fs::path file = pane->file;
    // The whole file has no frame of its own: the one shown is kept to
    // go back to; otherwise unticking once stays on the file.
    if (pane_frame > 0)
      whole_file_frame = pane_frame;
    load_pane_file(file);
    pane_show_line(file, file_line);
  }
  else
  {
    // The frame selected now, else the one before, else the slide's.
    const std::optional<session::Selection>& selection = core_.current_selection();
    std::size_t frame = selection ? selection->frame : 0;
    if (frame == 0)
      frame = whole_file_frame;
    if (frame == 0)
      frame = frame_shown();
    if (frame > 0)
      load_pane_frame(frame);
  }
}

void SourcePane::set_lock_action(QAction* lock)
{
  lock_frame_lines = lock;
  QObject::connect(lock_frame_lines, &QAction::toggled, source_box, [this](bool) {
    if (pane_frame == 0 || whole_file->isChecked())
      return;
    if (pane_modified())
    {
      //: View ▸ Lock Frame Lines turned on or off while the frame shown has
      //: unsaved edits: it applies once they are saved or another frame is opened.
      core_.say(tr("Lock Frame Lines applies once this frame is saved or another is opened."), 4000);
      return;
    }
    load_pane_frame(pane_frame);
  });
}

void SourcePane::fit_save_button()
{
  save_button->setProperty("fitTexts", QStringList{save_button->text()});
  fit_row_button(save_button);
}

// ----------------------------------------------------------------------
// The settings

int SourcePane::pane_send_ms() const
{ return core_.window_options().pane_send_ms.value_or(core_.current_settings().editing.pane_send_milliseconds); }

void SourcePane::time_sending() { pane_send_timer->setInterval(pane_send_ms()); }

void SourcePane::apply_font()
{
  const QFont mono = source_font(core_.current_settings().editing.source_font_size);
  if (source->font() == mono)
    return;
  source->setFont(mono);
  source->setTabStopDistance(source->fontMetrics().horizontalAdvance(QLatin1Char{' '}) * 4);
  for (QWidget* piece :
       std::initializer_list<QWidget*>{head_view, foot_view, title_field, subtitle_field, title_gap, head_tail})
    piece->setFont(mono);
  place_frame_foot();
}

void SourcePane::step_font(int step)
{
  engine::Settings s = core_.current_settings();
  if (step == 0)
  {
    s.editing.source_font_size = 0;
  }
  else
  {
    const int now = s.editing.source_font_size > 0 ? s.editing.source_font_size
                                                   : QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSize();
    s.editing.source_font_size = std::clamp(now + step, 6, 72);
  }
  core_.apply_settings(std::move(s));
}

void SourcePane::set_colours(const PaneColors& c)
{
  for (QWidget* on : {source_sheet, static_cast<QWidget*>(source)})
  {
    QPalette p = on->palette();
    p.setColor(QPalette::Base, c.background);
    p.setColor(QPalette::Text, c.text);
    p.setColor(QPalette::PlaceholderText, c.comment);
    on->setPalette(p);
  }
  for (QLabel* l : {head_view, foot_view, title_gap, head_tail})
  {
    QPalette p = l->palette();
    p.setColor(QPalette::WindowText, c.comment);
    l->setPalette(p);
  }
  // The title, unlike the locked text round it, in the text's color.
  for (HeadField* f : {title_field, subtitle_field})
  {
    QPalette p = f->palette();
    p.setColor(QPalette::Text, c.text);
    f->setPalette(p);
  }
  highlighter->set_colors(c);
}

void SourcePane::tint(const QColor& attention) { tint_bar(conflict_bar, attention); }

void SourcePane::show_hints(bool open)
{
  if (!pane_note.isEmpty())
    source->set_hint(pane_note);
  else
    source->set_hint(open ? tr("Choose a frame, or click a slide, to edit its source here")
                          : tr("A frame's source appears here, to edit"));
  if (!pane)
    //: The source pane's heading on a slide the theme made: nothing to edit.
    source_label->setText(!pane_note.isEmpty() ? tr("Generated, not editable")
                          : open               ? tr("No frame chosen")
                                               : tr("Source"));
  source->setReadOnly(!pane);
  whole_file->setEnabled(pane.has_value());
  save_button->setEnabled(pane.has_value());
}

// ----------------------------------------------------------------------
// What it shows

SourceEdit* SourcePane::editor() const { return source; }

const std::optional<session::Narrowed>& SourcePane::narrowed() const { return pane; }

const std::string& SourcePane::base() const { return pane_base; }

const std::shared_ptr<const session::Source>& SourcePane::read_from() const { return pane_source; }

bool SourcePane::pane_modified() const { return pane && source->document()->isModified(); }

bool SourcePane::sending() const { return pane_sent.has_value(); }

QCheckBox* SourcePane::whole_file_box() const { return whole_file; }

bool SourcePane::set_moving(bool moving) { return std::exchange(moving_pane, moving); }

FindBar& SourcePane::find_bar() const { return *finder; }

const session::FrameItem* SourcePane::frame_item(std::size_t n) const
{ return kit::frame_item(core_.deck_frames(), n); }

std::size_t SourcePane::frame_shown() const { return kit::frame_of(core_.deck_frames(), core_.current_page()); }

void SourcePane::load_pane(const std::shared_ptr<const session::Source>& from, std::optional<session::Narrowed> what,
                           std::size_t frame, Span head, Span foot)
{
  conflict_bar->hide();
  pane_note.clear();
  pending_save.reset();
  pane_sent.reset();
  save_after_send = false;
  pane_send_timer->stop();
  pane_source = from;
  pane = std::move(what);
  pane_frame = frame;
  loading = true;
  head_view->setVisible(pane && from && head.size() > 0);
  foot_wanted = pane && from && foot.size() > 0;
  foot_view->setVisible(foot_wanted);
  for (QWidget* piece : std::initializer_list<QWidget*>{title_field, subtitle_field, title_gap, head_tail})
    piece->hide();
  if (!pane || !from)
  {
    pane_base.clear();
    source->setPlainText({});
    source_label->clear();
  }
  else
  {
    const session::Narrowed& part = *pane;
    pane_base = from->deck.files.at(part.file).bytes;
    // Shown from the pane's left edge: the frame's own indent off each line.
    show_head(part, head, frame);
    set_fence(foot_view, fence_text(session::dedent(text(foot, pane_base), part.indent)));
    source->setPlainText(qstr(session::shown_text(pane_base, part)));
    label_pane();
  }
  source->document()->setModified(false);
  loading = false;
  place_frame_foot();
  core_.show_status();
}

void SourcePane::show_head(const session::Narrowed& part, Span head, std::size_t frame)
{
  head_title.reset();
  head_subtitle.reset();
  auto locked = [&](std::size_t from, std::size_t to) {
    return fence_text(session::dedent(text(Span{from, to}, pane_base), part.indent));
  };
  // The title, and a subtitle after it, edited here when written as
  // arguments on the opening line's last line, each on one line.
  std::optional<Span> title;
  std::optional<Span> subtitle;
  const session::FrameItem* f = head.size() > 0 ? frame_item(frame) : nullptr;
  if (f != nullptr && f->entry->file != nullptr && *f->entry->file == part.file && f->entry->bytes == pane_base)
  {
    const FrameView& v = f->entry->view;
    std::size_t line = head.end > head.begin ? head.end - 1 : head.begin; // past its newline
    while (line > head.begin && pane_base[line - 1] != '\n')
      --line;
    auto on_line = [&](const std::optional<Span>& s) -> std::optional<Span> {
      if (!s || s->begin < line || s->end > head.end || text(*s, pane_base).contains('\n'))
        return std::nullopt;
      return s;
    };
    if (v.title_form == TitleForm::argument)
      title = on_line(v.title);
    if (title && v.subtitle_form == TitleForm::argument)
      subtitle = on_line(v.subtitle);
  }
  if (!title)
  {
    set_fence(head_view, locked(head.begin, head.end));
    return;
  }
  // What is typed in a field, still being edited, stays as it is.
  auto fill = [](HeadField* field, const QString& s) {
    if (!(field->hasFocus() && field->isModified()))
      field->show_text(s);
    else
      field->keep_written(s);
    field->show();
  };
  head_title = title;
  head_subtitle = subtitle;
  set_fence(head_view, locked(head.begin, title->begin));
  fill(title_field, qstr(text(*title, pane_base)));
  std::size_t after = title->end;
  if (subtitle)
  {
    set_fence(title_gap, fence_text(text(Span{title->end, subtitle->begin}, pane_base)));
    title_gap->show();
    fill(subtitle_field, qstr(text(*subtitle, pane_base)));
    after = subtitle->end;
  }
  set_fence(head_tail, fence_text(text(Span{after, head.end}, pane_base)));
  head_tail->show();
}

void SourcePane::edit_head(session::Level level, std::string value)
{
  const auto& snap = core_.snapshot();
  session::Session* session = core_.deck_session();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  if (!session || !snap || !snap->source || pane_frame == 0)
    return;
  if (pane_modified())
  {
    // What is typed in the pane goes first; the title's edit stands on it.
    pending_head_edit = std::pair{level, std::move(value)};
    send_pane();
    return;
  }
  core_.send_edit(session::edit_in_place(frames, {pane_frame, level, {}}, value));
}

void SourcePane::label_pane()
{
  if (!pane || !pane_source)
    return;
  const auto lines = static_cast<std::size_t>(std::ranges::count(text(pane->span, pane_base), '\n'));
  const fs::path top = pane_source->deck.root.parent_path().parent_path();
  source_label->setText(tr("%1, lines %2–%3")
                          .arg(from_path(pane->file.lexically_relative(top)))
                          .arg(pane->first_line)
                          .arg(pane->first_line + std::max<std::size_t>(lines, 1) - 1));
}

void SourcePane::place_frame_foot()
{
  // Part way through a load the text is not yet the frame's.
  if (loading)
    return;
  if (!foot_wanted)
  {
    source->set_bottom_room(0);
    return;
  }
  // Right under the text's last line, or in the room under the pane when the
  // text is scrolled to its end; hidden while the text goes on below.
  const int h = foot_view->sizeHint().height();
  source->set_bottom_room(h);
  const QRect view = source->viewport()->geometry();
  const int bottom = view.top() + source->text_bottom();
  foot_view->setVisible(bottom <= view.bottom() + 2);
  const int y = std::min(bottom, view.bottom() + 1);
  const QRect place{0, y, source->width(), h};
  if (foot_view->geometry() != place)
    foot_view->setGeometry(place);
  foot_view->raise();
}

void SourcePane::load_pane_frame(std::size_t frame)
{
  const auto& snap = core_.snapshot();
  if (pane_modified() || !snap || !snap->source)
    return;
  const session::FrameItem* f = frame_item(frame);
  if (f == nullptr || f->entry->file == nullptr)
    return;
  // Ticked for a section hook's slide: a frame gone to is shown as before.
  if (std::exchange(whole_for_hook, false))
  {
    const QSignalBlocker quiet{whole_file};
    whole_file->setChecked(false);
  }
  if (whole_file->isChecked())
  {
    load_pane(snap->source, session::whole(*f->entry->file, f->entry->bytes), frame);
    pane_show_line(*f->entry->file, f->entry->line);
  }
  else if (const auto fenced = lock_frame_lines->isChecked() ? session::fence(*f->entry) : std::nullopt)
  {
    load_pane(snap->source, fenced->body, frame, fenced->head, fenced->foot);
  }
  else
  {
    load_pane(snap->source, session::narrow(*f->entry), frame);
  }
}

void SourcePane::load_pane_file(const fs::path& file)
{
  const auto& snap = core_.snapshot();
  if (pane_modified() || !snap || !snap->source)
    return;
  const auto it = snap->source->deck.files.find(file);
  if (it == snap->source->deck.files.end())
    return;
  load_pane(snap->source, session::whole(file, it->second.bytes), 0);
}

void SourcePane::pane_follow_reading()
{
  const auto& snap = core_.snapshot();
  if (!snap || !pane || snap->source == pane_source)
    return;
  if (!snap->source)
  {
    load_pane(nullptr, std::nullopt, 0);
    return;
  }
  const auto it = snap->source->deck.files.find(pane->file);
  if (it == snap->source->deck.files.end())
  {
    if (!pane_modified())
      load_pane(nullptr, std::nullopt, 0);
    return;
  }
  const std::string& now = it->second.bytes;
  if (pane_sent)
  {
    if (now == *pane_sent)
    {
      own_edit_read_back(*pane, now);
      return;
    }
    if (now == pane_base)
    {
      // Not yet applied: another round's reading.
      pane_source = snap->source;
      return;
    }
    // The file changed some other way first.
    pane_sent.reset();
  }
  const bool saved_mine = pending_save && now == *pending_save;
  if (pane_modified() && !saved_mine)
  {
    if (now == pane_base)
    {
      // Another file changed; the pane's part still stands where it was.
      pane_source = snap->source;
      return;
    }
    show_conflict(tr("%1 changed on disk while you were editing it.").arg(from_path(pane->file.filename())));
    return;
  }
  read_pane_again(*pane, now);
}

std::string SourcePane::typed_file(const session::Narrowed& part) const
{
  const QByteArray utf8 = source->toPlainText().toUtf8();
  return session::splice_back(pane_base, part,
                              std::string_view{utf8.constData(), static_cast<std::size_t>(utf8.size())});
}

void SourcePane::own_edit_read_back(session::Narrowed& part, const std::string& now)
{
  // Our own edit, read back: what is typed stays as it is, cursor and
  // all, and the pane's part of the file is as long as it now is.
  session::Session* session = core_.deck_session();
  part.span.end = part.span.end + now.size() - pane_base.size();
  pane_base = now;
  pane_source = core_.snapshot()->source;
  pane_sent.reset();
  finder->pane_read_back();
  label_pane();
  if (typed_file(part) == pane_base)
  {
    source->document()->setModified(false);
  }
  else
  {
    // Typed since it was sent.
    if (save_after_send)
    {
      send_pane();
    }
    else
    {
      pane_send_timer->start();
    }
  }
  if (std::exchange(save_after_send, false) && session)
    session->save_all();
  // A title edited in the opening line while this was on its way.
  if (pending_head_edit)
    QTimer::singleShot(0, source, [this] {
      if (auto p = std::exchange(pending_head_edit, std::nullopt))
        edit_head(p->first, std::move(p->second));
    });
}

void SourcePane::read_pane_again(const session::Narrowed& part, const std::string& now)
{
  // Read the pane again from the new reading, at the same place.
  const auto& snap = core_.snapshot();
  const int line = source->textCursor().blockNumber();
  const std::size_t file_line = part.first_line + static_cast<std::size_t>(line);
  const int scroll = source->verticalScrollBar()->value();
  const fs::path file = part.file;
  source->document()->setModified(false);
  const session::FrameItem* f = frame_item(pane_frame);
  if (!whole_file->isChecked() && f != nullptr && f->entry->file != nullptr && *f->entry->file == file)
    load_pane_frame(pane_frame);
  else
    load_pane(snap->source, session::whole(file, now), 0);
  pane_show_line(file, file_line);
  source->verticalScrollBar()->setValue(scroll);
}

void SourcePane::save()
{
  session::Session* session = core_.deck_session();
  if (!session)
    return;
  pane_send_timer->stop();
  if (pane_modified())
  {
    // An edit on its way: saved once it lands, with whatever was typed
    // after it.
    if (pane_sent)
    {
      save_after_send = true;
      return;
    }
    // As an edit, then written with every other unsaved file.
    send_pane();
    if (pane_sent)
    {
      session->save_all();
      return;
    }
  }
  // The session no longer holds the bytes the pane was read from, so the pane
  // saves them itself; the disk check refuses that if they changed.
  if (pane && source->document()->isModified())
  {
    std::string bytes = typed_file(*pane);
    pending_save = bytes;
    session->save(pane->file, pane_base, std::move(bytes));
  }
  // Then every other file with unsaved edits.
  session->save_all();
}

void SourcePane::keep_mine()
{
  const auto& snap = core_.snapshot();
  session::Session* session = core_.deck_session();
  if (!pane || !session)
    return;
  std::string bytes;
  if (source->document()->isModified())
    bytes = typed_file(*pane);
  else if (snap && snap->source && snap->source->deck.files.contains(pane->file))
  {
    // Unsaved edits made on the slide: the reading holds them.
    bytes = snap->source->deck.files.at(pane->file).bytes;
  }
  else
  {
    return;
  }
  pending_save = bytes;
  conflict_bar->hide();
  session->overwrite(pane->file, std::move(bytes));
}

void SourcePane::revert()
{
  const auto& snap = core_.snapshot();
  session::Session* session = core_.deck_session();
  conflict_bar->hide();
  if (!pane)
    return;
  source->document()->setModified(false);
  pending_save.reset();
  pane_source = nullptr; // so the newest reading is taken
  if (session && snap && std::ranges::contains(snap->unsaved, pane->file))
    session->discard(pane->file);
  pane_follow_reading();
  if (session)
    session->check_disk();
}

void SourcePane::show_conflict(const QString& why)
{
  conflict_label->setText(tr("%1 Reload it and lose your changes, or keep yours and "
                             "write them over it?")
                            .arg(why));
  conflict_bar->show();
}

void SourcePane::show_in_source(const fs::path& file, std::size_t line, std::size_t frame)
{
  if (pane_modified())
  {
    pane_show_line(file, line);
    return;
  }
  if (frame > 0)
    load_pane_frame(frame);
  if (!pane_show_line(file, line))
  {
    load_pane_file(file);
    pane_show_line(file, line);
  }
}

bool SourcePane::pane_show_line(const fs::path& file, std::size_t line)
{
  if (!pane)
    return false;
  const auto k = session::pane_line(*pane, pane_base, file, line);
  if (!k)
    return false;
  const QTextBlock block = source->document()->findBlockByNumber(static_cast<int>(*k));
  if (!block.isValid())
    return false;
  QTextCursor c{block};
  c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
  const bool was = std::exchange(moving_pane, true);
  source->setTextCursor(c);
  source->centerCursor();
  moving_pane = was;
  return true;
}

void SourcePane::pane_select(const fs::path& file, Span span)
{
  for (HeadField* f : {title_field, subtitle_field})
    if (!f->hasFocus())
      f->deselect();
  if (!pane || file != pane->file)
    return;
  // The title or subtitle, edited in its field on the opening line: its
  // text selected there, and none in the text below.
  for (const auto& [field, at] : {std::pair{title_field, head_title}, std::pair{subtitle_field, head_subtitle}})
    if (at && field->isVisible() && span.begin <= at->end && span.end >= at->begin && span.end <= pane->span.begin)
    {
      if (!field->hasFocus())
        field->selectAll();
      const bool was = std::exchange(moving_pane, true);
      QTextCursor c = source->textCursor();
      c.clearSelection();
      source->setTextCursor(c);
      moving_pane = was;
      return;
    }
  if (span.begin < pane->span.begin || span.end > pane->span.end)
    return;
  const std::string shown_bytes = session::shown_text(pane_base, *pane);
  const std::string_view shown = shown_bytes;
  const std::size_t from = session::shown_offset(pane_base, *pane, span.begin);
  const std::size_t to = session::shown_offset(pane_base, *pane, span.end);
  QTextCursor c{source->document()};
  c.setPosition(utf16_length(shown.substr(0, to)));
  c.setPosition(utf16_length(shown.substr(0, from)), QTextCursor::KeepAnchor);
  const bool was = std::exchange(moving_pane, true);
  source->setTextCursor(c);
  source->centerCursor();
  moving_pane = was;
}

void SourcePane::pane_cursor_moved()
{
  const auto& snap = core_.snapshot();
  const std::vector<session::FrameItem>& frames = core_.deck_frames();
  // Only where the pane's text is the reading's: typed text not yet sent
  // has moved the places after it.
  if (loading || moving_pane || core_.lists_syncing() || !pane || pane_modified() || !snap || !snap->source ||
      pane_source != snap->source)
    return;
  const QString before = source->toPlainText().left(source->textCursor().position());
  const auto shown = static_cast<std::size_t>(before.toUtf8().size());
  const std::size_t offset = session::file_offset(pane_base, *pane, shown);
  const auto s = session::selection_at(frames, pane->file, offset);
  if (!s || s == core_.current_selection())
    return;
  // Its slide, if another frame's; the pane stays as it is.
  if (s->frame != frame_shown())
    if (const session::FrameItem* f = frame_item(s->frame); f != nullptr && f->pages)
    {
      const bool was = std::exchange(moving_pane, true);
      core_.go_to_page(f->pages->first, false);
      moving_pane = was;
    }
  core_.select(s, false);
}

void SourcePane::send_pane()
{
  const auto& snap = core_.snapshot();
  session::Session* session = core_.deck_session();
  if (!session || !pane || !pane_modified() || pane_sent || !snap || !snap->source || pane_source != snap->source)
    return;
  const auto it = snap->source->deck.files.find(pane->file);
  // The file as the session holds it is not what the pane was read from:
  // that is for the conflict bar, not an edit.
  if (it == snap->source->deck.files.end() || it->second.bytes != pane_base)
    return;
  std::string bytes = typed_file(*pane);
  if (bytes == pane_base)
  {
    source->document()->setModified(false);
    return;
  }
  deck::Change change{{pane->file, {session::difference(pane_base, bytes)}}};
  pane_sent = std::move(bytes);
  session->edit(snap->source->revision, std::move(change));
}


void SourcePane::show_hook(const fs::path& file, Span span)
{
  if (pane_modified())
    return;
  // The whole file, as the box says; a frame gone to next is shown as its
  // own.
  if (!whole_file->isChecked())
  {
    if (pane_frame > 0)
      whole_file_frame = pane_frame;
    const QSignalBlocker quiet{whole_file};
    whole_file->setChecked(true);
    whole_for_hook = true;
  }
  load_pane_file(file);
  pane_select(file, span);
}

void SourcePane::show_citation(const fs::path& file, const std::string& bytes, Span span, std::size_t line)
{
  if (pane_modified())
  {
    // What is typed stays; the entry is shown if it is in view.
    pane_show_line(file, line);
    return;
  }
  const auto& snap = core_.snapshot();
  if (whole_file->isChecked())
  {
    load_pane(snap->source, session::whole(file, bytes), 0);
    pane_show_line(file, line);
  }
  else
  {
    load_pane(snap->source, session::narrow_lines(file, bytes, span), 0);
  }
}

void SourcePane::show_note(const QString& note)
{
  load_pane(core_.snapshot()->source, std::nullopt, 0);
  pane_note = note;
}

void SourcePane::deselect_head()
{
  for (HeadField* f : {title_field, subtitle_field})
    if (!f->hasFocus())
      f->deselect();
}

bool SourcePane::resend_refused()
{
  const auto& snap = core_.snapshot();
  if (snap->edit_error.empty() || !pane_sent || pane_source != snap->source)
    return false;
  // The pane's edit came after another and was refused: what is typed is
  // still there, and goes again to the reading it now stands on.
  pane_sent.reset();
  finder->pane_refused();
  if (std::exchange(save_after_send, false))
    save();
  else
    pane_send_timer->start();
  return true;
}

} // namespace deck::app
