// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// pseudo-ts makes the test language. It reads a Qt Linguist `.ts` file and
// writes one where each translation is its source with the letters accented,
// bracketed and made a third longer. In a window run in this language, text
// not marked for translation stays plain and a label too narrow for longer
// text gets cut off. The window tests look for both.
//
//   pseudo-ts <in.ts> <out.ts>
//   pseudo-ts --forms <context> <in.ts> <out.txt>   (see write_forms)
//
// Placeholders such as `%1`, `%n` and `%L1`, a shortcut's `&` or `&&`, HTML
// tags and entities, TeX commands and line breaks pass through unchanged. The
// libraries' `{}` placeholders have no letters, so they survive too.
#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QString>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

import std;

namespace
{

/// `c` with an accent, when it is a letter that takes one.
QChar accented(QChar c)
{
  static const QString plain = QStringLiteral("aeiouycnAEIOUYCN");
  static const QString marked = QStringLiteral("áéíóúýçñÁÉÍÓÚÝÇÑ");
  const qsizetype at = plain.indexOf(c);
  return at < 0 ? c : marked[at];
}

/// The length of the placeholder at `i` in `source` (%1, %99, %n, %L1);
/// 0 when there is none.
qsizetype placeholder_length(const QString& source, qsizetype i)
{
  if (source[i] != '%' || i + 1 >= source.size())
    return 0;
  qsizetype j = i + 1;
  if (source[j] == 'L')
    ++j;
  if (j < source.size() && source[j] == 'n')
    return j - i + 1;
  qsizetype k = j;
  while (k < source.size() && source[k].isDigit())
    ++k;
  return k > j ? k - i : 0;
}

/// The length of the HTML tag or entity at `i` in `source`, as the text
/// holds it; 0 when there is none.
qsizetype markup_length(const QString& source, qsizetype i)
{
  const QChar c = source[i];
  if (c == '<')
  {
    const qsizetype end = source.indexOf('>', i);
    return end > i ? end - i + 1 : 0;
  }
  if (c != '&')
    return 0;
  const qsizetype semi = source.indexOf(';', i);
  if (semi <= i || semi - i > 8 || !source.mid(i + 1, semi - i - 1).contains(QRegularExpression{"^#?\\w+$"}))
    return 0;
  return semi - i + 1;
}

/// The length of the TeX command at `i` in `source`: the backslash and
/// its letters; 0 when there is none.
qsizetype command_length(const QString& source, qsizetype i)
{
  if (source[i] != '\\')
    return 0;
  qsizetype k = i + 1;
  while (k < source.size() && source[k].isLetter())
    ++k;
  return k - i;
}

/// The pseudo-translation of `source`.
QString pseudo(const QString& source)
{
  QString out;
  qsizetype letters = 0;
  for (qsizetype i = 0; i < source.size(); ++i)
  {
    const QChar c = source[i];
    // A placeholder, an HTML tag or entity, or a TeX command: kept as it is.
    qsizetype kept = placeholder_length(source, i);
    if (kept == 0)
      kept = markup_length(source, i);
    if (kept == 0)
      kept = command_length(source, i);
    if (kept > 0)
    {
      out += source.mid(i, kept);
      i += kept - 1;
      continue;
    }
    // Keep a shortcut's `&`; the letter after it is treated like any other.
    if (c == '&')
    {
      out += c;
      continue;
    }
    if (c.isLetter())
      ++letters;
    out += accented(c);
  }
  // Pad by a third of the letters, at least two, inside the brackets.
  const qsizetype more = std::max<qsizetype>(2, (letters + 2) / 3);
  return QStringLiteral("[") + out + QString(more, QChar{0x00B7}) + QStringLiteral("]");
}


/// Write the source strings of `context` one per line, with `\` and line
/// breaks escaped as `\\` and `\n`. The window reads the libraries' message
/// forms, context `Messages`, from this file.
int write_forms(const QString& context, QFile& in, QFile& out)
{
  QXmlStreamReader r{&in};
  QStringList lines;
  QString current;
  while (!r.atEnd())
  {
    r.readNext();
    if (!r.isStartElement())
      continue;
    if (r.name() == u"name")
    {
      current = r.readElementText();
    }
    else if (r.name() == u"source" && current == context)
    {
      QString s = r.readElementText(QXmlStreamReader::IncludeChildElements);
      s.replace('\\', QStringLiteral("\\\\"));
      s.replace('\n', QStringLiteral("\\n"));
      if (!lines.contains(s))
        lines << s;
    }
  }
  if (r.hasError())
  {
    std::println(std::cerr, "pseudo-ts: {}", r.errorString().toStdString());
    return 1;
  }
  out.write(lines.join('\n').toUtf8());
  out.write("\n");
  return 0;
}

/// State while copying a message. `depth_in_translation` counts how deep the
/// reader is inside an existing translation, which is skipped.
struct Writing
{
  QString source;
  bool numerus{false};
  int depth_in_translation{0};
};

/// Copy the element `r` starts, skipping any existing translation; copy_end
/// writes a new one.
void copy_start(QXmlStreamReader& r, QXmlStreamWriter& w, Writing& at)
{
  const auto name = r.name();
  if (at.depth_in_translation > 0)
  {
    ++at.depth_in_translation;
    return;
  }
  if (name == u"TS")
  {
    w.writeStartElement(QStringLiteral("TS"));
    w.writeAttribute(QStringLiteral("version"), QStringLiteral("2.1"));
    // English has the two plural forms copy_end writes.
    w.writeAttribute(QStringLiteral("language"), QStringLiteral("en"));
    w.writeAttribute(QStringLiteral("sourcelanguage"), QStringLiteral("en"));
    return;
  }
  if (name == u"translation")
  {
    at.depth_in_translation = 1;
    return;
  }
  if (name == u"message")
  {
    at.numerus = r.attributes().value(u"numerus") == u"yes";
    at.source.clear();
  }
  w.writeStartElement(name.toString());
  w.writeAttributes(r.attributes());
  if (name == u"source")
  {
    at.source = r.readElementText(QXmlStreamReader::IncludeChildElements);
    w.writeCharacters(at.source);
    w.writeEndElement();
  }
  else if (name == u"comment" || name == u"extracomment" || name == u"translatorcomment" || name == u"name")
  {
    w.writeCharacters(r.readElementText(QXmlStreamReader::IncludeChildElements));
    w.writeEndElement();
  }
}

/// Close the element `r` ends, giving a message its pseudo-translation first.
void copy_end(QXmlStreamReader& r, QXmlStreamWriter& w, Writing& at)
{
  const auto name = r.name();
  if (at.depth_in_translation > 0)
  {
    --at.depth_in_translation;
    return;
  }
  if (name == u"message")
  {
    w.writeStartElement(QStringLiteral("translation"));
    if (at.numerus)
    {
      w.writeTextElement(QStringLiteral("numerusform"), pseudo(at.source));
      w.writeTextElement(QStringLiteral("numerusform"), pseudo(at.source));
    }
    else
    {
      w.writeCharacters(pseudo(at.source));
    }
    w.writeEndElement();
  }
  w.writeEndElement();
}

/// Copy `in` to `out`, replacing every translation with a pseudo-translation.
int write_pseudo(QFile& in, QFile& out, const char* in_name)
{
  QXmlStreamReader r{&in};
  QXmlStreamWriter w{&out};
  w.setAutoFormatting(true);
  w.writeStartDocument();
  w.writeDTD(QStringLiteral("<!DOCTYPE TS>"));
  Writing at;
  while (!r.atEnd())
  {
    r.readNext();
    if (r.isStartElement())
      copy_start(r, w, at);
    else if (r.isEndElement())
      copy_end(r, w, at);
  }
  w.writeEndDocument();
  if (r.hasError())
  {
    std::println(std::cerr, "pseudo-ts: {}: {}", in_name, r.errorString().toStdString());
    return 1;
  }
  return 0;
}

/// Run the tool and return its exit status.
int run_tool(int argc, char** argv)
{
  QCoreApplication app{argc, argv};
  const bool forms = argc == 5 && std::string_view{argv[1]} == "--forms";
  if (argc != 3 && !forms)
  {
    std::println(std::cerr, "usage: pseudo-ts <in.ts> <out.ts>\n       pseudo-ts --forms <context> <in.ts> <out.txt>");
    return 2;
  }
  const char* in_name = argv[forms ? 3 : 1];
  const char* out_name = argv[forms ? 4 : 2];
  QFile in{QString::fromLocal8Bit(in_name)};
  if (!in.open(QIODevice::ReadOnly))
  {
    std::println(std::cerr, "pseudo-ts: cannot read {}", in_name);
    return 1;
  }
  QFile out{QString::fromLocal8Bit(out_name)};
  if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
  {
    std::println(std::cerr, "pseudo-ts: cannot write {}", out_name);
    return 1;
  }
  if (forms)
    return write_forms(QString::fromLocal8Bit(argv[2]), in, out);
  return write_pseudo(in, out, in_name);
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
    std::println(std::cerr, "pseudo-ts: {}", e.what());
    return 1;
  }
}
