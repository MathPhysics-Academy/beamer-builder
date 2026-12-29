// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Presenting (present.hpp).

#include <QButtonGroup>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFont>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QTextBrowser>
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

import std;
import deck.core;
import deck.beamer;
import deck.session;

#include "present.hpp"

namespace deck::app
{

namespace
{

QString qstr(std::string_view s) { return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size())); }

// The views, by renderer slot.
constexpr int audience_slot = 0;
constexpr int current_slot = 1;
constexpr int next_slot = 2;
constexpr int ahead_slot = 3;
constexpr int behind_slot = 4;
constexpr int notes_slot = 5;
// Pictures kept, so that a page turn draws at once.
constexpr std::size_t cache_size = 16;

/// A page fitted and centered in the widget, or a black or white cover.
/// With `right_half` it shows the right half of a double-width page, where
/// Beamer puts notes beside the slide.
class PageView : public QWidget
{
public:
  explicit PageView(QColor ground, QWidget* parent = nullptr) : QWidget{parent}, ground_{ground}
  {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(80, 60);
  }

  std::function<void()> on_resize;
  bool right_half{false};
  // A thin line round the page, on a ground like its own.
  bool outlined{false};

  void set_image(QImage image, int page)
  {
    image_ = std::move(image);
    setProperty("page", page);
    update();
  }
  void clear()
  {
    image_ = {};
    setProperty("page", 0);
    update();
  }
  void set_cover(QColor cover)
  {
    cover_ = cover;
    setProperty("cover", cover.isValid() ? (cover == Qt::black ? "black" : "white") : "");
    update();
  }
  /// The device-pixel width to draw a page at so a slide of `aspect` fills
  /// the widget. A right-half view's page is twice as wide.
  [[nodiscard]] int wanted_width(double aspect) const
  {
    const double w = std::min(static_cast<double>(width()), height() * aspect);
    const double device = w * devicePixelRatioF() * (right_half ? 2 : 1);
    return std::max(16, static_cast<int>(std::lround(device)));
  }

protected:
  void paintEvent(QPaintEvent*) override
  {
    QPainter p{this};
    if (cover_.isValid())
    {
      p.fillRect(rect(), cover_);
      return;
    }
    p.fillRect(rect(), ground_);
    if (image_.isNull())
      return;
    QRectF source{0, 0, static_cast<double>(image_.width()), static_cast<double>(image_.height())};
    if (right_half)
      source.setLeft(source.width() / 2);
    const QSizeF fitted = source.size().scaled(QSizeF{size()}, Qt::KeepAspectRatio);
    const QRectF target{QPointF{(width() - fitted.width()) / 2, (height() - fitted.height()) / 2}, fitted};
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(target, image_, source);
    if (outlined)
    {
      p.setPen(palette().color(QPalette::Mid));
      p.drawRect(target.adjusted(-0.5, -0.5, 0.5, 0.5));
    }
  }
  void resizeEvent(QResizeEvent*) override
  {
    if (on_resize)
      on_resize();
  }

private:
  QColor ground_;
  QColor cover_;
  QImage image_;
};

/// A top-level window of a talk: its keys and clicks go to the talk, and
/// closing it ends the talk.
class TalkWindow : public QWidget
{
public:
  TalkWindow() : QWidget{nullptr, Qt::Window} {}

  std::function<bool(QKeyEvent*)> on_key;
  std::function<void(QMouseEvent*)> on_click;
  std::function<void()> on_close;
  std::function<void()> on_move;

protected:
  void keyPressEvent(QKeyEvent* e) override
  {
    if (on_key && on_key(e))
      return;
    QWidget::keyPressEvent(e);
  }
  bool event(QEvent* e) override
  {
    // Tab moves focus before keyPressEvent sees it; here it is the talk's.
    if (e->type() == QEvent::KeyPress)
    {
      auto* k = static_cast<QKeyEvent*>(e);
      if ((k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab) && on_key && on_key(k))
        return true;
    }
    return QWidget::event(e);
  }
  void mousePressEvent(QMouseEvent* e) override
  {
    if (on_click)
      on_click(e);
  }
  void mouseMoveEvent(QMouseEvent* e) override
  {
    if (on_move)
      on_move();
    QWidget::mouseMoveEvent(e);
  }
  void closeEvent(QCloseEvent* e) override
  {
    if (on_close)
      on_close();
    e->accept();
  }
};

