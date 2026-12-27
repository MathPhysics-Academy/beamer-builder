# Getting started

Beamer Builder edits a Beamer deck through its own `.tex` files. There is
no project file and nothing to import: the deck is the files you already
have, and they stay usable in any other editor, in git or on Overleaf.
When you change something, Beamer Builder rewrites only that part of the
file; your comments, indentation and the rest of the file stay as you
wrote them.

## Open a deck

A deck has one main file, the one with `\documentclass` in it. You can
open the deck from that file, from any other `.tex` file of it, or from
its folder:

- **File ▸ Open…** (⌘O, Ctrl+O) picks a `.tex` file.
- **File ▸ Open Folder…** picks a folder.
- **Drag** a deck's folder, or one of its `.tex` files, onto the window.
- **File ▸ Open Recent** lists the last ten decks, newest first.

With no deck open, the window also has **New Deck…** and **Open…**
buttons, and a click on the empty slide area chooses a file to open.

What Beamer Builder opens depends on what you pick:

- **The main file** opens its deck directly.
- **Another `.tex` file of the deck** (for example, a file that holds a few frames)
  opens the deck it belongs to. Beamer Builder finds the main file named
  on the file's `% !TEX root` line, or else a main file that reads the
  file, in the same folder or up to three folders above. It shows the
  first frame of the file you picked, and the status bar says which deck
  it opened.
- **A folder** opens the main file in it, or else one in the folders
  directly inside it.

If more than one deck could be meant, Beamer Builder asks **Which deck?**
with a button for each. If it finds no main file in a folder, it tells
you and opens nothing.

A deck kept on a cloud drive may still be downloading when you open it.
Beamer Builder then says it is waiting for the files, and opens the deck
when they arrive; the window keeps working meanwhile.

To find the open deck on your computer, choose **File ▸ Show in Finder**
(**Show in Explorer** on Windows, **Open Containing Folder** on Linux).
It shows the deck's main file in the file manager; on Linux it opens the
folder the main file is in.

### Open Recent

Each entry in **File ▸ Open Recent** shows the deck's title and its
folder; hold the pointer over one to see the full path. If a deck has
been moved or deleted, Beamer Builder says it can't find it and offers
**Locate…** and **Remove from Menu**. **Clear Menu** empties the list.

## Make a new deck

Choose **File ▸ New Deck…** (⌘N, Ctrl+N), or the **New Deck…** button in
an empty window.

![The New Deck window: a sidebar of theme groups (All Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks, My Themes) and a grid of theme previews under the heading Choose a Theme, with the Wide (16:9) choice at the top right](../assets/new-deck-themes.png)

1. Choose a theme under **Choose a Theme**. The sidebar takes you to a
   group:
    - **Beamer's Own**: the themes that come with Beamer.
    - **Popular Themes**: themes that are TeX Live packages, such as
      Metropolis.
    - **Included With the App**: themes that are not part of TeX Live.
      Their files and license are copied into your new deck's folder, so
      the deck builds anywhere.
    - **Whole Decks**: complete decks to start from. Each brings its own
      files, and its license, into the new folder.
    - **My Themes**: looks you have saved yourself.

    A theme marked **Builds with LuaLaTeX** makes a deck that is built
    with LuaLaTeX.

2. Choose the slides' shape at the top right: **Wide (16:9)** or
   **Standard (4:3)**.
3. Fill in the fields along the bottom:
    - **Title:** and **Author:** (the author is optional).
    - **Files:** how the deck is split into files:
        - **One file**: the preamble and every frame in one `.tex` file,
          named after the title. This suits a short talk.
        - **A file per section**: `main.tex`, a file for each section in
          a `sections` folder, and an `images` folder.
        - **A file per frame**: `main.tex`, a file for each frame in a
          `frames` folder, and an `images` folder.
    - **Folder:** the new folder's name. It follows the title until you
      type in it.
    - **In:** where that folder goes. **Choose…** picks a place.
    - **Language:** the language the deck is written in. Its preamble is
      set up for that language, and its first frames' words are in it.

    The line beside **Create** shows the main file that will be made.

4. Click **Create**, or double-click the theme's tile.

The new deck opens in the window. Beamer Builder never writes over a file
that is already there: if one is in the way, it tells you and makes
nothing.

## The window

![The Beamer Builder window: a toolbar across the top, the Frames list at the left, a slide in the middle with its source below it, and the Format sidebar at the right; the status bar at the bottom says "Ready, 4 slides"](../assets/window-parts.png)

**The toolbar.** From left to right: the button that shows or hides
Frames and Files; **New Frame**; the previous and next slide, with "2 of
4" between them (click it to go to a slide by its number); **Present from
This Slide**; buttons to insert text, an equation, a table, code, a
shape and an image; and, at the right end, the button that shows or hides
the Format sidebar.

**Frames and Files**, at the left, has two tabs:

- **Frames** lists the deck's frames in order, with a thumbnail of each,
  and the sections between them as rows of their own ("§ Introduction").
  A *frame* is one `\begin{frame}` … `\end{frame}` in the source; a
  *slide* is one page of the PDF. A frame with overlays makes several
  slides, and its row says which ("Slides 3–4"). Click a frame to show
  it.
- **Files** lists the deck's `.tex` files, with the sections and frames
  in each, and then its bibliography files, if it has any, with an entry
  on each row.

**The slide**, in the middle, is the deck's page as TeX made it. Click
something on it to select it; double-click text to edit it there. See
[Editing a deck](editing.md).

**The source**, under the slide, shows the source of the frame you are
on. **Whole file** shows all of the file instead, and **Save** saves.

