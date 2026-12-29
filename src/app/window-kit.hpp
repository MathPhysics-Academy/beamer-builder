// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// What the window's parts share: helpers and small widget classes.
//
// Include after window-qt.hpp, `import std;` and the deck modules: this
// header includes nothing, so that no standard or Qt header follows the
// std module, which GCC rejects. present.hpp does the same.
#pragma once

namespace deck::app::kit
{

namespace fs = std::filesystem;

/// Paints a notice bar in `tint`'s hue, pale in light mode and deep in dark
/// mode, so the palette's text stays readable. It goes through the palette
/// because a style sheet would draw the bar's buttons in a non-native style.
inline void tint_bar(QWidget* bar, const QColor& tint)
{
  const QWidget* around = bar->parentWidget();
  const QPalette window = around != nullptr ? around->palette() : QApplication::palette();
  const bool dark = window.color(QPalette::Window).lightness() < 128;
  const QColor ground = dark ? QColor::fromHsl(tint.hslHue(), 110, 58) : tint;
  QPalette p = bar->palette();
  p.setColor(QPalette::Window, ground);
  bar->setPalette(p);
  bar->setAutoFillBackground(true);
  bar->setProperty("ground", ground.name());
}

/// Brings `open`, a window already open, to the front; false when null.
inline bool raise_open(QWidget* open)
{
  if (open == nullptr)
    return false;
  open->raise();
  open->activateWindow();
  return true;
}

/// A notice bar's widget, its row and its label.
struct BarParts
{
  QWidget* bar{nullptr};
  QHBoxLayout* row{nullptr};
  QLabel* label{nullptr};
};

/// A notice bar whose word-wrapped label takes the spare width. The caller
/// adds its buttons after the label, then hides the bar.
inline BarParts notice_bar(QWidget* parent, const char* name, const char* label_name)
{
  auto* bar = new QWidget{parent};
  bar->setObjectName(name);
  auto* row = new QHBoxLayout{bar};
  row->setContentsMargins(4, 2, 4, 2);
  auto* label = new QLabel{bar};
  if (label_name != nullptr)
    label->setObjectName(label_name);
  label->setWordWrap(true);
  row->addWidget(label, 1);
  return {bar, row, label};
}

/// Whether this is Windows, where ctex picks other fonts.
#if defined(_WIN32)
inline constexpr bool on_windows = true;
#else
inline constexpr bool on_windows = false;
#endif

// Item data: the page a tree or list item shows, and its frame.
inline constexpr int page_role = Qt::UserRole;
inline constexpr int frame_role = Qt::UserRole + 1;
inline constexpr int file_role = Qt::UserRole + 2;
inline constexpr int line_role = Qt::UserRole + 3;
// Whether a Problems row is an error (bool), which the theme colors.
inline constexpr int error_role = Qt::UserRole + 7;
// The key of a .bib entry's row in Files (QString).
inline constexpr int bib_key_role = Qt::UserRole + 8;
// A section's row in Frames holds its 1-based number (qulonglong) and its
// title as written (QString), which renaming in place starts from.
inline constexpr int section_role = Qt::UserRole + 9;
inline constexpr int section_title_role = Qt::UserRole + 10;

// Renderer slots: the slide first, then thumbnails by page.
inline constexpr std::uint64_t slide_slot = 0;
// A talk's views (present.hpp), before the thumbnails.
inline constexpr std::uint64_t present_slot = 100;
inline constexpr std::uint64_t thumb_slot = 1000;
// The New Deck dialog's theme preview: its first page, and the second.
inline constexpr std::uint64_t preview_slot = 500;
// The theme grid's tiles, one slot per starter theme.
inline constexpr std::uint64_t tile_slot = 600;
// Import ▸ From a PDF's first pages, after the tiles, which take one slot
// per installed theme, about a hundred.
inline constexpr std::uint64_t import_slot = 900;
inline constexpr int import_pages_wanted = 12;
// File ▸ Export ▸ Slide Images, one slot per picture, well above the
// thumbnails, which take one slot per page from 1000.
inline constexpr std::uint64_t export_slot = 1000000000;
inline constexpr int export_image_width = 1920;
inline constexpr int tile_width = 240;
inline constexpr int thumb_width = 160;
// New Deck's large pictures of the chosen theme, two side by side.
inline constexpr int preview_width = 380;

inline QString qstr(std::string_view s) { return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size())); }

/// The rectangle around all of `rects`; null when there are none.
inline QRectF bounds(std::span<const QRectF> rects)
{
  QRectF all;
  for (const QRectF& r : rects)
    all = all.united(r);
  return all;
}

/// The platform's style with its uneven text insets evened out once, for
/// every widget. On macOS a line edit's text starts at its left edge while
/// a pop-up's sits well in; lint_layout in tests/app_tests.cpp checks this.
class DeckStyle : public QProxyStyle
{
public:
  DeckStyle()
  {
    // How far in a line edit's text must move to line up with a pop-up's.
    // Fusion starts them at 3 and 5 points, macOS at 0.5 and 9.5, and
    // Windows 11 at 5 and 7 or 8.
    const QString name = baseStyle()->name().toLower();
    if (name == "fusion")
      line_edit_inset_ = 2;
    if (name == "macos")
      line_edit_inset_ = 9;
    // macOS centers the font's whole line, descent included, so letters sit
    // low; one point up centers them.
    if (name == "macos")
      line_edit_lift_ = 1;
    if (name == "windows11")
      line_edit_inset_ = 2;
    native_popup_ = name == "macos";
  }
  // On macOS a pop-up uses the system's menu, which puts the check mark where
  // other Mac apps do; Qt's own list puts it off the text's line.
  int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                QStyleHintReturn* returned) const override
  {
    if (hint == SH_ComboBox_UseNativePopup && native_popup_)
      return 1;
    return QProxyStyle::styleHint(hint, option, widget, returned);
  }
  QRect subControlRect(ComplexControl control, const QStyleOptionComplex* option, SubControl sub,
                       const QWidget* widget) const override
  {
    QRect r = QProxyStyle::subControlRect(control, option, sub, widget);
    // The larger group title gets a label rectangle that fits it, and the
    // frame and contents move down to make room.
    if (control == CC_GroupBox && titled(option))
    {
      const int extra = title_extra(option, widget);
      if (sub == SC_GroupBoxLabel)
      {
        r.setHeight(r.height() + extra);
        const auto* box = qstyleoption_cast<const QStyleOptionGroupBox*>(option);
        r.setWidth(std::max(r.width(), QFontMetrics{title_font()}.horizontalAdvance(box->text) + 4));
      }
      else if (sub == SC_GroupBoxFrame || sub == SC_GroupBoxContents)
      {
        r.setTop(r.top() + extra);
      }
    }
    return r;
  }
  // Group titles in bold at the text's size, since macOS's 11-point titles are
  // hard to read. A font set on the box would pass to everything inside it.
  void drawComplexControl(ComplexControl control, const QStyleOptionComplex* option, QPainter* p,
                          const QWidget* widget) const override
  {
    if (control != CC_GroupBox || !titled(option))
    {
      QProxyStyle::drawComplexControl(control, option, p, widget);
      return;
    }
    // macOS draws its small title even when the label is not asked for, so
    // it is drawn transparent.
    QStyleOptionGroupBox box = *qstyleoption_cast<const QStyleOptionGroupBox*>(option);
    box.subControls &= ~SC_GroupBoxLabel;
    for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
      box.palette.setColor(group, QPalette::WindowText, Qt::transparent);
    QProxyStyle::drawComplexControl(control, &box, p, widget);
    const QRect label = subControlRect(CC_GroupBox, option, SC_GroupBoxLabel, widget);
    p->save();
    p->setFont(title_font());
    drawItemText(p, label, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextHideMnemonic, option->palette,
                 (option->state & State_Enabled) != 0, box.text, QPalette::WindowText);
    p->restore();
  }
  void polish(QWidget* w) override
  {
    QProxyStyle::polish(w);
    // A line edit's label is lifted with its text to stay on the same line.
    if (auto* label = qobject_cast<QLabel*>(w); label != nullptr)
    {
      auto* buddy = qobject_cast<QLineEdit*>(label->buddy());
      if (buddy != nullptr && buddy->hasFrame() && line_edit_lift_ != 0)
        label->setContentsMargins(0, 0, 0, 2 * line_edit_lift_);
      return;
    }
    auto* edit = qobject_cast<QLineEdit*>(w);
    if (edit == nullptr || !edit->hasFrame())
      return;
    // A spin box's or an editable pop-up's own field is placed by its owner.
    if (qobject_cast<QAbstractSpinBox*>(edit->parentWidget()) != nullptr ||
        qobject_cast<QComboBox*>(edit->parentWidget()) != nullptr)
      return;
    if (line_edit_inset_ != 0 || line_edit_lift_ != 0)
      edit->setTextMargins(line_edit_inset_, -line_edit_lift_, line_edit_inset_, line_edit_lift_);
  }

private:
  /// A titled group without a check box, which would sit in the title.
  static bool titled(const QStyleOptionComplex* option)
  {
    const auto* box = qstyleoption_cast<const QStyleOptionGroupBox*>(option);
    return box != nullptr && !box->text.isEmpty() && (box->subControls & SC_GroupBoxCheckBox) == 0;
  }
  static QFont title_font()
  {
    QFont f = QApplication::font();
    f.setBold(true);
    return f;
  }
  /// How much taller the title is than the base style made its place.
  int title_extra(const QStyleOptionComplex* option, const QWidget* widget) const
  {
    const QRect base = QProxyStyle::subControlRect(CC_GroupBox, option, SC_GroupBoxLabel, widget);
    return std::max(0, QFontMetrics{title_font()}.height() - base.height());
  }
  int line_edit_inset_{0};
  int line_edit_lift_{0};
  bool native_popup_{false};
};

inline fs::path to_path(const QString& s) { return fs::path{s.toStdU16String()}; }

inline QString from_path(const fs::path& p) { return QString::fromStdU16String(p.u16string()); }

/// `path` with the home folder as `~`, so a sentence holding it wraps less.
inline QString home_shortened(const QString& path)
{
  const QString home = QDir::homePath();
  if (path == home)
    return QStringLiteral("~");
  if (path.startsWith(home + '/'))
    return '~' + path.mid(home.size());
  return path;
}

/// A deck's menu name: its title, or else its file name, and its folder, so
/// that several decks' main.tex can be told apart.
inline QString deck_menu_name(const fs::path& root, const std::string& title)
{
  const QString folder = from_path(root.parent_path().filename());
  const QString first = title.empty() ? from_path(root.filename()) : qstr(title);
  return folder.isEmpty() ? first : QString{"%1 — %2"}.arg(first, folder);
}

inline QString deck_menu_name(const fs::path& root) { return deck_menu_name(root, session::deck_title(root)); }

/// Frame `n` of `frames` (1-based) with its outline entry; null if none.
inline const session::FrameItem* frame_item(const std::vector<session::FrameItem>& frames, std::size_t n)
{
  if (n < 1 || n > frames.size())
    return nullptr;
  require(frames[n - 1].number == n && frames[n - 1].entry != nullptr,
          "frame n is the nth frame, with its outline entry");
  return &frames[n - 1];
}

/// The frame page `p` (1-based) is a slide of; 0 when none.
inline std::size_t frame_of(const std::vector<session::FrameItem>& frames, int p)
{ return session::frame_of_page(frames, p).value_or(0); }

/// The app's templates: in the bundle, beside an installed program, or in
/// the source tree.
inline fs::path templates_folder()
{
  const QDir app{QCoreApplication::applicationDirPath()};
  for (const QString& candidate :
       {app.filePath("../Resources/templates"), app.filePath("../share/beamer-builder/templates")})
    if (QFileInfo::exists(candidate + "/kmbeamer"))
      return to_path(QDir::cleanPath(candidate));
#ifdef DECK_SOURCE_TEMPLATES
  return fs::path{DECK_SOURCE_TEMPLATES};
#else
  return {};
#endif
}

/// QPlainTextEdit counts UTF-16 units; the source counts bytes.
inline int utf16_length(std::string_view utf8) { return static_cast<int>(qstr(utf8).size()); }

inline QImage to_qimage(const pdf::Image& im, qreal ratio)
{
  QImage out(im.width, im.height, QImage::Format_ARGB32);
  const auto row = static_cast<std::size_t>(im.width);
  for (int y = 0; y < im.height; ++y)
    std::memcpy(out.scanLine(y), im.pixels.data() + static_cast<std::size_t>(y) * row, row * sizeof(std::uint32_t));
  out.setDevicePixelRatio(ratio);
  return out;
}

inline constexpr int hint_flags = Qt::AlignCenter | Qt::TextWordWrap;
/// The part of `r` a hint's words are drawn in; hint_rect looks there.
inline QRect hint_area(const QRect& r) { return r.adjusted(12, 12, -12, -12); }

/// The locale `use_language` last set, or the system's if it was given none.
inline QString& running_language()
{
  static QString language;
  return language;
}

