# TeX

Beamer Builder does not draw slides itself: TeX typesets them, and the
window shows the pages TeX made. It therefore needs a TeX with Beamer. It
can use one you already have (TeX Live, MacTeX, MiKTeX), or download a
small one for its own use.

To install a TeX yourself, follow its own instructions:
[TeX Live](https://tug.org/texlive/) for Windows and Linux,
[MacTeX](https://tug.org/mactex/) for macOS, and
[MiKTeX](https://miktex.org/download) for Windows.

TeX's settings are on the TeX page of Settings. To open Settings, choose
Beamer Builder ▸ Settings… (⌘,) on macOS, or File ▸ Settings… on Windows
and Linux.

## Use the TeX you have

Beamer Builder looks for TeX's programs in this order:

1. The folders in Folders to look in first, on the TeX page of Settings.
2. Then the search path (`PATH`), and after it the folders TeX is
   usually installed in, unless you untick the box Then the search path
   and the usual install folders:
    - macOS: MacTeX's `/Library/TeX/texbin`, TeX Live's
      `/usr/local/texlive/<year>/bin/…` (newest year first),
      `/opt/homebrew/bin`, `/usr/local/bin` and `/usr/bin`;
    - Windows: TeX Live's `C:\texlive\<year>\bin\windows` (newest year
      first), then MiKTeX, installed for you or for everyone;
    - Linux: TeX Live's `/usr/local/texlive/<year>/bin/…`, then
      `/usr/local/bin` and `/usr/bin`.

The usual folders matter because an app opened from the Finder or a
desktop menu often has a shorter search path than a terminal.

Under the list, the TeX page says where it found `pdflatex`, `xelatex`
and `lualatex`, with each one's version, or that one was not found. If
your TeX is somewhere else:

1. Click Add… and choose the folder TeX's programs are in. The page looks
   again and says what it finds there. Check Again does the same at any
   time.
2. Click OK.

If Beamer Builder starts and finds no TeX to build with, it opens
Settings by itself, at the TeX page, rather than letting the first build
fail.

## Let Beamer Builder download TeX

If you have no TeX, or would rather not use the one you have:

1. Open Settings, and go to its TeX page.
2. Click Download TeX for Me…. The button says how large the download is.
3. Wait for the progress bar. The status bar says "TeX is installed;
   building again." when it is done.

This installs TinyTeX, a small TeX Live distribution that includes
Beamer. It is for this app only:

- it goes into the app's own data folder, the one Settings ▸ Folders
  lists as Themes and TeX, and the TeX page shows where;
- it needs no administrator's password, and changes no other TeX on the
  computer;
- its folder is put first in Folders to look in first, so it is the TeX
  Beamer Builder uses from then on.

The download is about 150 to 250 MB, depending on your system. When a
deck later needs a package TinyTeX doesn't have, Beamer Builder offers to
install it, as described below.

### How the download is checked

The download is a program that will then run on your computer, so the
rules for it are fixed in the app, with no setting to loosen them:

- It is fetched over HTTPS only, with TLS 1.3, and the server's
  certificate is checked against the ones your system trusts. A redirect
  is followed only to HTTPS and to a short list of known hosts.
- Before it is unpacked, the file is checked against the SHA-256 that
  TinyTeX publishes for it, which the app carries. If it does not match,
  the file is deleted and nothing is installed.

Downloading TeX is the one time the app itself uses the network, and
only when you ask. If you are behind a proxy, it uses the one named by the
environment variables `https_proxy`, `HTTPS_PROXY`, `all_proxy` or
`ALL_PROXY`, and skips the hosts in `no_proxy` or `NO_PROXY`. A proxy
that asks for a user name and password, a SOCKS proxy and a proxy
configuration script (PAC) are not supported.

## Install a package a deck needs

When a build stops because TeX lacks a file, such as
``File `metropolis.sty' not found``, a bar at the top of the source pane
says which file the deck needs and offers Install It. Click it, and the
status bar says when the package is installed and the deck builds again.
Nothing is installed without your click.

Whether the bar is offered depends on whose TeX it is:

- **The TeX Beamer Builder downloaded:** the bar is always offered.
- **Your own TeX Live:** the bar is offered when you can change its
  folders without an administrator's password. The bar names that TeX's
  folder, so that you can see which TeX will change.
- **Any other TeX**, such as a Linux distribution's TeX packages, MiKTeX,
  or a TeX only an administrator can change: the bar is not offered. The
  error is shown in the Problems pane; install the package with that
  TeX's own tools.

In some cases the bar offers to install several packages at once:

- For Cyrillic text in pdfLaTeX that needs fonts the TeX lacks, it
  offers the Cyrillic fonts, about 70 MB.
- For a deck built with upLaTeX (see below), which TinyTeX does not
  have, it offers upLaTeX and its Japanese fonts, about 85 MB.

Packages are installed by TeX Live's own package manager, `tlmgr`,
over HTTPS. For the TeX Beamer Builder downloaded, `tlmgr` does not check
the packages' signatures: TinyTeX comes without GnuPG, which `tlmgr`
needs to check them.

## Engines: pdfLaTeX, XeLaTeX, LuaLaTeX

Beamer Builder builds with pdfLaTeX, XeLaTeX or LuaLaTeX. A deck that
uses the computer's own fonts needs XeLaTeX or LuaLaTeX. upLaTeX, the
Japanese engine, has partial, experimental support.

### How the engine is chosen

The engine belongs to the deck, so it is read from the deck's files
first, and from your settings last:

1. **A `% !TEX program` line.** Beamer Builder reads it from the comment
   lines at the top of the deck's main file, before anything else:

    ```latex
    % !TEX program = xelatex
    \documentclass{beamer}
    ```

    `% !TEX TS-program = …` is read too.

2. **A `latexmkrc` or `.latexmkrc` file** in the main file's folder. In
   it, `$pdf_mode = 5` means XeLaTeX, `4` means LuaLaTeX, and `1` means
   pdfLaTeX, or the engine that `$pdflatex` names.
3. **What the deck loads.** From this, Beamer Builder guesses LuaLaTeX
   for `luatexja`, `luacode` or `\directlua`, and XeLaTeX for
   `fontspec`, `unicode-math`, `polyglossia`, `xeCJK` or `ctex`. It reads
   the deck's own files, and the packages, classes and themes kept in its
   folder.
4. **Your setting.** This is Engine (unless the deck names one), in
   Settings ▸ General. It is pdfLaTeX unless you change it.

### Keep a guessed engine

When the engine was guessed from what the deck loads, a bar at the top
of the source pane tells you, for example: "This deck doesn't name a TeX
engine, so XeLaTeX was chosen: it loads fontspec."

![The bar above the source for a guessed engine: "This deck doesn't name a TeX engine, so upLaTeX was chosen", with Always Use upLaTeX and Dismiss](../assets/engine-guess-bar.png)

- **Always Use XeLaTeX** adds `% !TEX program = xelatex` to the top of
  the deck, so that it is built this way everywhere. It is an edit you
  can undo.
- **Dismiss** hides the bar for this deck. Nothing in the deck changes.

The bar is not shown when the guess is the engine your setting names
anyway.

## Text pdfLaTeX can't set

When a build stops on a character pdfLaTeX cannot set with its usual
fonts, a bar at the top of the source pane names the writing system and
offers a fix. Each fix is an edit you can undo.

| The deck's text | What the bar offers |
|---|---|
| Cyrillic | Add Cyrillic Fonts (`\usepackage[T2A]{fontenc}`) |
| Vietnamese | Add Vietnamese Fonts (`\usepackage[T5]{fontenc}`) |
| Chinese | Build with XeLaTeX and ctex |
| Japanese | Build with LuaLaTeX and LuaTeX-ja |
| Korean | Add ko.TeX, or Build with XeLaTeX and a font this computer has |
| Another writing system, such as Greek or Thai | Build with XeLaTeX and a font this computer has with it |
| Written right to left, such as Hebrew or Arabic | Names the writing system, but offers no fix yet |

A deck that loads `ctex` looks for the system's Chinese fonts, which are
not always there:

- On a Mac, under LuaLaTeX, the bar offers Use TeX Live's Chinese Fonts
  (the Fandol fonts, which come with TeX Live) or Build with XeLaTeX.
- On Windows, some of ctex's fonts come only with Windows' optional
  feature Chinese (Simplified) Supplemental Fonts. The bar tells you
  this, and offers Use TeX Live's Chinese Fonts. Windows set to Chinese
  usually has them already. To add them, or the Japanese and Korean
  ones, use Settings ▸ System ▸ Optional features, as Microsoft's
  [How to add fonts missing after upgrading Windows](https://learn.microsoft.com/en-us/windows/deployment/windows-missing-fonts)
  describes.

A font the deck names that the computer does not have is reported in the
Problems pane, by name: install the font, or name another in the deck.

## Fonts macOS downloads

macOS has fonts it downloads only when they are asked for. Beamer Builder
asks you first, before TeX does:

![The bar above the source when macOS has not downloaded a font: "macOS didn't download Offered Sans, which this deck uses", with Try Again, Open Font Book, Use TeX Live's Chinese Fonts and Build Without Them](../assets/fonts-bar.png)

- **When you open a deck** that names such fonts, it asks "Download the
  fonts this deck uses?" Download fetches them all, then opens the deck.
  Not Now opens it at once, and macOS then offers each font in turn while
  the deck builds.
- **If the deck names one later**, the build waits, and a bar
  says: "This deck uses …, which macOS can download but hasn't yet. It
  builds once they're here." It offers Download, Open Font Book, Use TeX
  Live's Chinese Fonts (for a deck that loads `ctex`), and Build Without
  Them.

macOS does the download. A font downloaded this way is then available
to every program, not only Beamer Builder. If macOS doesn't download one,
the bar tells you and offers Try Again.

## Allow programs a deck may run

TeX can run other programs while it builds, such as Ghostscript for EPS
images, or Python for `minted`. Opening a deck builds it at once, so a
deck someone sends you would run them before you click anything.
Beamer Builder therefore lets decks run no programs unless you allow it.

![The bar above the source when a deck asks to run programs: "This deck tried to run kpsewhich and 1 more. Decks run no programs unless you allow it.", with Allow Safe List and Allow Any Program…](../assets/programs-bar.png)

When a deck tries to run one, a bar at the top of the source pane names
the program: "This deck tried to run …. Decks run no programs unless you
allow it." It offers:

- **Allow Safe List** allows the programs on TeX's own list of safe ones
  (`kpsewhich`, `repstopdf`, `makeindex` and others).
- **Allow Any Program…** allows any program, after a question that warns
  that the deck's TeX will be able to run any command as you, with
  access to your files and the network. Do this only for a deck you
  trust.

To see or change what the open deck may run, choose File ▸ Programs This
Deck May Run, which offers None, TeX's Safe List and Any Program…. The
choice is kept
in Beamer Builder's settings for that deck, never in the deck's files, so
no deck can give itself permission, and what you allow one deck does not
change what the others may run.

## When a build fails

The status bar shows how a build goes: "Building… page 3 of 12", then
"Ready, 12 slides", or "Build failed" with the reason. When a build
fails, the slides from the last build that worked stay on screen, and the
status bar tells you.

### The Problems pane

TeX's errors and warnings from the last build are listed in the Problems
pane, beside the source. Each line says whether it is an error or a
warning, where it is (file and line, or the frame), and TeX's message,
with a count when the same message repeats.

![The window after a failed build: the Problems pane beside the source lists an error, "talk.tex:5 Undefined control sequence", the Hide Problems Pane button has a red dot, and the status bar says Build failed; showing the last good build](../assets/problems-pane.png)

- **Click a problem** to go to its line in the source.
- **Step through them** with Frame ▸ Go To ▸ Next Problem (⌘' or Ctrl+')
  and Previous Problem (⇧⌘' or Ctrl+Shift+').
- **Copy a message**: right-click it and choose Copy Message, or Copy All
  Messages for the whole list.

The pane shows itself after a build with an error, and hides itself after
a build with no problems. To show or hide it yourself, use:

- macOS: View ▸ Show Problems Pane, or Hide Problems Pane (⌥⌘P);
- Windows: View ▸ Problems (Ctrl+Shift+P);
- Linux: View ▸ Problems (Ctrl+Alt+P);
- or the button at the end of the source pane's top row.

While there are problems, that button shows a dot: red when there is an
error, and yellow when there are only warnings.

### A build that runs too long

Settings ▸ General ▸ Stop a build after sets how long a build may take,
in seconds. It is 300 unless you change it.

## Where to go next

- [Getting started](getting-started.md): open or make a deck, and see it
  build.
- [Editing a deck](editing.md): edit on the slide or in the source.
- [beambu](../beambu/index.md): build decks from a terminal, with
  `--engine` and `--programs` for the choices above.
