# beambu

`beambu` is Beamer Builder on the command line. It reads, edits and
builds a deck as the app does, without the window. Use it in a terminal,
in a script, or in CI to build a course's slides on every push.

It comes with the app. To run it by name, set it up as follows:

- **Linux:** the package puts it on the search path as `/usr/bin/beambu`.
- **Windows:** choose "Add beambu to the PATH" in the installer, then open
  a new terminal.
- **macOS:** choose Beamer Builder ▸ Install the beambu Command. It links
  `/usr/local/bin/beambu` to the copy inside the app, and asks for an
  administrator's password if you do not have permission to change that
  folder. You can also make the link yourself in a terminal:

    ```sh
    sudo ln -s "/Applications/Beamer Builder.app/Contents/MacOS/beambu" /usr/local/bin/beambu
    ```

`beambu --version` says which version you have and where its templates
are.

## Make a deck

```sh
beambu new talk --title "My talk" --author "A. Speaker" --theme Madrid
```

`--layout` chooses how the deck is split into files: `single` (one file,
the default), `sections` (a file per section) or `frames` (a file per
frame). `beambu themes` lists the themes your TeX can load.

## See what is in a deck

```console
$ beambu outline --paths talk/talk.tex
Title:     My talk
Author:    A. Speaker
Date:      \today
Class:     beamer [aspectratio=169]
Theme:     Madrid (usetheme)
Frames:    3, slides: 3

Frame 1  (1 slide)  talk.tex:11
    1       titlepage

section 1: Introduction

Frame 2 "Introduction"  (1 slide)  talk.tex:17
    1       itemize
```

Frames are counted from 1 in presentation order. The numbers before each
block (`1`, and `2.1` for the first item of a second block) are the paths
you give to edits.

## Edit a deck

On its own, an edit shows what it would change as a diff, and changes
nothing:

```console
$ beambu edit talk/talk.tex 2 title "Why it matters"
@@ talk.tex:17 @@
-\begin{frame}{Introduction}
+\begin{frame}{Why it matters}
```

Add `--write` to save it, and `--build` to build the deck with the edit.
A file is written only if it has not changed since `beambu` read it. The
edits include a frame's title and options, a block's text, list items,
alignment, inserting blocks, and sections; the [reference](reference.md)
lists them all.

## Build a deck

```sh
beambu build talk/talk.tex --out build
```

The deck is built in a copy of its folder, so nothing TeX writes lands
beside your files. `beambu export` makes a handout or notes pages.

## Build in CI

`beambu build` exits with a non-zero status when the deck does not build,
so a CI job can build every deck and fail on the first that breaks:

```sh
for deck in decks/*/main.tex; do beambu build "$deck" --out "build/$(dirname "$deck")" || exit 1; done
```

The machine needs TeX on its search path; otherwise, pass `--tex-dir`
with the folder TeX's programs are in.

## Where to go next

The [reference](reference.md) is the manual page. It lists every
command, option, edit and exit status.