/// Loads the app's words for `language`, a locale name, `pseudo`, or empty
/// for the system's; English, which supplies the plurals, when there are
/// none. Qt's own words follow the language even where the app has none.
/// Call before any widget is made; a later call replaces the language.
inline void use_language(const QString& language)
{
  // The translators live for the app's life and are reloaded for each
  // language, since a load drops what was loaded before.
  static QTranslator app_words;
  static QTranslator qt_words;
  static std::optional<QString> installed_for;
  running_language() = language.isEmpty() ? QLocale::system().name() : language;
  if (installed_for == language)
    return;
  installed_for = language;
  QCoreApplication::removeTranslator(&app_words);
  QCoreApplication::removeTranslator(&qt_words);
  bool loaded = false;
  if (language == "pseudo")
    loaded = app_words.load(":/i18n/beamer-builder_pseudo.qm");
  else
    loaded =
      app_words.load(language.isEmpty() ? QLocale::system() : QLocale{language}, "beamer-builder", "_", ":/i18n");
  // Whether the app has words of its own in the language asked for.
  const bool own = loaded;
  if (!loaded)
    loaded = app_words.load(":/i18n/beamer-builder_en.qm");
  // Built without translations, so everything stays in English.
  if (!loaded)
    return;
  QCoreApplication::installTranslator(&app_words);
  // Where the app has no translation yet, Qt's words still follow the
  // language and the app's stay in English.
  const QLocale qt_locale = own                  ? QLocale{app_words.language()}
                            : language.isEmpty() ? QLocale::system()
                                                 : QLocale{language};
  const bool qt_loaded =
    language == "pseudo" ? qt_words.load(":/i18n/qtbase_pseudo.qm") : qt_words.load(qt_locale, "qtbase", "_", ":/i18n");
  if (qt_loaded)
    QCoreApplication::installTranslator(&qt_words);
}

/// A library's label, marked with `QT_TRANSLATE_NOOP`, in the app's language.
inline QString library_words(const char* context, std::string_view label)
{
  const std::string text{label};
  return QCoreApplication::translate(context, text.c_str());
}

/// One of the libraries' message forms (context `Messages`), with a pattern
/// that reads its values back out of the English.
struct MessageForm
{
  QString source;
  QRegularExpression pattern;
  /// The length of its words without placeholders; longer forms go first.
  qsizetype words{0};
  /// The capture of `%n` in a plural message such as "%n item(s)". Qt picks
  /// the plural form from it; the `{}` values are the other captures.
  std::optional<int> count;
};

/// The libraries' message forms, one per line with `\n` and `\\` escaped.
/// Empty when the app is built without translations.
inline const std::vector<MessageForm>& message_forms()
{
  static const std::vector<MessageForm> forms = [] {
    std::vector<MessageForm> out;
    QFile file{":/i18n/messages.txt"};
    if (!file.open(QIODevice::ReadOnly))
      return out;
    static const QRegularExpression placeholder{"\\{[^{}]*\\}|%n"};
    for (const auto those = QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
         const QString& line : those)
    {
      QString source;
      for (qsizetype i = 0; i < line.size(); ++i)
      {
        if (line[i] == '\\' && i + 1 < line.size())
        {
          source += line[i + 1] == 'n' ? QChar{'\n'} : line[i + 1];
          ++i;
        }
        else
        {
          source += line[i];
        }
      }
      // Each `{…}` becomes a lazy capture. A count's "(s)" matches both the
      // singular and the plural English that deck::counted writes.
      auto words_of = [](const QString& part) { return QRegularExpression::escape(part).replace("\\(s\\)", "(?:s)?"); };
      QString pattern{"^"};
      qsizetype words = 0;
      qsizetype from = 0;
      int captures = 0;
      std::optional<int> count;
      for (auto it = placeholder.globalMatch(source); it.hasNext();)
      {
        const auto m = it.next();
        ++captures;
        if (m.captured() == u"%n")
          count = captures;
        pattern += words_of(source.mid(from, m.capturedStart() - from)) + "(.*?)";
        words += m.capturedStart() - from;
        from = m.capturedEnd();
      }
      pattern += words_of(source.mid(from)) + "$";
      words += source.size() - from;
      out.push_back(
        {source, QRegularExpression{pattern, QRegularExpression::DotMatchesEverythingOption}, words, count});
    }
    std::ranges::stable_sort(out, std::greater{}, &MessageForm::words);
    return out;
  }();
  return forms;
}

/// `english`, one of the libraries' messages, in the app's language. Its
/// form is translated and its values, translated in turn, go back in at
/// `{}` or `{0}`, `{1}`…. A "<file>: <message>" that no form makes keeps
/// its file; anything else is left as it is.
inline QString library_message(std::string_view english, int depth = 0)
{
  const QString text = qstr(english);
  if (depth > 4 || text.isEmpty())
    return text;
  for (const MessageForm& form : message_forms())
  {
    const auto m = form.pattern.match(text);
    if (!m.hasMatch())
      continue;
    const QByteArray key = form.source.toUtf8();
    // `%n` picks the plural form and Qt writes it in; the other values are
    // translated in turn.
    QStringList values;
    int count = -1;
    for (int i = 1; i <= m.lastCapturedIndex(); ++i)
    {
      if (form.count && i == *form.count)
      {
        bool number = false;
        count = m.captured(i).toInt(&number);
        if (!number)
          count = -1;
        continue;
      }
      values << library_message(m.captured(i).toStdString(), depth + 1);
    }
    const QString translated = QCoreApplication::translate("Messages", key.constData(), nullptr, count);
    QString out;
    int next = 0;
    for (qsizetype i = 0; i < translated.size(); ++i)
    {
      const qsizetype close = translated[i] == '{' ? translated.indexOf('}', i) : -1;
      if (close < 0)
      {
        out += translated[i];
        continue;
      }
      const QString inside = translated.mid(i + 1, close - i - 1);
      bool numbered = false;
      const int n = inside.section(':', 0, 0).toInt(&numbered);
      const int at = numbered ? n : next++;
      out += at >= 0 && at < values.size() ? values[at] : translated.mid(i, close - i + 1);
      i = close;
    }
    return out;
  }
  if (const qsizetype colon = text.indexOf(": "); colon > 0)
    return text.left(colon + 2) + library_message(text.mid(colon + 2).toStdString(), depth + 1);
  return text;
}

/// Words an edit writes into a deck (context `DeckText`), in the deck's
/// language rather than the app's. Empty when that language has no
/// translation, so the edit writes English. Window thread only.
inline std::string deck_words(std::string_view language, std::string_view english)
{
  require(QThread::currentThread() == QCoreApplication::instance()->thread(),
          "deck words are looked up on the window's thread only");
  static std::map<std::string, std::unique_ptr<QTranslator>, std::less<>> loaded;
  auto at = loaded.find(language);
  if (at == loaded.end())
  {
    auto t = std::make_unique<QTranslator>();
    if (!t->load(QLocale{qstr(language)}, "beamer-builder", "_", ":/i18n"))
      t.reset();
    at = loaded.emplace(std::string{language}, std::move(t)).first;
  }
  if (!at->second)
    return {};
  const std::string source{english};
  return at->second->translate("DeckText", source.c_str()).toStdString();
}

/// The languages the app or Qt has words for, as locale names, from the
/// translations built in; the test language left out.
inline QStringList built_in_languages()
{
  QStringList out;
  const QDir i18n{":/i18n"};
  for (const QString& prefix : {QString{"beamer-builder_"}, QString{"qtbase_"}})
  {
    for (const auto those = i18n.entryList({prefix + "*.qm"}, QDir::Files); const QString& file : those)
    {
      const QString name = file.mid(prefix.size(), file.size() - prefix.size() - 3);
      if (name != "pseudo" && !out.contains(name))
        out << name;
    }
  }
  return out;
}

/// A language as its speakers name it, capitalized, with its country when
/// it has one ("Português (Brasil)", "中文 (台灣)").
inline QString language_name(const QString& name)
{
  // A bare `es` is es_ES to QLocale, named "español de España"; our Spanish
  // is written for Spain and Latin America alike, and Qt has no name for
  // that (es, es_ES, es_419 and es_MX each name a region).
  if (name == u"es")
    return QStringLiteral("Español");
  const QLocale locale{name};
  QString shown = locale.nativeLanguageName();
  if (shown.isEmpty())
    return name;
  // Georgian is written without capitals: upper-cased, its first letter
  // turns Mtavruli ("Ქართული" for "ქართული").
  if (shown[0].script() != QChar::Script_Georgian)
    shown[0] = shown[0].toUpper();
  if (name.contains('_') && !locale.nativeTerritoryName().isEmpty())
    shown += " (" + locale.nativeTerritoryName() + ")";
  return shown;
}

/// How far each language is translated and reviewed, read once from the
/// build's `:/i18n/languages.txt`, whose lines are `<locale> <words>
/// <translated> <reviewed>`. Empty without translations.
inline const std::map<QString, LanguageProgress>& language_progress()
{
  static const std::map<QString, LanguageProgress> progress = [] {
    std::map<QString, LanguageProgress> out;
    QFile file{":/i18n/languages.txt"};
    if (!file.open(QIODevice::ReadOnly))
      return out;
    for (const auto those = QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
         const QString& line : those)
    {
      const QStringList f = line.split(' ', Qt::SkipEmptyParts);
      if (f.size() != 4)
        continue;
      out[f[0]] = LanguageProgress{f[1].toInt(), f[2].toInt(), f[3].toInt()};
    }
    return out;
  }();
  return progress;
}

/// The event that tells the window its inbox has results.
inline QEvent::Type inbox_event()
{
  static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
  return type;
}

/// The area of a pane's empty-state text, which a click must hit when the
/// text is clickable.
inline QRect hint_rect(const QRect& area, const QFontMetrics& metrics, const QString& hint)
{ return metrics.boundingRect(hint_area(area), hint_flags, hint).adjusted(-6, -6, 6, 6); }

/// The page, drawn to fit, and where a click lands on it.
class SlideView : public QWidget
{
public:
  explicit SlideView(QWidget* parent) : QWidget{parent}
  {
    setObjectName("slide");
    setMinimumSize(240, 135);
    setAttribute(Qt::WA_OpaquePaintEvent);
    // A click gives it the keyboard, for Escape.
    setFocusPolicy(Qt::ClickFocus);
  }

  /// A point of the page, in points from its top-left.
  std::function<void(double, double)> on_click;
  std::function<void()> on_resize;
  /// Escape selects what holds the selection.
  std::function<void()> on_escape;
  /// A double-click, after its first click, edits the selection.
  std::function<void()> on_double_click;
  /// A right-click on the slide, at a global point.
  std::function<void(QPoint)> on_context;
  /// The slide as drawn, at the size it is shown.
  [[nodiscard]] const QImage& image() const { return image_; }
  /// The selection dragged and let go at a point of the page (points).
  std::function<void(QPointF)> on_drop;
  /// The width handle dragged to `x` of the page (points).
  std::function<void(double)> on_width;

  /// The color round the slide, the theme's.
  void set_canvas(const QColor& c)
  {
    if (c == canvas_)
      return;
    canvas_ = c;
    setProperty("canvas", c.name());
    update();
  }

  /// Whether the selection is a block that can move among its siblings;
  /// nothing else shows a drop line. `across` draws the line upright, for
  /// siblings side by side in columns.
  void set_draggable(bool on, bool across)
  {
    draggable_ = on;
    across_ = across;
    setProperty("draggable", on);
  }
  /// A handle at the selection's bottom right corner, for its width.
  void set_handle(bool on)
  {
    if (on == handle_)
      return;
    handle_ = on;
    setProperty("handle", on);
    update();
  }

  /// Where a page rectangle, in points, is drawn in the widget.
  [[nodiscard]] QRectF to_widget(const QRectF& r) const
  {
    if (page_.width <= 0)
      return {};
    const double s = scale_for(page_);
    const QPointF o = origin(s);
    return {o.x() + r.left() * s, o.y() + r.top() * s, r.width() * s, r.height() * s};
  }
  /// Widget pixels per page point, so text drawn over the slide matches it.
  [[nodiscard]] double scale() const { return page_.width > 0 ? scale_for(page_) : 1.0; }

  void set_image(QImage image, pdf::Size page)
  {
    image_ = std::move(image);
    page_ = page;
    publish();
    update();
  }
  void clear()
  {
    image_ = {};
    highlights_.clear();
    page_outline_ = false;
    update();
  }
  /// The text shown while there is no page. When `clickable`, a click on it
  /// calls `on_empty_click`.
  void set_hint(const QString& hint, bool clickable = false)
  {
    clickable_ = clickable;
    setMouseTracking(clickable_);
    if (!clickable_)
      unsetCursor();
    if (hint == hint_)
      return;
    hint_ = hint;
    setProperty("hint", hint_);
    if (image_.isNull())
      update();
  }
  std::function<void()> on_empty_click;
  void set_highlights(std::vector<QRectF> areas)
  {
    highlights_ = std::move(areas);
    setProperty("highlights", static_cast<int>(highlights_.size()));
    update();
  }
  /// The whole page outlined: its frame is selected.
  void set_page_outline(bool on)
  {
    if (on == page_outline_)
      return;
    page_outline_ = on;
    setProperty("pageOutline", on);
    update();
  }

  /// A build's progress in a small pill at the top right: `text` over a bar
  /// at `value` of `maximum`. A maximum of 0 shows an indeterminate bar.
  void set_progress(const QString& text, int value, int maximum)
  {
    // The old area too, in case the text got shorter.
    update(progress_rect().toAlignedRect().adjusted(-2, -2, 2, 2));
    progress_text_ = text;
    progress_value_ = value;
    progress_maximum_ = maximum;
    setProperty("progressText", text);
    setProperty("progressValue", value);
    setProperty("progressMaximum", maximum);
    if (maximum == 0 && !busy_timer_.isActive())
    {
      busy_clock_.start();
      busy_timer_.start(33, this);
    }
    else if (maximum > 0)
    {
      busy_timer_.stop();
    }
    update(progress_rect().toAlignedRect().adjusted(-2, -2, 2, 2));
  }
  void clear_progress()
  {
    if (progress_text_.isEmpty())
      return;
    const QRect was = progress_rect().toAlignedRect().adjusted(-2, -2, 2, 2);
    progress_text_.clear();
    busy_timer_.stop();
    setProperty("progressText", QString{});
    update(was);
  }