QString clock_text(std::chrono::seconds s)
{
  const auto h = s.count() / 3600;
  const auto m = (s.count() / 60) % 60;
  const auto sec = s.count() % 60;
  if (h > 0)
    return qstr(std::format("{}:{:02}:{:02}", h, m, sec));
  return qstr(std::format("{}:{:02}", m, sec));
}

} // namespace

struct Presenting::Impl
{
  // Translated in the `Present` context.
  Q_DECLARE_TR_FUNCTIONS(Present)

public:
  QWidget* owner;
  session::Talk talk;
  PresentHooks hooks;
  int page{1};
  double aspect{4.0 / 3.0};
  std::string screen_name;
  // Digits typed toward a page number, until Return.
  QString typed;
  QColor cover;
  bool ended{false};
  // Tab swaps the views' screens, or with one screen shows the presenter
  // view instead of the slides.
  bool tabbed{false};

  std::shared_ptr<const std::string> notes_pdf;
  // Whether the user or the settings chose typeset notes. They show whenever
  // built; a failed build falls back to the text.
  bool wanted_typeset{false};
  std::map<std::tuple<const std::string*, int, int>, QImage> cache;
  std::deque<std::tuple<const std::string*, int, int>> cache_order;

  QElapsedTimer clock;
  std::chrono::milliseconds paused_total{0};
  std::optional<std::chrono::steady_clock::time_point> paused_at;

  // Top-level windows, not the main window's children, so they go with the
  // talk.
  std::unique_ptr<TalkWindow> audience;
  PageView* audience_view{nullptr};
  QTimer* cursor_timer{nullptr};

  std::unique_ptr<TalkWindow> presenter;
  PageView* current_view{nullptr};
  PageView* next_view{nullptr};
  PageView* notes_view{nullptr};
  QTextBrowser* notes_text{nullptr};
  QLabel* where{nullptr};
  QLabel* frame_label{nullptr};
  QLabel* notice{nullptr};
  QLabel* elapsed{nullptr};
  QLabel* time_of_day{nullptr};
  QPushButton* pause{nullptr};
  QPushButton* notes_as_text{nullptr};
  QPushButton* notes_typeset{nullptr};
  QLabel* notes_status{nullptr};
  QTimer* tick{nullptr};

  void build_audience();
  void build_presenter();
  QPushButton* presenter_button(const char* name, const QString& text);
  void build_presenter_top(QVBoxLayout* outer);
  void connect_timer(QPushButton* reset);
  void build_presenter_side(QHBoxLayout* body, const QColor& ground);
  QHBoxLayout* build_notes_row();
  /// The notes as text or typeset, as the user clicked.
  void choose_notes(bool typeset);
  void place();
  void show_page();
  void draw(PageView* view, int slot, int at, const std::shared_ptr<const std::string>& pdf);
  void keep(const std::shared_ptr<const std::string>& pdf, int at, int width, const QImage& image);
  void update_labels();
  bool key(QKeyEvent* e);
  /// Handles typing a page number; false when `e` is not part of one.
  bool page_number_key(QKeyEvent* e);
  /// The slides covered in black or white (key `k`), or shown again.
  void toggle_cover(int k);
  void go(int to);
  void end();
  void say(std::string_view text);
  [[nodiscard]] std::chrono::seconds running() const;
};

