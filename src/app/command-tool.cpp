// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Beamer Builder ▸ Install the beambu Command. See command-tool.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "command-tool.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

namespace
{

/// `text` as an AppleScript string's inside: backslashes and quotes escaped.
QString applescript_quoted(QString text)
{ return text.replace('\\', QStringLiteral("\\\\")).replace('"', QStringLiteral("\\\"")); }

/// A link this item made for a copy of the app since moved or deleted. Only
/// such a link is replaced.
bool ours(const QFileInfo& there)
{ return there.isSymLink() && there.symLinkTarget().endsWith(QStringLiteral(".app/Contents/MacOS/beambu")); }

} // namespace

CommandTool::CommandTool(WindowCore& core, QMenu* menu) : core_{core}
{
  //: macOS, in the application's menu: makes the beambu command (Beamer
  //: Builder on the command line) work in a terminal. beambu is a name.
  action_ = menu->addAction(tr("Install the beambu Command"));
  action_->setObjectName("installCommand");
  action_->setMenuRole(QAction::ApplicationSpecificRole);
  QObject::connect(action_, &QAction::triggered, action_, [this] { install(); });
}

void CommandTool::install()
{
  const WindowOptions& options = core_.window_options();
  const QString program = options.beambu_program.isEmpty()
                            ? QDir{QCoreApplication::applicationDirPath()}.filePath("beambu")
                            : options.beambu_program;
  if (!QFileInfo::exists(program))
  {
    core_.say(tr("This copy of the app has no beambu beside it (%1).").arg(program), 8000);
    return;
  }
  const QString folder = options.command_folder.isEmpty() ? QStringLiteral("/usr/local/bin") : options.command_folder;
  const QString link = QDir{folder}.filePath("beambu");
  const QFileInfo there{link};
  if (there.isSymLink() && there.canonicalFilePath() == QFileInfo{program}.canonicalFilePath())
  {
    core_.say(tr("beambu is installed already: %1.").arg(link), 6000);
    return;
  }
  if ((there.exists() || there.isSymLink()) && !ours(there))
  {
    core_.say(tr("%1 is something else already; it was left as it is.").arg(link), 8000);
    return;
  }
  // The folder is the user's, as Homebrew's /usr/local/bin is on an Intel
  // Mac, so no password is needed.
  if (QFileInfo{folder}.isWritable() && (!there.isSymLink() || QFile::remove(link)) && QFile::link(program, link))
  {
    core_.say(tr("Installed: a terminal now runs beambu (%1).").arg(link), 8000);
    return;
  }
  install_as_administrator(program, link);
}

void CommandTool::install_as_administrator(const QString& program, const QString& link)
{
  const QString folder = QFileInfo{link}.path();
  const QString script = QStringLiteral("do shell script \"/bin/mkdir -p \" & quoted form of \"%1\" & "
                                        "\" && /bin/ln -sfn \" & quoted form of \"%2\" & \" \" & "
                                        "quoted form of \"%3\" with administrator privileges")
                           .arg(applescript_quoted(folder), applescript_quoted(program), applescript_quoted(link));
  auto* run = new QProcess{action_};
  QObject::connect(run, &QProcess::finished, action_, [this, run, link](int code, QProcess::ExitStatus) {
    administrator_done(code, QString::fromUtf8(run->readAllStandardError()).trimmed(), link);
    run->deleteLater();
  });
  QObject::connect(run, &QProcess::errorOccurred, action_, [this, run, link](QProcess::ProcessError e) {
    if (e != QProcess::FailedToStart)
      return;
    administrator_done(-1, run->errorString(), link);
    run->deleteLater();
  });
  run->start(QStringLiteral("/usr/bin/osascript"), {"-e", script});
}

void CommandTool::administrator_done(int code, const QString& error, const QString& link)
{
  if (code == 0)
    core_.say(tr("Installed: a terminal now runs beambu (%1).").arg(link), 8000);
  // osascript's error -128: the password dialog's Cancel.
  else if (error.contains("-128"))
    core_.say(tr("beambu was not installed: canceled."), 6000);
  else
    core_.say(tr("beambu could not be installed: %1").arg(error), 10000);
}

} // namespace deck::app
