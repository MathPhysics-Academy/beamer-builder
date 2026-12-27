# beamer-builder: rules for Claude

## Code
- C++23 with modules and `import std`, built with Homebrew Clang (LLVM 23) and Ninja. Every library is a module (`deck.core`, `deck.beamer`, `deck.engine`, `deck.compile`, `deck.pdf`, `deck.session`). The window (src/app) is Qt 6 code that imports them.
- **Window structure:**
  - The window has no `Q_OBJECT` and no moc, by design.
  - Parts are plain classes held by `WindowImpl` (inside `WindowParts`, so they outlive the widgets). They reach the rest through `WindowCore`; reuse its functions rather than adding look-alikes.
  - Connections use a widget the part owns as their context object.
  - Widget object names stay as they are: the window tests find widgets by name.
- **Size and layout:**
  - No function longer than 60 lines (`function_length` test).
  - One declaration per line (clang-tidy's readability-isolate-declaration).
  - Format changed files with `clang-format -i` (.clang-format, the "lam" style). The `clang_format` test fails on any file it would change.
- **Analysis:**
  - Warnings are errors with `-DDECK_WERROR=ON`.
  - clang-tidy with .clang-tidy (bugprone, concurrency, one declaration a line) is clean over src/ and tools/.
  - With `-DDECK_CLAZY=<clazy-standalone>`, `cmake --build <build> --target clazy` checks the Qt mistakes kept out of src/app.
- **Language:** American English everywhere: color, center, canceled, license. Third-party license texts stay as written.
- **Banned:** no Python or Node in the app or its build (the docs site's generator, Zensical, is the one exception: it builds the site alone, `requirements-docs.txt`), no FetchContent (third-party code is installed separately and found with find_package), no AppImage.

## Docs
- The site is `docs/` with `mkdocs.yml` (Zensical); docs/develop/writing-docs.md says how to write and build it. Guide pages are for people using the app, Developers pages for people changing it.
- A change people see updates its Guide page in the same branch. A man page is the source of its reference page (`cmake/docs-man.cmake`): never edit the made page.

## Translations
- Window words use `tr()` (context `Window`); library messages use `QT_TRANSLATE_NOOP("Messages", …)`.
- After words change, run `cmake --build <build> --target update_translations` and commit **every** .ts file it changes, the 13 languages' with the source's.
- New words get drafted for the 13 languages through `translation-check --export`/`--import`, then `refresh_translations`. Drafts stay drafts until a native speaker reviews them.

## Tests
- `ctest --test-dir <build> -E '^app\.'`: everything but the window.
- The window: `DECK_APP_ONLY=<parts> QT_QPA_PLATFORM=offscreen <build>/bin/deck_app_tests tests/corpus`. `--list` names the parts. With no `DECK_APP_ONLY` it runs them all.
- Scale the tests to the change: the parts a change touches while working. The whole window suite and the ASan build (`-DDECK_SANITIZE=address;undefined`) run once at the end of a series, not after every step.
- A window part's check count varies from run to run: compare failures, not counts.

## Git
- Never push, open pull requests, or merge into main: the user does. Never squash: branches land by merge commit.
- Fetch before rewriting history.
