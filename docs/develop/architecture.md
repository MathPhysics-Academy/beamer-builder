# Architecture

Beamer Builder consists of six C++ modules of its own, a Qt window that
imports them, and `beambu`, which does the same work on the command
line. This page is a map of how they fit together.

## Where the code is

| Folder | What it holds |
|---|---|
| `src/core`, `src/beamer`, `src/engine`, `src/compile`, `src/pdf`, `src/session` | One module each. `deck.<name>.cppm` is the module's interface; `deck.<name>-<partition>.cppm` are its partitions (`deck.engine-process.cppm` is `deck.engine:process`). |
| `src/app` | The window: plain Qt 6 code, not a module, that imports the modules. |
| `tools/beambu` | `beambu`, the command line. |
| `tools/theme-shots`, `tools/pseudo-ts`, `tools/translation-check` | Tools for the build and the source. They make the theme pictures the app carries and the test language, and report how far each language is translated. |
| `tests`, `fuzz` | The tests and the fuzz targets ([Testing](testing.md)). |
| `resources/templates` | The third-party Beamer templates the app carries, each with its own license. |
| `translations` | The window's words in each language ([Translating](../translating.md)). |

## The modules

| Module | What it does | Third-party code |
|---|---|---|
| `deck.core` | What every backend shares: a file's bytes as a lossless tree, splices, frame views, the undo history, and `:diagnose` (`trace` and `require`). It does no I/O. | none |
| `deck.beamer` | The Beamer backend: reading a deck, editing it, and reading what a TeX run left behind (the log, `.nav`, SyncTeX). It does no I/O: it is handed bytes. | none |
| `deck.engine` | Everything that touches the outside world: the deck's files and safe saves, the event loop, running programs, finding TeX, the copy of a deck's folder that builds unsaved edits, settings, and the one download. | Capy and Corosio in `:loop`, `:process` and `:fetch` (with OpenSSL); Glaze in `:settings` and `:presets` |
| `deck.compile` | Where `deck.beamer` and `deck.engine` meet: the truth build (the only PDF ever shown), the locator build, variant builds for export and the presenter, and locating a point of a page in the source. | none |
| `deck.pdf` | A PDF's pages, sizes and characters with their boxes, and pages drawn as pixels on a thread of its own. It knows nothing about decks. | PDFium, used only here |
| `deck.session` | The engine thread. It reads, saves and builds one open deck off the window's thread, and hands out what it knows as immutable snapshots. | none |

Each piece of third-party code stays in one place. Capy's task is the
only Capy type that other modules see: `deck.engine:loop` exports it as
`engine::Task`, and `deck.compile`, `deck.session` and the tests await it
without including Capy. Qt appears only in `src/app` and in the tools
and tests that need it. Neither `deck.compile` nor `deck.session` imports PDFium or Qt.

### Which module imports which

An arrow points from a module to one it imports, as the `import deck.*;`
lines in `src/` and `tools/` say.

```mermaid
flowchart TD
  app["src/app (the window)"]
  beambu["tools/beambu"]
  session["deck.session"]
  compile["deck.compile"]
  beamer["deck.beamer"]
  engine["deck.engine"]
  pdf["deck.pdf"]
  core["deck.core"]

  app --> session
  app --> pdf
  beambu --> session
  beambu --> pdf
  session --> compile
  session --> beamer
  session --> engine
  session --> core
  compile --> beamer
  compile --> engine
  compile --> core
  beamer --> core
  engine --> core
  pdf --> core
```

The window and `beambu` import all six modules directly; the diagram
draws only their arrows to `deck.session` and `deck.pdf`, the two
modules that no other module of ours imports.

## The window

The window is `src/app`. It is Qt Widgets code with **no `Q_OBJECT` and
no moc**, by design: nothing casts to one of its classes with
`qobject_cast` or finds one with `findChild`. A header with `Q_OBJECT`
could not import modules in any case, since moc's output is not scanned
for them.

This is how it is put together:

- **`Window`** (`window.hpp`) is the `QMainWindow`. It inherits
  `WindowParts` before `QMainWindow`, and `WindowParts` holds the
  window's state, **`WindowImpl`** (`window.cpp`). Bases are destroyed in
  the reverse of their order, so the state outlives the widgets: a signal
  that a widget sends while Qt destroys it still finds the state intact.
- **Parts** are plain classes, each in its own files: the find bar,
  Settings, New Deck, the source pane, the Format sidebar, export,
  presenting and others (`find-bar.cpp`, `settings-dialog.cpp`,
  `new-deck.cpp`, `source-pane.cpp`, `format-part.cpp`, …). A part owns
  its root widget and is held by `WindowImpl` in a `unique_ptr`, so it
  outlives its widgets too.
- A part reaches the rest of the window only through **`WindowCore`**
  (`window-core.hpp`), an interface `WindowImpl` implements. It gives
  access to the current snapshot, the deck's session, the slide shown and
  the status bar, among others. Reuse what it has before adding to it.
- A part's connections use **a widget the part owns as their context
  object**, never the main window, and its lambdas capture the part.
- Widgets keep their **object names**: the window's tests find them by
  name, from the main window.
- A part's words keep the context `Window`
  (`Q_DECLARE_TR_FUNCTIONS(Window)`).
- The helpers and small widgets the parts share are in `window-kit.hpp`
  (namespace `deck::app::kit`), and the Qt headers are in `window-qt.hpp`. A
  part's file includes `window-qt.hpp`, then imports `std` and the
  modules, then includes the kit and the core.

All the panes are views of the same bytes. An edit from any pane is a
splice followed by a fresh reading of the deck, so the panes cannot drift
apart.

## Threads

- **The window's thread** is Qt's. It owns the widgets, and every result
  is shown from it.
- **The session's thread** (`deck.session`): there is one for the open
  deck. It runs one event loop (`engine::Loop`), reads the files, saves them, and
  builds the deck and its locator. Requests are queued and the window
  never waits for them; a request that changes the files stops a build in
  progress, so the next build is of the newest bytes. Each new snapshot
  goes to a listener the window gives it.
- **The renderer's thread** (`deck.pdf`'s `Renderer`) draws pages as
  pixels. While it runs it is the only user of PDFium, which is not
  thread-safe.
- **TeX** runs as a child process, never inside the app.
- **Parts' own jobs:** some parts run work on a `std::jthread` of their
  own: export, the presenter's notes, importing a look, the window's TeX
  jobs (downloading TeX, installing a package, moving the data folder)
  and others.

### How results reach the window

Results reach the window through one inbox, guarded by a mutex of its
own, rather than through Qt's event queue:

1. The session's listener, its progress callback and the renderer's
   callback each add their result to the inbox, on their own thread. A
   part's thread hands over a function through `WindowCore::post`.
2. The first addition posts one Qt event to the window. Later additions
   are carried by the same event until it is delivered.
3. On the window's thread, `WindowImpl::deliver` takes everything at once
   and handles it in order: snapshots first, then progress, then rendered
   pages, then the parts' functions, which may read the snapshots.

Where a later request makes an earlier answer stale, the request carries
a number, so that an answer to an earlier request can be recognized as
stale.

## Where to go next

- [Building from source](building.md): the tools, the build's options,
  and the third-party libraries it finds.
- [Testing](testing.md): the tests, the sanitizer builds, fuzzing, and
  tracing with `DECK_TRACE`.