void Presenting::Impl::build_audience()
{
  audience = std::make_unique<TalkWindow>();
  audience->setObjectName("presentAudience");
  audience->setWindowTitle(tr("Slides"));
  audience->setWindowFlag(Qt::FramelessWindowHint);
  audience->setMouseTracking(true);
  auto* layout = new QVBoxLayout{audience.get()};
  layout->setContentsMargins(0, 0, 0, 0);
  audience_view = new PageView{Qt::black, audience.get()};
  audience_view->setObjectName("presentSlide");
  audience_view->setMouseTracking(true);
  audience_view->setAttribute(Qt::WA_TransparentForMouseEvents);
  layout->addWidget(audience_view);
  audience_view->on_resize = [this] { show_page(); };
  // The pointer hides when it has not moved for two seconds.
  cursor_timer = new QTimer{audience.get()};
  cursor_timer->setSingleShot(true);
  cursor_timer->setInterval(2000);
  QObject::connect(cursor_timer, &QTimer::timeout, audience.get(), [this] { audience->setCursor(Qt::BlankCursor); });
  audience->on_move = [this] {
    audience->unsetCursor();
    cursor_timer->start();
  };
  audience->on_key = [this](QKeyEvent* e) { return key(e); };
  audience->on_click = [this](QMouseEvent* e) {
    if (e->button() == Qt::LeftButton)
      go(talk.next(page));
    if (e->button() == Qt::RightButton)
      go(talk.previous(page));
  };
  audience->on_close = [this] { end(); };
}

void Presenting::Impl::build_presenter()
{
  presenter = std::make_unique<TalkWindow>();
  presenter->setObjectName("presentPresenter");
  //: The presenter view's window title (the speaker's view, beside the slides).
  presenter->setWindowTitle(tr("Presenter"));
  auto* outer = new QVBoxLayout{presenter.get()};
  outer->setContentsMargins(16, 12, 16, 16);
  outer->setSpacing(10);

  build_presenter_top(outer);

  notice = new QLabel{presenter.get()};
  notice->setObjectName("presentNotice");
  notice->setWordWrap(true);
  notice->hide();
  outer->addWidget(notice);

  // The slide shown, large; beside it the next one and the notes.
  auto* body = new QHBoxLayout;
  body->setSpacing(16);
  // On the window's own ground, each slide outlined.
  const QColor ground = presenter->palette().color(QPalette::Window);
  current_view = new PageView{ground, presenter.get()};
  current_view->setObjectName("presentCurrent");
  current_view->outlined = true;
  body->addWidget(current_view, 3);
  build_presenter_side(body, ground);
  outer->addLayout(body, 1);

  current_view->on_resize = [this] { show_page(); };
  next_view->on_resize = [this] { show_page(); };
  notes_view->on_resize = [this] { show_page(); };

  // Clicks only, because a fallback to text after the typeset notes fail
  // checks Text without being the user's choice.
  QObject::connect(notes_as_text, &QPushButton::clicked, presenter.get(), [this] { choose_notes(false); });
  QObject::connect(notes_typeset, &QPushButton::clicked, presenter.get(), [this] { choose_notes(true); });

  presenter->on_key = [this](QKeyEvent* e) { return key(e); };
  presenter->on_close = [this] { end(); };
  tick = new QTimer{presenter.get()};
  tick->setInterval(500);
  QObject::connect(tick, &QTimer::timeout, presenter.get(), [this] { update_labels(); });
}

QPushButton* Presenting::Impl::presenter_button(const char* name, const QString& text)
{
  auto* b = new QPushButton{text, presenter.get()};
  b->setObjectName(name);
  b->setFocusPolicy(Qt::NoFocus); // the keys stay the talk's
  return b;
}

