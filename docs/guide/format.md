# Themes and the Format sidebar

The Format sidebar, at the right of the window, shows the options for
what you have selected and writes each change into the deck's `.tex`
files. You switch between its three tabs with the buttons along its top:

- **Slide**: the block you selected and the frame it is in.
- **Deck**: the title page's data and the options of `\documentclass`.
- **Theme**: the deck's theme, layout, fonts and colors.

To show or hide the sidebar, see
[Show and hide the panes](getting-started.md#show-and-hide-the-panes).
When you click another frame, the sidebar stays on the same tab and at
the same place in it.

## How a setting is written

- Each field shows what the source says. **Not set** means the deck
  writes nothing there. Where Beamer's choice is known, the pop-up names
  it instead, such as **Default (11pt)**.
- Choosing **Not set** again, or emptying a field, removes what was
  written in the source.
- A value the sidebar cannot change is shown dimmed, and its tooltip
  says **Edited in the source**. Change it in the source pane.
- Hold the pointer over a setting's name to see its name in TeX.
- Changes on the **Slide** tab go into the frame's file. Changes on the
  **Deck** and **Theme** tabs go into the preamble of the deck's main
  file.
- Every change is one step of **Edit ▸ Undo**, and the deck is built
  again after it, as after any edit.

## The Slide tab

Click something on the slide to select it (see
[Select something on the slide](editing.md#select-something-on-the-slide)).
The Slide tab then has a group for the selected block and one for its
frame. With nothing selected, it asks you to click a frame or something
on the slide.

![The Slide tab with a paragraph selected on the slide: under Text 1.1, Alignment is set to Center, and the source shows the paragraph inside a center environment](../assets/format-slide-alignment.png)

The block's group is headed by what the block is and where it is in the
frame, such as "Picture 2.2.1" (the first block in the second block in
the second block). Its settings depend on what it is:

- **Appears on**: the overlay slides the block is shown on, as Beamer
  writes them (`2-` means from the second slide on).
- **Kind**: for a list, **Bullets**, **Numbers** or **Descriptions**;
  for a block, its environment, such as `alertblock`.
- **Alignment**: see [Align a block](editing.md#align-a-block).
- For a picture: **Width**, **Height**, **Scale** and **Keep aspect ratio**.
- For columns: **Alignment**, **Only text width** and **Total width**.
- For a code listing: **Language** and **Line numbers**.
- For a table: **Table cells**, a grid of its cells as TeX. Type in a cell
  to change it; Tab moves to the next cell.

The frame's group, headed "Frame" and the frame's number, has these
settings:

- **Title** and **Subtitle**.
- The frame's options: **Plain** (no head, foot or sidebar from the
  theme), **Squeeze**, **No frame number**, **Fragile (verbatim)** (needed
  for verbatim text and code), **Break over slides**, **Break equations**,
  **Shrink to fit** and **Label**. An option that can take a value has a
  box to turn it on and a field for the value, which can stay empty.
- **Alignment**: Beamer's `t`, `c`, `b` or `s` option for the frame.
  When it is not set, the frame follows the deck's alignment.
- **Transition** and **Transition seconds**.
- **Note**: the frame's speaker note.

When the title page is selected, the Slide tab says that the title page
shows the deck's title, author and date. **Edit Them in Deck** goes to
the Deck tab, where you can edit them.

## The Deck tab

The Deck tab has one group, **Deck**. Its first fields are the title
page's data: **Title**, **Subtitle**, **Author**, **Institute**,
**Date**, **Title graphic**, **Subject** and **Keywords**.

- A **Date** that is not set shows today's date on the title page.
- You can type TeX into **Title graphic**, or click **Picture…** to
  choose a picture, such as a logo. A picture from outside the deck's
  folder is copied into the deck's `images` folder first. It is written as
  `\includegraphics[height=1.5cm]{…}`.
- **Subject** and **Keywords** go into the PDF's document properties,
  not onto a slide.

The rest are the options of `\documentclass`:

- **Aspect ratio**: the slides' shape, such as 16:9 or 4:3. When it is
  not set, the slides are 4:3.
- **Font size**: from 8pt to 20pt. When it is not set, the size is 11pt.
- **Variant**: `handout` or `trans`. When it is not set, the deck is
  built as slides to present.
- **Alignment**: `t` puts every frame's content at the top, and `c`
  centers it. When it is not set, the content is centered.
- **Draft**, **Ignore text outside frames**, **Compact navigation**,
  **Only text width**, **Number theorems by section**, **No theorem
  environments**, **Without amsthm**, **Without amssymb**, **Equation
  numbers on the left** and **Equations flush left**: each of these is a
  box that adds or removes its option.

## The Theme tab

![The Theme tab's first group: the theme's name, Beamer's default, with Change… beside it; Import… and Save… buttons; pop-ups for Colors (set to whale), Fonts, Inner (lists, blocks) and Outer (head and foot), each but Colors set to Theme's own; and the Navigation symbols box, checked](../assets/theme-tab-theme-group.png){ align=right width=231 }

The Theme tab's first group, **Theme**, names the deck's theme
("Beamer's default" when it has none). Under it are the theme's options,
the **Import…** and **Save…** buttons, the color, font, inner and outer
themes, and **Navigation symbols**. Below that are three more groups:
**Layout**, **Fonts** and **Colors**.

Where a pop-up's first choice is the theme's own (**Theme's own**, or a
name followed by "(theme)"), choosing it removes the deck's line, so the
theme decides again.

### Choose a theme

1. On the Theme tab, click **Change…** beside the theme's name.
2. The **Choose a Theme** window shows the themes New Deck offers first,
   then every other theme your TeX can load. Each tile is a picture built
   with your TeX, and the tiles fill in as they are built. A grayed-out
   tile could not be built; hold the pointer over it to see why.
3. Double-click a theme, or choose one and click **Use This Theme**.

![The Choose a Theme window: "Double-click a theme to use it, or choose one and press Use This Theme." over a grid of title-page pictures (Beamer's default, Madrid, Boadilla, CambridgeUS, Singapore, Berlin, Copenhagen, Warsaw and more), Madrid chosen, with Use This Theme and Cancel at the bottom](../assets/choose-a-theme.png)

Beamer Builder writes the deck's `\usetheme` line, or changes it. If the
theme comes with the app (New Deck's **Included With the App**), its
files and its license are copied beside the deck's main file, so the
deck builds anywhere. If a file of the same name is already there,
Beamer Builder leaves it unchanged.

### Set the theme's options

Under the theme's name are the options its theme file declares:

- An option that is turned on by writing it and off by leaving it out
  is a box.
- An option that takes true or false is a pop-up of **On**, **Off** and
  **The theme's default**.
- An option that takes a value is a field. If you leave it empty, the
  theme's default is used.

**As written** shows the whole option list exactly as it appears in the
deck's `\usetheme[…]{…}` line. You can type an option there that the
sidebar does not list. For a theme that declares no options the sidebar can read, the
field is named **Options**.

The color, font, inner and outer themes chosen below have their options
under their pop-ups in the same way, when they have any.

### Choose color, font, inner and outer themes

The **Colors**, **Fonts**, **Inner (lists, blocks)** and **Outer (head
and foot)** pop-ups list Beamer's own color, font, inner and outer
themes. Choosing one writes its `\usecolortheme`, `\usefonttheme`,
`\useinnertheme` or `\useoutertheme` line.

**Navigation symbols** shows or hides Beamer's small arrows at the bottom
right of each slide. When it is turned off, it writes
`\setbeamertemplate{navigation symbols}{}`.

### Change the layout

The **Layout** group has a pop-up for each of **Head**, **Foot**, **List
bullets**, **Numbered lists**, **Contents entries** and **Title page**.
The first choice is the theme's own template, which is named when TeX
can tell what it is, such as **Triangle (theme)**. Another choice writes a
`\setbeamertemplate` line, such as
`\setbeamertemplate{footline}[frame number]`.

- A template the deck writes as TeX code shows **Written in the source**
  and cannot be changed here.
- **Another template…** lists every other template that Beamer and the
  deck's themes offer a choice for. Choose one to add a row for it.

### Change fonts

The **Fonts** group has a row for each of **Title**, **Frame title**,
**Block titles**, **Accent text** and **Foot**. Each row has two pop-ups:

- A size, from **Tiny** to **Hugest** (LaTeX's `\tiny` to `\Huge`).
- A style: **Bold**, **Italic**, **Bold italic**, **Small capitals** or
  **Regular**.

Both are written in one `\setbeamerfont` line, which keeps any other
keys the deck wrote in it. **Another font…** adds a row for any other
font that Beamer and the deck's themes name.

### Change colors

The **Colors** group has a row for each of **Accent**, **Text**,
**Background**, **Frame title**, **Title page title**, **Alerted text**
and **Bars: first** to **Bars: fourth**, and then one for every other
color the deck sets, by Beamer's name for it.

Each row has a swatch for the text color, a swatch for the fill, or
both. Hold the pointer over a swatch to see which it is and its value.

- A dashed edge means the swatch shows the theme's color, as TeX works
  it out after a build. A solid edge means the deck sets the color.
- Click a swatch to choose a color. It is written as one
  `\setbeamercolor` line.
- **Theme's**, beside the color's name, removes the deck's line and goes
  back to the theme's color.

### Files that compile alone

Some decks repeat the theme in the preamble of each frame file, so that
each file can be built alone. When the deck has such files, the Theme tab
has a group, **Files That Compile Alone**. It says how many there are,
names up to three whose look differs from the main file's, and says that
changes on the Theme tab go to the main file only.

**Give Them This Look** writes the main file's theme, color, layout and
font lines into each of those files. One **Edit ▸ Undo** takes back the
change to all of them.

## Take the look of another deck

A deck's *look* is its theme lines, its `\setbeamercolor`,
`\setbeamertemplate` and `\setbeamerfont` lines, and the color
definitions those lines use.

1. On the Theme tab, choose **Import… ▸ From Another Deck…**.
2. Choose the other deck's main `.tex` file.
3. The **Bring In a Look** window lists the lines of that deck's look,
   each checked. Uncheck a line to leave it out.
4. If that deck keeps theme files beside it, they are listed under
   **Files it uses, copied beside this deck:**, each checked. A file
   this deck already has is marked **(already here, kept)** and is not
   copied.
5. Click **Apply**.

The lines you kept take the place of this deck's theme, colors, layout
and fonts in its preamble. Its other color definitions stay.
**Edit ▸ Undo** brings the old look back.

### Use a theme's files

1. Choose **Import… ▸ Theme Files (.sty)…**.
2. Choose the theme's files: its `.sty` files and any pictures they use.

The files are copied beside the deck's main file. If a file of the same
name is already there, Beamer Builder leaves it unchanged. If one of the files is a theme
(`beamertheme<Name>.sty`, or a color, font, inner or outer theme such as
`beamercolortheme<Name>.sty`), the deck uses it. The status bar says
what was copied and which line the deck now has.

### Take the look of a compiled PDF

A PDF does not say which theme made it, so this import is a best effort:
Beamer Builder finds a theme that draws its bars and bands in the same
places, and recolors it.

1. Choose **Import… ▸ From a PDF (Best Effort)…** and choose the PDF.
2. Beamer Builder reads the PDF's first 12 pages. The **Bring In the Look
   of a PDF** window shows a frame of the PDF beside up to six of the
   themes New Deck offers, each with a percentage that says how alike its
   layout is.
3. Choose a theme and click **Use This Theme**, or double-click it.
4. TeX works out the theme's colors. The **Bring In a Look** window then
   lists the theme's line and the color lines that match it to the PDF.
   Review them and click **Apply**, as you would for another deck.

Logos, pictures, shading and fonts are not brought in. If the PDF is in
Beamer's default look, the status bar says there is nothing to bring in.

## Save a look as one of My Themes

1. On the Theme tab, choose **Save… ▸ As a Preset…**.
2. In **Name:**, type a name for it. The field starts with the deck's
   folder name.
3. Click **Save**.

If a preset of that name already exists, the window tells you. Click
**Save** again to replace it.

The saved look, a *preset*, is then offered in two places:

- **Import…** lists it as **Preset:** followed by its name. Choosing it opens the
  **Bring In a Look** window with its lines.
- **File ▸ New Deck…** lists it first, under **My Themes**, with the
  theme it is based on.

A preset is a TOML file. It is kept in the `themes` folder inside the
folder that Settings shows as **Themes and TeX:** on its **Folders**
tab. A deck in
Beamer's default look, with no look lines of its own, cannot be saved.

### Save the look as a theme file

1. Choose **Save… ▸ As a Theme File…**.
2. In **Theme name:**, type a name of letters and digits only. The field
   starts with `MyTheme`.
3. Click **Save**.

Beamer Builder writes the look into `beamertheme<Name>.sty` beside the
deck's main file, and the deck's look lines become one line,
`\usetheme{<Name>}`. The theme file stays in the deck's folder, so it
goes wherever the folder goes.

## The window's appearance and language

These settings change the window, not the deck.

**View ▸ Appearance** chooses **Same as the System**, **Light** or
**Dark**, and then the window's colors: **Beamer Builder**, **Solarized**,
**GitHub**, **One**, **Dracula (dark only)** or **Nord (dark only)**. A
choice takes effect at once.

Settings (**Beamer Builder ▸ Settings…**, ⌘, on macOS; **File ▸
Settings…** on Windows and Linux) has the same choices on its
**Appearance** tab, named **Appearance:** and **Theme:**. There,
**TeX colors:** colors the TeX in the source pane, and in the editor that
opens over the slide, with another theme's colors, or **Same as the
theme**. The picture under them shows the window
in the colors chosen. Buttons, pop-up menus and tabs keep the system's
look.

You set the window's language with **App language:**, under **Language**
on the **General** tab. Choose **Same as the system** or a language. A
language that is not fully translated shows how far its translation has
got, such as "not yet translated" or "machine-translated, not yet
reviewed". The new
language takes effect when Beamer Builder starts again.

[Settings](settings.md) describes the rest of what Settings holds.

## Where to go next

- [Editing a deck](editing.md): text on the slide, the source, inserting
  things, frames and sections.
- [Getting started](getting-started.md): New Deck, where your presets
  appear under My Themes.
- [TeX](tex.md): which TeX builds the deck, and what to do when a theme
  needs a package or font you do not have.