  /// Device pixels wide to draw `page` at, to fill the widget.
  [[nodiscard]] int wanted_width(pdf::Size page) const
  {
    if (page.width <= 0 || page.height <= 0)
      return 0;
    return static_cast<int>(std::lround(page.width * scale_for(page) * devicePixelRatioF()));
  }

protected:
  void paintEvent(QPaintEvent*) override
  {
    QPainter p{this};
    p.fillRect(rect(), canvas_);
    if (image_.isNull() || page_.width <= 0)
    {
      p.setPen(canvas_.lightness() < 128 ? QColor{0xc8, 0xc8, 0xc8} : QColor{0x40, 0x40, 0x40});
      p.drawText(hint_area(rect()), hint_flags, hint_);
      paint_progress(p);
      return;
    }
    const double s = scale_for(page_);
    const QPointF o = origin(s);
    p.drawImage(QRectF{o, QSizeF{page_.width * s, page_.height * s}}, image_);
    p.setPen(QPen{QColor{0x1e, 0x6f, 0xe0}, 2});
    p.setBrush(QColor{0x1e, 0x6f, 0xe0, 40});
    for (const QRectF& r : highlights_)
      p.drawRect(to_widget(r));
    if (page_outline_)
    {
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen{QColor{0x1e, 0x6f, 0xe0}, 3});
      p.drawRect(QRectF{o, QSizeF{page_.width * s, page_.height * s}}.adjusted(1.5, 1.5, -1.5, -1.5));
    }
    const QRectF area = selection_area();
    if (handle_ && !area.isNull())
    {
      p.setPen(QPen{Qt::white, 1});
      p.setBrush(QColor{0x1e, 0x6f, 0xe0});
      p.drawRect(handle_rect(area));
    }
    // While dragging: the new width, or where the selection would go.
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen{QColor{0x1e, 0x6f, 0xe0}, 2, Qt::DashLine});
    if (mode_ == Mode::resize && !area.isNull())
    {
      const double w = std::max(4.0, live_.x() - area.left());
      p.drawRect(QRectF{area.left(), area.top(), w, area.height() * w / area.width()});
    }
    else if (mode_ == Mode::drag && !area.isNull())
    {
      if (across_)
        p.drawLine(QPointF{live_.x(), area.top()}, QPointF{live_.x(), area.bottom()});
      else
        p.drawLine(QPointF{area.left(), live_.y()}, QPointF{area.right(), live_.y()});
    }
    paint_progress(p);
  }
  void timerEvent(QTimerEvent* e) override
  {
    if (e->timerId() != busy_timer_.timerId())
    {
      QWidget::timerEvent(e);
      return;
    }
    update(progress_rect().toAlignedRect().adjusted(-2, -2, 2, 2));
  }
  void mouseDoubleClickEvent(QMouseEvent* e) override
  {
    if (e->button() != Qt::LeftButton || image_.isNull() || !on_double_click)
      return;
    // Select what is under the double-click first, since its first click
    // may not have arrived; synthesized ones may not.
    if (const auto at = page_point(e->position()); at && on_click)
      on_click(at->x(), at->y());
    on_double_click();
  }
  void keyPressEvent(QKeyEvent* e) override
  {
    if (e->key() == Qt::Key_Escape && on_escape)
    {
      on_escape();
      return;
    }
    QWidget::keyPressEvent(e);
  }
  /// A right-click or the menu key selects what is under it, unless it is
  /// already selected, then opens the menu.
  void contextMenuEvent(QContextMenuEvent* e) override
  {
    if (image_.isNull() || !on_context)
      return;
    if (const auto at = page_point(e->pos()); at && on_click && !selection_area().contains(e->pos()))
      on_click(at->x(), at->y());
    on_context(e->globalPos());
  }
  void mouseMoveEvent(QMouseEvent* e) override
  {
    const QPointF at = e->position();
    if ((e->buttons() & Qt::LeftButton) && mode_ != Mode::none)
    {
      // A press on the selection becomes a drag once it has moved a little.
      if (mode_ == Mode::pressed && draggable_ && (at - press_).manhattanLength() > 6)
        mode_ = Mode::drag;
      live_ = at;
      update();
      return;
    }
    if (on_hint(at.toPoint()))
      setCursor(Qt::PointingHandCursor);
    else if (handle_ && handle_rect(selection_area()).contains(at))
      setCursor(Qt::SizeHorCursor);
    else
      unsetCursor();
  }
  void mousePressEvent(QMouseEvent* e) override
  {
    if (on_hint(e->position().toPoint()))
    {
      if (e->button() == Qt::LeftButton && on_empty_click)
        on_empty_click();
      return;
    }
    if (!on_click || e->button() != Qt::LeftButton)
      return;
    press_ = e->position();
    live_ = press_;
    // Dragging the handle sets the selection's width.
    if (handle_ && handle_rect(selection_area()).contains(press_))
    {
      mode_ = Mode::resize;
      return;
    }
    // A press on a draggable selection keeps it, so a drag moves the column
    // that holds the words pressed. Released without a drag, it is a click.
    if (draggable_ && selection_area().contains(press_))
    {
      mode_ = Mode::pressed;
      click_on_release_ = true;
      return;
    }
    if (const auto at = page_point(e->position()))
      on_click(at->x(), at->y());
    // A press on the new selection may become a drag.
    mode_ = selection_area().contains(press_) ? Mode::pressed : Mode::none;
  }
  void mouseReleaseEvent(QMouseEvent* e) override
  {
    const Mode was = std::exchange(mode_, Mode::none);
    const bool click = std::exchange(click_on_release_, false);
    if (e->button() != Qt::LeftButton)
      return;
    update();
    if (was == Mode::pressed && click && on_click)
      if (const auto at = page_point(press_))
        on_click(at->x(), at->y());
    if (page_.width <= 0)
      return;
    const double s = scale_for(page_);
    const QPointF o = origin(s);
    if (was == Mode::resize && on_width)
      on_width((e->position().x() - o.x()) / s);
    if (was == Mode::drag && on_drop)
      on_drop((e->position() - o) / s);
  }
  /// The point of the page under `p`, in points; nothing off the page.
  [[nodiscard]] std::optional<QPointF> page_point(QPointF p) const
  {
    if (page_.width <= 0)
      return std::nullopt;
    const double s = scale_for(page_);
    const QPointF o = origin(s);
    const double x = (p.x() - o.x()) / s;
    const double y = (p.y() - o.y()) / s;
    if (x < 0 || y < 0 || x > page_.width || y > page_.height)
      return std::nullopt;
    return QPointF{x, y};
  }
  void resizeEvent(QResizeEvent*) override
  {
    publish();
    if (on_resize)
      on_resize();
  }

private:
  /// The progress pill's place at the top right, as wide as its text.
  [[nodiscard]] QRectF progress_rect() const
  {
    if (progress_text_.isEmpty())
      return {};
    const QFontMetricsF m{font()};
    constexpr double pad = 10;
    constexpr double margin = 10;
    const double w = std::max(120.0, m.horizontalAdvance(progress_text_) + 2 * pad);
    const double h = m.height() + 2 * 6 + 4;
    return {width() - margin - w, margin, w, h};
  }
  void paint_progress(QPainter& p) const
  {
    const QRectF r = progress_rect();
    if (r.isNull())
      return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor{0x20, 0x20, 0x20, 210});
    p.drawRoundedRect(r, 7, 7);
    p.setPen(QColor{0xf0, 0xf0, 0xf0});
    p.drawText(r.adjusted(10, 5, -10, -8), Qt::AlignLeft | Qt::AlignVCenter, progress_text_);
    // The bar, along the bottom inside the pill.
    const QRectF track{r.left() + 10, r.bottom() - 7, r.width() - 20, 3};
    p.setBrush(QColor{0xff, 0xff, 0xff, 50});
    p.drawRoundedRect(track, 1.5, 1.5);
    p.setBrush(QColor{0x4c, 0x9b, 0xff});
    if (progress_maximum_ > 0)
    {
      const double part = std::clamp(static_cast<double>(progress_value_) / progress_maximum_, 0.0, 1.0);
      if (part > 0)
        p.drawRoundedRect(QRectF{track.left(), track.top(), track.width() * part, track.height()}, 1.5, 1.5);
    }
    else
    {
      // Indeterminate: a third of the track sweeps back and forth, 1.5 s
      // each way.
      const double t = static_cast<double>(busy_clock_.isValid() ? busy_clock_.elapsed() % 3000 : 0) / 1500.0;
      const double at = t <= 1 ? t : 2 - t;
      const double w = track.width() / 3;
      p.drawRoundedRect(QRectF{track.left() + (track.width() - w) * at, track.top(), w, track.height()}, 1.5, 1.5);
    }
    p.restore();
  }
  [[nodiscard]] bool on_hint(QPoint at) const
  { return image_.isNull() && clickable_ && hint_rect(rect(), fontMetrics(), hint_).contains(at); }
  [[nodiscard]] double scale_for(pdf::Size page) const
  { return std::min(width() / page.width, height() / page.height); }
  [[nodiscard]] QPointF origin(double s) const
  { return {(width() - page_.width * s) / 2, (height() - page_.height * s) / 2}; }
  /// Publishes the page's scale and origin for tests.
  void publish()
  {
    if (page_.width <= 0)
      return;
    const double s = scale_for(page_);
    const QPointF o = origin(s);
    setProperty("pageScale", s);
    setProperty("pageOriginX", o.x());
    setProperty("pageOriginY", o.y());
  }

  /// The selection's outlined areas together, in widget pixels.
  [[nodiscard]] QRectF selection_area() const
  {
    QRectF all;
    for (const QRectF& r : highlights_)
    {
      const QRectF w = to_widget(r);
      all = all.united(w);
    }
    return all;
  }
  [[nodiscard]] static QRectF handle_rect(const QRectF& area) { return {area.right() - 5, area.bottom() - 5, 10, 10}; }

  enum class Mode : std::uint8_t
  {
    none,
    pressed,
    drag,
    resize
  };
  Mode mode_{Mode::none};
  QPointF press_;
  QPointF live_;
  bool handle_{false};
  bool draggable_{false};
  bool across_{false};
  /// A press kept the selection for a drag; a release without one clicks.
  bool click_on_release_{false};

  QImage image_;
  pdf::Size page_;
  std::vector<QRectF> highlights_;
  bool page_outline_{false};
  QString hint_;
  QColor canvas_{0x50, 0x50, 0x50};
  bool clickable_{false};
  // The build's progress pill, hidden while the text is empty.
  QString progress_text_;
  int progress_value_{0};
  int progress_maximum_{0};
  QBasicTimer busy_timer_;
  QElapsedTimer busy_clock_;
};

/// The editor over the slide for text edited in place. Return commits,
/// Shift+Return starts a new line, Escape cancels, and leaving it commits.
/// A QTextEdit because a plain-text layout ignores a block's line height.
/// It keeps only the styles `session::read_runs` reads, so pasted text
/// brings none of its own.
class InPlaceEdit : public QTextEdit
{
public:
  static constexpr int border = 2;

  explicit InPlaceEdit(QWidget* parent) : QTextEdit{parent}
  {
    setObjectName("inPlace");
    setAcceptRichText(false);
    setFrameShape(QFrame::NoFrame);
    set_ground(Qt::white, Qt::black);
    // The text one pixel in from the border, where the slide had it.
    document()->setDocumentMargin(1);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // As the text grows a line, so does the box.
    QObject::connect(document(), &QTextDocument::contentsChanged, this, [this] { fit(); });
    hide();
  }
  std::function<void()> on_commit;
  std::function<void()> on_cancel;

  /// Background and text colors: the slide's over its words, the source
  /// pane's over source.
  void set_ground(const QColor& background, const QColor& text)
  {
    setStyleSheet(QString{"QTextEdit#inPlace { background: %2; color: %3;"
                          " border: %1px solid #1e6fe0; padding: 0; }"}
                    .arg(border)
                    .arg(background.name(), text.name()));
    setProperty("ground", background.name());
    setProperty("ink", text.name());
  }
  /// The slide's distance between lines, in pixels; 0 for the font's own.
  void set_pitch(double pixels) { pitch_ = pixels; }
  /// Source such as math keeps its lines as written, in a box as wide as
  /// the longest; other text wraps at the slide's width.
  void set_as_source(bool on)
  {
    as_source_ = on;
    setLineWrapMode(on ? QTextEdit::NoWrap : QTextEdit::WidgetWidth);
    // A long command broken anywhere rather than run out of the box.
    setWordWrapMode(on ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::WordWrap);
  }
  /// The drawn page in the parent's pixels. Source wraps inside it rather
  /// than running over the surround; empty means the parent's whole width.
  void set_bounds(QRect r) { bounds_ = r; }
  /// For code: Return adds a line, Cmd+Return ends the edit, and style
  /// shortcuts are off.
  void set_code(bool on) { code_ = on; }
  /// Centers the lines or not, as the page does, without an undo step or a
  /// change.
  void set_centred(bool centred)
  {
    QTextCursor all{document()};
    all.select(QTextCursor::Document);
    QTextBlockFormat f;
    f.setAlignment(centred ? Qt::AlignHCenter : Qt::AlignLeft);
    all.mergeBlockFormat(f);
    document()->clearUndoRedoStacks();
    document()->setModified(false);
  }
  /// Opens over the text as drawn.
  void set_base(QRect r)
  {
    base_ = r;
    spaced_ = false;
    setGeometry(r);
  }
  /// The lines spaced as the slide's, and the box as tall as they are.
  void fit()
  {
    if (fitting_)
      return;
    fitting_ = true;
    // Source gets a margin; prose stays where the slide drew it.
    if (const qreal margin = as_source_ ? 6 : 1; document()->documentMargin() != margin)
      document()->setDocumentMargin(margin);
    space_lines();
    QRect r = base_;
    if (as_source_)
      widen_for_source(r);
    else
    {
      // A rich-text layout lays out everything, so its height is the lines'.
      document()->setTextWidth(viewport()->width());
    }
    const int want = static_cast<int>(std::ceil(document()->size().height())) + 2 * border + 2;
    if (want > r.height())
      r.setHeight(want);
    // Source shorter than the box is centered in it.
    const int above = as_source_ && want < r.height() ? (r.height() - want) / 2 : 0;
    setViewportMargins(0, above, 0, 0);
    if (parentWidget() != nullptr)
      r = r.intersected(parentWidget()->rect());
    if (r != geometry())
      setGeometry(r);
    fitting_ = false;
  }