void Presenting::Impl::build_presenter_top(QVBoxLayout* outer)
{
  // Top: where we are, the clock, the timer and what it can do.
  auto* top = new QHBoxLayout;
  where = new QLabel{presenter.get()};
  where->setObjectName("presentWhere");
  QFont big = where->font();
  big.setPointSizeF(big.pointSizeF() * 1.6);
  big.setBold(true);
  where->setFont(big);
  frame_label = new QLabel{presenter.get()};
  frame_label->setObjectName("presentFrame");
  QFont medium = frame_label->font();
  medium.setPointSizeF(medium.pointSizeF() * 1.25);
  frame_label->setFont(medium);
  // A long title takes a second line on a narrow screen, not a cut end.
  frame_label->setWordWrap(true);
  time_of_day = new QLabel{presenter.get()};
  time_of_day->setObjectName("presentClock");
  time_of_day->setFont(medium);
  elapsed = new QLabel{presenter.get()};
  elapsed->setObjectName("presentElapsed");
  elapsed->setFont(big);
  //: Presenter view's button: pause the talk's timer.
  pause = presenter_button("presentPause", tr("Pause"));
  //: Presenter view's button: the talk's timer back to 0:00.
  auto* reset = presenter_button("presentReset", tr("Reset"));
  //: Presenter view's button: present the latest build.
  auto* refresh = presenter_button("presentRefresh", tr("Refresh"));
  refresh->setToolTip(tr("Present the latest build, keeping your place"));
  //: Presenter view's button: end the talk.
  auto* finish = presenter_button("presentEnd", tr("End"));
  top->addWidget(where);
  top->addSpacing(16);
  top->addWidget(frame_label, 1);
  top->addWidget(time_of_day);
  top->addSpacing(16);
  top->addWidget(elapsed);
  top->addWidget(pause);
  top->addWidget(reset);
  top->addSpacing(16);
  top->addWidget(refresh);
  top->addWidget(finish);
  outer->addLayout(top);
  connect_timer(reset);
  QObject::connect(refresh, &QPushButton::clicked, presenter.get(), [this] { hooks.refresh(); });
  QObject::connect(finish, &QPushButton::clicked, presenter.get(), [this] { end(); });
}

void Presenting::Impl::connect_timer(QPushButton* reset)
{
  QObject::connect(pause, &QPushButton::clicked, presenter.get(), [this] {
    if (paused_at)
    {
      paused_total +=
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - *paused_at);
      paused_at.reset();
    }
    else
    {
      paused_at = std::chrono::steady_clock::now();
    }
    update_labels();
  });
  QObject::connect(reset, &QPushButton::clicked, presenter.get(), [this] {
    clock.restart();
    paused_total = {};
    if (paused_at)
      paused_at = std::chrono::steady_clock::now();
    update_labels();
  });
}

void Presenting::Impl::build_presenter_side(QHBoxLayout* body, const QColor& ground)
{
  auto* side = new QVBoxLayout;
  side->setSpacing(6);
  //: The presenter view's heading over the next slide's picture.
  auto* next_label = new QLabel{tr("Next"), presenter.get()};
  side->addWidget(next_label);
  next_view = new PageView{ground, presenter.get()};
  next_view->setObjectName("presentNext");
  next_view->outlined = true;
  side->addWidget(next_view, 2);
  side->addLayout(build_notes_row());
  notes_text = new QTextBrowser{presenter.get()};
  notes_text->setObjectName("presentNotes");
  notes_text->setFocusPolicy(Qt::NoFocus);
  QFont reading = notes_text->font();
  reading.setPointSizeF(reading.pointSizeF() * 1.4);
  notes_text->setFont(reading);
  // The column's width comes from the stretch alone, the same with the
  // text or the typeset notes, not from the text box's wish.
  notes_text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
  side->addWidget(notes_text, 3);
  notes_view = new PageView{ground, presenter.get()};
  notes_view->setObjectName("presentNotesTypesetView");
  notes_view->right_half = true;
  notes_view->outlined = true;
  notes_view->hide();
  side->addWidget(notes_view, 3);
  body->addLayout(side, 2);
}

QHBoxLayout* Presenting::Impl::build_notes_row()
{
  auto* notes_row = new QHBoxLayout;
  notes_row->addWidget(new QLabel{tr("Notes"), presenter.get()});
  notes_status = new QLabel{presenter.get()};
  notes_status->setObjectName("presentNotesStatus");
  notes_status->setEnabled(false); // the quieter color
  notes_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  notes_row->addWidget(notes_status, 1);
  //: Presenter view's switch: the notes as plain text.
  notes_as_text = presenter_button("presentNotesText", tr("Text"));
  //: Presenter view's switch: the notes as Beamer typesets them (a picture
  //: of the notes page), as against their plain text.
  notes_typeset = presenter_button("presentNotesTypeset", tr("Typeset"));
  notes_as_text->setCheckable(true);
  notes_typeset->setCheckable(true);
  notes_as_text->setChecked(true);
  // Until the typeset notes are built (set_typeset_notes).
  notes_typeset->setEnabled(false);
  notes_typeset->setToolTip(tr("Beamer's typeset notes, once they are built"));
  auto* notes_choice = new QButtonGroup{presenter.get()};
  notes_choice->setExclusive(true);
  notes_choice->addButton(notes_as_text);
  notes_choice->addButton(notes_typeset);
  notes_row->addWidget(notes_as_text);
  notes_row->addWidget(notes_typeset);
  return notes_row;
}

