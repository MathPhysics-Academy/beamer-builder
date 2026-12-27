# Developers

These pages are for people who build Beamer Builder from source or change
it. If you want to use the app, start with the [Guide](../guide/installing.md)
instead.

## What is here

- [Building from source](building.md): what to install on macOS and
  Linux, and how to configure, build, run and install. Windows has
  [a page of its own](building-windows.md).
- [Architecture](architecture.md): the six modules and which imports
  which, the window and its parts, and the threads.
- [Testing](testing.md): CTest and its labels, the window's suite, the
  sanitizer builds, fuzzing and the static checks.
- [Writing these docs](writing-docs.md): how this site is built, and how
  its pages are written.
- [Translating](../translating.md) and the
  [translation glossary](../translation-glossary.md): adding a language,
  and keeping the 13 languages in step with the source.

## The project's rules in brief

The full list is
[CLAUDE.md](https://github.com/MathPhysics-Academy/beamer-builder/blob/main/CLAUDE.md)
at the top of the repository. It is written for Claude sessions working
on the code, and the same rules hold for everyone. In short:

- **C++23 with modules and `import std`.** Every library is a module:
  `deck.core`, `deck.beamer`, `deck.engine`, `deck.compile`, `deck.pdf`
  and `deck.session`. The window (`src/app`) is Qt 6 code that imports
  them.
- **The window uses no `Q_OBJECT` and no moc.** The window's parts are plain classes, and
  their connections use a widget the part owns as their context object
  ([Architecture](architecture.md#the-window)).
- **No function may be longer than 60 lines**, and each line holds one
  declaration. The test `function_length` and clang-tidy's
  `readability-isolate-declaration` check them
  ([Testing](testing.md#static-checks)).
- **Code is formatted with clang-format**, in the style `.clang-format`
  sets. Run
  `clang-format -i` on the files you change: the test `clang_format`
  fails on any file it would change.
- **Warnings are errors in CI** (`-DDECK_WERROR=ON`), and clang-tidy with
  `.clang-tidy` is clean over `src/` and `tools/`.
- **Use American English** everywhere: color, center, canceled, license.
  Third-party license texts stay as their authors wrote them.
- **The window's words are translated.** They use `tr()` (context
  `Window`); the libraries' messages use
  `QT_TRANSLATE_NOOP("Messages", …)`. After words change, every `.ts`
  file is brought up to date ([Translating](../translating.md)).
- **The project uses no Python or Node**, apart from Zensical, which
  builds this site and never the app. It does not use FetchContent:
  third-party code is installed separately and found with
  `find_package`. It makes no AppImage.
- **Branches land on `main` by merge commit**, never squashed.