  /// Moves the box so its first line's capitals start at `glyph_top`, in the
  /// parent's pixels, where the slide draws them. Where a font puts letters
  /// in a fixed-height line varies, so it is measured.
  void align_first_line(double glyph_top)
  {
    const QTextBlock first = document()->begin();
    if (!first.isValid() || first.layout() == nullptr || first.layout()->lineCount() == 0)
      return;
    const QTextLine line = first.layout()->lineAt(0);
    const double baseline = document()->documentLayout()->blockBoundingRect(first).top() + line.y() + line.ascent();
    const double cap = QFontMetricsF{font()}.capHeight();
    const double now = y() + border + baseline - cap;
    const int shift = static_cast<int>(std::lround(glyph_top - now));
    if (shift == 0)
      return;
    base_.translate(0, shift);
    QRect r = geometry().translated(0, shift);
    if (parentWidget() != nullptr)
      r = r.intersected(parentWidget()->rect());
    setGeometry(r);
  }

  /// The text to edit, with `session::styled_command`'s commands such as
  /// `\emph{…}` shown styled and the rest as TeX.
  void set_runs(std::span<const session::Run> runs)
  {
    clear();
    QTextCursor c{document()};
    for (const session::Run& r : runs)
      c.insertText(qstr(r.text), format_for(r.styles));
    setCurrentCharFormat(format_for({}));
    document()->clearUndoRedoStacks();
    document()->setModified(false);
  }
  /// The text as runs; a line break takes the styles its two sides share.
  [[nodiscard]] std::vector<session::Run> runs() const
  {
    std::vector<session::Run> out;
    auto add = [&out](std::string text, std::vector<session::Style> styles) {
      if (text.empty())
        return;
      if (!out.empty() && out.back().styles == styles)
        out.back().text += text;
      else
        out.push_back({std::move(text), std::move(styles)});
    };
    std::optional<std::vector<session::Style>> pending_break; // styles before it
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
    {
      if (b != document()->begin())
        pending_break = out.empty() ? std::vector<session::Style>{} : out.back().styles;
      for (auto it = b.begin(); !it.atEnd(); ++it)
      {
        const QTextFragment f = it.fragment();
        if (!f.isValid())
          continue;
        std::vector<session::Style> styles = styles_of(f.charFormat());
        if (pending_break)
        {
          add("\n", common(*pending_break, styles));
          pending_break.reset();
        }
        add(f.text().toStdString(), std::move(styles));
      }
      if (pending_break)
      { // an empty line
        add("\n", *pending_break);
        pending_break.reset();
      }
    }
    return out;
  }
  /// Toggles `command`, or the look-alike styles in `same`, on the
  /// selection: off if all of it has one, else on. With no selection it
  /// applies to what is typed next.
  void toggle_style(std::string_view command, std::span<const std::string_view> same)
  {
    auto matches = [&](const session::Style& s) {
      return s.command == command || std::ranges::contains(same, std::string_view{s.command});
    };
    auto has = [&](const std::vector<session::Style>& styles) { return std::ranges::any_of(styles, matches); };
    auto without = [&](std::vector<session::Style> styles) {
      std::erase_if(styles, matches);
      return styles;
    };
    QTextCursor c = textCursor();
    if (!c.hasSelection())
    {
      const std::vector<session::Style> now = styles_of(currentCharFormat());
      std::vector<session::Style> next = without(now);
      if (!has(now))
        next.push_back({std::string{command}, next_id_++});
      setCurrentCharFormat(format_for(next));
      return;
    }
    // The pieces selected, each with its styles.
    const int from = c.selectionStart();
    const int to = c.selectionEnd();
    std::vector<std::pair<std::pair<int, int>, std::vector<session::Style>>> pieces;
    for (QTextBlock b = document()->findBlock(from); b.isValid() && b.position() < to; b = b.next())
      for (auto it = b.begin(); !it.atEnd(); ++it)
      {
        const QTextFragment f = it.fragment();
        const int a = std::max(from, f.position());
        const int z = std::min(to, f.position() + f.length());
        if (a < z)
          pieces.push_back({{a, z}, styles_of(f.charFormat())});
      }
    if (pieces.empty())
      return;
    const bool all = std::ranges::all_of(pieces, [&](const auto& p) { return has(p.second); });
    // A new style goes in after those every piece shares, so that one
    // style round them all stays whole: \emph{a\textbf{b}c}, not three.
    std::vector<session::Style> shared = pieces.front().second;
    for (const auto& p : pieces)
      shared = common(shared, p.second);
    const session::Style added{std::string{command}, next_id_++};
    c.beginEditBlock();
    for (auto& [span, styles] : pieces)
    {
      std::vector<session::Style> next = without(styles);
      if (!all)
        next.insert(next.begin() + static_cast<std::ptrdiff_t>(std::min(shared.size(), next.size())), added);
      QTextCursor piece{document()};
      piece.setPosition(span.first);
      piece.setPosition(span.second, QTextCursor::KeepAnchor);
      piece.setCharFormat(format_for(next));
    }
    c.endEditBlock();
  }

  /// Close without committing.
  void close_quietly()
  {
    closing_ = true;
    hide();
    closing_ = false;
  }

protected:
  /// The editor keeps Return with any modifier. Cmd+Return ends an edit of
  /// code and would otherwise trigger Present ▸ From Here.
  bool event(QEvent* e) override
  {
    if (e->type() == QEvent::ShortcutOverride)
    {
      const int key = static_cast<QKeyEvent*>(e)->key();
      if (key == Qt::Key_Return || key == Qt::Key_Enter)
      {
        e->accept();
        return true;
      }
    }
    return QTextEdit::event(e);
  }
  void keyPressEvent(QKeyEvent* e) override
  {
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
    {
      // In code Return adds a line and ⌘Return ends the edit; elsewhere
      // Shift+Return adds a line. It inserts a paragraph, because a rich-text
      // line separator, U+2028, is not a newline in the source.
      if (code_ ? (e->modifiers() & Qt::ControlModifier) != 0 : !(e->modifiers() & Qt::ShiftModifier))
        finish(on_commit);
      else
        textCursor().insertBlock();
      return;
    }
    if (e->key() == Qt::Key_Escape)
    {
      finish(on_cancel);
      return;
    }
    // Code has no style shortcuts.
    if (code_)
    {
      QTextEdit::keyPressEvent(e);
      return;
    }
    static constexpr std::array italic_too{std::string_view{"textit"}, std::string_view{"textsl"}};
    if (e->matches(QKeySequence::Italic))
    {
      toggle_style("emph", italic_too);
      return;
    }
    if (e->matches(QKeySequence::Bold))
    {
      toggle_style("textbf", {});
      return;
    }
    if (e->matches(QKeySequence::Underline))
    {
      toggle_style("underline", {});
      return;
    }
    QTextEdit::keyPressEvent(e);
  }
  void focusOutEvent(QFocusEvent* e) override
  {
    QTextEdit::focusOutEvent(e);
    if (isVisible() && !closing_)
      finish(on_commit);
  }

private:
  static constexpr int styles_property = QTextFormat::UserProperty + 1;

  /// Spaces the opening text's lines as the slide does, or source a little
  /// apart as the pane does, once and without an undo step. New lines take
  /// their line's spacing.
  void space_lines()
  {
    if (spaced_ || document()->isEmpty() || (!(pitch_ > 0) && !as_source_))
      return;
    QTextCursor all{document()};
    all.select(QTextCursor::Document);
    QTextBlockFormat f;
    if (pitch_ > 0)
      f.setLineHeight(pitch_, QTextBlockFormat::FixedHeight);
    else
      f.setLineHeight(125, QTextBlockFormat::ProportionalHeight);
    all.mergeBlockFormat(f);
    document()->clearUndoRedoStacks();
    document()->setModified(false);
    spaced_ = true;
  }

  /// Widens `r` to the longest source line, up to the page's width, where
  /// longer lines wrap. The box moves to stay on the page.
  void widen_for_source(QRect& r)
  {
    QRect room = bounds_;
    if (!room.isValid() && parentWidget() != nullptr)
      room = parentWidget()->rect();
    if (lineWrapMode() != QTextEdit::NoWrap)
      setLineWrapMode(QTextEdit::NoWrap);
    document()->setTextWidth(-1);
    const int extra = 2 * border + 2 * static_cast<int>(document()->documentMargin()) + 6;
    const int wide = static_cast<int>(std::ceil(document()->idealWidth())) + extra;
    if (wide > r.width())
      r.setWidth(wide);
    if (room.isValid())
    {
      r.setWidth(std::min(r.width(), room.width()));
      if (r.right() > room.right())
        r.moveRight(room.right());
      if (r.left() < room.left())
        r.moveLeft(room.left());
    }
    if (wide > r.width())
    {
      const int text_width = std::max(40, r.width() - extra);
      setLineWrapMode(QTextEdit::FixedPixelWidth);
      setLineWrapColumnOrWidth(text_width);
      document()->setTextWidth(text_width);
    }
  }

  /// The format for a run in `styles`, which it also keeps.
  [[nodiscard]] static QTextCharFormat format_for(const std::vector<session::Style>& styles)
  {
    QTextCharFormat f;
    bool italic = false;
    bool bold = false;
    bool mono = false;
    bool underline = false;
    bool alert = false;
    bool caps = false;
    QStringList kept;
    for (const session::Style& s : styles)
    {
      const std::string_view c = s.command;
      italic = italic || c == "emph" || c == "textit" || c == "textsl";
      bold = bold || c == "textbf";
      mono = mono || c == "texttt";
      underline = underline || c == "underline";
      alert = alert || c == "alert";
      caps = caps || c == "textsc";
      kept << QString{"%1#%2"}.arg(qstr(s.command), QString::number(s.id));
    }
    f.setFontItalic(italic);
    f.setFontWeight(bold ? QFont::Bold : QFont::Normal);
    f.setFontUnderline(underline);
    f.setFontCapitalization(caps ? QFont::SmallCaps : QFont::MixedCase);
    // Beamer's alert red; other text keeps the editor's color.
    if (alert)
      f.setForeground(QBrush{QColor{255, 0, 0}});
    if (mono)
      f.setFontFamilies(QFontDatabase::systemFont(QFontDatabase::FixedFont).families());
    f.setProperty(styles_property, kept);
    return f;
  }
  [[nodiscard]] static std::vector<session::Style> styles_of(const QTextCharFormat& f)
  {
    std::vector<session::Style> out;
    for (const auto those = f.property(styles_property).toStringList(); const QString& s : those)
    {
      const auto hash = s.lastIndexOf('#');
      if (hash < 0)
        continue;
      out.push_back({s.left(hash).toStdString(), s.mid(hash + 1).toInt()});
    }
    return out;
  }
  /// The styles `a` and `b` share at their start.
  [[nodiscard]] static std::vector<session::Style> common(const std::vector<session::Style>& a,
                                                          const std::vector<session::Style>& b)
  {
    std::vector<session::Style> out;
    for (std::size_t k = 0; k < a.size() && k < b.size() && a[k] == b[k]; ++k)
      out.push_back(a[k]);
    return out;
  }

  /// Ids for styles made here, apart from those read from the source.
  int next_id_{1'000'000};
  double pitch_{0};
  QRect base_;
  bool fitting_{false};
  bool spaced_{false};
  QRect bounds_;
  bool as_source_{false};
  bool code_{false};

  void finish(const std::function<void()>& then)
  {
    if (closing_)
      return;
    closing_ = true;
    if (then)
      then();
    hide();
    closing_ = false;
  }
  bool closing_{false};
};

/// A list or tree that says, in gray across its middle, why it is empty.
/// A clickable hint calls `on_empty_click` on a click while it is empty.
template<std::derived_from<QAbstractItemView> Base>
class Hinted : public Base
{
public:
  explicit Hinted(QWidget* parent) : Base{parent} {}

