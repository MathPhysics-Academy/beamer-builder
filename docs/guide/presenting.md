# Presenting and exporting

Beamer Builder presents the deck's PDF full screen, with a presenter view
for you on the side. **File ▸ Export** writes the slides, a handout,
notes pages or pictures of the slides.

## Give a talk

Start the talk from the Present menu:

- **Present ▸ Start from Beginning** (⇧⌘↩, Ctrl+Shift+Return) starts on
  the first slide.
- **Present ▸ Start from This Slide** (⌘↩, Ctrl+Return) starts on the
  slide the window shows. The **Present from This Slide** button on the
  toolbar does the same; right-click it to choose either. The slide's
  right-click menu has **Start from This Slide** too.

The slides fill the screen against a black background. The pointer hides
when you have not moved it for two seconds.

If the deck has not been built yet, the status bar says there is nothing
to present. If the latest build failed, the talk shows the last build that
worked, and the presenter view tells you.

### Turn the pages

The same keys work in the slides and in the presenter view:

| To | Press |
|---|---|
| Go to the next slide | → ↓ Page Down Space Return N, or click the slides |
| Go back one slide | ← ↑ Page Up Backspace P, or right-click the slides |
| Go to the first or last slide | Home, End |
| Go to slide 12 | 1 2 Return |
| Cover the slides in black | B or . |
| Cover the slides in white | W or , |
| Swap the slides and the presenter view | Tab |
| End the talk | Esc |

- Each overlay step is a slide of its own, so → shows the next step.
- While you type a slide number, the presenter view shows "Go to 12…".
  Backspace deletes a digit, and Esc clears the number without ending
  the talk.
- When the slides are covered, B or . (or W or ,) shows them again. Any
  key or click that turns the page also shows them, without turning the
  page.

Beamer Builder reads the keys, not the device: a presentation clicker
works if it sends one of the keys above.

!!! note
    Presenting on two real screens, and with a clicker, has not yet been
    tried. The tests run with one screen.

### The presenter view

