# Translating Beamer Builder

## Adding a language

Start from a build of the app (see the README), which makes the tools below.

1. Make the language's file, naming the locale the way Qt does (`es`,
   `de`, `pt_BR`, `zh_CN`):
   `<build>/bin/translation-check --new translations/beamer-builder.ts pt_BR`.
   It sets the file's language, which Qt's tools take the plural forms
   from, and refuses a name Qt does not know.
2. Run `cmake --build <build> --target refresh_translations`, which gives
   each plural word the forms your language has.
3. Translate the file (below). Use the terms in
   [the glossary](translation-glossary.md), and add your language's terms
   there.
4. Build the app and run the `translations` test:
   `ctest --test-dir <build> -R translations`. A mistake in the steps
   above fails the test with a message that says what to change.

The build finds every `beamer-builder_<locale>.ts` in `translations/`, so
there is nothing else to edit. The language is built into the app, and
Settings lists it with how much of it is translated.

## Keeping a language up to date

When the app's words change, whoever changes them runs
`cmake --build <build> --target refresh_translations` and commits the files
it changes. It brings every language file up to the source
(`update_translations`) and checks them as the `translations` test does.
New words come in empty, and changed words come back unfinished, in every
language. The `translations` test fails until this has been run.

## Translating the file

Use Qt Linguist, which comes with Qt's installers, or a translation site
that reads Qt's `.ts` files.

- **Finished and unfinished.** In Qt Linguist, a translation stays
  unfinished until you accept it (Ctrl+Enter, or the check mark button).
  Accept only what a person wrote, or read and agrees with. The app shows
  unfinished translations too, and Settings marks the language
  "machine-translated, not yet reviewed" or "62% translated, partly by
  machine" until every word is accepted.
- **Drafting by machine.** Qt Linguist 6.12 can draft the whole file with
  a large language model (Tools ▸ AI Translation), local through Ollama or
  LM Studio, or a cloud service. Everything it writes stays unfinished.
  Give the model your language's section of the glossary, and review every
  word before you accept it.
- **In a spreadsheet, without Qt Linguist.** `translation-check` writes a
  language's words that no one has reviewed to a tab-separated file, which
  any spreadsheet opens, and reads it back:

  ```
  translation-check --export translations/beamer-builder_de.ts de.tsv
  translation-check --import translations/beamer-builder_de.ts de.tsv
  ```

  (`translation-check` is built with the app, in `<build>/bin`.) One row a
  word, or a plural form: `context`, `source`, `comment` (what tells two
  same words apart), `note` (the developers' note to you), `form` (a plural
  form's number, 0, 1…; empty for a word without), `translation` and
  `state`. Fill in `translation`; set `state` to `reviewed` for a word you
  have read and agree with, and leave `draft` for one you have not. Change
  no other column. A tab, a new line and a backslash in a word are written
  `\t`, `\n` and `\\`. A row the file has no word for stops the import,
  naming it, and nothing is written. Then run `refresh_translations`, which
  lays the file out as Qt's tools do. `--export … --all` writes the
  reviewed words too.
- **Two things no check catches.** Chinese and Japanese put a menu's
  shortcut letter after the word, as Windows does: `文件(&F)`, `ファイル(&F)`.
  A plural's forms come in your language's order of CLDR's categories:
  one, then other (French, German); one, few, many (Russian); a single
  form (Chinese, Japanese).
- **Contexts.** Each word has one: `Window` (the main window and its
  dialogs), `Present` (the presenter view), `Format` (the Format sidebar's
  labels), `Theme` (the Theme tab's labels), `NewDeck` (the decks that
  come with the app), `DeckText` (words the app writes into a deck) and
  `Messages` (the libraries' error messages).
- **`DeckText`** words go into the user's TeX, so they are in the deck's
  language. They are placeholders the author types over, such as "New
  frame" or a block's "Title": keep them short and plain. The app escapes
  TeX's special characters for you.
- **`Messages`** are lower-case sentences, as the libraries write them.
  Their values are `{}`, not `%1`: keep them in order with `{}`, or reorder
  them with `{0}`, `{1}`… counting from 0. Keep backquoted TeX names
  (`` `emph` ``) as they are.
- **Keep** `%1`, `%2`… and `%n`, a shortcut's `&` before its letter, HTML
  tags, and the names in the glossary's "Kept as they are". `%n` is a
  count: give every plural form your language has.
- **Notes.** Short or unclear words carry a note for translators, which Qt
  Linguist shows. "Off" and "On" are an option's state (Fragile: Off), and
  "Theme's" is "Theme's own" shortened to fit a narrow pop-up.
- **TeX keys** shown as tooltips (`fragile`, `allowframebreaks`) are not
  translated. Each sits beside a label that says the same thing in words.

## What the test checks

- The file is named for a locale Qt knows, and its `<TS>` line gives the
  same language.
- It holds every word the app has, and none it no longer has.
- Qt's `lcheck`: `%1` placeholders, a shortcut's `&`, spaces at either
  end, and the ending punctuation.
- In `Messages`, every `{}` value is kept.
- It notes when Qt has no translation of its own words for the language.

## Qt's own words

OK, Cancel, Undo, Copy and Paste, and the file dialogs, are not in our
file. They come from Qt's own translations, built in for every language Qt
has (32). When Qt has none for your language, those words stay English;
the test notes it.

## Seeing the app in a language

Settings ▸ Language, then start Beamer Builder again. To check that every
word is marked and nothing is cut short before a language exists, set
`[language] app = "pseudo"` in `settings.toml`: every marked word is then
accented, bracketed and a third longer. A word left plain was missed, and
a label cut short needs more room.
