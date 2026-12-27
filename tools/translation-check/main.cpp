// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// translation-check covers what Qt's tools do not check in our translations.
//
//   translation-check --counts <source.ts> <out.txt> <lang.ts>...
//     Writes `<locale> <words> <translated> <reviewed>` for each language,
//     with the locale taken from the file name. `words` counts every string
//     in `source.ts`, `translated` those the language's file has text for,
//     and `reviewed` those a person accepted. Linguist keeps a translation
//     unfinished until someone accepts it, and as of Qt 6.12 its AI
//     translation leaves its text unfinished too, so unaccepted text is an
//     unreviewed draft.
//
//   translation-check --placeholders <lang.ts>...
//     The libraries' messages, context `Messages`, take their values at `{}`
//     or by number at `{0}`, `{1}`, which lcheck does not know; it checks
//     `%1`. Each translation must take every value of its source at least
//     once and no other. Exits 1 and names each translation that does not.
//
//   translation-check --new <template.ts> <locale>
//     Writes a new language's file beside the template, with its language set.
//
//   translation-check --export <lang.ts> <out.tsv> [--all]
//     Writes a language's unreviewed words, or every word with --all, to an
//     exchange file, described below, for drafting in bulk or for a reviewer
//     without Qt Linguist.
//
//   translation-check --import <lang.ts> <in.tsv>
//     Writes an exchange file's rows back into the language's file.
//
//   translation-check --languages <source.ts> <Qt's translations folder> <lang.ts>...
//     Reports what a person adding or keeping a language can get wrong, with
//     the fix: a file name with a locale Qt does not know, a `language` on the
//     `<TS>` line that is missing or differs from the file name, and a file
//     behind the source. A copy of the starter file has no `language`, and
//     lupdate fills it in only for files it creates. A language with no
//     `qtbase_<locale>.qm` in Qt gets a note, not a failure. Exits 1 when
//     anything is wrong.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QString>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

import std;