void Presenting::Impl::choose_notes(bool typeset)
{
  wanted_typeset = typeset;
  hooks.typeset_notes(typeset);
  show_page();
}

/// Puts the slides on another screen than the window's, preferring the one
/// named, and the presenter view on the window's. With one screen, shows the
/// slides, or the presenter view after Tab.
void Presenting::Impl::place()
{
  QScreen* home = owner->screen();
  QScreen* other = nullptr;
  for (const auto those = QGuiApplication::screens(); QScreen* s : those)
  {
    if (s == home)
      continue;
    if (!screen_name.empty() && s->name() == qstr(screen_name))
    {
      other = s;
      break;
    }
    if (other == nullptr)
      other = s;
  }
  auto put = [](QWidget* w, QScreen* s) {
    if (w->isFullScreen() && w->screen() == s)
      return;
    w->hide();
    w->setScreen(s);
    w->setGeometry(s->geometry());
    w->showFullScreen();
  };
  if (other != nullptr)
  {
    put(audience.get(), tabbed ? home : other);
    put(presenter.get(), tabbed ? other : home);
    presenter->setProperty("oneScreen", false);
  }
  else
  {
    presenter->setProperty("oneScreen", true);
    QWidget* shown = tabbed ? presenter.get() : audience.get();
    QWidget* hidden = tabbed ? audience.get() : presenter.get();
    hidden->hide();
    put(shown, home);
  }
  QWidget* front = other != nullptr || tabbed ? presenter.get() : audience.get();
  front->raise();
  front->activateWindow();
  front->setFocus();
  show_page();
}

/// The picture of `at` for `view`: from those kept if there, else asked for.
void Presenting::Impl::draw(PageView* view, int slot, int at, const std::shared_ptr<const std::string>& pdf)
{
  if (view == nullptr || !view->isVisible() || !pdf || at < 1 || at > talk.pages)
  {
    if (view != nullptr && (at < 1 || at > talk.pages))
      view->clear();
    return;
  }
  const int width = view->wanted_width(aspect);
  if (const auto it = cache.find({pdf.get(), at, width}); it != cache.end())
  {
    view->set_image(it->second, at);
    return;
  }
  hooks.render(slot, pdf, at, width);
}

void Presenting::Impl::keep(const std::shared_ptr<const std::string>& pdf, int at, int width, const QImage& image)
{
  const std::tuple key{pdf.get(), at, width};
  if (!cache.contains(key))
    cache_order.push_back(key);
  cache[key] = image;
  while (cache_order.size() > cache_size)
  {
    cache.erase(cache_order.front());
    cache_order.pop_front();
  }
}

void Presenting::Impl::show_page()
{
  if (ended)
    return;
  draw(audience_view, audience_slot, page, talk.pdf);
  draw(current_view, current_slot, page, talk.pdf);
  draw(next_view, next_slot, page + 1, talk.pdf);
  // The pages either side, ready for the next turn.
  if (audience_view != nullptr && audience_view->isVisible())
  {
    const int width = audience_view->wanted_width(aspect);
    for (const auto& [slot, at] : {std::pair{ahead_slot, page + 1}, std::pair{behind_slot, page - 1}})
      if (at >= 1 && at <= talk.pages && !cache.contains({talk.pdf.get(), at, width}))
        hooks.render(slot, talk.pdf, at, width);
  }
  const bool typeset = notes_typeset != nullptr && notes_typeset->isChecked() && notes_pdf;
  if (notes_text != nullptr)
  {
    notes_text->setVisible(!typeset);
    notes_view->setVisible(typeset);
    const std::string_view notes = talk.notes_of(page);
    notes_text->setPlainText(notes.empty() ? QString{} : qstr(notes));
    notes_text->setPlaceholderText(tr("No notes for this frame."));
    if (typeset)
      draw(notes_view, notes_slot, page, notes_pdf);
  }
  update_labels();
}

