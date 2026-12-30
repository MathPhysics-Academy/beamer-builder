<h1>
  <img src="resources/icons/beamer-builder.svg" width="48" align="top" alt="">
  Beamer Builder
</h1>

Beamer Builder is a cross-platform, interactive editor for
[LaTeX Beamer](https://ctan.org/pkg/beamer) presentations that works on a slide
deck's own `.tex` files. Bundled with Beamer Builder is a command-line tool
`beambu`, built on the same libraries as the GUI.

<p align="center">
  <img src="docs/assets/readme-window.png" width="800" alt="The Beamer Builder window: the frames on the left, the slide as TeX drew it, its source below, and the Format sidebar on the right">
</p>

Beamer Builder brings functionality common in other presentation software to
the creation of LaTeX Beamer slides:

- Edit slides directly in the Slide View
  - insert blocks, lists, equations, tables, code and images
  - add sections, move and duplicate frames
  - undo / redo edits
- See TeX's errors where they come from, and the source of whatever you
  click on the slide.
- Present with Presenter View (notes, the next slide, a timer); export
  a handout, notes pages or an image per slide.
- Bring your own TeX distribution, or let the app download TinyTeX.
- Use `beambu` to outline, build, edit and export decks from a terminal, in
  scripts and CI.

## Languages

The app is written in English and contains machine translations for the
following languages:

- Chinese, Simplified (简体中文)
- French (Français)
- German (Deutsch)
- Italian (Italiano)
- Japanese (日本語)
- Korean (한국어)
- Polish (Polski)
- Portuguese, Brazil (Português, Brasil)
- Russian (Русский)
- Spanish (Español)
- Swedish (Svenska)
- Turkish (Türkçe)
- Ukrainian (Українська)

Change the app's language in Settings and restart the app. For contributors
looking to add or modify translations, please see
[Translating](docs/translating.md).

## Install

Beamer Builder runs on

- Apple Silicon and Intel macOS 15 and later,
- Windows 11, and
- Linux (Debian 13, Ubuntu 25.10 and later, Fedora 42 and later).

Download it from the
[releases](https://github.com/MathPhysics-Academy/beamer-builder/releases),
then see [Installing](docs/guide/installing.md).

Conceivably other platforms are also supported (untested), see
[building for macOS and Linux](docs/develop/building.md) or
[building for Windows](docs/develop/building-windows.md) for building from
source.

## Documentation

- [Guide](docs/guide/getting-started.md): using the app.
- [`beambu`](docs/beambu/index.md): the command line tool.
- [Developers](docs/develop/index.md): building it from source, how the
  code is laid out, the tests.

[Writing these docs](docs/develop/writing-docs.md) explains how documentation
is built.

## License

Copyright &copy; 2026 Math/Physics Academy.

Beamer Builder is licensed under the Apache License, Version 2.0: see
[LICENSE](LICENSE).

Some folders hold other people's work, each under its own license:

- [`licenses/`](licenses/README.md): the license texts of everything
  that ships with the app, from the libraries it is built with (Qt,
  PDFium and others) to the Beamer themes it carries in
  `resources/templates/`. Its README lists each part, its version,
  its license and its copyright holders.
- [`tests/decks/`](tests/decks/SOURCES.md): Beamer decks published by their
  authors, which the tests build to check the app against decks as
  people write them. They are not part of the app and do not ship with
  it. Each folder keeps its own license file; `tests/decks/SOURCES.md`
  gives each deck's source, the commit it was copied at, and its
  license (MIT, Apache-2.0, GPL-3.0, CC-BY-SA-4.0, LPPL-1.3c, CC0 or
  the Unlicense). Logos and other marks in them belong to their owners.
