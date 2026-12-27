# Test corpus

Real decks the reader must round-trip byte for byte. Files here are test
data: never reformat, re-indent or "fix" them, and keep their line endings.

- `sample-deck/` — 13 frames in 13 files, pulled in by `\import` from
  `all/all.tex`. Each frame file is a `standalone` document with its own
  preamble.
- `overlay-cases/` — one frame per way of writing an overlay (`<+->`
  lists, `\pause`, `\only`, `\alt`, overlays on blocks, images, titles,
  inside TikZ, less-than signs in math). It needs `tikz` to compile.
- `planted-errors/` — a deck that fails on purpose: an undefined macro in
  the preamble, in a normal frame in an `\input` file, and in fragile
  frames written seven ways. Every line holding a macro named
  `\undefined…` must get exactly one error report (in a normal frame, at
  its `\end{frame}` line). It needs only Beamer.

- `section-hooks/` — frames TeX makes that are not written in the body:
  `\AtBeginSection[]` (none for the starred section), `\AtBeginPart`, and
  an `\AtBeginSubsection` set halfway through that makes two frames, one of
  two slides, with a commented-out frame that must not count. It needs only
  Beamer.
- `theme-frames/` — frames TeX makes that the deck does not write, as
  themes make them: a title page from `\maketitle` and a section page from
  a hook in a package the reader does not read (`themeframes.sty`); and
  frames written as decks write them: one in a group of its own (`{ …
  }`), one in parts (`allowframebreaks`). TeX makes 8 frames of the 4
  written. It needs only Beamer.
- `long-build/` — a frame TeX takes minutes over (a loop of two billion
  steps), for stopping a build part way: `beambu_stop` sends `beambu` a TERM
  signal and checks no TeX is left running. It needs only Beamer.
- `columns/` — a frame of two columns, the second of a single line: each
  column is drawn where it is, not across the row (TeX reads the row
  mostly where the second column starts). It needs only Beamer.

Beside each deck, `<name>.expected/` holds what the deck is known to
produce:

- `slides.txt` — slides per frame as TeX made them (from the `.nav` file);
  a line `hook <n>` is a frame a section hook made.
  The reader's own count is tested against it. Regenerate it by compiling
  the deck whenever the deck changes.
- `outline.txt` — the output of `beambu outline`, compared line for line.
  After an intended change, regenerate with
  `beambu outline tests/corpus/sample-deck/all/all.tex`.