void Presenting::Impl::update_labels()
{
  if (presenter == nullptr)
    return;
  if (!typed.isEmpty())
  {
    where->setText(tr("Go to %1…").arg(typed));
  }
  else
  {
    where->setText(QString{"%1 / %2"}.arg(page).arg(talk.pages));
  }
  QString frame;
  if (const session::TalkFrame* f = talk.frame_at(page))
  {
    const auto [step, steps] = talk.step_of(page);
    const QString title = f->title.empty() ? tr("Untitled") : qstr(f->title);
    if (steps > 1)
      frame = f->number == 0 ? tr("%1 · step %2 of %3").arg(title, QString::number(step), QString::number(steps))
                             : tr("Frame %1 · %2 · step %3 of %4")
                                 .arg(QString::number(f->number), title, QString::number(step), QString::number(steps));
    else
      frame = f->number == 0 ? title : tr("Frame %1 · %2").arg(f->number).arg(title);
  }
  frame_label->setText(frame);
  time_of_day->setText(QTime::currentTime().toString("HH:mm"));
  elapsed->setText(clock_text(running()));
  pause->setText(paused_at ? tr("Resume") : tr("Pause"));
  presenter->setProperty("elapsedSeconds", static_cast<int>(running().count()));
  if (audience_view != nullptr)
    audience->setProperty("page", page);
  presenter->setProperty("page", page);
}

std::chrono::seconds Presenting::Impl::running() const
{
  auto ms = std::chrono::milliseconds{clock.elapsed()} - paused_total;
  if (paused_at)
    ms -= std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - *paused_at);
  return std::chrono::duration_cast<std::chrono::seconds>(std::max(ms, std::chrono::milliseconds{0}));
}

void Presenting::Impl::go(int to)
{
  // A covered screen is uncovered first; the page stays.
  if (cover.isValid())
  {
    cover = QColor{}; // not `{}`: that is Qt::color0, white
    audience_view->set_cover(cover);
    say({});
    return;
  }
  page = talk.clamp(to);
  show_page();
}

bool Presenting::Impl::key(QKeyEvent* e)
{
  const int k = e->key();
  if (page_number_key(e))
    return true;
  switch (k)
  {
    case Qt::Key_Right:
    case Qt::Key_Down:
    case Qt::Key_PageDown:
    case Qt::Key_Space:
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_N:
      go(talk.next(page));
      return true;
    case Qt::Key_Left:
    case Qt::Key_Up:
    case Qt::Key_PageUp:
    case Qt::Key_Backspace:
    case Qt::Key_P:
      go(talk.previous(page));
      return true;
    case Qt::Key_Home:
      go(1);
      return true;
    case Qt::Key_End:
      go(talk.pages);
      return true;
    case Qt::Key_B:
    case Qt::Key_Period:
    case Qt::Key_W:
    case Qt::Key_Comma:
      toggle_cover(k);
      return true;
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
      tabbed = !tabbed;
      place();
      return true;
    case Qt::Key_Escape:
      end();
      return true;
    default:
      return false;
  }
}

bool Presenting::Impl::page_number_key(QKeyEvent* e)
{
  const int k = e->key();
  if (k >= Qt::Key_0 && k <= Qt::Key_9 && e->modifiers() == Qt::NoModifier)
  {
    typed += QChar{static_cast<char16_t>(u'0' + (k - Qt::Key_0))};
    update_labels();
    return true;
  }
  if (typed.isEmpty())
    return false;
  if (k == Qt::Key_Return || k == Qt::Key_Enter)
  {
    const int to = typed.toInt();
    typed.clear();
    go(to);
    return true;
  }
  if (k == Qt::Key_Escape)
  {
    typed.clear();
    update_labels();
    return true;
  }
  if (k == Qt::Key_Backspace)
  {
    typed.chop(1);
    update_labels();
    return true;
  }
  return false;
}

void Presenting::Impl::toggle_cover(int k)
{
  const QColor want = (k == Qt::Key_B || k == Qt::Key_Period) ? QColor{Qt::black} : QColor{Qt::white};
  cover = cover == want ? QColor{} : want;
  audience_view->set_cover(cover);
  if (cover.isValid())
    say((cover == Qt::black ? tr("The slides are black: B or . again shows them.")
                            : tr("The slides are white: W or , again shows them."))
          .toStdString());
  else
    say({});
}

