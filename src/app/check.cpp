// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// `beamer-builder --check` tests an installed copy from inside it, so that
// a broken package fails a test or a release step instead of a user's first
// start. It looks only where the installed app looks, never in the build or
// source tree.
#include "check.hpp"

#include "window.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QLabel>
#include <QList>
#include <QProcess>
#include <QSize>
#include <QTemporaryDir>
#include <QTimer>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__linux__)
#include <link.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
// windows.h first: psapi.h uses its types and includes nothing itself.
#include <windows.h>

#include <psapi.h>
#endif

import std;
import deck.engine;
import deck.pdf;

namespace deck::app
{

namespace
{

struct Checks
{
  int failed{0};

  void ok(std::string_view what) { std::println("ok      {}", what); }
  void fail(std::string_view what, std::string_view why)
  {
    ++failed;
    std::println("FAILED  {}: {}", what, why);
  }
  void expect(bool good, std::string_view what, std::string_view why)
  {
    if (good)
      ok(what);
    else
      fail(what, why);
  }
};

/// The installed copy's root: the .app bundle on macOS, else the prefix above `bin`.
QString installed_root()
{
  const QDir app{QCoreApplication::applicationDirPath()};
#if defined(__APPLE__)
  return QDir::cleanPath(app.filePath("../.."));
#else
  return QDir::cleanPath(app.filePath(".."));
#endif
}

/// Where the install puts the app's own files (CMakeLists.txt, install()).
QString resources_folder()
{
  const QDir app{QCoreApplication::applicationDirPath()};
#if defined(__APPLE__)
  return QDir::cleanPath(app.filePath("../Resources"));
#else
  return QDir::cleanPath(app.filePath("../share/beamer-builder"));
#endif
}

/// Paths of the libraries this process has loaded; empty on other platforms.
std::vector<std::string> loaded_libraries()
{
  std::vector<std::string> out;
#if defined(__APPLE__)
  const std::uint32_t n = _dyld_image_count();
  for (std::uint32_t i = 0; i < n; ++i)
    if (const char* name = _dyld_get_image_name(i))
      out.emplace_back(name);
#elif defined(__linux__)
  dl_iterate_phdr(
    [](dl_phdr_info* info, std::size_t, void* data) {
      if (info->dlpi_name != nullptr && info->dlpi_name[0] != '\0')
        static_cast<std::vector<std::string>*>(data)->emplace_back(info->dlpi_name);
      return 0;
    },
    &out);
#elif defined(_WIN32)
  std::array<HMODULE, 2048> modules{};
  DWORD needed = 0;
  if (K32EnumProcessModules(GetCurrentProcess(), modules.data(), static_cast<DWORD>(sizeof(modules)), &needed))
  {
    const std::size_t n = std::min<std::size_t>(needed / sizeof(HMODULE), modules.size());
    for (std::size_t i = 0; i < n; ++i)
    {
      std::array<wchar_t, 4096> name{};
      const DWORD length = GetModuleFileNameW(modules[i], name.data(), static_cast<DWORD>(name.size()));
      if (length > 0)
        out.push_back(QDir::fromNativeSeparators(QString::fromWCharArray(name.data(), static_cast<qsizetype>(length)))
                        .toStdString());
    }
  }
#endif
  return out;
}

/// Whether `path` is inside `prefix`, which ends in a slash. Case-insensitive
/// on Windows, as its file system is.
bool under(std::string_view path, std::string_view prefix)
{
#if defined(_WIN32)
  return QString::fromUtf8(path.data(), static_cast<qsizetype>(path.size()))
    .startsWith(QString::fromUtf8(prefix.data(), static_cast<qsizetype>(prefix.size())), Qt::CaseInsensitive);
#else
  return path.starts_with(prefix);
#endif
}

/// Whether `path` is a system library rather than one from Homebrew, another
/// Qt or a TeX elsewhere on the computer.
bool system_library(std::string_view path)
{
#if defined(__APPLE__)
  return under(path, "/usr/lib/") || under(path, "/System/");
#elif defined(_WIN32)
  std::array<wchar_t, 1024> windows{};
  const UINT length = GetWindowsDirectoryW(windows.data(), static_cast<UINT>(windows.size()));
  const std::string folder =
    QDir::fromNativeSeparators(QString::fromWCharArray(windows.data(), static_cast<qsizetype>(length))).toStdString() +
    "/";
  return length > 0 && under(path, folder);
#else
  // No folder: the kernel's own, linux-vdso.
  return !path.contains('/') || under(path, "/lib/") || under(path, "/lib64/") || under(path, "/usr/lib/") ||
         under(path, "/usr/lib64/");
#endif
}

/// A PDF of one 100×50 page whose left half is blue, as in `render_tests`.
std::string half_blue_pdf()
{
  const std::string content = "0 0 1 rg 0 0 50 50 re f\n";
  const std::vector<std::string> objects{
    "<< /Type /Catalog /Pages 2 0 R >>",
    "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
    "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 50] /Contents 4 0 R >>",
    std::format("<< /Length {} >>\nstream\n{}endstream", content.size(), content),
  };
  std::string out = "%PDF-1.4\n";
  std::vector<std::size_t> offsets;
  for (std::size_t i = 0; i < objects.size(); ++i)
  {
    offsets.push_back(out.size());
    out += std::format("{} 0 obj\n{}\nendobj\n", i + 1, objects[i]);
  }
  const std::size_t xref = out.size();
  out += std::format("xref\n0 {}\n0000000000 65535 f \n", objects.size() + 1);
  for (const std::size_t o : offsets)
    out += std::format("{:010} 00000 n \n", o);
  out += std::format("trailer\n<< /Size {} /Root 1 0 R >>\nstartxref\n{}\n%%EOF\n", objects.size() + 1, xref);
  return out;
}

void check_files(Checks& c)
{
  const QDir resources{resources_folder()};
  c.expect(QFileInfo::exists(resources.filePath("templates/kmbeamer")), "the templates the app carries",
           std::format("no templates/kmbeamer in {}", resources.path().toStdString()));
  c.expect(QFileInfo::exists(resources.filePath("licenses/README.md")) &&
             QFileInfo::exists(resources.filePath("licenses/LICENSE")),
           "the license texts", std::format("no licenses/README.md and LICENSE in {}", resources.path().toStdString()));
}

/// The window's icon from the built-in resources and, on macOS, the bundle
/// icon that Finder and the Dock show.
void check_icon(Checks& c)
{
  const QList<QSize> sizes = QGuiApplication::windowIcon().availableSizes();
  bool good = sizes.contains(QSize{16, 16}) && sizes.contains(QSize{512, 512});
  std::string why = std::format("the window's icon has {} sizes", sizes.size());
#if defined(__APPLE__)
  const QString icns = QDir{resources_folder()}.filePath("beamer-builder.icns");
  if (!QFileInfo::exists(icns))
  {
    good = false;
    why = std::format("no {}", icns.toStdString());
  }
#endif
  c.expect(good, "the app's icon", why);
}

void check_languages(Checks& c)
{
  c.expect(QFile::exists(":/i18n/beamer-builder_es.qm") && QFile::exists(":/i18n/qtbase_es.qm"),
           "the languages built in", "no :/i18n/beamer-builder_es.qm or qtbase_es.qm");
}

void check_pdf(Checks& c)
{
  auto doc = pdf::Document::open(std::make_shared<const std::string>(half_blue_pdf()));
  if (!doc)
  {
    c.fail("PDFium draws a page", doc.error());
    return;
  }
  const pdf::Image im = doc->render(0, 200);
  const bool blue = im.width == 200 && im.height == 100 &&
                    (im.pixels[static_cast<std::size_t>(50) * 200 + 20] & 0x00ffffffu) == 0x0000ffu;
  c.expect(blue, "PDFium draws a page", std::format("{}x{}, not blue on the left", im.width, im.height));
}

/// Builds a one-frame deck in a scratch folder as a user's first deck is
/// built, with TeX run from the app under the hardened runtime when signed.
void check_build(Checks& c)
{
  const auto tex = engine::find_program("pdflatex");
  if (!tex)
  {
    std::println("skipped a build: no pdflatex found");
    return;
  }
  QTemporaryDir scratch;
  if (!scratch.isValid())
  {
    c.fail("a deck builds", "no scratch folder");
    return;
  }
  const QDir dir{scratch.path()};
  const QString deck = dir.filePath("check.tex");
  {
    QFile f{deck};
    if (!f.open(QIODevice::WriteOnly))
    {
      c.fail("a deck builds", "the deck could not be written");
      return;
    }
    f.write("\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{Check}\n  Installed.\n"
            "\\end{frame}\n\\end{document}\n");
  }
  WindowOptions options;
  options.settings_folder = dir.filePath("settings");
  options.data_home = dir.filePath("data");
  options.build_folder = dir.filePath("builds");
  options.language = "en";
  Window w{options};
  w.show();
  w.open(deck);
  auto* state = w.findChild<QLabel*>("state");
  QString last;
  QEventLoop loop;
  QTimer poll;
  QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
    last = state != nullptr ? state->text() : QString{};
    if (last.startsWith("Ready") || last.startsWith("Build failed"))
      loop.quit();
  });
  QTimer::singleShot(std::chrono::minutes{3}, &loop, &QEventLoop::quit);
  poll.start(std::chrono::milliseconds{100});
  loop.exec();
  c.expect(last.startsWith("Ready, 1 slide"), std::format("a deck builds, with {}", tex->program.string()),
           last.isEmpty() ? std::string{"nothing said in three minutes"} : last.toStdString());
}