  void set_hint(const QString& hint, bool clickable = false)
  {
    clickable_ = clickable;
    this->viewport()->setMouseTracking(true);
    if (!clickable_)
      this->viewport()->unsetCursor();
    if (hint == hint_)
      return;
    hint_ = hint;
    this->setProperty("hint", hint_);
    this->viewport()->update();
  }
  std::function<void()> on_empty_click;

protected:
  void paintEvent(QPaintEvent* e) override
  {
    Base::paintEvent(e);
    if (this->model()->rowCount() > 0 || hint_.isEmpty())
      return;
    QPainter p{this->viewport()};
    p.setPen(this->palette().color(QPalette::PlaceholderText));
    p.drawText(hint_area(this->viewport()->rect()), hint_flags, hint_);
  }
  void mouseMoveEvent(QMouseEvent* e) override
  {
    if (on_hint(e->position().toPoint()))
      this->viewport()->setCursor(Qt::PointingHandCursor);
    else
      this->viewport()->unsetCursor();
    Base::mouseMoveEvent(e);
  }
  void mousePressEvent(QMouseEvent* e) override
  {
    if (on_hint(e->position().toPoint()))
    {
      if (e->button() == Qt::LeftButton && on_empty_click)
        on_empty_click();
      return;
    }
    Base::mousePressEvent(e);
  }

private:
  [[nodiscard]] bool on_hint(QPoint at) const
  {
    return clickable_ && this->model()->rowCount() == 0 &&
           hint_rect(this->viewport()->rect(), this->viewport()->fontMetrics(), hint_).contains(at);
  }

  QString hint_;
  bool clickable_{false};
};

/// Marks a sidebar pop-up's choice as the theme's own, unset in the deck
/// (bool).
inline constexpr int combo_theme_role = Qt::UserRole + 20;
/// That choice's text when closed, such as "Larger" for "Larger (theme)"
/// (QString).
inline constexpr int combo_shut_role = Qt::UserRole + 21;

/// A Format sidebar pop-up whose first choice is the theme's own. Its menu
/// says "Larger (theme)"; closed, it shows "Larger" dimmed, short enough
/// for two pop-ups to share a row.
class SidebarCombo : public QComboBox
{
public:
  using QComboBox::QComboBox;
  /// The current choice's text when closed.
  [[nodiscard]] QString shut_text() const
  {
    QString text = currentText();
    if (!itemData(currentIndex(), combo_theme_role).toBool())
      return text;
    const QVariant shut = itemData(currentIndex(), combo_shut_role);
    return shut.isValid() ? shut.toString() : text;
  }

protected:
  void paintEvent(QPaintEvent*) override
  {
    QStylePainter p{this};
    QStyleOptionComboBox opt;
    initStyleOption(&opt);
    opt.currentText = shut_text();
    p.drawComplexControl(QStyle::CC_ComboBox, opt);
    // The theme's own choice is italic, and dimmed where the style allows;
    // macOS draws its own color.
    if (itemData(currentIndex(), combo_theme_role).toBool())
    {
      QFont italic = font();
      italic.setItalic(true);
      p.setFont(italic);
      opt.palette.setColor(QPalette::ButtonText, palette().color(QPalette::PlaceholderText));
    }
    p.drawControl(QStyle::CE_ComboBoxLabel, opt);
  }
};

/// A sidebar pop-up's theme's-own choice, in the menu and when closed.
struct ThemeOwn
{
  QString menu;
  QString shut;
};

/// The theme's own, when what it chose is not known.
inline ThemeOwn theme_own()
{
  //: First choice of a Format sidebar pop-up: what the theme itself uses, set nothing.
  return {QCoreApplication::translate("Window", "Theme's own"),
          //: That choice as the pop-up shows it shut, in a narrow sidebar: short for "Theme's own".
          QCoreApplication::translate("Window", "Theme's")};
}

/// The theme's own when it is known to be `label`.
inline ThemeOwn theme_own_choice(const QString& label)
{
  //: First choice of a Format sidebar pop-up: what the theme chose, %1, e.g. "Larger (theme)".
  return {QCoreApplication::translate("Window", "%1 (theme)").arg(label), label};
}

/// The theme's own added to `combo` as its next choice.
inline void add_theme_own(QComboBox* combo, const ThemeOwn& own)
{
  combo->addItem(own.menu);
  const int k = combo->count() - 1;
  combo->setItemData(k, true, combo_theme_role);
  combo->setItemData(k, own.shut, combo_shut_role);
}

/// The menu item that shows a file in the system's file manager.
inline QString reveal_label()
{
#if defined(Q_OS_MACOS)
  return QCoreApplication::translate("Window", "Show in Finder");
#elif defined(Q_OS_WIN)
  return QCoreApplication::translate("Window", "Show in Explorer");
#else
  return QCoreApplication::translate("Window", "Open Containing Folder");
#endif
}

/// A block's alignment named from its environment, as the Format sidebar
/// and the Align menu show it. No environment means Default.
inline QString align_words(std::string_view environment)
{
  if (environment == "flushleft")
    return QCoreApplication::translate("Window", "Left", "a block's alignment");
  if (environment == "center")
    return QCoreApplication::translate("Window", "Center", "a block's alignment");
  if (environment == "flushright")
    return QCoreApplication::translate("Window", "Right", "a block's alignment");
  return QCoreApplication::translate("Window", "Default", "a block's alignment: none of its own");
}

/// Secondary text, three quarters of the way from `ground` to `text`. Two
/// thirds gave 2.3 to 1 contrast on Solarized, and macOS's disabled gray is
/// unreadable in dark mode.
inline QColor secondary(const QColor& text, const QColor& ground)
{
  auto mix = [](int a, int b) { return (3 * a + b) / 4; };
  return QColor{mix(text.red(), ground.red()), mix(text.green(), ground.green()), mix(text.blue(), ground.blue())};
}

/// A note under a setting, in `secondary` text that follows light and dark.
class NoteLabel : public QLabel
{
public:
  NoteLabel(const QString& text, QWidget* parent) : QLabel{text, parent}
  {
    setWordWrap(true);
    tint();
  }

protected:
  void changeEvent(QEvent* event) override
  {
    QLabel::changeEvent(event);
    if (event->type() == QEvent::ApplicationPaletteChange)
      tint();
  }

private:
  void tint()
  {
    const QPalette app = QApplication::palette(this);
    QPalette pal = palette();
    pal.setColor(QPalette::WindowText, secondary(app.color(QPalette::WindowText), app.color(QPalette::Window)));
    setPalette(pal);
  }
};

/// Item data a theme tile may carry beyond its picture and name.
inline constexpr int tile_alternate_role = Qt::UserRole + 4; // QPixmap: shown while hovered
inline constexpr int tile_detail_role = Qt::UserRole + 5;    // QString: a gray line under the name
inline constexpr int tile_built_role = Qt::UserRole + 6;     // bool: drawn from a PDF TeX built here

/// A theme tile in the style of Keynote's and Google Slides': a rounded
/// picture with its name and a gray detail line under it. An accent ring
/// marks the chosen tile; hovering shows a faint ring and the theme's
/// second picture, if it has one.
class ThemeTileDelegate : public QStyledItemDelegate
{
public:
  ThemeTileDelegate(QObject* parent, const QSize* tile) : QStyledItemDelegate{parent}, tile_{tile} {}

  void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
  {
    const QSize tile = *tile_;
    const QRect cell = option.rect;
    const QRect picture{cell.x() + (cell.width() - tile.width()) / 2, cell.y() + pad, tile.width(), tile.height()};
    const QPalette& pal = option.palette;
    const bool chosen = (option.state & QStyle::State_Selected) != 0;
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath rounded;
    rounded.addRoundedRect(QRectF{picture}, radius, radius);
    p->setClipPath(rounded);
    p->fillRect(picture, pal.color(QPalette::Mid));
    const QVariant alternate = index.data(tile_alternate_role);
    if (hovered && alternate.canConvert<QPixmap>() && !alternate.value<QPixmap>().isNull())
      p->drawPixmap(picture, alternate.value<QPixmap>());
    else
      index.data(Qt::DecorationRole).value<QIcon>().paint(p, picture, Qt::AlignCenter);
    p->setClipping(false);
    p->setBrush(Qt::NoBrush);
    QColor edge = pal.color(QPalette::Text);
    edge.setAlphaF(0.18F);
    p->setPen(QPen{edge, 1.0});
    p->drawRoundedRect(QRectF{picture}.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    if (chosen || hovered)
    {
      QColor ring = pal.color(QPalette::Highlight);
      if (!chosen)
        ring.setAlphaF(0.4F);
      p->setPen(QPen{ring, chosen ? 3.0 : 2.0});
      p->drawRoundedRect(QRectF{picture}.adjusted(-4, -4, 4, 4), radius + 3, radius + 3);
    }
    // The name takes the item's own color, so a tile that failed to build
    // is grayed; the detail under it is smaller and gray.
    const QFontMetrics fm{option.font};
    const QVariant fg = index.data(Qt::ForegroundRole);
    p->setFont(option.font);
    p->setPen(fg.canConvert<QBrush>() ? fg.value<QBrush>().color() : pal.color(QPalette::Text));
    const QRect name{picture.x(), picture.bottom() + 1 + gap, picture.width(), fm.height()};
    p->drawText(name, Qt::AlignLeft | Qt::AlignTop,
                fm.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, name.width()));
    if (const QString detail = index.data(tile_detail_role).toString(); !detail.isEmpty())
    {
      QFont detail_font = option.font;
      detail_font.setPointSizeF(detail_font.pointSizeF() * 0.88);
      p->setFont(detail_font);
      p->setPen(pal.color(QPalette::Disabled, QPalette::Text));
      const QFontMetrics sm{detail_font};
      p->drawText(QRect{name.x(), name.bottom() + 2, name.width(), sm.height()}, Qt::AlignLeft | Qt::AlignTop,
                  sm.elidedText(detail, Qt::ElideRight, name.width()));
    }
    p->restore();
  }

  [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
  { return {tile_->width() + 2 * pad, height(option.fontMetrics)}; }

  /// A tile's height with its name, its detail and room for the ring.
  [[nodiscard]] int height(const QFontMetrics& fm) const
  { return pad + tile_->height() + gap + 2 * fm.height() + 4 + pad; }

private:
  static constexpr int pad = 10;
  static constexpr int gap = 8;
  static constexpr qreal radius = 5;
  const QSize* tile_;
};

/// The theme grid, with as many columns as fit. A scrolling grid shares the
/// spare width among its columns. One sized to its tiles, as a section of a
/// longer scrolling page, is as tall as its rows.
class ThemeGrid : public QListWidget
{
public:
  ThemeGrid(QWidget* parent, QSize tile, bool sized_to_tiles = false)
    : QListWidget{parent}, tile_{tile}, sized_{sized_to_tiles}
  {
    aspect_ = static_cast<double>(tile.height()) / std::max(1, tile.width());
    setViewMode(QListView::IconMode);
    setMovement(QListView::Static);
    setResizeMode(QListView::Adjust);
    setWrapping(true);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setMouseTracking(true);
    setIconSize(tile);
    setItemDelegate(new ThemeTileDelegate{this, &tile_});
    if (sized_)
    {
      setFrameShape(QFrame::NoFrame);
      setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
      setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
      viewport()->setAutoFillBackground(false);
      setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    else
    {
      setViewportMargins(0, 6, 0, 6);
    }
    fit();
  }
  void set_tile(QSize tile)
  {
    aspect_ = static_cast<double>(tile.height()) / std::max(1, tile.width());
    tile_ = tile;
    setIconSize(tile);
    fit();
  }
  /// One row's height: the tile and its name.
  [[nodiscard]] int row_height() const
  { return static_cast<const ThemeTileDelegate*>(itemDelegate())->height(fontMetrics()); }
  /// Refits the grid; call it after adding tiles.
  void fit()
  {
    constexpr int gap = 16;
    if (sized_)
    {
      // Up to three columns of tiles at least 240 points wide, grown to fill
      // the width like a gallery page.
      constexpr int least = 240;
      constexpr int ring = 2 * 10; // the delegate's pad on each side
      const int width = std::max(viewport()->width(), least + ring);
      const int columns = std::clamp(width / (least + ring + gap), 1, 3);
      // A few points spare, since the icon view wraps a row that fills its
      // width exactly.
      const int cell = (width - 4) / columns;
      const int w = std::max(least, cell - ring - gap);
      const QSize tile{w, static_cast<int>(std::lround(w * aspect_))};
      if (tile != tile_)
      {
        tile_ = tile;
        setIconSize(tile);
      }
      const QSize grid{cell, row_height()};
      if (grid != gridSize())
        setGridSize(grid);
      const int rows = std::max(1, (count() + columns - 1) / columns);
      const int h = rows * grid.height() + 2 * frameWidth();
      if (h != height())
        setFixedHeight(h);
      return;
    }
    const int step = tile_.width() + gap;
    const int width = std::max(viewport()->width(), step);
    const int columns = std::max(1, width / step);
    const QSize grid{width / columns, row_height()};
    if (grid != gridSize())
      setGridSize(grid);
  }

protected:
  // Fit to the viewport, not the list: a scroll bar changes only the
  // viewport's width, and a grid fitted to the list would wrap early.
  bool viewportEvent(QEvent* e) override
  {
    if (e->type() == QEvent::Resize)
      fit();
    return QListWidget::viewportEvent(e);
  }
  // A grid sized to its tiles lets the page around it scroll.
  void wheelEvent(QWheelEvent* e) override
  {
    if (sized_)
      e->ignore();
    else
      QListWidget::wheelEvent(e);
  }

private:
  QSize tile_;
  bool sized_{false};
  double aspect_{9.0 / 16.0};
};

/// The Frames list: a frame dragged between two others is moved there.
/// Qt's own move is not made; the next reading redraws the list.
class FramesTree : public Hinted<QTreeWidget>
{
public:
  explicit FramesTree(QWidget* parent) : Hinted<QTreeWidget>{parent}
  {
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::InternalMove);
  }
  /// The top-level item dragged and the index it is dropped before, or the
  /// count for the end.
  std::function<void(QTreeWidgetItem*, int)> on_drop;
  /// Whether a row is being renamed in place. Rebuilding the list meanwhile
  /// would close the editor mid-typing.
  [[nodiscard]] bool editing() const { return state() == QAbstractItemView::EditingState; }

protected:
  // ← on a slide's row goes to its frame, as in Finder, and a second ←
  // folds it. macOS's style alone only folds, so ← on a slide did nothing.
  void keyPressEvent(QKeyEvent* e) override
  {
    if (e->key() == Qt::Key_Left && e->modifiers() == Qt::NoModifier && currentItem() != nullptr &&
        currentItem()->parent() != nullptr)
    {
      setCurrentItem(currentItem()->parent());
      return;
    }
    Hinted<QTreeWidget>::keyPressEvent(e);
  }
  void dropEvent(QDropEvent* e) override
  {
    e->setDropAction(Qt::IgnoreAction);
    e->accept();
    // Only drags from this list count; a file dropped from Finder would
    // otherwise move the current frame.
    if (e->source() != this)
      return;
    QTreeWidgetItem* moved = currentItem();
    if (!on_drop || moved == nullptr)
      return;
    if (moved->parent() != nullptr)
      moved = moved->parent();
    // Above or below the item under the pointer, by its middle. Worked out
    // here, not from Qt's indicator, so a test's synthetic drop lands the
    // same way.
    const QPoint at = e->position().toPoint();
    QTreeWidgetItem* target = itemAt(at);
    int before = topLevelItemCount();
    if (target != nullptr)
    {
      if (target->parent() != nullptr)
        target = target->parent();
      const QRect r = visualItemRect(target);
      before = indexOfTopLevelItem(target) + (at.y() > r.center().y() ? 1 : 0);
    }
    on_drop(moved, before);
  }
};

/// The colors a theme gives what the window draws itself: the source pane
/// and its TeX, and the slide's surround. An invalid color is the
/// palette's own.
struct PaneColors
{
  QColor background;
  QColor text;
  QColor comment; // and the frame's locked lines
  QColor command;
  QColor environment;
  QColor overlay;
  QColor math;
  QColor canvas; // round the slide
  QColor error;  // in the Problems list
  // The window's own background for sidebars, panels and the status bar,
  // and the selection's colors. Lists and fields take `background`.
  QColor window;
  QColor highlight;
  QColor highlighted_text;
};

/// A theme's settings id, its untranslated name, and its light and dark
/// colors. A theme with only one form uses it for both.
struct PaneTheme
{
  std::string_view id;
  const char* name;
  std::optional<PaneColors> light;
  std::optional<PaneColors> dark;