namespace
{

struct Message
{
  QString context;
  QString source;
  /// The `<comment>`, tr()'s second argument. With the context and source,
  /// it identifies the message.
  QString comment;
  /// The translators' note (`<extracomment>`, a `//:` line).
  QString note;
  /// Whether it takes a count (`numerus="yes"`) and has plural forms.
  bool numerus{false};
  /// One text, or one per plural form.
  QStringList translations;
  /// The translation's `type`: empty when accepted, `unfinished`, or
  /// `obsolete` or `vanished` once the source drops the message.
  QString type;
};

/// A `<translation>`'s `numerusform`s, or its plain text as the only form.
struct TranslationText
{
  QStringList forms;
  bool plural{false};
};

/// Read the `<translation>` `r` is at, to its end.
TranslationText read_translation(QXmlStreamReader& r)
{
  TranslationText out;
  QString text;
  while (!r.atEnd())
  {
    r.readNext();
    if (r.isStartElement() && r.name() == u"numerusform")
    {
      out.plural = true;
      out.forms << r.readElementText();
    }
    else if (r.isCharacters())
    {
      text += r.text();
    }
    else if (r.isEndElement() && r.name() == u"translation")
    {
      break;
    }
  }
  if (!out.plural)
    out.forms = {text};
  return out;
}

/// The messages of a `.ts` file; nothing when it cannot be read.
std::optional<std::vector<Message>> read_ts(const QString& name)
{
  QFile file{name};
  if (!file.open(QIODevice::ReadOnly))
    return std::nullopt;
  std::vector<Message> out;
  QXmlStreamReader r{&file};
  QString context;
  Message m;
  while (!r.atEnd())
  {
    r.readNext();
    if (!r.isStartElement())
      continue;
    const auto tag = r.name();
    if (tag == u"name")
    {
      context = r.readElementText();
    }
    else if (tag == u"message")
    {
      m = Message{};
      m.context = context;
      m.numerus = r.attributes().value(u"numerus") == u"yes";
    }
    else if (tag == u"source")
    {
      m.source = r.readElementText();
    }
    else if (tag == u"comment")
    {
      m.comment = r.readElementText();
    }
    else if (tag == u"extracomment")
    {
      m.note = r.readElementText();
    }
    else if (tag == u"translation")
    {
      m.type = r.attributes().value(u"type").toString();
      m.translations << read_translation(r).forms;
      out.push_back(m);
    }
  }
  if (r.hasError())
  {
    std::println(std::cerr, "translation-check: {}: {}", name.toStdString(), r.errorString().toStdString());
    return std::nullopt;
  }
  return out;
}

/// `read_ts`, printing an error when the file cannot be read.
std::optional<std::vector<Message>> read_ts_or_say(const QString& name)
{
  auto messages = read_ts(name);
  if (!messages)
    std::println(std::cerr, "translation-check: cannot read {}", name.toStdString());
  return messages;
}

/// Whether `m` has text in every form.
bool has_text(const Message& m)
{
  return !m.translations.isEmpty() &&
         std::ranges::all_of(m.translations, [](const QString& t) { return !t.trimmed().isEmpty(); });
}

/// The locale in a language file's name (`beamer-builder_pt_BR.ts`: `pt_BR`).
QString file_locale(const QString& name)
{
  const QString base = QFileInfo{name}.completeBaseName();
  return base.mid(base.indexOf('_') + 1);
}

int counts(const QString& source_name, const QString& out_name, const QStringList& languages)
{
  const auto source = read_ts_or_say(source_name);
  if (!source)
    return 1;
  std::set<std::pair<QString, QString>> words;
  for (const Message& m : *source)
    words.emplace(m.context, m.source);
  QString out;
  for (const QString& name : languages)
  {
    const auto messages = read_ts_or_say(name);
    if (!messages)
      return 1;
    const QString locale = file_locale(name);
    std::size_t translated = 0;
    std::size_t reviewed = 0;
    for (const Message& m : *messages)
    {
      if (m.type == u"obsolete" || m.type == u"vanished" || !words.contains({m.context, m.source}))
        continue;
      if (!has_text(m))
        continue;
      ++translated;
      if (m.type.isEmpty())
        ++reviewed;
    }
    out += QString{"%1 %2 %3 %4\n"}.arg(locale).arg(words.size()).arg(translated).arg(reviewed);
  }
  QFile file{out_name};
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
  {
    std::println(std::cerr, "translation-check: cannot write {}", out_name.toStdString());
    return 1;
  }
  file.write(out.toUtf8());
  return 0;
}

/// How many `{…}` placeholders a source message has, matched the way the
/// window matches them.
int values_in_source(const QString& source)
{
  static const QRegularExpression placeholder{"\\{[^{}]*\\}"};
  int n = 0;
  for (auto it = placeholder.globalMatch(source); it.hasNext(); it.next())
    ++n;
  return n;
}

/// The values a translation takes, as the window fills them. `{}` takes the
/// next in order; `{2}` or `{2:…}` takes one by number.
std::set<int> values_taken(const QString& translation)
{
  std::set<int> out;
  int next = 0;
  for (qsizetype i = 0; i < translation.size(); ++i)
  {
    if (translation[i] != '{')
      continue;
    const qsizetype close = translation.indexOf('}', i);
    if (close < 0)
      break;
    const QString inside = translation.mid(i + 1, close - i - 1);
    bool numbered = false;
    const int n = inside.section(':', 0, 0).toInt(&numbered);
    out.insert(numbered ? n : next++);
    i = close;
  }
  return out;
}

int placeholders(const QStringList& languages)
{
  int failures = 0;
  for (const QString& name : languages)
  {
    const auto messages = read_ts_or_say(name);
    if (!messages)
      return 1;
    for (const Message& m : *messages)
    {
      if (m.context != u"Messages" || m.type == u"obsolete" || m.type == u"vanished")
        continue;
      const int values = values_in_source(m.source);
      for (const QString& t : m.translations)
      {
        if (t.trimmed().isEmpty())
          continue;
        std::set<int> wanted;
        for (int v = 0; v < values; ++v)
          wanted.insert(v);
        if (values_taken(t) == wanted)
          continue;
        ++failures;
        std::println("{}: the values of the source ({}) are not each taken once at least\n"
                     "    Source:      {}\n    Translation: {}",
                     QFileInfo{name}.fileName().toStdString(), values, m.source.toStdString(), t.toStdString());
      }
    }
  }
  if (failures > 0)
  {
    std::println("{} translation(s) of the libraries' messages lose or invent a value.", failures);
    return 1;
  }
  std::println("every value kept");
  return 0;
}

/// The `language` written on a `.ts` file's `<TS>` line; empty when there
/// is none, nothing when the file cannot be read.
std::optional<QString> ts_language(const QString& name)
{
  QFile file{name};
  if (!file.open(QIODevice::ReadOnly))
    return std::nullopt;
  QXmlStreamReader r{&file};
  while (!r.atEnd())
  {
    r.readNext();
    if (r.isStartElement() && r.name() == u"TS")
      return r.attributes().value(u"language").toString();
  }
  return QString{};
}

/// The words of a `.ts` file, by context and source.
using Words = std::set<std::pair<QString, QString>>;

/// How many of `words` are missing from `messages`, and how many live words
/// of `messages` are not in `words`.
std::pair<std::size_t, std::size_t> missing_and_extra(const Words& words, const std::vector<Message>& messages)
{
  Words has;
  for (const Message& m : messages)
    if (m.type != u"obsolete" && m.type != u"vanished")
      has.emplace(m.context, m.source);
  std::size_t missing = 0;
  std::size_t extra = 0;
  for (const auto& w : words)
    missing += has.contains(w) ? 0U : 1U;
  for (const auto& h : has)
    extra += words.contains(h) ? 0U : 1U;
  return {missing, extra};
}

/// Print the problems of the language file `name` and return how many;
/// nothing when it cannot be read.
std::optional<int> language_problems(const QString& name, const Words& words, const QString& qt_translations,
                                     bool qt_has_any)
{
  const std::string file = QFileInfo{name}.fileName().toStdString();
  const QString locale = file_locale(name);
  const QLocale wanted{locale};
  // QLocale gives "C" for a name it does not know. The language code must
  // also map back to itself, so "sp" is not read as some other language.
  if (wanted.language() == QLocale::C || wanted.language() == QLocale::AnyLanguage ||
      QLocale::languageToCode(wanted.language()) != locale.section('_', 0, 0))
  {
    std::println("{}: \"{}\" is not a locale Qt knows; name the file with one, as `es`, `pt_BR` or `zh_CN`", file,
                 locale.toStdString());
    return 1;
  }
  const auto written = ts_language(name);
  const auto messages = read_ts(name);
  if (!written || !messages)
    return std::nullopt;
  int failures = 0;
  const QLocale says{*written};
  const bool territory_named = locale.contains('_');
  if (written->isEmpty() || says.language() != wanted.language() ||
      (territory_named && says.territory() != wanted.territory()))
  {
    ++failures;
    std::println("{}: its <TS> line says language=\"{}\"; write language=\"{}\" there, as its name says "
                 "(Qt's tools take the plural forms from it)",
                 file, written->toStdString(), locale.toStdString());
  }
  if (const auto [missing, extra] = missing_and_extra(words, *messages); missing > 0 || extra > 0)
  {
    ++failures;
    std::println("{}: behind the source ({} word(s) missing, {} no longer used); run "
                 "cmake --build <build> --target update_translations, and keep what it changes",
                 file, missing, extra);
  }
  // Qt's own words, such as OK and Cancel, get a note, not a failure.
  if (qt_has_any && !QFile::exists(QDir{qt_translations}.filePath(QString{"qtbase_%1.qm"}.arg(locale))) &&
      !QFile::exists(QDir{qt_translations}.filePath(QString{"qtbase_%1.qm"}.arg(locale.section('_', 0, 0)))))
    std::println("note: {}: Qt has no translation of its own words for {}; its buttons and dialogs stay in English",
                 file, locale.toStdString());
  return failures;
}

int languages(const QString& source_name, const QString& qt_translations, const QStringList& files)
{
  const auto source = read_ts_or_say(source_name);
  if (!source)
    return 1;
  Words words;
  for (const Message& m : *source)
    words.emplace(m.context, m.source);
  const bool qt_has_any = !QDir{qt_translations}.entryList({"qtbase_*.qm"}, QDir::Files).isEmpty();
  int failures = 0;
  for (const QString& name : files)
  {
    const std::optional<int> problems = language_problems(name, words, qt_translations, qt_has_any);
    if (!problems)
    {
      std::println(std::cerr, "translation-check: cannot read {}", name.toStdString());
      return 1;
    }
    failures += *problems;
  }
  if (failures > 0)
  {
    std::println("{} problem(s) with the language files.", failures);
    return 1;
  }
  std::println("every language file in order");
  return 0;
}

// The exchange file is tab-separated with one row per form, so a reviewer
// without Qt Linguist can open it in a spreadsheet.
//   context  source  comment  note  form  translation  state
// `form` is the plural form's number, empty for a word without plurals, and
// `state` is `draft` or `reviewed`. Tabs, newlines, returns and backslashes
// in a field are written \t, \n, \r and \\.

QString escaped(QString t)
{
  t.replace('\\', "\\\\");
  t.replace('\t', "\\t");
  t.replace('\n', "\\n");
  t.replace('\r', "\\r");
  return t;
}

QString unescaped(const QString& t)
{
  QString out;
  for (qsizetype i = 0; i < t.size(); ++i)
  {
    if (t[i] != '\\' || i + 1 == t.size())
    {
      out += t[i];
      continue;
    }
    const QChar next = t[++i];
    out += next == 't' ? QChar{'\t'} : next == 'n' ? QChar{'\n'} : next == 'r' ? QChar{'\r'} : next;
  }
  return out;
}

constexpr std::string_view exchange_header = "context\tsource\tcomment\tnote\tform\ttranslation\tstate";

/// Write the unreviewed words of `lang`, or all of them with `all`, to
/// `out_name` as exchange rows.
int export_words(const QString& lang, const QString& out_name, bool all)
{
  const auto messages = read_ts_or_say(lang);
  if (!messages)
    return 1;
  QString out = QString::fromUtf8(exchange_header) + '\n';
  std::size_t rows = 0;
  for (const Message& m : *messages)
  {
    if (m.type == u"obsolete" || m.type == u"vanished")
      continue;
    if (!all && m.type.isEmpty())
      continue;
    // Number a plural's forms even in a language with only one, such as
    // Chinese; otherwise an empty form there is not matched back.
    const bool plural = m.numerus;
    for (qsizetype k = 0; k < m.translations.size(); ++k)
    {
      out += QStringList{escaped(m.context),
                         escaped(m.source),
                         escaped(m.comment),
                         escaped(m.note),
                         plural ? QString::number(k) : QString{},
                         escaped(m.translations[k]),
                         m.type.isEmpty() ? QString{"reviewed"} : QString{"draft"}}
               .join('\t') +
             '\n';
      ++rows;
    }
  }
  QFile file{out_name};
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
  {
    std::println(std::cerr, "translation-check: cannot write {}", out_name.toStdString());
    return 1;
  }
  file.write(out.toUtf8());
  std::println("{} row(s) of {} written to {}", rows, lang.toStdString(), out_name.toStdString());
  return 0;
}

/// A row of the exchange file, as `--import` takes it.
struct Row
{
  QString text;
  bool reviewed{false};
  bool used{false};
};

/// The rows with a translation, by context, source, comment and form.
using Rows = std::map<std::tuple<QString, QString, QString, QString>, Row>;

/// The rows of the exchange file `in_name`. Prints an error and returns
/// nothing when it cannot be read or a row is short.
std::optional<Rows> read_rows(const QString& in_name)
{
  QFile in{in_name};
  if (!in.open(QIODevice::ReadOnly))
  {
    std::println(std::cerr, "translation-check: cannot read {}", in_name.toStdString());
    return std::nullopt;
  }
  Rows rows;
  const QStringList lines = QString::fromUtf8(in.readAll()).split('\n');
  for (qsizetype n = 1; n < lines.size(); ++n)
  {
    QString line = lines[n];
    if (line.endsWith('\r'))
      line.chop(1);
    if (line.isEmpty())
      continue;
    const QStringList f = line.split('\t');
    if (f.size() < 7)
    {
      std::println("{}:{}: {} field(s), not 7", in_name.toStdString(), n + 1, f.size());
      return std::nullopt;
    }
    if (f[5].isEmpty())
      continue;
    rows[{unescaped(f[0]), unescaped(f[1]), unescaped(f[2]), f[4]}] = {unescaped(f[5]), f[6] == u"reviewed", false};
  }
  return rows;
}

/// The reader's place in the `.ts` file: the current message's context,
/// source and comment, and the element being read.
struct Place
{
  QString context;
  QString source;
  QString comment;
  QString element;
};

/// Update `at` from the token `r` is at.
void track(const QXmlStreamReader& r, Place& at)
{
  if (r.isStartElement())
    at.element = r.name().toString();
  if (r.isStartElement() && r.name() == u"message")
  {
    at.source.clear();
    at.comment.clear();
  }
  if (r.isCharacters() && at.element == u"name")
    at.context += r.text();
  if (r.isStartElement() && r.name() == u"name")
    at.context.clear();
  if (r.isCharacters() && at.element == u"source")
    at.source += r.text();
  if (r.isCharacters() && at.element == u"comment")
    at.comment += r.text();
  if (r.isEndElement())
    at.element.clear();
}

/// Whether the rows set any of a translation's forms, and whether every
/// form is then reviewed.
struct RowsTaken
{
  bool changed{false};
  bool all_reviewed{true};
};

/// Set `t`'s forms from the rows that name them, and mark those rows used.
RowsTaken take_rows(TranslationText& t, const QString& type, const Place& at, Rows& rows)
{
  RowsTaken out;
  if (type == u"obsolete" || type == u"vanished")
    return out;
  for (qsizetype k = 0; k < t.forms.size(); ++k)
  {
    auto it = rows.find({at.context, at.source, at.comment, t.plural ? QString::number(k) : QString{}});
    // A language's only plural form may come in a row without a number.
    if (it == rows.end() && t.plural && t.forms.size() == 1)
      it = rows.find({at.context, at.source, at.comment, QString{}});
    if (it == rows.end())
    {
      out.all_reviewed = out.all_reviewed && type.isEmpty();
      continue;
    }
    it->second.used = true;
    t.forms[k] = it->second.text;
    out.all_reviewed = out.all_reviewed && it->second.reviewed;
    out.changed = true;
  }
  return out;
}

/// Write the translation `t` with its old attributes, except that `type`
/// becomes `new_type`, or is dropped when that is empty.
void write_translation(QXmlStreamWriter& w, const QXmlStreamAttributes& attributes, const QString& new_type,
                       const TranslationText& t)
{
  w.writeStartElement("translation");
  for (const QXmlStreamAttribute& a : attributes)
    if (a.name() != u"type")
      w.writeAttribute(a.qualifiedName().toString(), a.value().toString());
  if (!new_type.isEmpty())
    w.writeAttribute("type", new_type);
  if (t.plural)
  {
    for (const QString& form : t.forms)
    {
      w.writeCharacters("\n            ");
      w.writeTextElement("numerusform", form);
    }
    w.writeCharacters("\n        ");
  }
  else
  {
    w.writeCharacters(t.forms.front());
  }
  w.writeEndElement();
}

/// Read the whole translation `r` is at and write it to `w`, updated from
/// the rows. Returns whether the rows changed it.
bool rewrite_translation(QXmlStreamReader& r, QXmlStreamWriter& w, const Place& at, Rows& rows)
{
  const QXmlStreamAttributes attributes = r.attributes();
  const QString type = attributes.value(u"type").toString();
  TranslationText t = read_translation(r);
  const RowsTaken taken = take_rows(t, type, at, rows);
  const QString new_type = !taken.changed ? type : taken.all_reviewed ? QString{} : QString{"unfinished"};
  write_translation(w, attributes, new_type, t);
  return taken.changed;
}

/// Print up to ten rows that name no word of the file; returns how many.
std::size_t unused_rows(const Rows& rows, const QString& in_name)
{
  std::size_t unknown = 0;
  for (const auto& [key, row] : rows)
    if (!row.used)
    {
      if (++unknown <= 10)
        std::println("{}: no word \"{}\" in context {}{}", in_name.toStdString(), std::get<1>(key).toStdString(),
                     std::get<0>(key).toStdString(),
                     std::get<3>(key).isEmpty() ? std::string{} : " (form " + std::get<3>(key).toStdString() + ")");
    }
  return unknown;
}

/// Write the rows of `in_name` into `lang`. Each row with a translation sets
/// that form, marked `unfinished` unless its state is `reviewed`. If a row
/// names no word of the file, nothing is written and the exit status is 1.
/// Run update_translations afterward so lupdate lays the file out again.
int import_words(const QString& lang, const QString& in_name)
{
  std::optional<Rows> rows = read_rows(in_name);
  if (!rows)
    return 1;
  QFile file{lang};
  if (!file.open(QIODevice::ReadOnly))
  {
    std::println(std::cerr, "translation-check: cannot read {}", lang.toStdString());
    return 1;
  }
  QByteArray written;
  QXmlStreamReader r{&file};
  QXmlStreamWriter w{&written};
  Place at;
  std::size_t set = 0;
  while (!r.atEnd())
  {
    r.readNext();
    track(r, at);
    if (!(r.isStartElement() && r.name() == u"translation"))
    {
      w.writeCurrentToken(r);
      continue;
    }
    if (rewrite_translation(r, w, at, *rows))
      ++set;
    at.element.clear();
  }
  if (r.hasError())
  {
    std::println(std::cerr, "translation-check: {}: {}", lang.toStdString(), r.errorString().toStdString());
    return 1;
  }
  if (const std::size_t unknown = unused_rows(*rows, in_name); unknown > 0)
  {
    std::println("{} row(s) name no word of {}: nothing written", unknown, lang.toStdString());
    return 1;
  }
  file.close();
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
  {
    std::println(std::cerr, "translation-check: cannot write {}", lang.toStdString());
    return 1;
  }
  file.write(written);
  std::println("{} word(s) of {} set from {}", set, lang.toStdString(), in_name.toStdString());
  return 0;
}

/// Write `beamer-builder_<locale>.ts` beside the template: a copy with
/// `language="<locale>"` on its `<TS>` line, where Qt's tools get the plural
/// forms. Refuses a locale Qt does not know or an existing file. Run
/// refresh_translations afterward.
int new_language(const QString& template_name, const QString& locale)
{
  const QLocale wanted{locale};
  if (wanted.language() == QLocale::C || wanted.language() == QLocale::AnyLanguage ||
      QLocale::languageToCode(wanted.language()) != locale.section('_', 0, 0))
  {
    std::println("\"{}\" is not a locale Qt knows; write one as `es`, `pt_BR` or `zh_CN`", locale.toStdString());
    return 1;
  }
  QFile in{template_name};
  if (!in.open(QIODevice::ReadOnly))
  {
    std::println(std::cerr, "translation-check: cannot read {}", template_name.toStdString());
    return 1;
  }
  QString text = QString::fromUtf8(in.readAll());
  const QRegularExpression ts{R"re(<TS version="([^"]*)"[^>]*>)re"};
  const auto found = ts.match(text);
  if (!found.hasMatch())
  {
    std::println("{}: no <TS> line", template_name.toStdString());
    return 1;
  }
  text.replace(found.capturedStart(), found.capturedLength(),
               QString{R"re(<TS version="%1" language="%2">)re"}.arg(found.captured(1), locale));
  const QString name =
    QFileInfo{template_name}.dir().filePath(QFileInfo{template_name}.completeBaseName() + "_" + locale + ".ts");
  if (QFile::exists(name))
  {
    std::println("{} is there already", name.toStdString());
    return 1;
  }
  QFile out{name};
  if (!out.open(QIODevice::WriteOnly))
  {
    std::println(std::cerr, "translation-check: cannot write {}", name.toStdString());
    return 1;
  }
  out.write(text.toUtf8());
  std::println("{} made; run cmake --build <build> --target refresh_translations", name.toStdString());
  return 0;
}

/// Run the tool and return its exit status.
int run_tool(int argc, char** argv)
{
  QCoreApplication app{argc, argv};
  const QStringList args = QCoreApplication::arguments().mid(1);
  if (args.size() >= 3 && args[0] == u"--counts")
    return counts(args[1], args[2], args.mid(3));
  if (args.size() >= 2 && args[0] == u"--placeholders")
    return placeholders(args.mid(1));
  if (args.size() >= 3 && args[0] == u"--languages")
    return languages(args[1], args[2], args.mid(3));
  if ((args.size() == 3 || args.size() == 4) && args[0] == u"--export")
    return export_words(args[1], args[2], args.size() == 4 && args[3] == u"--all");
  if (args.size() == 3 && args[0] == u"--import")
    return import_words(args[1], args[2]);
  if (args.size() == 3 && args[0] == u"--new")
    return new_language(args[1], args[2]);
  std::println(std::cerr, "usage: translation-check --counts <source.ts> <out.txt> <lang.ts>...\n"
                          "       translation-check --placeholders <lang.ts>...\n"
                          "       translation-check --languages <source.ts> <Qt's translations folder> <lang.ts>...\n"
                          "       translation-check --export <lang.ts> <out.tsv> [--all]\n"
                          "       translation-check --import <lang.ts> <in.tsv>\n"
                          "       translation-check --new <template.ts> <locale>");
  return 2;
}

} // namespace

int main(int argc, char** argv)
{
  try
  {
    return run_tool(argc, argv);
  }
  catch (const std::exception& e)
  {
    std::println(std::cerr, "translation-check: {}", e.what());
    return 1;
  }
}