void Presenting::Impl::end()
{
  if (ended)
    return;
  ended = true;
  tick->stop();
  audience->hide();
  presenter->hide();
  hooks.ended(page);
}

Presenting::Presenting(QWidget* owner, session::Talk talk, PresentOptions options, PresentHooks hooks)
  : d_{std::make_unique<Impl>()}
{
  d_->owner = owner;
  d_->talk = std::move(talk);
  d_->hooks = std::move(hooks);
  d_->page = d_->talk.clamp(options.page);
  d_->aspect = options.aspect > 0 ? options.aspect : 4.0 / 3.0;
  d_->screen_name = options.screen;
  d_->wanted_typeset = options.typeset_notes;
  d_->build_audience();
  d_->build_presenter();
  say(options.notice);
  d_->clock.start();
  d_->tick->start();
  // Screens plugged in or out while presenting: placed again.
  QObject::connect(qGuiApp, &QGuiApplication::screenAdded, d_->presenter.get(), [this] { d_->place(); });
  QObject::connect(qGuiApp, &QGuiApplication::screenRemoved, d_->presenter.get(),
                   [this] { QTimer::singleShot(0, d_->presenter.get(), [this] { d_->place(); }); });
  d_->place();
}

Presenting::~Presenting()
{
  // Windows first, because their callbacks use the talk as they close.
  d_->audience.reset();
  d_->presenter.reset();
}

void Presenting::rendered(int slot, const std::shared_ptr<const std::string>& pdf, int page, const QImage& image)
{
  if (image.isNull() || d_->ended)
    return;
  if (pdf != d_->talk.pdf && pdf != d_->notes_pdf)
    return;
  d_->keep(pdf, page, image.width(), image);
  if (slot == audience_slot && pdf == d_->talk.pdf)
    d_->aspect = static_cast<double>(image.width()) / image.height();
  // Each view takes the picture if it still shows that page at that width.
  auto offer = [&](PageView* view, int at, const std::shared_ptr<const std::string>& of) {
    if (view == nullptr || !view->isVisible() || of != pdf || at != page)
      return;
    if (view->wanted_width(d_->aspect) == image.width())
      view->set_image(image, at);
  };
  offer(d_->audience_view, d_->page, d_->talk.pdf);
  offer(d_->current_view, d_->page, d_->talk.pdf);
  offer(d_->next_view, d_->page + 1, d_->talk.pdf);
  offer(d_->notes_view, d_->page, d_->notes_pdf);
  // A first picture can change the shape the views ask for.
  if (slot == audience_slot || slot == current_slot)
    d_->show_page();
}

void Presenting::refresh(session::Talk talk, std::string notice)
{
  const int at = session::refreshed(d_->talk, d_->page, talk);
  d_->talk = std::move(talk);
  d_->page = at;
  say(notice);
  // The typeset notes belong to the old build, so show text until new ones come.
  set_typeset_notes(nullptr);
}

void Presenting::set_typeset_notes(std::shared_ptr<const std::string> pdf)
{
  d_->notes_pdf = std::move(pdf);
  // The cache keys PDFs by address, which a new PDF may reuse.
  d_->cache.clear();
  d_->cache_order.clear();
  d_->notes_typeset->setEnabled(d_->notes_pdf != nullptr);
  if (d_->notes_pdf && d_->wanted_typeset)
    d_->notes_typeset->setChecked(true);
  else
    d_->notes_as_text->setChecked(true);
  d_->show_page();
}

void Presenting::notes_status(std::string_view status, std::string_view detail)
{
  d_->notes_status->setText(qstr(status));
  d_->notes_status->setToolTip(qstr(detail));
}

void Presenting::Impl::say(std::string_view text)
{
  notice->setText(qstr(text));
  notice->setVisible(!text.empty());
}

void Presenting::say(std::string_view notice) { d_->say(notice); }

const session::Talk& Presenting::talk() const { return d_->talk; }

} // namespace deck::app
