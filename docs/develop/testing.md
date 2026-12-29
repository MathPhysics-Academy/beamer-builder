# Testing

The tests are registered with CTest. Most are plain programs, one for each
part of the code; the window has a suite of its own, run on Qt's
offscreen platform.

## Run the tests

To run everything but the window:

```sh
ctest --test-dir build/dev -E '^app\.' --output-on-failure
```

To run everything, with the window's parts in parallel:

```sh
ctest --test-dir build/dev -LE app --output-on-failure
ctest --test-dir build/dev -L app -j4 --output-on-failure
```

That is what CI runs: the window's tests four at a time (three on macOS),
and the rest one at a time.

### Labels

Run a group alone with `ctest -L <label>`, or leave one out with
`-LE <label>`.

| Label | What it holds |
|---|---|
| `unit` | Small hand-written cases, the corpus replays of the fuzz targets, and the checks of the source (`function_length`, `clang_format`, `translations`). |
| `corpus` | Real decks read from `tests/corpus`, and `beambu` reading and editing a copy of the sample deck in the build folder. |
| `random` | Generated input, edits included. |
| `needs-tex` | Tests that build with the TeX installed on this machine, the window's tests among them. |
| `app` | The window's suite, one test for each part (`app.<part>`). |
| `install` | Installs the app into a scratch folder and checks it there (`beamer-builder --check`). |
| `fuzz` | Each fuzz target replays its corpus once (`fuzz_<target>_corpus`). |
| `network` | `fetch_network`, which runs against real hosts. It is skipped unless `DECK_NETWORK_TESTS=1`. |

A test is registered only if configure finds what it needs. Without TeX and
Beamer there are no `needs-tex` tests and no window tests; without the
sample deck's own packages (`standalone`, `import`, `dsfont`, `mathrsfs`,
`bm`, `listings`) its builds are not registered, and the window's `main`
part is listed but not run. The configure step says what it left out.

## The window's suite

The window's tests are one program, `deck_app_tests`, made of parts. CTest
asks it for its parts as it starts (`deck_app_tests --list`) and makes a
test of each, `app.<part>`, with that part's own time limit. To run one
part through CTest:

```sh
ctest --test-dir build/dev -R 'app\.fonts-bar'
```

You can also run the program yourself, with `DECK_APP_ONLY` naming the
parts to run, separated by commas:

```sh
build/dev/bin/deck_app_tests --list
DECK_APP_ONLY=find_deck,sections QT_QPA_PLATFORM=offscreen build/dev/bin/deck_app_tests tests/corpus
```

- `--list` prints each part's name, its time limit in seconds, and
  `sample` when it builds the sample deck (or `-` when it does not).
- Without `DECK_APP_ONLY` it runs every part. A name that matches no part
  is an error, not a run that tests nothing.
- Without `QT_QPA_PLATFORM` it uses the offscreen platform.
- `DECK_APP_SHOTS=<folder>` saves a picture of the window at each view
  the tests check, as `<name>.png` in that folder.
- A part's count of checks varies from run to run: compare failures, not
  counts.

The tests find widgets by their object names, so keep a widget's name when
you change it.

## Scale the tests to the change

While you work, run the tests your change touches: the program for the
module you changed, or the window parts that show it. Run the whole window
suite and the ASan build once, at the end of a series of changes, not
after every step.

## Sanitizer builds

