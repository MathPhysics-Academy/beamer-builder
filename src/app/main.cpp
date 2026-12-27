// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// beamer-builder: the window. `beamer-builder [deck.tex]`.
//
// `--version` prints the version and the windowing plugin Qt loaded.
// `--check` tests an installed copy (check.cpp) and reports through the
// exit status.
#include "check.hpp"
#include "window.hpp"

#include <QApplication>
#include <QIcon>
#include <QSize>
#include <QStringList>

#include <cstdio>
#include <exception>
#include <string>

#ifdef __APPLE__
#include "mac_language.h"
#endif

namespace
{

// An exception escaping an event handler would unwind through Qt and system
// code that do not expect it. Caught here, the app stops at once and keeps
// unsaved edits.
class Application : public QApplication
{
public:
  using QApplication::QApplication;

  bool notify(QObject* receiver, QEvent* event) override
  {
    try
    {
      return QApplication::notify(receiver, event);
    }
    catch (const std::exception& e)
    {
      deck::app::stop_unexpectedly(std::string{"an exception in the window: "} + e.what());
    }
    catch (...)
    {
      deck::app::stop_unexpectedly("an exception in the window");
    }
  }
};

} // namespace

int main(int argc, char** argv)
{
  deck::app::stop_on_uncaught();
#ifdef __APPLE__
  // macOS's own windows (open, save) in the app's language, when the
  // settings choose one; it must come before Qt starts AppKit.
  if (const std::string language = deck::app::language_at_start(); !language.empty())
    deck_prefer_mac_language(language.c_str());
#endif
  Application app{argc, argv};
  // The name for folders and settings stays beamer-builder; people see
  // Beamer Builder.
  QApplication::setApplicationName("beamer-builder");
  QApplication::setApplicationDisplayName("Beamer Builder");
  QApplication::setApplicationVersion(DECK_VERSION);
  // Each icon size is drawn for itself; the smallest use a simpler drawing.
  {
    QIcon icon;
    for (const int size : {16, 32, 48, 64, 128, 256, 512})
      icon.addFile(QStringLiteral(":/icons/%1.png").arg(size), QSize{size, size});
    QApplication::setWindowIcon(icon);
  }
  const QStringList args = QApplication::arguments();
  if (args.size() > 1 && args[1] == "--version")
  {
    std::printf("beamer-builder %s (Qt %s, %s)\n", DECK_VERSION, qVersion(),
                QApplication::platformName().toUtf8().constData());
    return 0;
  }
  if (args.size() > 1 && args[1] == "--check")
    return deck::app::check_installed();
  deck::app::Window window;
  window.show();
  if (args.size() > 1)
    window.open(args[1]);
  return QApplication::exec();
}
