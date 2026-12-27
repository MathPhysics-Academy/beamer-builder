// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// File ▸ Open Recent. See recent-part.hpp.
#include "window.hpp"

#include "window-qt.hpp"

#if defined(__APPLE__)
#include <sys/stat.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "recent-part.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

namespace
{

/// Whether `file`'s bytes are on this computer. Reading an online-only file
/// would download it, which a menu label is not worth. The system flags
/// such files for every cloud drive, on macOS and Windows alike.
bool bytes_here(const fs::path& file)
{
#if defined(__APPLE__)
  struct stat st{};
  if (::stat(file.c_str(), &st) == 0 && (st.st_flags & SF_DATALESS) != 0)
    return false;
#elif defined(_WIN32)
  const DWORD attributes = GetFileAttributesW(file.c_str());
  if (attributes != INVALID_FILE_ATTRIBUTES &&
      (attributes & (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_OFFLINE)) != 0)
    return false;
#else
  (void)file;
#endif
  return true;
}

/// Menu names for `decks`, by title where the file can be read. Run off the
/// window's thread, since a cloud or sleeping disk can take seconds.
std::vector<std::pair<std::string, QString>> recent_names_for(const std::vector<std::string>& decks,
                                                              const std::stop_token& stop)
{
  std::vector<std::pair<std::string, QString>> out;
  for (const std::string& deck : decks)
  {
    if (stop.stop_requested())
      break;
    const fs::path p = engine::from_utf8(deck);
    out.emplace_back(deck, deck_menu_name(p, bytes_here(p) ? session::deck_title(p) : std::string{}));
  }
  return out;
}

} // namespace

RecentPart::RecentPart(WindowCore& core, QMenu* menu) : core_{core}, menu_{menu} {}

RecentPart::~RecentPart() { stop(); }

void RecentPart::stop() { job_ = {}; }

void RecentPart::rebuild()
{
  fill();
  name();
}

/// Titles are read again each time, since they may have changed. A request
/// during a reading queues one more after it.
void RecentPart::name()
{
  const std::vector<std::string>& decks = core_.current_settings().window.recent_decks;
  if (decks.empty())
    return;
  if (naming_)
  {
    again_ = true;
    return;
  }
  naming_ = true;
  job_ = std::jthread{[this, decks](const std::stop_token& stop) {
    auto names = recent_names_for(decks, stop);
    core_.post([this, names = std::move(names)]() mutable { on_named(std::move(names)); });
  }};
}

void RecentPart::on_named(std::vector<std::pair<std::string, QString>> names)
{
  for (auto& [deck, title] : names)
    names_[deck] = std::move(title);
  naming_ = false;
  fill();
  if (std::exchange(again_, false))
    name();
}

void RecentPart::fill()
{
  menu_->clear();
  const std::vector<std::string>& decks = core_.current_settings().window.recent_decks;
  for (const std::string& deck : decks)
  {
    const fs::path p = engine::from_utf8(deck);
    const auto named = names_.find(deck);
    QString label = named != names_.end() ? named->second : deck_menu_name(p, std::string{});
    QAction* a = menu_->addAction(label.replace('&', "&&"));
    a->setToolTip(from_path(p));
    a->setStatusTip(from_path(p));
    QObject::connect(a, &QAction::triggered, a, [this, p] {
      std::error_code ec;
      if (fs::is_regular_file(p, ec))
        core_.window().open(from_path(p));
      else
        missing(p);
    });
  }
  if (!decks.empty())
    menu_->addSeparator();
  QAction* clear = menu_->addAction(tr("Clear Menu"));
  clear->setEnabled(!decks.empty());
  QObject::connect(clear, &QAction::triggered, clear, [this] {
    engine::Settings s = core_.current_settings();
    s.window.recent_decks.clear();
    core_.apply_settings(std::move(s));
  });
}

/// A recent deck that is missing. A message on the window, which the status
/// bar alone was not, offers to find it or drop it; otherwise it stays, as
/// it may be on a drive not connected now.
void RecentPart::missing(const fs::path& deck)
{
  Window& w = core_.window();
  auto* box = new QMessageBox{&w};
  box->setObjectName("missingRecent");
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setIcon(QMessageBox::Warning);
  //: File ▸ Open Recent: the deck's file is not where it was; %1 is its name.
  box->setText(tr("Beamer Builder can't find “%1”.").arg(from_path(deck.filename())));
  //: File ▸ Open Recent: %1 is the folder the deck's file was in.
  box->setInformativeText(tr("It was in %1. It may have been moved, renamed or deleted, or be on a drive that "
                             "isn't connected.")
                            .arg(home_shortened(from_path(deck.parent_path()))));
  QPushButton* locate = box->addButton(tr("Locate…"), QMessageBox::AcceptRole);
  locate->setObjectName("locateDeck");
  QPushButton* remove = box->addButton(tr("Remove from Menu"), QMessageBox::DestructiveRole);
  remove->setObjectName("removeRecent");
  box->addButton(QMessageBox::Cancel);
  box->setDefaultButton(locate);
  auto forget = [this, deck] {
    engine::Settings s = core_.current_settings();
    std::erase(s.window.recent_decks, engine::to_utf8(deck));
    core_.apply_settings(std::move(s));
  };
  QObject::connect(box, &QMessageBox::buttonClicked, box, [this, deck, locate, remove, forget](QAbstractButton* b) {
    if (b == remove)
    {
      forget();
    }
    else if (b == locate)
    {
      // After the message is deleted, so it cannot be the context. Starts in
      // the nearest folder that still exists.
      QTimer::singleShot(0, menu_, [this, deck, forget] {
        fs::path from = deck.parent_path();
        std::error_code ec;
        while (!from.empty() && !fs::is_directory(from, ec) && from != from.parent_path())
          from = from.parent_path();
        const QString start = from.empty() || !fs::is_directory(from, ec) ? QDir::homePath() : from_path(from);
        Window& window = core_.window();
        const auto& choose_deck = core_.window_options().choose_deck;
        //: The file dialog of File ▸ Open Recent's Locate…; %1 is the deck's file name.
        const QString found =
          choose_deck ? choose_deck()
                      : QFileDialog::getOpenFileName(&window, tr("Locate “%1”").arg(from_path(deck.filename())), start,
                                                     tr("TeX (*.tex)"));
        if (found.isEmpty())
          return;
        forget();
        window.open(found);
      });
    }
  });
  box->open();
}

} // namespace deck::app