  [[nodiscard]] const PaneColors& colors(bool on_dark) const
  {
    if (dark && (on_dark || !light))
      return *dark;
    if (light)
      return *light;
    // No colors at all: the palette's own.
    static constexpr PaneColors none{};
    return none;
  }
};

/// The themes, the app's own first. The others use their authors' published
/// colors, mapped as their editors map code: commands as keywords,
/// environments as types, overlays as numbers and math as strings.
inline const std::vector<PaneTheme>& pane_themes()
{
  static const std::vector<PaneTheme> themes{
    {"", "Beamer Builder",
     PaneColors{{},
                {},
                {},
                QColor{"#1f4fbf"},
                QColor{"#8a2bb2"},
                QColor{"#b35c00"},
                QColor{"#00796b"},
                QColor{"#505050"},
                QColor{"#c02020"},
                {},
                {},
                {}},
     PaneColors{{},
                {},
                {},
                QColor{"#7aa7ff"},
                QColor{"#d49bff"},
                QColor{"#ffb35c"},
                QColor{"#5fd3c0"},
                QColor{"#505050"},
                QColor{"#ff6b6b"},
                {},
                {},
                {}}},
    {"solarized", "Solarized",
     PaneColors{QColor{"#fdf6e3"}, QColor{"#586e75"}, QColor{"#93a1a1"}, QColor{"#268bd2"}, QColor{"#6c71c4"},
                QColor{"#cb4b16"}, QColor{"#2aa198"}, QColor{"#93a1a1"}, QColor{"#dc322f"}, QColor{"#eee8d5"},
                QColor{"#268bd2"}, QColor{"#ffffff"}},
     PaneColors{QColor{"#002b36"}, QColor{"#93a1a1"}, QColor{"#586e75"}, QColor{"#268bd2"}, QColor{"#6c71c4"},
                QColor{"#cb4b16"}, QColor{"#2aa198"}, QColor{"#073642"}, QColor{"#dc322f"}, QColor{"#002b36"},
                QColor{"#268bd2"}, QColor{"#ffffff"}}},
    {"github", "GitHub",
     PaneColors{QColor{"#ffffff"}, QColor{"#1f2328"}, QColor{"#6e7781"}, QColor{"#0550ae"}, QColor{"#8250df"},
                QColor{"#953800"}, QColor{"#116329"}, QColor{"#d0d7de"}, QColor{"#cf222e"}, QColor{"#f6f8fa"},
                QColor{"#0969da"}, QColor{"#ffffff"}},
     PaneColors{QColor{"#0d1117"}, QColor{"#e6edf3"}, QColor{"#8b949e"}, QColor{"#79c0ff"}, QColor{"#d2a8ff"},
                QColor{"#ffa657"}, QColor{"#7ee787"}, QColor{"#010409"}, QColor{"#ff7b72"}, QColor{"#161b22"},
                QColor{"#1f6feb"}, QColor{"#ffffff"}}},
    {"one", "One",
     PaneColors{QColor{"#fafafa"}, QColor{"#383a42"}, QColor{"#a0a1a7"}, QColor{"#4078f2"}, QColor{"#a626a4"},
                QColor{"#986801"}, QColor{"#0184bc"}, QColor{"#c8c8ca"}, QColor{"#e45649"}, QColor{"#eaeaeb"},
                QColor{"#4078f2"}, QColor{"#ffffff"}},
     PaneColors{QColor{"#282c34"}, QColor{"#abb2bf"}, QColor{"#5c6370"}, QColor{"#61afef"}, QColor{"#c678dd"},
                QColor{"#d19a66"}, QColor{"#56b6c2"}, QColor{"#21252b"}, QColor{"#e06c75"}, QColor{"#21252b"},
                QColor{"#4d78cc"}, QColor{"#ffffff"}}},
    {"dracula", "Dracula", std::nullopt,
     PaneColors{QColor{"#282a36"}, QColor{"#f8f8f2"}, QColor{"#6272a4"}, QColor{"#ff79c6"}, QColor{"#bd93f9"},
                QColor{"#ffb86c"}, QColor{"#8be9fd"}, QColor{"#21222c"}, QColor{"#ff5555"}, QColor{"#21222c"},
                QColor{"#44475a"}, QColor{"#f8f8f2"}}},
    {"nord", "Nord", std::nullopt,
     PaneColors{QColor{"#2e3440"}, QColor{"#d8dee9"}, QColor{"#616e88"}, QColor{"#81a1c1"}, QColor{"#b48ead"},
                QColor{"#d08770"}, QColor{"#8fbcbb"}, QColor{"#242933"}, QColor{"#bf616a"}, QColor{"#3b4252"},
                QColor{"#5e81ac"}, QColor{"#ffffff"}}},
  };
  return themes;
}

/// Whether the system is dark, judged from the palette where the platform
/// does not say, as offscreen.
inline bool system_dark()
{
  const Qt::ColorScheme s = QGuiApplication::styleHints()->colorScheme();
  if (s != Qt::ColorScheme::Unknown)
    return s == Qt::ColorScheme::Dark;
  return QGuiApplication::palette().color(QPalette::Window).lightness() < 128;
}

/// The theme of `id`; the app's own for a name not known.
inline const PaneTheme& pane_theme(std::string_view id)
{
  for (const PaneTheme& t : pane_themes())
    if (t.id == id)
      return t;
  return pane_themes().front();
}

/// Whether appearance `mode` ("light", "dark", else the system's) is dark.
inline bool asked_dark(std::string_view mode) { return mode == "dark" || (mode != "light" && system_dark()); }

/// Whether the window shows dark: as `mode` asks, unless `theme` has only
/// the other form, as the dark-only Dracula and Nord do.
inline bool shown_dark(std::string_view mode, std::string_view theme)
{
  const PaneTheme& t = pane_theme(theme);
  const bool dark = asked_dark(mode);
  return (!t.id.empty() && !(dark ? t.dark : t.light)) ? !dark : dark;
}

/// A theme's colors, with the TeX colors of `syntax` when set, for a light
/// or dark appearance. `palette` fills in what the theme leaves out.
inline PaneColors pane_colors(std::string_view theme, std::string_view syntax, bool dark, const QPalette& palette)
{
  PaneColors c = pane_theme(theme).colors(dark);
  // Another theme's TeX colors apply only if it has this appearance, since
  // a dark theme's are too pale to read on a light background.
  const PaneTheme& other = pane_theme(syntax);
  if (!syntax.empty() && syntax != theme && (dark ? other.dark : other.light))
  {
    const PaneColors& s = other.colors(dark);
    c.command = s.command;
    c.environment = s.environment;
    c.overlay = s.overlay;
    c.math = s.math;
    if (s.comment.isValid())
      c.comment = s.comment;
  }
  if (!c.background.isValid())
    c.background = palette.color(QPalette::Base);
  if (!c.text.isValid())
    c.text = palette.color(QPalette::Text);
  if (!c.comment.isValid())
    c.comment = palette.color(QPalette::PlaceholderText);
  return c;
}

/// Settings ▸ Appearance's preview: the whole window drawn small in a
/// theme's colors, with real TeX in the source pane, to show that a theme
/// colors more than the source. Shapes stand for words.
class ThemeSketch : public QWidget
{
public:
  explicit ThemeSketch(QWidget* parent) : QWidget{parent}, code_{new QPlainTextEdit{this}}
  {
    code_->setFrameShape(QFrame::NoFrame);
    code_->setReadOnly(true);
    code_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    code_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  }
  [[nodiscard]] QPlainTextEdit* code() const { return code_; }
  void set_colors(const PaneColors& c)
  {
    c_ = c;
    update();
  }
  /// The height for a source pane of `code_height`.
  void fit(int code_height)
  {
    code_height_ = code_height;
    setFixedHeight(strip + slide_height + code_height_ + status);
    place();
  }

protected:
  void resizeEvent(QResizeEvent* e) override
  {
    QWidget::resizeEvent(e);
    place();
  }
  void paintEvent(QPaintEvent*) override
  {
    QPainter p{this};
    p.setRenderHint(QPainter::Antialiasing);
    const QRect all = rect();
    const QColor line = blend(c_.window, c_.comment, 0.45);
    p.fillRect(all, c_.window);
    draw_panes_bar(p, all, line);
    const int body_top = strip;
    const int body_bottom = all.height() - status;
    const QRect left_side{0, body_top, sidebar_width(), body_bottom - body_top};
    const QRect right_side{all.width() - format_width(), body_top, format_width(), body_bottom - body_top};
    draw_frames_side(p, left_side, line);
    draw_format_side(p, right_side, line);
    // The source pane is the real editor, placed below the slide.
    const QRect middle{left_side.right() + 1, body_top, right_side.left() - left_side.right() - 1, slide_height};
    draw_slide(p, middle, line);
    // The status bar.
    p.drawLine(0, body_bottom, all.width(), body_bottom);
    words(p, 8, body_bottom + 5, all.width() / 6, c_.comment);
    p.setPen(line);
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF{all}.adjusted(0.5, 0.5, -0.5, -0.5));
  }

private:
  static constexpr int strip = 22;
  static constexpr int slide_height = 118;
  static constexpr int status = 16;
  [[nodiscard]] int sidebar_width() const { return std::max(90, width() * 22 / 100); }
  [[nodiscard]] int format_width() const { return std::max(80, width() * 20 / 100); }
  void place()
  {
    code_->setGeometry(sidebar_width() + 1, strip + slide_height + 2, width() - sidebar_width() - format_width() - 2,
                       std::max(0, code_height_ - 2));
  }
  [[nodiscard]] static QColor blend(const QColor& a, const QColor& b, double t)
  {
    return QColor::fromRgbF(static_cast<float>(a.redF() + (b.redF() - a.redF()) * t),
                            static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
                            static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t));
  }
  /// A line of words, as a bar.
  static void words(QPainter& p, int x, int y, int width, const QColor& c)
  {
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawRoundedRect(
      QRectF{static_cast<double>(x), static_cast<double>(y), static_cast<double>(std::max(width, 6)), 4}, 2, 2);
  }
  /// The panes bar, its two buttons.
  void draw_panes_bar(QPainter& p, const QRect& all, const QColor& line) const
  {
    p.setPen(line);
    p.drawLine(0, strip - 1, all.width(), strip - 1);
    auto pane_button = [&](int x, bool left) {
      const QRectF r{static_cast<double>(x), 5.5, 15, 11};
      p.setPen(QPen{c_.text, 1});
      p.setBrush(Qt::NoBrush);
      p.drawRoundedRect(r, 2, 2);
      p.fillRect(left ? QRectF{r.left() + 1, r.top() + 1, 4, r.height() - 2}
                      : QRectF{r.right() - 5, r.top() + 1, 4, r.height() - 2},
                 c_.text);
    };
    pane_button(8, true);
    pane_button(all.width() - 23, false);
  }
  /// The Frames and Files sidebar, its rows with a slide chosen.
  void draw_frames_side(QPainter& p, const QRect& left_side, const QColor& line) const
  {
    switcher(p, left_side, 2, 0, line);
    for (int k = 0; k < 6; ++k)
    {
      const QRect row{0, left_side.top() + 28 + k * 24, left_side.width(), 24};
      if (row.bottom() > left_side.bottom())
        break;
      const bool chosen = k == 2;
      if (chosen)
        p.fillRect(row, c_.highlight);
      p.setPen(QPen{line, 1});
      p.setBrush(QColor{Qt::white});
      p.drawRect(QRectF{row.left() + 8.5, row.top() + 4.5, 26, 15});
      words(p, row.left() + 40, row.top() + 6, (row.width() - 48) * 6 / 10, chosen ? c_.highlighted_text : c_.text);
      words(p, row.left() + 40, row.top() + 14, (row.width() - 48) * 4 / 10, chosen ? c_.highlighted_text : c_.comment);
    }
    p.setPen(line);
    p.drawLine(left_side.topRight(), left_side.bottomRight());
  }
  /// The Format sidebar, its fields.
  void draw_format_side(QPainter& p, const QRect& right_side, const QColor& line) const
  {
    switcher(p, right_side, 3, 1, line);
    for (int k = 0; k < 5; ++k)
    {
      const int y = right_side.top() + 30 + k * 26;
      if (y + 22 > right_side.bottom())
        break;
      words(p, right_side.left() + 8, y, right_side.width() / 3, c_.text);
      p.setPen(QPen{line, 1});
      p.setBrush(c_.background);
      p.drawRoundedRect(QRectF{right_side.left() + 8.5, y + 6.5, right_side.width() - 17.0, 12}, 2, 2);
    }
    p.setPen(line);
    p.drawLine(right_side.topLeft(), right_side.bottomLeft());
  }
  /// The slide on its surround in `middle`, with a title and three lines.
  void draw_slide(QPainter& p, const QRect& middle, const QColor& line) const
  {
    p.fillRect(middle, c_.canvas);
    const double h = middle.height() - 16.0;
    const double wd = std::min(h * 16 / 9, middle.width() - 16.0);
    const QRectF slide{middle.left() + (middle.width() - wd) / 2, middle.top() + 8.0, wd, wd * 9 / 16};
    p.setPen(Qt::NoPen);
    p.setBrush(QColor{Qt::white});
    p.drawRect(slide);
    const QColor ink{0x55, 0x5b, 0x6e};
    p.fillRect(QRectF{slide.left(), slide.top(), slide.width(), slide.height() * 0.2}, QColor{0xe4, 0xe7, 0xef});
    words(p, static_cast<int>(slide.left() + 8), static_cast<int>(slide.top() + slide.height() * 0.07),
          static_cast<int>(slide.width() * 0.4), ink);
    for (int k = 0; k < 3; ++k)
      words(p, static_cast<int>(slide.left() + 14), static_cast<int>(slide.top() + slide.height() * (0.34 + 0.14 * k)),
            static_cast<int>(slide.width() * (0.6 - 0.1 * k)), ink);
    p.setPen(line);
    p.drawLine(middle.left(), middle.bottom() + 1, middle.right(), middle.bottom() + 1);
  }
  /// A sidebar's switch of `count` parts, part `chosen` on, outlined in `line`.
  void switcher(QPainter& p, const QRect& side, int count, int chosen, const QColor& line) const
  {
    const QRectF r{side.left() + 8.5, side.top() + 7.5, side.width() - 17.0, 13};
    const double part = r.width() / count;
    for (int k = 0; k < count; ++k)
    {
      const QRectF piece{r.left() + k * part, r.top(), part, r.height()};
      p.fillRect(piece, k == chosen ? c_.highlight : c_.background);
      words(p, static_cast<int>(piece.center().x() - part / 4), static_cast<int>(piece.center().y() - 2),
            static_cast<int>(part / 2), k == chosen ? c_.highlighted_text : c_.text);
    }
    p.setPen(QPen{line, 1});
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r, 3, 3);
  }

  QPlainTextEdit* code_;
  PaneColors c_;
  int code_height_{100};
};

