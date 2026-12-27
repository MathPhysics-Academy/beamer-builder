#!/bin/sh
# The translations, checked:
#
# 1. Every marked word is in a context the app looks words up in. A `tr()`
#    in a member of `Window` itself, rather than `Window::Impl`, is filed by
#    lupdate under `deck::app::Window` but looked up at run time as
#    `QMainWindow`, so it is never translated.
# 2. The translators' starter file, translations/beamer-builder.ts, holds
#    every word the source has, and no other.
# 3. Each language's file, finished words included, passes Qt's lcheck, which
#    checks `%1`, a shortcut's `&`, surrounding spaces and ending punctuation.
# 4. Its translations of the libraries' messages keep their `{}` values,
#    which lcheck does not know (translation-check --placeholders).
# 5. Each language file is named for a locale Qt knows, says that language
#    on its `<TS>` line, and is up to date with the source
#    (translation-check --languages). A language Qt has no words of its own
#    for is noted.
# 6. No library message with words in it is left unmarked. An error returned
#    or set from a string literal, such as `unexpected("…")` or
#    `error = "…"`, needs QT_TRANSLATE_NOOP on its line, or it shows in
#    English in every language. Crash reports stay in English.
#
#   translations.sh <lupdate> <lcheck> <translation-check> <source folder>
#                   <scratch folder> <Qt's translations folder>
#                   <language .ts files…> -- <sources…>
lupdate=$1
lcheck=$2
check=$3
src=$4
dir=$5
qt_translations=$6
shift 6
languages=""
while [ $# -gt 0 ] && [ "$1" != "--" ]; do
  languages="$languages $1"
  shift
done
[ "$1" = "--" ] && shift
rm -rf "$dir"
mkdir -p "$dir"
failed=0

# 1 and 2: the words of the source, as update_translations reads them.
"$lupdate" -silent -extensions cpp,cppm,hpp -locations none -no-obsolete "$@" -ts "$dir/beamer-builder.ts" 2>/dev/null
contexts=$(sed -n 's:.*<name>\(.*\)</name>.*:\1:p' "$dir/beamer-builder.ts" | sort -u)
known="DeckText Format Messages NewDeck Present Theme Window"
bad=""
for c in $contexts; do
  case " $known " in
    *" $c "*) ;;
    *) bad="$bad $c" ;;
  esac
done
if [ -n "$bad" ]; then
  echo "words in contexts the app does not look up:$bad"
  failed=1
else
  echo "every context known: $(echo $contexts | tr '\n' ' ')"
fi
if cmp -s "$dir/beamer-builder.ts" "$src/translations/beamer-builder.ts"; then
  echo "the starter file is up to date"
else
  echo "translations/beamer-builder.ts is behind the source:" \
    "run cmake --build <build> --target update_translations, and keep what it changes"
  diff "$src/translations/beamer-builder.ts" "$dir/beamer-builder.ts" | head -20
  failed=1
fi

# 3, 4 and 5: each language.
for ts in $languages; do
  if ! "$lcheck" --check-finished "$ts" 2>"$dir/lcheck.txt"; then
    echo "lcheck: $ts"
    cat "$dir/lcheck.txt"
    failed=1
  fi
done
if [ -n "$languages" ]; then
  "$check" --placeholders $languages || failed=1
  "$check" --languages "$dir/beamer-builder.ts" "$qt_translations" $languages || failed=1
fi
echo "languages checked:${languages:- none yet}"

# The English plurals file: every plural message given its English forms,
# or an English user reads "1 item(s)". `update_translations` adds a new
# plural message to it empty.
empty_en=$(grep -c '<numerusform></numerusform>' "$src/translations/beamer-builder_en.ts")
if [ "$empty_en" -gt 0 ]; then
  echo "translations/beamer-builder_en.ts: $empty_en plural form(s) empty: give each its English, one and many"
  failed=1
else
  echo "every English plural written"
fi

# 6: messages left unmarked. Not src/app/check.cpp: `--check` reports to
# a terminal and to CI, in English, never in the window.
unmarked=$(grep -rnE '(unexpected|fail)\((std::format\()?"|(error|why|problem|edit_error) = (std::format\()?"' \
  "$src/src" --include='*.cpp' --include='*.cppm' | grep -v QT_TRANSLATE | grep -v deck.core-diagnose |
  grep -v 'src/app/check\.cpp:' |
  awk -F'"' '{ s = $2; gsub(/\{[^}]*\}/, "", s); if (s ~ /[A-Za-z]/) print }')
# Messages of two or more words that the libraries return, build as a
# std::string, say first or keep in a field must be marked too, or they reach
# the window untranslated. Text starting with `#` is not shown, and a line
# ending in `// not for translation` is a trace, left out on purpose.
more=$(grep -rnE '(why|problem|unusable) = (std::format\()?"|return (std::format\()?"|std::string\{"|say_first\([a-z]+, (std::format\()?"' \
  "$src/src/engine" "$src/src/session" "$src/src/compile" --include='*.cpp' --include='*.cppm' |
  grep -v QT_TRANSLATE | grep -v 'not for translation' |
  awk -F'"' '{ s = $2; gsub(/\{[^}]*\}/, "", s); if (s !~ /^#/ && s ~ /[A-Za-z]{2,} [A-Za-z]/) print }')
unmarked=$(printf '%s\n%s' "$unmarked" "$more" | sed '/^$/d')
if [ -n "$unmarked" ]; then
  echo "messages not marked for translation (wrap each in QT_TRANSLATE_NOOP(\"Messages\", …)):"
  echo "$unmarked"
  failed=1
else
  echo "every message marked"
fi

[ $failed -eq 0 ] && echo "translations all right"
exit $failed
