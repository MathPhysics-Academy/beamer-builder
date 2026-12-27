# Settings

Settings holds what applies to every deck: where TeX is, how builds and
saving behave, the app's language, where it keeps its files, and its
colors.

To open it, choose **Beamer Builder ▸ Settings…** (⌘,) on macOS, or
**File ▸ Settings…** on Windows and Linux. It has four pages: **TeX**,
**General**, **Folders** and **Appearance**. Changes take effect when you
click **OK**. Moving the data on the Folders page is the exception: it
applies the changes you have made so far before it moves anything.

The TeX page has [a page of its own](tex.md).

## Choose the engine for decks that name none

**Engine (unless the deck names one)**, under Building on the General
page, sets the TeX program for a deck that does not say which one it
needs: pdflatex, xelatex, lualatex, or uplatex (experimental). A deck
that names its engine is always built with that one.
[TeX](tex.md#engines-pdflatex-xelatex-lualatex) explains how the engine
is chosen.

## Stop a build that runs too long

**Stop a build after**, on the General page, sets how many seconds a
build may run before Beamer Builder stops it. It starts at 300, and you
can set it from 10 to 3600.

## Change when your edits are saved and built

Two settings on the General page control this:

- **Save edits after:** how many seconds after an edit the deck's files
  are saved. It starts at 30. At the lowest value it reads "Off: only
  ⌘S" (Ctrl+S), and edits are saved only when you save.
- **Build source typed after:** how long after you stop typing in the
  source pane what you typed is built, in milliseconds. It starts at
  1000, one second. At the lowest value it too reads "Off: only ⌘S"
  (Ctrl+S), and what you type is built when you save.

## Change the source pane's text size

**Text size**, under Source Pane on the General page, sets the size of
the text in the source pane, in points. At the lowest value it reads
"System" with a size, such as "System (10 pt)", and the pane uses the
size your system gives fixed-width text.

## Keep the panes from sliding

**Slide panes in and out as they are shown and hidden**, under Window on
the General page, is on to begin with. Turn it off, and the panes appear
and disappear at once.

## Change the app's language

1. On the General page, under Language, choose a language from **App
   language**. **Same as the system** follows your system's language.
2. Click **OK**, then quit Beamer Builder and start it again. The
   language changes when the app starts.

A language marked "machine-translated, not yet reviewed" was drafted by
machine and has not been checked by a person. Corrections are welcome:
see [Translating](../translating.md).

## See or move where the app keeps its files

The Folders page shows three folders:

- **Settings:** the settings themselves.
- **Themes and TeX:** the app's data, which includes the TeX it
  downloaded.
- **Cache:** files the app can make again.

To keep the settings and the data somewhere else, on another disk or in
a folder you back up:

1. Click **Move…**, and choose the folder. The data goes in a folder
   named `beamer-builder` inside the one you choose, unless the folder
   you choose already has that name.
2. Beamer Builder tells you what there is to copy and asks what to do.
   **Move** copies it there, and **Start Empty There** uses the folder
   without copying anything. If the folder already holds this app's
   settings, **Use What's There** uses them as they are. **Cancel**
   leaves everything where it is.
3. Once the data is in its new place, Beamer Builder asks whether to
   remove the old copy: **Remove Old Copy** or **Keep It**. It removes
   only what the app made.

**Move Back to the Usual Place** returns to the folders the app uses to
begin with. While TeX is downloading or installing, wait for it to
finish before you move the data.

## Choose light or dark, and the window's colors

On the Appearance page:

- **Appearance:** Same as the system, Light or Dark.
- **Theme:** the colors of the window: Beamer Builder, Solarized,
  GitHub, One, Dracula or Nord. Dracula and Nord are marked "dark only".
  A theme colors the whole window; buttons, pop-up menus and tabs keep
  the system's look.
- **TeX colors:** the colors of the TeX in the source pane and in the
  editor that opens over the slide. Same as the theme, or any of the
  themes' own.

A small preview of the window under these settings shows the colors you
chose before you click **OK**.

You can also choose light or dark, and the theme, from **View ▸
Appearance**.

## Where to go next

- [TeX](tex.md): the TeX page of Settings, engines, and what to do when
  a build fails.
- [Getting started](getting-started.md): the window and its panes.