/// Colors TeX in the source pane: commands, environments, overlays, inline
/// math and comments. It changes only the look, never the text.
class TexHighlighter : public QSyntaxHighlighter
{
public:
  TexHighlighter(QTextDocument* doc, const PaneColors& colors) : QSyntaxHighlighter{doc}
  {
    environment_.setFontWeight(QFont::Bold);
    comment_.setFontItalic(true);
    paint(colors);
  }

  void set_colors(const PaneColors& colors)
  {
    paint(colors);
    rehighlight();
  }

private:
  void paint(const PaneColors& c)
  {
    command_.setForeground(c.command);
    environment_.setForeground(c.environment);
    // \begin, \end and the outline's commands are bold, so a frame's
    // structure stands out.
    structure_ = command_;
    structure_.setFontWeight(QFont::Bold);
    overlay_.setForeground(c.overlay);
    math_.setForeground(c.math);
    comment_.setForeground(c.comment);
  }

protected:
  void highlightBlock(const QString& text) override
  {
    static const QRegularExpression command{R"(\\(?:[A-Za-z@]+\*?|.))"};
    static const QRegularExpression environment{R"((\\(?:begin|end))\s*\{([^}]*)\})"};
    static const QRegularExpression structure{
      R"(\\(?:part|section|subsection|subsubsection|frametitle|framesubtitle)\*?(?![A-Za-z@]))"};
    static const QRegularExpression overlay{R"((?<=[A-Za-z\]}])<[-0-9,|+.a-z@ ]+>)"};
    static const QRegularExpression math{R"((?<!\\)\$[^$]*(?<!\\)\$)"};
    auto each = [&](const QRegularExpression& re, auto&& apply) {
      for (auto it = re.globalMatch(text); it.hasNext();)
        apply(it.next());
    };
    // Formats each match of `re`; later formats override earlier ones.
    auto whole = [&](const QRegularExpression& re, const QTextCharFormat& look) {
      each(re, [&](const QRegularExpressionMatch& m) {
        setFormat(static_cast<int>(m.capturedStart()), static_cast<int>(m.capturedLength()), look);
      });
    };
    whole(command, command_);
    whole(structure, structure_);
    each(environment, [&](const QRegularExpressionMatch& m) {
      setFormat(static_cast<int>(m.capturedStart(1)), static_cast<int>(m.capturedLength(1)), structure_);
      setFormat(static_cast<int>(m.capturedStart(2)), static_cast<int>(m.capturedLength(2)), environment_);
    });
    whole(overlay, overlay_);
    whole(math, math_);
    // A comment starts at a % not escaped by a backslash; an even run of
    // backslashes escapes nothing.
    for (qsizetype i = 0; i < text.size(); ++i)
    {
      if (text[i] != '%')
        continue;
      qsizetype slashes = 0;
      while (i - slashes - 1 >= 0 && text[i - slashes - 1] == '\\')
        ++slashes;
      if (slashes % 2 != 0)
        continue;
      setFormat(static_cast<int>(i), static_cast<int>(text.size() - i), comment_);
      break;
    }
  }

private:
  QTextCharFormat command_;
  QTextCharFormat environment_;
  QTextCharFormat structure_;
  QTextCharFormat overlay_;
  QTextCharFormat math_;
  QTextCharFormat comment_;
};

/// The system's fixed-width font, at `size` points, or its own size for 0.
inline QFont source_font(int size)
{
  QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  if (size > 0)
    mono.setPointSize(size);
  return mono;
}

/// The source pane's text editor. Empty, it says why across its middle.
class SourceEdit : public QPlainTextEdit
{
public:
  explicit SourceEdit(QWidget* parent) : QPlainTextEdit{parent}
  {
    setObjectName("source");
    setLineWrapMode(QPlainTextEdit::WidgetWidth);
    setFont(source_font(0));
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char{' '}) * 4);
    // Its frame is the sheet it sits on, with the locked lines.
    setFrameShape(QFrame::NoFrame);
  }

  std::function<void()> on_resize;
  /// Adds the window's items to the pane's menu. `place` is the click's text
  /// position, or the selection's start when the click is inside it.
  std::function<void(QMenu*, int place)> on_menu;

  /// The bottom of the text's last line, in the viewport.
  [[nodiscard]] int text_bottom() const
  {
    const QTextBlock last = document()->lastBlock();
    return static_cast<int>(std::ceil(blockBoundingGeometry(last).translated(contentOffset()).bottom()));
  }
  /// Room under the viewport, for the frame's last locked line when the
  /// text is taller than the pane.
  void set_bottom_room(int h)
  {
    if (h == bottom_room_)
      return;
    bottom_room_ = h;
    setViewportMargins(0, 0, 0, h);
  }

  void set_hint(const QString& hint)
  {
    if (hint == hint_)
      return;
    hint_ = hint;
    setProperty("hint", hint_);
    viewport()->update();
  }

protected:
  void resizeEvent(QResizeEvent* e) override
  {
    QPlainTextEdit::resizeEvent(e);
    if (on_resize)
      on_resize();
  }

  void contextMenuEvent(QContextMenuEvent* e) override
  {
    QMenu* menu = createStandardContextMenu(e->pos());
    menu->setObjectName("sourceMenu");
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (on_menu)
    {
      const QTextCursor selected = textCursor();
      int place = cursorForPosition(e->pos()).position();
      if (selected.hasSelection() && place >= selected.selectionStart() && place <= selected.selectionEnd())
        place = selected.selectionStart();
      on_menu(menu, place);
    }
    menu->popup(e->globalPos());
  }

  void paintEvent(QPaintEvent* e) override
  {
    QPlainTextEdit::paintEvent(e);
    if (!document()->isEmpty() || hint_.isEmpty())
      return;
    QPainter p{viewport()};
    p.setPen(palette().color(QPalette::PlaceholderText));
    p.setFont(QApplication::font());
    p.drawText(hint_area(viewport()->rect()), hint_flags, hint_);
  }

private:
  QString hint_;
  int bottom_room_{0};
};

/// TeX Live's Latin Modern OpenType folder: in the texmf-dist beside
/// pdftex's real path, since texbin is only a link. A Linux distribution's
/// TeX keeps its fonts elsewhere, so there kpsewhich is asked for one.
inline const std::optional<fs::path>& latin_modern_folder(const engine::ToolSearch& search)
{
  static const std::optional<fs::path> folder = [&search] -> std::optional<fs::path> {
    std::error_code ec;
    if (const auto tex = engine::find_program("pdftex"))
    {
      const fs::path real = fs::canonical(tex->program, ec);
      const fs::path dir =
        real.parent_path().parent_path().parent_path() / "texmf-dist" / "fonts" / "opentype" / "public" / "lm";
      if (!ec && fs::is_directory(dir, ec))
        return dir;
    }
    if (const auto one = engine::find_tex_file(search, "lmroman10-regular.otf"))
      return one->parent_path();
    return std::nullopt;
  }();
  return folder;
}

/// The background and text colors in `area`, in page points, of a page's
/// picture: the most common color, and the most common one far enough from
/// it to read. White and black when there is none. Text edited over a slide
/// uses these.
inline std::pair<QColor, QColor> drawn_colours(const QImage& image, pdf::Size page, const QRectF& area)
{
  std::pair<QColor, QColor> out{Qt::white, Qt::black};
  if (image.isNull() || page.width <= 0 || page.height <= 0 || area.isEmpty())
    return out;
  const double sx = image.width() / page.width;
  const double sy = image.height() / page.height;
  const QRect within =
    QRectF{area.left() * sx, area.top() * sy, area.width() * sx, area.height() * sy}.toAlignedRect().intersected(
      image.rect());
  if (within.isEmpty())
    return out;
  // Counts colors at 5 bits a channel, sampling about 40,000 pixels.
  const int step = std::max(1, static_cast<int>(std::sqrt(within.width() * within.height() / 40000.0)));
  std::map<QRgb, std::pair<int, QRgb>> counts;
  for (int y = within.top(); y <= within.bottom(); y += step)
    for (int x = within.left(); x <= within.right(); x += step)
    {
      const QRgb c = image.pixel(x, y);
      auto& [n, first] = counts[c & 0x00f8f8f8u];
      if (n++ == 0)
        first = c;
    }
  const auto most = std::ranges::max_element(counts, {}, [](const auto& e) { return e.second.first; });
  const QColor ground = QColor::fromRgb(most->second.second);
  out.first = ground;
  out.second = ground.lightness() < 128 ? QColor{Qt::white} : QColor{Qt::black};
  int best = 0;
  for (const auto& [key, seen] : counts)
  {
    const QColor c = QColor::fromRgb(seen.second);
    const int distance =
      std::abs(c.red() - ground.red()) + std::abs(c.green() - ground.green()) + std::abs(c.blue() - ground.blue());
    if (distance > 150 && seen.first > best)
    {
      best = seen.first;
      out.second = c;
    }
  }
  return out;
}