![The presenter view: "3 / 7" and "Frame 2 · Steps · step 2 of 3" at the top left, the time of day, an elapsed time of 0:01 with Pause and Reset, and Refresh and End at the top right; the current slide large at the left; at the right the next slide under "Next", and under "Notes" the frame's note, "Note for steps.", with Text chosen and Typeset grayed out while it says "Typesetting…"](../assets/presenter-view.png)

- **At the top**: the slide's number and the number of slides ("3 / 7"),
  and the frame's number, title and step ("Frame 2 · Steps · step 2 of
  3").
- **The clock**: the time of day, and the time since the talk started.
  **Pause** stops that timer and **Resume** starts it again; **Reset**
  sets it back to 0:00.
- **The slides**: the slide the audience sees, shown large, and under
  **Next**, the slide after it.
- **Notes**: the notes of the frame you are on, or "No notes for this
  frame." See [Write speaker notes](#write-speaker-notes).
- **Refresh** and **End**: see
  [Show changes made during a talk](#show-changes-made-during-a-talk)
  and [End the talk](#end-the-talk).

The notes show as plain text at first. **Typeset** shows them instead as
Beamer typesets them, as a notes page beside each slide. Beamer Builder
builds those pages with TeX when the talk starts, so **Typeset** is grayed
out and the view says "Typesetting…" until they are ready. If TeX cannot
build them, the view says "Not typeset"; hold the pointer over it to see
why. Your choice of **Text** or **Typeset** is kept for your next talk.

### Choose the screens

- **With two or more screens**, the slides go on a screen other than the
  window's, and the presenter view goes on the window's screen. To choose
  the slides' screen, open **Present ▸ Show Slides On** and pick a screen
  by name, or **Another Screen than This Window's**. Beamer Builder
  remembers the choice. **Tab** puts each view on the other's screen.
- **With one screen**, the slides fill it. **Tab** shows the presenter
  view in their place, and pressing **Tab** again shows the slides. Use
  this to rehearse.

### End the talk

Press **Esc**, click **End** in the presenter view, or close either of
the talk's windows. The window shows the slide the talk ended on.

## Show changes made during a talk

A talk keeps the build it started with. Changes to the deck, in Beamer
Builder or in another program, are built as usual but not shown until
you ask:

- Click **Refresh** in the presenter view, or choose **Present ▸ Refresh
  Presentation** (⇧⌘R, Ctrl+Shift+R) in the window.

The talk then shows the latest build and stays on the same frame and
step, even if frames were added before it. If no newer build is ready,
the presenter view tells you. The typeset notes are built again for the new
build.

### Edit while presenting

While a talk runs, the deck is locked: the window's panes and the Edit
and Insert menus are turned off, so a stray key cannot change the deck.
To edit during a talk, turn on **Present ▸ Allow Editing While
Presenting**. It stays on for later talks until you turn it off.

## Write speaker notes

Speaker notes are Beamer's `\note`, written inside a frame:

```latex
\begin{frame}{Results}
  \includegraphics[width=\linewidth]{images/results}
  \note{Start with the left column. The outlier is the 2019 run.}
\end{frame}
```

The presenter view shows a frame's note on each of its slides.

To write a note without editing the source:

1. Select the frame, or something on its slide.
2. On the Format sidebar's **Slide** tab, find **Note**, the last of the
   frame's settings.
3. Type the note and press **Return**, or click elsewhere. Beamer Builder
   writes `\note{…}` at the end of the frame.

To change a note, edit the text in **Note**. To remove it, empty the
field. A frame with more than one `\note` shows **Note** grayed out:
edit those notes in the source.

## Export

**File ▸ Export** exports the build the window shows, which includes
edits you have not saved. Its items are grayed out until the deck has
been built, and while another export runs.

| Choose | You get |
|---|---|
| **Slides PDF…** | The deck's PDF, as built |
| **Handout ▸ 1 per Sheet…** | Beamer's handout: one page for each frame, at the slides' size |
| **Handout ▸ 2 per Sheet…**, **4 per Sheet…** | The handout with 2 or 4 frames on each sheet of paper |
| **Notes PDF…** | The slides, with a notes page after each slide of a frame that has notes |
| **Slide Images ▸ Every Slide…** | A PNG picture of every slide |
| **Slide Images ▸ Last Step of Each Frame…** | A PNG picture of each frame's last slide |

### Export a PDF

1. Choose the item from **File ▸ Export**.
2. Choose where to save it. Beamer Builder suggests a file in the deck's
   folder, named after the main file. For `talk.tex`, it suggests
   `talk.pdf`, `talk-handout.pdf`, `talk-handout-2-per-sheet.pdf` or
   `talk-notes.pdf`.
3. Click **Save**.

The slides PDF is written at once. A handout or notes PDF is built with
TeX first, and a bar above the source shows that it is being built;
**Cancel** stops the build and writes nothing.

![The bar above the source pane while a handout is built: "Building the handout…" with a Cancel button](../assets/export-handout-bar.png)

Handouts with 2 or 4 frames per sheet use letter paper if your
computer's region is the United States or Canada, and A4 elsewhere.

### Export pictures of the slides

1. Choose **File ▸ Export ▸ Slide Images ▸ Every Slide…** or **Last Step
   of Each Frame…**.
2. Choose the folder the pictures go in.

Each picture is a PNG 1920 pixels wide, named after the main file and
numbered in order: `talk-slide-01.png`, `talk-slide-02.png`, and so on.
The bar above the source counts them ("Saving slide images… 3 of 12")
and has a **Cancel** button.

### When an export finishes or fails

When an export is done, the status bar says where it went. If it fails,
the bar above the source turns yellow and says why; **Close** hides it.

To export from a terminal, or in CI, use `beambu export`: see the
[beambu reference](../beambu/reference.md).

## Where to go next

- [Editing a deck](editing.md): text on the slide, the source, frames
  and sections.
- [Themes and the Format sidebar](format.md): the Slide, Deck and Theme
  tabs.
- [TeX](tex.md): which TeX builds the deck, and what to do when a build
  fails.