/// beambu, installed beside the app, runs and finds the app's own templates.
void check_beambu(Checks& c)
{
  const QDir app{QCoreApplication::applicationDirPath()};
#if defined(_WIN32)
  const QString program = app.filePath("beambu.exe");
#else
  const QString program = app.filePath("beambu");
#endif
  QProcess run;
  run.start(program, {"--version"});
  if (!run.waitForFinished(30000) || run.exitStatus() != QProcess::NormalExit || run.exitCode() != 0)
  {
    c.fail("beambu runs", std::format("{}: {}", program.toStdString(), run.errorString().toStdString()));
    return;
  }
  const QString said = QString::fromUtf8(run.readAllStandardOutput());
  const QString want = QFileInfo{QDir{resources_folder()}.filePath("templates")}.canonicalFilePath();
  QString found;
  const QStringList lines = said.split('\n');
  for (const QString& line : lines)
    if (line.startsWith("templates: "))
      found = QFileInfo{line.mid(11).trimmed()}.canonicalFilePath();
  c.expect(!want.isEmpty() && found == want, std::format("beambu runs: {}", said.section('\n', 0, 0).toStdString()),
           std::format("its templates are {}, not the app's {}", found.toStdString(), want.toStdString()));
}

void check_libraries(Checks& c)
{
  const std::vector<std::string> loaded = loaded_libraries();
  if (loaded.empty())
  {
    std::println("skipped the libraries: not read on this platform");
    return;
  }
  const std::string root = installed_root().toStdString() + "/";
  std::vector<std::string> outside;
  for (const std::string& l : loaded)
    if (!under(l, root) && !system_library(l))
      outside.push_back(l);
  c.expect(outside.empty(), std::format("{} libraries, each from the app or the system", loaded.size()),
           std::format("from elsewhere: {}", [&] {
             std::string s;
             for (const std::string& o : outside)
               s += (s.empty() ? "" : ", ") + o;
             return s;
           }()));
}

} // namespace

int check_installed()
{
  std::println("beamer-builder {} (Qt {}, {}) in {}", QCoreApplication::applicationVersion().toStdString(), qVersion(),
               QGuiApplication::platformName().toStdString(), installed_root().toStdString());
  Checks c;
  check_files(c);
  check_icon(c);
  check_languages(c);
  check_pdf(c);
  check_build(c);
  check_beambu(c);
  // Last: by now the window has loaded its plugins and the renderer.
  check_libraries(c);
  return c.failed == 0 ? 0 : 1;
}

} // namespace deck::app
