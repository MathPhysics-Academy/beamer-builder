# Editing a deck

Every change you make, on the slide, in the source or in the Format
sidebar, is a change to the deck's `.tex` files. Beamer Builder builds
the deck again after each one, before it is saved, and the slide shows
the new build when it is ready. How saving works is in
[Getting started](getting-started.md#save-your-work).

## Select something on the slide

- **Click** a title, a paragraph, a list item, a block or a picture to
  select it. An outline shows what is selected.
- **Esc** widens the selection: from an item to the block around it, and
  then to the whole frame.
- Clicking a slide shows its frame's source in the source pane, and the
  Format sidebar shows the options for what you selected.

Some slides are not written in the deck as frames: for example, a page
the theme makes, or one that a command such as `\AtBeginSection` makes
for each section. The Frames list shows them without a number, and on
such a slide the source pane says where it comes from.

## Edit text on the slide

Double-click text on the slide, or right-click it and choose **Edit
Text**. A small editor opens over the text, showing its source.

- **Return** keeps the change; **Shift+Return** starts a new line.
- **Esc** throws the change away.
- Clicking somewhere else, or moving to another slide, keeps the change.
- **⌘B**, **⌘I** and **⌘U** (Ctrl+B, Ctrl+I, Ctrl+U) make the selected
  words bold, emphasized or underlined, written as `\textbf`, `\emph` and
  `\underline`. Press the same keys again to remove the style.

What you type is TeX: write an ampersand as `\&`. Math and
equations open as their TeX source. The slide shows the old text until
the new build is ready.

![An equation edited on the slide: a box over it holds its TeX source, V = \frac{4}{3}\pi r^3, and the same lines are selected in the source pane](../assets/equation-in-place.png)

A few kinds of text open differently:

- **Code listings** keep every line exactly as you type it, so **Return**
  starts a new line, and **⌘Return** (Ctrl+Return) or a click outside keeps the
  change.
- **Table cells**: select the table, then double-click a cell to edit
  that cell.
- **A block's title** or **an item's label**: select the block or item,
  then double-click the title or label.

![A code listing edited on the slide: a box over it holds two lines, alpha = 1 and beta = 2, and the status bar says Return starts a new line; ⌘↵ or a click outside keeps the change, Esc throws it away](../assets/listing-in-place.png)

If what you double-click has no text of its own (for example, a whole
list), the cursor goes to that place in the source pane instead.

## Edit the source

The source pane, under the slide, shows the source of the frame you are
on. Use it for anything you cannot change on the slide.

- Type in it as in any text editor. When you stop typing for a second,
  what you typed is built and the slide shows it. You can change the
  delay with **Build source typed after:** on the **General** tab of
  Settings.
- **Whole file** shows the whole file the frame is in, not only the
  frame.
- When you move the cursor in the source, the slide selects what is at
  the cursor.
  Right-click and choose **Show on Slide** to go to the slide where that
  line is first drawn.
- On the slide, right-click something and choose **Show in Source** to
  put the cursor there.

**View ▸ Lock Frame Lines** is on by default: a frame's `\begin{frame}` and
`\end{frame}` lines are shown locked around what you edit, so they cannot
be broken by mistake. A title written on the `\begin{frame}` line can
still be edited there: click it, type, and press **Return** to keep the
change or **Esc** to throw it away. Turn Lock Frame Lines off to edit the
whole frame as text.

**View ▸ Bigger Source Text** (⌘+, Ctrl++), **Smaller Source Text** (⌘-,
Ctrl+-) and **Source Text at Usual Size** (⌘0, Ctrl+0) change the size
of the source text.

## Insert things

The **Insert** menu adds something after what is selected:

- **List Item** (⇧⌘I, Ctrl+Shift+I) adds an item to the selected list.
- **Bulleted List** and **Numbered List** start a new list.
- **Text**: a paragraph.
- **Block**: a Beamer block, with a title.
- **Equation**.
- **Columns**: two columns side by side, each half the width.
- **Table**.
- **Code**: a code listing, its lines shown as written.
- **Shape** ▸ **Rectangle**, **Rounded Rectangle**, **Circle**,
  **Arrow**, **Line**, and **Diagram** (three boxes joined by arrows, to
  start a diagram). Shapes are drawn by TikZ, and Beamer Builder adds
  `\usepackage{tikz}` to the deck. To change a shape, edit it in the
  source.
- **Image…** asks for a picture (PNG, JPEG, PDF or EPS). The deck refers
  to it by its path from the main file's folder.

The toolbar has buttons for text, equations, tables, code, shapes and
images.

Where the new block goes:

- After the selected block. With a list item selected, a new item goes
  after it, and anything else goes after the whole list.
- At the end of the frame, when the whole frame is selected.

The new block is selected once it appears.

![The slide's right-click menu for a selected block: Edit Text, Slides It Appears On…, Align, Move Up, Move Down, Duplicate, Delete, Insert Before, Insert After, Copy as LaTeX, Copy Slide as Image, Show in Source, Frame, and Start from This Slide](../assets/slide-menu.png){ align=right width=164 }

To put something *before* the selected block instead, right-click the
block and use **Insert Before**, which has the Insert menu's items from
**List Item** to **Image…**. **Insert After** is there too, and does
what the Insert menu does.

## Change, move, copy and delete blocks

Right-click a block on the slide to see what you can do with it:

- **Slides It Appears On…** goes to the Format sidebar's field for the
  overlay slides the block appears on.
- **Change To** turns a block into a **Block**, an **Alert Block** or an
  **Example Block**.
- **Align**: see [Align a block](#align-a-block).
- **Move Up** and **Move Down** (⌥⌘↑ and ⌥⌘↓, Ctrl+Alt+Up and
  Ctrl+Alt+Down, also in the Edit menu) move it past its neighbor.
- **Duplicate** puts a copy directly after it.
- **Delete**, or the Delete key on the slide, removes it.
- **Copy as LaTeX** copies its source; **Copy Slide as Image** copies the
  slide as a picture.

With a block selected on the slide, **Edit ▸ Copy** (⌘C, Ctrl+C) copies
its source too, and **Edit ▸ Cut** (⌘X, Ctrl+X) copies its source and
then deletes the block.

A selected picture also has **Replace Image…**, **Reset Size**, and
**Show in Finder** (**Show in Explorer** on Windows, **Open Containing
Folder** on Linux). Drag the handle at a selected picture's corner to
change its width.

You can also drag a list item on the slide to another place in its list.

## Align a block

A selected paragraph, list, picture, table or block can be aligned
left, centered or right. Choose its **Alignment** on the Format
sidebar's **Slide** tab, or right-click it and choose **Align**:

![The Align menu's four choices: Default, Left, Center and Right, with Center checked](../assets/align-menu.png)

- **Left**, **Center** and **Right** put the block inside a `flushleft`,
  `center` or `flushright` environment. Changing it later renames that
  environment rather than adding another.
- **Default** removes the environment again, so the block is aligned
  like the text around it.

A list item is aligned with its whole list. When several blocks share
one alignment environment, changing one changes them all, and the status
bar tells you. A `\centering` written in the deck is left alone; a block
after it shows **Default**.

## Work with frames

| To | Do this |
|---|---|
| Add a frame after the selected one | **Frame ▸ New Frame** (⇧⌘N, Ctrl+Shift+N), or **+** under the Frames list |
| Add a frame before the selected one | **Frame ▸ New Frame Before** (⌥⇧⌘N; Ctrl+Alt+Shift+N on Linux, Ctrl+Shift+B on Windows) |
| Duplicate a frame | **Frame ▸ Duplicate Frame** (⌘D, Ctrl+D) |
| Delete a frame | **Frame ▸ Delete Frame…**, or the Delete key in the Frames list |
| Move a frame | Drag it in the Frames list, or **Edit ▸ Move Up** / **Move Down** (⌥⌘↑ / ⌥⌘↓, Ctrl+Alt+Up / Ctrl+Alt+Down) |

Hold or right-click the **+** under the Frames list to choose **New
Frame Before** or **New Frame After**.

Right-click a frame in the Frames list to choose **New Frame Before**, **New
Frame After**, **New Section Before…**, **New Subsection Before…**,
**Duplicate**, **Copy Frame**, **Paste Frame After**, **Move Up**,
**Move Down** and **Delete…**. **Copy Frame** copies the frame's source,
so that **Paste Frame After** can put it elsewhere, in this deck or
another. With a frame selected in the Frames list, **Edit ▸ Copy** (⌘C,
Ctrl+C) and **Edit ▸ Paste** (⌘V, Ctrl+V) do the same as **Copy Frame**
and **Paste Frame After**.

Right-click the empty space under the frames in the Frames list to
choose **New Frame**, which adds a frame at the end of the deck.

On the slide, the right-click menu has the frame's commands too, under
**Frame** when something inside the frame is selected. The first of them
is **Show Frame in Source** (**Show in Source** under **Frame**), which
selects the whole frame and puts the cursor in its source.

Beamer Builder always asks before it deletes a frame, and **Cancel** is
the default. The
frame is removed from the source, and **Edit ▸ Undo** brings it back. If
the frame was the only one in a file the deck includes, the line that
includes the file is removed and the file itself is left alone.

A deck keeps at least one frame, so you cannot delete a deck's only
frame. **Delete…** in the Frames list's right-click menu is dimmed then.
**Frame ▸ Delete Frame…** and the Delete key still ask, and when you
choose **Delete** the frame stays and the status bar says "a deck keeps
at least one frame".

## Add sections and subsections

1. Select the frame the section goes before.
2. Choose **Insert ▸ New Section…** or **Insert ▸ New Subsection…**. (A
   frame's right-click menu, in the Frames list or on the slide, has
   **New Section Before…** and **New Subsection Before…**.)
3. The new section's row opens in the Frames list with a title ready to
   replace. Type its name and press **Return**. **Esc** keeps the title
   it was given.

![The Frames list with a section "Intro", a frame "One", a new section row, "New section", and a frame "Two"](../assets/new-section-rename.png)

The Frames list shows each section as a row of its own, "§ title", with
subsections indented. To rename one, double-click its row, or right-click
it and choose **Rename Section**. To remove one, choose **Delete
Section** or press the Delete key: only the section's own line is removed, and
its frames stay in the deck, joining the section before. Deleting does
not ask first; **Edit ▸ Undo** brings the section back.

A new section is written just before the frame you selected. When that
frame is the first in a file of its own, the section goes before the
line that includes the file instead. A new section never makes a new
file.

## Find and edit a bibliography entry

The **Files** tab lists the deck's bibliography (`.bib`) files after its
`.tex` files, with a row for each entry.

- Click an entry on the Files tab to show it in the source pane, where
  you can edit it. Click the bibliography file's own row to show the
  whole file.
- On a slide that shows the bibliography, click a reference to show its
  entry in the source pane. The status bar names the reference, or says
  that no `.bib` file of the deck has it. Double-click the reference to
  put the cursor in the source pane.
- Right-click a reference on the slide and choose **Show Entry in
  Source** to show its entry and put the cursor there, or **Copy Key** to
  copy the entry's key.

Right-click a file on the Files tab and choose **Show in Finder**
(**Show in Explorer** on Windows, **Open Containing Folder** on Linux)
to see it in the file manager. A bibliography entry's right-click menu
has that item too, for the entry's file, and **Copy Key**.

## Undo and redo

**Edit ▸ Undo** (⌘Z, Ctrl+Z) and **Edit ▸ Redo** (⇧⌘Z; Ctrl+Y on
Windows, Ctrl+Shift+Z on Linux) step back and forward through your
changes: edits on the slide, settings in the Format sidebar, frames and
sections added or deleted, and what you typed in the source. They all
share one history, which continues past a save.

If another program changes one of the deck's files, Beamer Builder reads
the file again and starts a new history: what you did before that can no
longer be undone.

## Find and replace

**Edit ▸ Find ▸ Find…** (⌘F, Ctrl+F) opens the find bar over the source.
**Edit ▸ Find ▸ Find and Replace…** (⌥⌘F, Ctrl+H) opens it with a
second row for replacing.

![The find bar over the source pane: the word "apples" typed, "Matches: 3", the up and down arrows, Match Case, Whole Deck, and Done; the first match is highlighted in the frame's source](../assets/find-bar.png)

- Type what to look for; text you had selected on one line in the source
  is filled in for you. **Matches:** says how many there are.
- **Return** or the down arrow finds the next match, and **Shift+Return**
  or the up arrow finds the one before. **Edit ▸ Find ▸ Find Next** and **Find
  Previous** do the same.
- Finding starts in the frame you are on and goes on through its file.
  With **Whole Deck** chosen it goes on through the deck's other files;
  with **This File**, it stays in the file.
- **Match Case** finds only text with the same capitals.
- Type the new text in **Replace With**. **Replace** replaces the match
  that is selected and finds the next. **Replace All** replaces every
  match: in every file when **Whole Deck** is chosen, or in the whole
  file when **This File** is chosen. One **Edit ▸ Undo** takes back the
  whole Replace All.
- **Done** or **Esc** closes the bar.

## Change a file in another program

Beamer Builder watches the deck's files, so you can keep a text editor,
git or a sync service working on them at the same time.

- **A file you have no unsaved edits in** is read again when it changes,
  and the deck is built again. The undo history starts over (see
  [Undo and redo](#undo-and-redo)).
- **A file you do have unsaved edits in** is not read again, and neither
  Save nor saving by itself writes your edits over it.
  If the file is in the source pane, a bar above the source says that it
  changed on disk while it had unsaved edits, and offers two buttons:
    - **Reload from disk** takes the other program's version and throws
      your unsaved edits to that file away.
    - **Keep mine** writes your version over the other program's.

If the file with unsaved edits is not in the source pane, the status bar
says instead that it changed on disk and that your unsaved edits to it
are kept, not saved.

If a file can't be written at all (for example, because its folder is
read-only or the disk is full), the status bar says why, and your edits
stay unsaved.

**File ▸ Reload from Disk** reads all of the deck's files again and
builds the deck again, running TeX even if nothing changed. Use it when
something outside the deck's files changed, such as your TeX's packages.
It keeps your unsaved edits; only the **Reload from disk** button in the
bar throws edits away.

## Where to go next

- [TeX](tex.md): which TeX builds the deck, missing packages and fonts,
  and build problems.
- [Getting started](getting-started.md): opening decks, making new ones,
  and the window's parts.