**Problems**, beside the source, lists TeX's errors and warnings. The
button above the source, **Show Problems Pane** or **Hide Problems
Pane**, shows or hides it. A red dot on the button means there are
errors, and a yellow one means there are only warnings.

**Format**, at the right, sets options for what is selected. Its tabs
are **Slide** (the selected block and its frame), **Deck** and
**Theme**.

**The status bar**, at the bottom, says what the deck is doing: building,
ready, or failed.

### Show and hide the panes

Every pane but the slide can be hidden, from the View menu or with its
keys:

| Pane | macOS | Linux | Windows |
|---|---|---|---|
| Frames and Files | ⌥⌘S | Ctrl+Alt+S | Ctrl+Shift+S |
| Source | ⌥⌘C | Ctrl+Alt+C | Ctrl+Shift+C |
| Problems | ⌥⌘P | Ctrl+Alt+P | Ctrl+Shift+P |
| Format | ⌥⌘I | Ctrl+Alt+I | Ctrl+Shift+F |

On macOS the View menu names what each item will do, such as "Hide
Format"; on Windows and Linux it ticks the panes that are shown. The
window remembers its size, its place and its dividers for next time.

### Move between slides

**Frame ▸ Go To** moves around the deck:

- **Previous Slide** and **Next Slide**: ⌥↑ and ⌥↓ (Alt+Up, Alt+Down).
- **Previous Frame**, **Next Frame**, **First Slide**, **Last Slide**.
- **Slide…** (⌘L, Ctrl+L) goes to a slide by its number.
- **Next Problem** and **Previous Problem** step through the Problems
  list.

## Building

There is no Build command. Beamer Builder builds the deck with TeX when
you open it, and again after every change you make, saved or not. The
slide keeps showing the last build until the next one is ready.

![The window while a long deck builds: the Frames list filling with frames, "Building… 38 / 150" over the slide, and "Building… page 38 of 150" in the status bar](../assets/build-progress.png)

The status bar shows how far a build has gone, such as "Building… page
23 of 51", and then the result:

- **Ready, 51 slides**: the build succeeded.
- **unchanged since the last build**: nothing changed since Beamer
  Builder last built this deck, so the slides were shown without running
  TeX again.
- **showing the slides from last time**: the deck changed since its last
  build (for example, in another editor), so the old slides are shown
  while the new build runs. Clicks on the slide wait for the new build.
- **unsaved changes**: you have edits that are not yet saved.
- **Build failed; showing the last good build**: TeX stopped with an
  error. The Problems pane opens when a build has errors.

Click a problem to go to its line in the source. Right-click it to
**Copy Message** or **Copy All Messages**.

Which TeX Beamer Builder uses, and what to do about missing packages and
fonts, is on the [TeX](tex.md) page.

## Save your work

- **File ▸ Save** (⌘S, Ctrl+S), or **Save** above the source, saves every
  file with unsaved edits.
- Beamer Builder also saves edits by itself, 30 seconds after the last
  one. To change the delay, open Settings (**Beamer Builder ▸ Settings…**,
  ⌘, on macOS; **File ▸ Settings…** on Windows and Linux) and, on the
  **General** tab, change **Save edits after:**. At 0 it is off, and
  edits are saved only when you choose Save.
- When you close the window, or open another deck in it, with unsaved
  edits, Beamer Builder saves them first and then closes or opens the
  other deck. If you have turned saving by itself off, it asks whether to
  save them, throw them away, or cancel and stay. If a save fails, the
  deck stays open and the status bar says why.

Saving never writes over a file that another program changed after
Beamer Builder read it. See
[Change a file in another program](editing.md#change-a-file-in-another-program),
which also describes **File ▸ Reload from Disk**.

**File ▸ Close** (⌘W; Ctrl+W on Linux, Ctrl+F4 on Windows) closes the
window, as its close button does. Quit does the same: it is **Quit** in
the Beamer Builder menu on macOS (⌘Q), **File ▸ Quit** (Ctrl+Q) on
Linux, and **File ▸ Exit** on Windows. Both deal with unsaved edits
first, as described above.

## Get back edits after a crash

If Beamer Builder stops unexpectedly while a file has unsaved edits, it
keeps those edits in a copy beside the file, named after it with
`.unsaved` added (`main.tex.unsaved`). The next time you open the deck,
a bar in the source pane says that Beamer Builder stopped unexpectedly
and that your unsaved edits to the file were kept, and offers two
buttons:

- **Restore** puts the edits back as unsaved edits. They are one step in
  the history, so **Edit ▸ Undo** takes them out again.
- **Discard** throws the edits away.

Either way the copy is removed. If more than one file had unsaved edits,
the bar asks about each file in turn.

## Get help

The **Help** menu has:

- **Beamer Builder Help** (⌘? on macOS, F1 on Windows and Linux) opens
  these pages in your browser.
- **Beamer User Guide** opens the manual of Beamer itself, the LaTeX
  package your decks are written in, as a PDF. Beamer Builder
  opens the copy that comes with your TeX; if your TeX has none, it opens
  the copy on CTAN, and the status bar says so.
- **Keyboard Shortcuts** lists every menu item that has keys, with its
  keys.
- **About Beamer Builder** shows the version you have. On macOS this
  item is in the Beamer Builder menu.
- **Third-Party Licenses…** shows the third-party license texts that
  come with Beamer Builder: an overview first, then each text. The About
  window has a button for it too.

On macOS, the Beamer Builder menu also has **Install the beambu
Command**. See
[Run beambu in a terminal](installing.md#run-beambu-in-a-terminal).

## Where to go next

- [Editing a deck](editing.md): text on the slide, the source, inserting
  things, frames, sections, undo, find and replace.
- [TeX](tex.md): which TeX builds the deck, and what to do when a build
  fails.
