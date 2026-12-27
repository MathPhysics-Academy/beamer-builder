# Third-party notices

Beamer Builder itself is licensed under the Apache License 2.0 (`LICENSE`,
here and at the top of the source).

Beamer Builder is built with the software below. Each part's license
text is in this folder, as its authors ship it; the app carries this
folder (on macOS in `Beamer Builder.app/Contents/Resources/licenses`) and
shows it under Help ▸ Third-Party Licenses.

| Part | Version | License | Copyright | Text | In the app |
|---|---|---|---|---|---|
| Qt (Core, Gui, Widgets, Svg, and the platform, style, image-format and icon plugins) | 6.12.1, Qt's own builds | LGPL-3.0-only (Qt is also offered under GPL and commercial terms) | The Qt Company Ltd. and other contributors | `qt/LICENSES/LGPL-3.0-only.txt`, `qt/LICENSES/GPL-3.0-only.txt` | Linked dynamically, as the frameworks and plugins in the bundle |
| Parts bundled inside Qt (FreeType, HarfBuzz, libjpeg-turbo, libpng, PCRE2, double-conversion, md4c, tinycbor, Unicode data and others) | as in Qt 6.12.1 | each listed, with its copyright, in `qt/qtbase-6.12.1.spdx` and `qt/qtsvg-6.12.1.spdx` (Qt's own, from its macOS build) | their authors, as listed there | `qt/LICENSES/` | Inside the Qt frameworks |
| PDFium | chromium/8165 | BSD-3-Clause | The PDFium Authors | `pdfium/licenses/pdfium.txt` | Linked dynamically (`libpdfium.dylib`) |
| Parts bundled inside PDFium (Abseil, AGG, dragonbox, fast_float, FreeType, HarfBuzz, Highway, ICU, Little CMS, libjpeg-turbo, OpenJPEG, libpng, LLVM libc, simdutf, zlib) | as in that build | each in its own file | their authors, as each file says | `pdfium/licenses/` | Inside `libpdfium.dylib` |
| pdfium-binaries (the build of PDFium used) | 8165 | MIT | Benoit Blanchon | `pdfium/LICENSE-pdfium-binaries` | — |
| OpenSSL | 3.5 | Apache-2.0 | The OpenSSL Project Authors | `openssl/LICENSE.txt` | Linked dynamically (`libssl`, `libcrypto`), for downloading TeX |
| LLVM libc++, libc++abi, libunwind | 23 | Apache-2.0 WITH LLVM-exception | The LLVM Project contributors | `llvm/LICENSE.TXT` | Linked dynamically, in the bundle |
| Glaze | commit fffc946c | MIT | Stephen Berry | `glaze/LICENSE` | Compiled in (headers) |
| Boost.Capy, Boost.Corosio | the commits in `cmake/DeckDependencyCommits.cmake` | BSL-1.0 | their authors | `boost/LICENSE_1_0.txt` | Compiled in |
| GCC's libstdc++ and libgcc (Linux packages only) | 16.2 | GPL-3.0 with the GCC Runtime Library Exception 3.1, which lets programs of any license use them | Free Software Foundation, Inc. | `gcc/COPYING3`, `gcc/COPYING.RUNTIME` | Linked dynamically, in `lib` |
| ICU (Linux packages only, as Qt's Linux build needs it) | 73.2 | Unicode-DFS-2016 (the Unicode license agreement of ICU 73), with the notices of the parts in ICU | Unicode, Inc. and others | `icu/LICENSE` | Linked dynamically by Qt, in `lib` |

**The app's icon.** Drawn for the project (`resources/icons`) and under
the app's own license. Its letters "BB" are Fira Sans Medium (The Mozilla Foundation,
Telefonica S.A., bBox Type GmbH and Carrois Corporate GbR; SIL Open Font
License 1.1, Reserved Font Name "Fira"), drawn as outlines; the font
itself is not part of the app.

**Theme pictures.** The app carries a picture of each theme New Deck
and the theme picker offer (`resources/theme-previews`, made by the
project's `theme-shots` tool): a small deck of the project's own text,
typeset by TeX in that theme. The themes stay in the user's TeX; these
are pictures of what they produce. Each theme is its authors' work:
Beamer's own themes (Madrid, Boadilla, CambridgeUS, Singapore, Berlin,
Copenhagen, Warsaw, the default), GPL-2.0-or-later or LPPL-1.3c; Metropolis,
Matthias Vogelgesang and the LaTeX community, CC-BY-SA-4.0; Moloch, Johan Larsson, CC-BY-SA-4.0;
Focus, Pasquale Claudio Africa and the LaTeX community, GPL-3.0;
SimplePlus and SimpleDarkBlue,
Pin-Yen Huang, Unlicense. The pictures of Metropolis and Moloch are shared under
CC-BY-SA-4.0 as those themes are. Fonts shown: Latin Modern and Computer
Modern (GUST Font License, Knuth's), Fira Sans and Fira Math (SIL Open
Font License 1.1).

**Color themes.** Settings ▸ Appearance offers the colors of five
well-known editor themes, as their authors publish them, under their
names: Solarized (Ethan Schoonover), GitHub's Primer colors (GitHub),
One Light and One Dark (the Atom project), Dracula (Zeno Rocha and
contributors) and Nord (Arctic Ice Studio and Sven Greb), each MIT
licensed. Only color values are used; no file of theirs is in the app.

**Themes the app carries.** Five themes are in the app itself
(`resources/templates`), and their files are copied beside a deck that
uses one, with their license file, so the terms travel with the deck:

| Theme | License | Copyright | Text |
|---|---|---|---|
| Execushares | MIT | Kenton Hamaluik | `templates/execushares/LICENSE`, copied as `LICENSE-Execushares.txt` |
| Blackboard, Notebook, DarkConsole, LightConsole (kmbeamer) | MIT | Kazuki Maeda | `templates/kmbeamer/LICENSE`, copied as `LICENSE-kmbeamer.txt` |

Two whole decks are carried too, to start a deck from (New Deck ▸ From a
template); their files and license are copied into the new deck's folder:

| Template | License | Copyright | Text |
|---|---|---|---|
| Minimalist | MIT | Pascal Michaillat | `templates/michaillat/LICENSE.md`, copied as `LICENSE-michaillat.md` |
| Clean | Apache-2.0 | klb2 (github.com/klb2/beamer-presentation-template) | `templates/klb2/LICENSE`, copied as `LICENSE-klb2.txt` |

**Qt under the LGPL.** Every package carries Qt's own build of Qt
6.12.1, unmodified (qtbase, qtsvg, and from qttools and qttranslations
what the app loads), whose sources are at
https://download.qt.io/archive/qt/6.12/6.12.1/submodules/. It is linked
dynamically, so it can be replaced with another build of the same
version: the Qt frameworks in the macOS app's bundle, the DLLs beside
`beamer-builder.exe`, and the libraries in `/opt/beamer-builder/lib`.

Not part of the app, so not listed above:

- TeX, Beamer, its themes and the packages a deck loads: the TeX
  installation found on the computer (or TinyTeX, downloaded on request),
  run as separate programs. Their licenses are in that installation.
- The decks in the repository's `templates/` folder: each keeps its own
  license, listed in `templates/SOURCES.md`. None is in the app.