/// The Latin Modern file that twins TeX font `name`, in lower case: cmr10
/// or the EC font sfrm1000 gives lmroman10-regular.otf. Empty for a font
/// with no twin, such as math.
inline std::string latin_modern_twin(std::string_view name)
{
  struct Twin
  {
    std::string_view shape;
    std::string_view family;
    std::string_view style;
  };
  static constexpr std::array cm{
    Twin{"r", "lmroman", "regular"},       Twin{"bx", "lmroman", "bold"},         Twin{"ti", "lmroman", "italic"},
    Twin{"bxti", "lmroman", "bolditalic"}, Twin{"sl", "lmromanslant", "regular"}, Twin{"ss", "lmsans", "regular"},
    Twin{"ssbx", "lmsans", "bold"},        Twin{"ssi", "lmsans", "oblique"},      Twin{"tt", "lmmono", "regular"},
    Twin{"itt", "lmmono", "italic"},       Twin{"sltt", "lmmonoslant", "regular"}};
  static constexpr std::array ec{Twin{"rm", "lmroman", "regular"}, Twin{"bx", "lmroman", "bold"},
                                 Twin{"ti", "lmroman", "italic"},  Twin{"sl", "lmromanslant", "regular"},
                                 Twin{"ss", "lmsans", "regular"},  Twin{"sx", "lmsans", "bold"},
                                 Twin{"si", "lmsans", "oblique"},  Twin{"tt", "lmmono", "regular"},
                                 Twin{"it", "lmmono", "italic"},   Twin{"st", "lmmonoslant", "regular"}};
  const bool is_cm = name.starts_with("cm");
  if (!is_cm && !name.starts_with("sf"))
    return {};
  const std::string_view rest = name.substr(2);
  const std::size_t digits = rest.find_first_of("0123456789");
  if (digits == std::string_view::npos || rest.find_first_not_of("0123456789", digits) != std::string_view::npos)
    return {};
  const std::string_view shape = rest.substr(0, digits);
  std::string_view size = rest.substr(digits);
  // The EC fonts' sizes in hundredths of a point: 1000 is 10, 0800 is 8.
  if (!is_cm)
  {
    if (size.size() != 4)
      return {};
    size = size.substr(0, 2);
    if (size.starts_with('0'))
      size.remove_prefix(1);
  }
  for (const Twin& t : is_cm ? std::span<const Twin>{cm} : std::span<const Twin>{ec})
    if (shape == t.shape)
      return std::format("{}{}-{}.otf", t.family, size, t.style);
  return {};
}

/// TeX's OpenType file for the font a PDF calls `pdf_name`. Latin and
/// Computer Modern come from Latin Modern's folder, at 10 points when the
/// design size is missing; others from `kpsewhich`. Cached per name.
inline std::optional<fs::path> tex_font_file(const engine::ToolSearch& search, std::string_view pdf_name)
{
  static std::map<std::string, std::optional<fs::path>, std::less<>> found;
  if (const auto it = found.find(pdf_name); it != found.end())
    return it->second;
  std::string lower;
  for (const char c : pdf_name)
    lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  std::optional<fs::path> file;
  std::error_code ec;
  const std::string twin = latin_modern_twin(lower);
  if (const std::optional<fs::path>& lm = latin_modern_folder(search); lm && (!twin.empty() || lower.starts_with("lm")))
  {
    std::vector<std::string> names;
    if (twin.empty())
    {
      names.push_back(lower + ".otf");
    }
    else
    {
      names.push_back(twin);
      // At 10 when Latin Modern has no file at the design size.
      const std::size_t size = twin.find_first_of("0123456789");
      names.push_back(twin.substr(0, size) + "10" + twin.substr(twin.find('-')));
    }
    for (const std::string& n : names)
      if (!file && fs::is_regular_file(*lm / n, ec))
        file = *lm / n;
  }
  if (!file && twin.empty())
    for (const std::string& n : {std::string{pdf_name} + ".otf", lower + ".otf"})
      if (!file)
        file = engine::find_tex_file(search, n);
  found.emplace(std::string{pdf_name}, file);
  return file;
}

/// The font a slide's text is set in, at its size, for editing over it.
/// It is TeX's own file when found, else a system font matching the PDF's
/// name, such as Helvetica-Bold, else `fallback`.
inline QFont slide_font(const engine::ToolSearch& search, std::string_view pdf_name, double pixels, QFont fallback)
{
  std::string lower;
  for (const char c : pdf_name)
    lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  QFont font = fallback;
  bool from_file = false;
  if (const std::optional<fs::path> file = pdf_name.empty() ? std::nullopt : tex_font_file(search, pdf_name))
  {
    // Each file is loaded once; its family and style are kept.
    static std::map<fs::path, std::pair<QString, QString>> loaded;
    auto [it, fresh] = loaded.try_emplace(*file);
    if (fresh)
    {
      const int id = QFontDatabase::addApplicationFont(from_path(*file));
      const QStringList families = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList{};
      if (!families.isEmpty())
        it->second = {families.front(), QRawFont{from_path(*file), 12}.styleName()};
    }
    if (!it->second.first.isEmpty())
    {
      font = QFont{it->second.first};
      font.setStyleName(it->second.second);
      from_file = true;
    }
  }
  if (!from_file && !pdf_name.empty())
  {
    // Helvetica-Bold → Helvetica, if the system has it.
    const QString family = QString::fromStdString(std::string{pdf_name.substr(0, pdf_name.find('-'))});
    if (QFontDatabase::hasFamily(family))
    {
      font = QFont{family};
      font.setBold(lower.contains("bold"));
      font.setItalic(lower.contains("italic") || lower.contains("oblique"));
    }
  }
  font.setPixelSize(std::max(9, static_cast<int>(std::lround(pixels))));
  return font;
}

/// The source pane's background behind the editor and the locked lines. It
/// passes on clicks below them.
class Sheet : public QFrame
{
public:
  explicit Sheet(QWidget* parent) : QFrame{parent}
  {
    setFrameShape(QFrame::StyledPanel);
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
  }
  std::function<void()> on_click;

protected:
  void mousePressEvent(QMouseEvent* e) override
  {
    if (on_click && e->button() == Qt::LeftButton)
    {
      on_click();
      e->accept();
      return;
    }
    QFrame::mousePressEvent(e);
  }
};

/// A frame's locked lines above or below the editor, grayed and read-only
/// in the editor's font and indent.
inline QLabel* fence_label(QWidget* parent, const QPlainTextEdit* editor, const char* name)
{
  auto* label = new QLabel{parent};
  label->setObjectName(name);
  label->setTextFormat(Qt::RichText);
  label->setFont(editor->font());
  label->setTextInteractionFlags(Qt::TextSelectableByMouse);
  const int indent = editor->frameWidth() + static_cast<int>(editor->document()->documentMargin());
  label->setContentsMargins(indent, 1, indent, 1);
  QPalette pal = label->palette();
  pal.setColor(QPalette::WindowText, pal.color(QPalette::PlaceholderText));
  label->setPalette(pal);
  label->setToolTip(QCoreApplication::translate(
    "Window", "Locked. Check Whole file, or turn off View ▸ Lock Frame Lines, to edit it."));
  label->hide();
  return label;
}

/// Edits a frame's title or subtitle in place on its locked opening line,
/// as wide as its text. Return or a click elsewhere keeps a change; Esc
/// discards it.
class HeadField : public QLineEdit
{
public:
  explicit HeadField(QWidget* parent, const char* name) : QLineEdit{parent}
  {
    setObjectName(name);
    setFrame(false);
    // Negative margins undo the line edit's two-pixel inset, so the title
    // sits against its brace as in the file.
    setTextMargins(-2, 0, -2, 0);
    setContentsMargins(0, 0, 0, 0);
    setAttribute(Qt::WA_MacShowFocusRect, false);
    setStyleSheet("QLineEdit { border: none; padding: 0px; margin: 0px; background: transparent; }");
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    QObject::connect(this, &QLineEdit::textChanged, this, [this](const QString&) { fit(); });
    hide();
  }
  /// Shows the text as written, which Esc returns to.
  void show_text(const QString& s)
  {
    written_ = s;
    setText(s);
    setModified(false);
    fit();
  }
  [[nodiscard]] const QString& written() const { return written_; }
  /// Updates what Esc returns to without touching the text being typed.
  void keep_written(const QString& s) { written_ = s; }
  void fit()
  {
    const QFontMetrics m{font()};
    // Room for the text and the cursor, never narrower than "MM".
    setFixedWidth(std::max(m.horizontalAdvance(text()), m.horizontalAdvance(QStringLiteral("MM"))) + 1);
  }
  std::function<void()> on_escape;
  /// Called on focus, so the slide selects what the field edits.
  std::function<void()> on_focus;

protected:
  void focusInEvent(QFocusEvent* e) override
  {
    QLineEdit::focusInEvent(e);
    if (on_focus)
      on_focus();
  }
  void keyPressEvent(QKeyEvent* e) override
  {
    if (e->key() == Qt::Key_Escape)
    {
      setText(written_);
      setModified(false);
      if (on_escape)
        on_escape();
      return;
    }
    QLineEdit::keyPressEvent(e);
  }
  void changeEvent(QEvent* e) override
  {
    QLineEdit::changeEvent(e);
    if (e->type() == QEvent::FontChange)
      fit();
  }

private:
  QString written_;
};

/// Text for a fence label: tabs as the editor shows them, the last
/// newline dropped.
inline QString fence_text(std::string_view bytes)
{
  QString s = qstr(bytes);
  s.replace('\t', "    ");
  s.remove('\r');
  if (s.endsWith('\n'))
    s.chop(1);
  return s;
}

/// Shows a fence label's text with \begin{…}, \end{…} and the outline's
/// commands in bold, as the editor shows them. The plain text stays on
/// the label as the "plainText" property.
inline void set_fence(QLabel* label, const QString& s)
{
  static const QRegularExpression bold{
    R"(\\(?:begin|end)\s*\{[^}]*\}|\\(?:part|section|subsection|subsubsection|frametitle|framesubtitle)\*?(?![A-Za-z@]))"};
  QString html;
  qsizetype at = 0;
  for (auto it = bold.globalMatch(s); it.hasNext();)
  {
    const auto m = it.next();
    html += s.mid(at, m.capturedStart() - at).toHtmlEscaped();
    html += "<b>" + m.captured().toHtmlEscaped() + "</b>";
    at = m.capturedEnd();
  }
  html += s.mid(at).toHtmlEscaped();
  html.replace('\n', "<br>");
  label->setProperty("plainText", s);
  label->setText("<span style=\"white-space:pre\">" + html + "</span>");
}

/// fit_row_button's sizes on macOS, in points: the style's margin outside a
/// push button's bezel, and the room left inside it beside the words.
inline constexpr int row_button_margin = 2;
inline constexpr int row_button_room = 5;

/// Sizes a button on the source's row to its widest "fitTexts" text and its
/// icon. macOS pads push buttons for dialogs, too much for a pane's row.
inline void fit_row_button(QPushButton* b)
{
  const QStringList texts = b->property("fitTexts").toStringList();
  const QString was = b->text();
  int widest = 0;
  const auto* proxy = qobject_cast<const QProxyStyle*>(b->style());
  const QStyle* base = proxy != nullptr && proxy->baseStyle() != nullptr ? proxy->baseStyle() : b->style();
  if (base->name().compare("macos", Qt::CaseInsensitive) == 0)
  {
    const QFontMetrics m = b->fontMetrics();
    for (const QString& t : texts)
      widest = std::max(widest, m.horizontalAdvance(t));
    widest += 2 * (row_button_margin + row_button_room);
    if (!b->icon().isNull())
      widest += b->iconSize().width() + 4;
    b->setFixedWidth(widest);
    return;
  }
  for (const QString& t : texts)
  {
    b->setText(t);
    widest = std::max(widest, b->sizeHint().width());
  }
  b->setText(was);
  b->setMinimumWidth(widest);
}

/// A pane button's tooltip: what a click does, its key, and the button's
/// "counts" property under it, if any.
inline void retip(QAbstractButton* b, const QAction* a)
{
  QString tip = QString{"%1 (%2)"}.arg(a->property(a->isChecked() ? "hideText" : "showText").toString(),
                                       a->property("keyText").toString());
  const QString counts = b->property("counts").toString();
  if (!counts.isEmpty())
    tip += "\n" + counts;
  b->setToolTip(tip);
}

/// A segmented row of buttons replacing `tabs`' hidden tab bar, one per
/// page. Both sidebars use one, so they look alike. `name` names each
/// page's button.
inline QWidget* page_switcher(QTabWidget* tabs, QWidget* parent, const std::function<QString(int)>& name)
{
  tabs->setDocumentMode(true);
  tabs->tabBar()->hide();
  auto* switcher = new QWidget{parent};
  auto* row = new QHBoxLayout{switcher};
  row->setContentsMargins(0, 0, 0, 0);
  row->setSpacing(0);
  auto* group = new QButtonGroup{switcher};
  group->setExclusive(true);
  for (int k = 0; k < tabs->count(); ++k)
  {
    auto* b = new QPushButton{tabs->tabText(k), switcher};
    b->setObjectName(name(k));
    b->setCheckable(true);
    b->setFocusPolicy(Qt::NoFocus);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    const QString radius = k == 0                   ? "border-top-left-radius: 6px; border-bottom-left-radius: 6px;"
                           : k == tabs->count() - 1 ? "border-top-right-radius: 6px; border-bottom-right-radius: 6px;"
                                                    : "";
    b->setStyleSheet(QString{"QPushButton { border: 1px solid palette(mid); %1 padding: 5px 0;"
                             " background: palette(button); }"
                             "QPushButton:checked { background: palette(highlight);"
                             " color: palette(highlighted-text); }"}
                       .arg(radius));
    group->addButton(b, k);
    row->addWidget(b, 1);
  }
  QObject::connect(group, &QButtonGroup::idClicked, tabs, &QTabWidget::setCurrentIndex);
  QObject::connect(tabs, &QTabWidget::currentChanged, group, [group](int k) {
    if (QAbstractButton* b = group->button(k))
      b->setChecked(true);
  });
  if (QAbstractButton* b = group->button(tabs->currentIndex() < 0 ? 0 : tabs->currentIndex()))
    b->setChecked(true);
  return switcher;
}

} // namespace deck::app::kit
