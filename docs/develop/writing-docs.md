# Writing these docs

This site is built from the Markdown in `docs/` with
[Zensical](https://zensical.org) (`mkdocs.yml`). Zensical is a Python
tool, and the one exception to the project's rule against Python: it
builds this site and nothing else, never the app.

## Preview and build

```sh
python3 -m venv .venv-docs && .venv-docs/bin/pip install -r requirements-docs.txt
cmake -P cmake/docs-man.cmake        # the man pages' pages
.venv-docs/bin/zensical serve        # http://localhost:8000, rebuilt as you edit
.venv-docs/bin/zensical build --strict
```

On Windows the venv's programs are in `Scripts`, not `bin`:

```powershell
python -m venv .venv-docs; .venv-docs\Scripts\pip install -r requirements-docs.txt
cmake -P cmake/docs-man.cmake
.venv-docs\Scripts\zensical serve
.venv-docs\Scripts\zensical build --strict
```

`cmake/docs-man.cmake` makes the two reference pages from the man pages
with `mandoc`, which macOS has and Linux installs as the `mandoc`
package. Without it, the script warns and writes stand-in pages, so the
site still builds but those two pages are not the real ones.

`--strict` fails on a broken link or a page missing from the navigation,
as the docs CI job does (`.github/workflows/docs.yml`).

## Who each part is for

- **Guide** (`docs/guide/`): people using the app. Assume no knowledge of
  the code, CMake or the build. Explain in the app's own words.
- **beambu** (`docs/beambu/`): people using the command line, in a
  terminal or in CI. The reference page is made from `docs/man/beambu.1.in`:
  change the man page, never `reference.md`.
- **Developers** (`docs/develop/`, and the documents kept in place:
  `translating.md`, `translation-glossary.md`):
  people building or changing the app.

A page belongs to one of them. If a user page needs a developer's detail,
link to it.

## How to write

- Address the reader as "you". One task a section, titled by what the
  reader wants to do ("Open a deck's folder", not "Folder support").
- Short sentences. Lists for steps, in the order they are done.
- Full sentences, each with a subject and a verb. Do not write in a clipped
  style that drops verbs and articles to save space ("A preset for
  Windows, which git ignores:", "Built so", "for yours to build on"). Write instead what a
  person would say: "You can put your own presets in
  `CMakeUserPresets.json`, which git ignores."
- American English: color, center, canceled, license.
- Menu paths as the app shows them, with ▸: File ▸ Open Folder…. Take
  every menu item's, button's and setting's name from the code (the
  `tr("…")` strings in `src/app/`), not from memory, and the macOS
  application menu as "Beamer Builder ▸ …".
- Keyboard shortcuts as macOS writes them, with the Windows and Linux one
  after: ⌘S (Ctrl+S).
- Steps that differ by system go in content tabs:
  `=== "macOS"`, `=== "Windows"`, `=== "Linux"`, each followed by its
  steps indented four spaces.
- Admonitions for what the reader must not miss: `!!! note`, `!!! warning`.
  Not for decoration.
- End a Guide page with where to go next.

## Say only what is true

Every statement about what the app does is checked against the app or its
code before it is written: run it, read the code, or find the test that
shows it. What could not be checked is left out, or marked as not yet
tried. Never describe a feature as it was planned rather than as it is
built.

How the operating system behaves (security prompts, Gatekeeper,
SmartScreen and Smart App Control, editing the PATH) is not ours to
describe or hedge about: say what the reader will see and link to the
system maker's help page.

## Pictures

- In `docs/assets/`, PNG, named for what they show
  (`open-folder-menu.png`), each with alt text that says what it shows.
- Pictures of the window are taken by the window's tests running on a
  Mac's real display, so they show the app as people see it (the system's
  look, at the display's resolution), and scaled for the page:

    ```sh
    cmake -DTESTS=build/dev/bin/deck_app_tests -P cmake/docs-shots.cmake
    ```

  The script needs ImageMagick's `magick` (`brew install imagemagick`)
  and stops without it. It lists which test shot becomes which picture.
  To add one, add its line there; to remake them after the window
  changes, run it again. Test windows open on the screen while it runs.
  Never use the tests' offscreen shots (Qt's plain Fusion look), and
  crop away any path that names the computer's user.
