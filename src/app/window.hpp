// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The main window: frames and files on the left, the slide in the middle
// with the source below it.
//
// Only plain Qt here, the rest behind a pointer: window.cpp imports our
// modules, which a header read by other files cannot. No Q_OBJECT anywhere;
// connections are lambdas.
//
// Widgets hold no decisions: what to list, what a click means and
// what a save writes come from deck.session and deck.compile.
#pragma once

#include <QMainWindow>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace deck::app
{

/// What a TeX job gave: a value (a folder, a package's name), or why not.
struct TexJobResult
{
  QString value;
  QString error;
};

struct WindowOptions
{
  /// Folders to look in for TeX before the usual places.
  QStringList tex_dirs;
  /// Where builds go; empty: the user's cache folder.
  QString build_folder;
  /// Whether to look for TeX on the search path and in the usual install
  /// folders; tests that bring their own TeX turn it off.
  bool search_for_tex{true};
  /// Asks which deck to open (File ▸ Open, or a click on an empty pane);
  /// empty: the system's file dialog. Tests answer without one.
  std::function<QString()> choose_deck;
  /// Asks for a folder that holds a deck (File ▸ Open Folder); empty: the
  /// system's folder dialog. Empty answer: canceled.
  std::function<QString()> choose_deck_folder;
  /// Runs off the window's thread before a deck is looked for. Tests stall
  /// it to stand in for a cloud drive's download.
  std::function<void()> before_finding;
  /// beambu, for Install the beambu Command (macOS); empty: the one beside
  /// the app's own program. Tests give their own.
  QString beambu_program;
  /// Where that item makes the beambu command; empty: /usr/local/bin.
  /// Tests give a scratch folder.
  QString command_folder;
  /// Asks which of `choices` to open when a folder or file belongs to
  /// several decks; empty for none. Empty: the window asks.
  std::function<QString(const QStringList& choices)> choose_root;
  /// Stand-ins for `fonts::downloadable`, `fonts::download` and
  /// `fonts::offer_showing`, so tests start no download or system window.
  /// Empty: the system's.
  std::function<bool(const std::string& name)> font_downloadable;
  std::function<void(const std::vector<std::string>& names, std::function<void(double)> progress,
                     std::function<void(std::string)> done)>
    download_fonts;
  std::function<bool()> font_offer_showing;
  /// Asks whether to download `fonts` before the deck is built: true to
  /// download them. Empty: the window asks.
  std::function<bool(const QStringList& fonts)> confirm_fonts;
  /// Asks whether to save unsaved edits as the window closes or opens
  /// another deck. Returns QMessageBox::Save, Discard or Cancel; `deck` is
  /// the main file's name. Empty: the window asks.
  std::function<int(const QString& deck)> confirm_close;
  /// Opens a file or web page the window shows outside itself (Help ▸
  /// Beamer User Guide); empty: the system opens it. Tests watch it.
  std::function<void(const QUrl& url)> open_url;
  /// Asks which image to insert (Insert ▸ Image); empty: the system's file
  /// dialog.
  std::function<QString()> choose_image;
  /// Shows a file in the system's file manager (Show in Finder); empty:
  /// Finder, Explorer, or the file's folder opened.
  std::function<void(const QString& path)> reveal;
  /// Asks for a theme's files to copy beside the deck (Theme ▸ Import ▸
  /// Theme Files); empty: the system's file dialog.
  std::function<QStringList()> choose_theme_files;
  /// Asks for a compiled deck to take a look from (Theme ▸ Import ▸ From a
  /// PDF); empty: the system's file dialog.
  std::function<QString()> choose_pdf;
  /// Asks for a folder TeX's programs are in (Settings ▸ Add…); empty: the
  /// system's folder dialog.
  std::function<QString()> choose_folder;
  /// Asks where an export goes (File ▸ Export), offering `suggested`, a
  /// full path; empty: the system's save dialog. Empty answer: canceled.
  std::function<QString(const QString& suggested)> choose_save;
  /// Asks which folder slide images go in (File ▸ Export ▸ Slide Images);
  /// empty: the system's folder dialog.
  std::function<QString()> choose_export_folder;
  /// Installs TeX into the folder given and returns its programs' folder,
  /// off the window's thread. Empty: downloads the pinned TinyTeX.
  std::function<TexJobResult(const QString& into, const std::function<void(int)>& percent)> install_tex;
  /// Installs the package holding a file into the TeX whose programs are
  /// in a folder, and gives its name; empty: that TeX's own package
  /// manager. Run off the window's thread. The file is "uplatex" for
  /// upLaTeX and its Japanese fonts, a set of packages.
  std::function<TexJobResult(const QString& bin, const QString& file)> install_package;
  /// Milliseconds after typing stops before the source pane sends its text
  /// as an edit; 0 waits for ⌘S. Unset: the user's setting.
  std::optional<int> pane_send_ms;
  /// The folder `settings.toml` is read from and written to; empty: the
  /// user's settings folder. Tests give their own.
  QString settings_folder;
  /// The language the app speaks (a locale's name, or `pseudo`); empty:
  /// the settings' choice, else the system's. Tests give their own.
  QString language;
  /// Stands in for the platform's data folders, for tests of moving; empty:
  /// the platform's. A given `settings_folder` wins, and then the data
  /// cannot be moved.
  QString data_home;
};

struct WindowImpl;

/// The window's state, in a base declared before QMainWindow so that it is
/// destroyed after the widgets. Callbacks widgets make as Qt takes them
/// down, such as focus changes, still find it whole.
class WindowParts
{
protected:
  WindowParts();
  ~WindowParts();
  WindowParts(const WindowParts&) = delete;
  WindowParts& operator=(const WindowParts&) = delete;

  std::unique_ptr<WindowImpl> d_;
};

class Window : private WindowParts, public QMainWindow
{
public:
  explicit Window(WindowOptions options = {}, QWidget* parent = nullptr);
  ~Window() override;
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  /// Opens the deck `chosen` belongs to: its root file, another of its
  /// files, whose first frame is then shown, or its folder. The deck is
  /// found off the window's thread, since its files may still be downloading.
  void open(const QString& chosen);

  /// Show slide `page` (1-based) and select its frame.
  void show_page(int page);

protected:
  void changeEvent(QEvent* event) override;
  /// A deck's file or folder dragged from the Finder onto the window opens.
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dropEvent(QDropEvent* event) override;
  /// Remembers the window's place and dividers in the settings.
  void closeEvent(QCloseEvent* event) override;
  /// Results from the engine and renderer threads are waiting.
  void customEvent(QEvent* event) override;

private:
  friend struct WindowImpl;
};

/// The app's language in the user's settings, read before Qt starts; empty
/// for the system's, the test language, or no settings. On macOS, `main`
/// passes it on for macOS's own windows.
std::string language_at_start();

/// From the start of `main`: an exception nothing caught stops the app
/// through `deck::stop_unexpectedly`, which keeps unsaved edits first.
void stop_on_uncaught();
/// Stop the app now, keeping unsaved edits first: for an exception caught
/// at the top of the window's event handling.
[[noreturn]] void stop_unexpectedly(const std::string& why);

/// One of the libraries' messages (`english`, as they write it) in the
/// app's language, as the window shows it; for tests.
QString translated_message(std::string_view english);

/// How far a language is translated, counted by the build from its .ts
/// file. A word is reviewed once a person accepted it in Qt Linguist.
struct LanguageProgress
{
  int words{0};
  int translated{0};
  int reviewed{0};
};

/// A language as Settings lists it: its own name, marked when it is not
/// translated yet, in part, or by drafts no one has reviewed ("Deutsch —
/// 62% translated"); `progress` empty for a language the app has no words
/// in. English, the app's own, is never marked. For tests.
QString language_entry(const QString& locale, std::optional<LanguageProgress> progress);

} // namespace deck::app