The presets `mac-asan`, `mac-tsan`, `linux-clang-asan`,
`linux-clang-tsan` and `msvc-asan` are sanitizer builds
([Building from source](building.md#with-a-preset)). They get their
settings from two hidden presets, which presets of your own can inherit
too:

| Preset | Sets |
|---|---|
| `asan-mixin` | `DECK_SANITIZE=address;undefined`, `DECK_HARDEN=debug`: the address and undefined-behavior sanitizers, with the standard library's checks in debug mode |
| `tsan-mixin` | `DECK_SANITIZE=thread` |

Build Capy and Corosio for each with the same sanitizers, into a prefix of
their own (`build-dependencies.cmake -DSANITIZE=… -DHARDEN=…`), so they
are instrumented too. CI runs the sanitizer builds with these settings:

```sh
ASAN_OPTIONS=detect_leaks=1:strict_string_checks=1 \
UBSAN_OPTIONS=print_stacktrace=1 \
  ctest --test-dir build/asan --output-on-failure
```

The window's tests read a suppression file for the memory that macOS's
frameworks hold on to (`tests/support/lsan-macos-frameworks.supp`); CTest
passes it to each part. CI's Linux sanitizer jobs build no window
([Choose a compiler](building.md#choose-a-compiler)), so the window's
suite under the sanitizers is run on a developer's machine.

## Coverage

With `coverage-mixin` (`DECK_COVERAGE=ON`, Clang only), the target
`deck_coverage` runs the tests, prints line and branch coverage of `src/`,
and writes an HTML report to `coverage-html` in the build folder:

```sh
cmake --build build/coverage --target deck_coverage
```

The figure is a floor to watch, not a target.

## Fuzzing

Every reader of bytes we did not write has a libFuzzer target in `fuzz/`:

| Target | What it reads |
|---|---|
| `reader` | `.tex`: the tree, frame views, edits, a whole deck with its includes |
| `results` | TeX's and its tools' output: logs, `.nav`, SyncTeX, `.aux`, `.bcf`, the probes, `latexmkrc`, `% !TEX` |
| `http` | URLs, a response's head, a chunked body, tar's listing and the check that it is safe to unpack |
| `text` | Settings, presets, theme files, a look's lines, overlay specifications, block paths, the editor's runs |

In every build, each target replays its corpus, `fuzz/corpus/<target>`,
once, as the test `fuzz_<target>_corpus`. To fuzz, build with
`fuzz-mixin` (`DECK_FUZZ=ON` with the address and undefined-behavior
sanitizers; Clang only) and run a target from its corpus:

```sh
build/fuzz/bin/fuzz_reader -print_funcs=0 -max_total_time=300 build/fuzz/work-reader fuzz/corpus/reader
```

`-print_funcs=0` matters: printing new functions leaks in the sanitizer's
own symbolizer, and the leak check then stops the run. Give each target a
work folder of its own, as above, so that what it learns stays out of the
corpus. An input that found a fault is added to the corpus once the fault
is fixed (named `found-…`), so it keeps being tried. CI's fuzz job runs
each target for three minutes on every change and keeps what it finds.

## Static checks

| Check | How to run it | What it holds |
|---|---|---|
| Warnings as errors | `-DDECK_WERROR=ON` | Our own targets build without a warning. Every CI job sets it. |
| clang-tidy | `-DDECK_CLANG_TIDY=clang-tidy` runs it on each file as it compiles, and a finding stops the build; or `run-clang-tidy -p <build> src tools` after a build | `src/` and `tools/` are clean under `.clang-tidy`: the bugprone and concurrency checks, five on coroutines and captures, and one declaration per line. CI's plain Linux job builds with it, which covers all but the window. |
| clang-format | The test `clang_format`; fix with `clang-format -i <files>` | Every file of `src/`, `tools/`, `tests/` and `fuzz/` is laid out as `.clang-format` says. The test is registered only where clang-format 23 is found, since other major versions lay out some lines differently. |
| Function length | The test `function_length` | No function in `src/` or `tools/` is longer than 60 lines. It reads the code as clang-format lays it out, so format first. |
| clazy | `-DDECK_CLAZY=<clazy-standalone>` with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`, then `cmake --build <build> --target clazy` | The Qt mistakes once fixed in `src/app` stay out: chained `.arg` calls, range loops that detach, regular expressions made at every call, connections without a context or capturing locals. CI does not run it, since it has no clazy. |
| Translations | The tests `translations` and `translation_check` | `translations` looks up every word's context, checks that the translators' starter file is up to date, and checks each language with Qt's `lcheck` and `translation-check` ([Translating](../translating.md)). `translation_check` tests `translation-check` itself. Neither is registered on Windows. |

## Tests that fail now and then

A few tests fail now and then for reasons not yet found or fixed. If one
of these fails alone, with no sanitizer report, it is not treated as a
bug in the change at hand:

- `app.teardown`, under ASan.
- `app.slide_menu`.

When you find another, or fix one, update this list.

## Tracing a test that hangs

`DECK_TRACE` names areas to trace on stderr, separated by commas
(`window,session`), or `all`. CI's Windows job runs the window's tests
with `DECK_TRACE=window,session`, so a test that runs out of time shows
where it stopped. There are three areas:

- `session`: each request, round, build begun and ended, stop and
  snapshot.
- `process`: each program started, the end of its output, and its exit,
  with its process ID.
- `window`: each snapshot that reaches the window, and each delivery it
  asks for.

## What CI runs

`.github/workflows/ci.yml` runs on every pull request and on every push to
`main`:

- **Linux, Clang 23 with libc++:** a plain Debug build with clang-tidy, a
  Release build, the address and undefined-behavior sanitizers, and the
  thread sanitizer. None of them builds the window.
- **Linux, GCC 16 with the window:** a Release build on x86_64 and 64-bit
  ARM, with the window's tests and the `.deb` and `.rpm`.
- **Windows, MSVC:** a Release build with the window and the installer,
  and an address sanitizer build without the window
  ([Building on Windows](building-windows.md)).
- **macOS, Clang 23 with the window:** a Release build on Apple silicon,
  with the window's tests and a disk image. CI has no Intel Mac job.
- **Fuzzing:** each fuzz target runs for three minutes.

The docs site is built by `.github/workflows/docs.yml`
([Writing these docs](writing-docs.md)).
