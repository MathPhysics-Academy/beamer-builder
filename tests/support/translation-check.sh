#!/bin/sh
# translation-check on small hand-made files, one case per option.
#   --counts        Four source words, one each accepted, drafted, empty and
#                   gone from the source, count as 4 words, 2 translated and
#                   1 reviewed.
#   --placeholders  `{}` values reordered by number pass; lost or invented
#                   ones fail.
#   --languages     A whole file passes. A file with no `language`, one named
#                   for no locale and one behind the source make three
#                   problems, with a note for each language Qt has no words for.
#   --export, --import  Words go out to a tab-separated file and back.
#   --new           A language's file is made from the template.
#   translation-check.sh <translation-check> <scratch folder>
check=$1
dir=$2
rm -rf "$dir"
mkdir -p "$dir"
cat > "$dir/source.ts" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1">
<context>
    <name>Window</name>
    <message><source>Open</source><translation type="unfinished"></translation></message>
    <message><source>Save</source><translation type="unfinished"></translation></message>
    <message><source>Close</source><translation type="unfinished"></translation></message>
</context>
<context>
    <name>Messages</name>
    <message><source>{} is not in {}</source><translation type="unfinished"></translation></message>
</context>
</TS>
EOF
cat > "$dir/app_de.ts" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="de">
<context>
    <name>Window</name>
    <message><source>Open</source><translation>Öffnen</translation></message>
    <message><source>Save</source><translation type="unfinished">Sichern</translation></message>
    <message><source>Close</source><translation type="unfinished"></translation></message>
    <message><source>Gone</source><translation type="vanished">Weg</translation></message>
</context>
<context>
    <name>Messages</name>
    <message><source>{} is not in {}</source><translation type="unfinished"></translation></message>
</context>
</TS>
EOF
"$check" --counts "$dir/source.ts" "$dir/languages.txt" "$dir/app_de.ts" || exit 1
echo "counts: $(cat "$dir/languages.txt")"

cat > "$dir/good_fr.ts" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="fr">
<context>
    <name>Messages</name>
    <message><source>{} is not in {}</source><translation>{1} ne contient pas {0}</translation></message>
</context>
</TS>
EOF
cat > "$dir/bad_es.ts" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="es">
<context>
    <name>Messages</name>
    <message><source>{} is not in {}</source><translation>{} no está</translation></message>
    <message><source>a file</source><translation type="unfinished">un {} archivo</translation></message>
</context>
</TS>
EOF
if "$check" --placeholders "$dir/good_fr.ts" >/dev/null; then echo "reordered: kept"; else echo "reordered: refused"; fi
"$check" --placeholders "$dir/bad_es.ts"
echo "bad: exit $?"

mkdir -p "$dir/qt"
: > "$dir/qt/qtbase_de.qm"
if "$check" --languages "$dir/source.ts" "$dir/qt" "$dir/app_de.ts" >/dev/null; then
  echo "languages: in order"
else
  echo "languages: refused"
fi
sed 's/ language="de"//' "$dir/app_de.ts" > "$dir/copy_es.ts"
cp "$dir/app_de.ts" "$dir/app_sp.ts"
"$check" --languages "$dir/source.ts" "$dir/qt" "$dir/copy_es.ts" "$dir/app_sp.ts" "$dir/good_fr.ts"
echo "languages bad: exit $?"

# --export writes each unreviewed word one row per form, escaping tabs and new
# lines. --import reads drafts and a reviewed word back, and refuses a row
# naming no word without touching the file.
cat > "$dir/xfer_es.ts" <<'EOF2'
<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="es">
<context>
    <name>Window</name>
    <message><source>Open</source><translation>Abrir</translation></message>
    <message><source>Pause</source><comment>a noun</comment><translation type="unfinished"></translation></message>
    <message><source>Pause</source><comment>a verb</comment><translation type="unfinished"></translation></message>
    <message numerus="yes"><source>%n slide(s)</source><translation type="unfinished"><numerusform></numerusform><numerusform></numerusform></translation></message>
    <message><source>Two	lines
here</source><translation type="unfinished"></translation></message>
</context>
</TS>
EOF2
"$check" --export "$dir/xfer_es.ts" "$dir/xfer.tsv" >/dev/null || exit 1
echo "exported: $(($(wc -l < "$dir/xfer.tsv") - 1)) rows, $(grep -c 'a verb' "$dir/xfer.tsv") verb, $(grep -c 'Two\\tlines\\nhere' "$dir/xfer.tsv") escaped"
awk -F'\t' 'BEGIN { OFS = "\t" }
    NR == 1 { print; next }
    $3 == "a noun" { $6 = "Pausa"; $7 = "reviewed" }
    $3 == "a verb" { $6 = "Pausar" }
    $5 == "0" { $6 = "%n diapositiva" }
    $5 == "1" { $6 = "%n diapositivas" }
    { print }' "$dir/xfer.tsv" > "$dir/xfer-filled.tsv"
"$check" --import "$dir/xfer_es.ts" "$dir/xfer-filled.tsv" >/dev/null || exit 1
"$check" --export "$dir/xfer_es.ts" "$dir/xfer-all.tsv" --all >/dev/null || exit 1
echo "imported: $(grep -c 'Pausa	reviewed' "$dir/xfer-all.tsv") reviewed, $(grep -c 'Pausar	draft' "$dir/xfer-all.tsv") draft, $(grep -c 'diapositivas*	draft' "$dir/xfer-all.tsv") forms"
cp "$dir/xfer_es.ts" "$dir/before.ts"
printf 'context\tsource\tcomment\tnote\tform\ttranslation\tstate\nWindow\tNo such word\t\t\t\tNada\tdraft\n' > "$dir/stray.tsv"
"$check" --import "$dir/xfer_es.ts" "$dir/stray.tsv"
echo "stray: exit $?, $(cmp -s "$dir/xfer_es.ts" "$dir/before.ts" && echo unchanged || echo changed)"

# A language with one plural form (Chinese, Japanese): its plural is
# exported as form 0, and read back from form 0 or from no form at all.
cat > "$dir/one_ja.ts" <<'EOF2'
<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="ja">
<context>
    <name>Window</name>
    <message numerus="yes"><source>%n slide(s)</source><translation type="unfinished"><numerusform></numerusform></translation></message>
</context>
</TS>
EOF2
"$check" --export "$dir/one_ja.ts" "$dir/one.tsv" >/dev/null || exit 1
printf 'context\tsource\tcomment\tnote\tform\ttranslation\tstate\nWindow\t%%n slide(s)\t\t\t\t%%n 枚\tdraft\n' > "$dir/one-noform.tsv"
"$check" --import "$dir/one_ja.ts" "$dir/one-noform.tsv" >/dev/null
echo "one form: exported form $(tail -1 "$dir/one.tsv" | cut -f5), imported without: exit $?, $(grep -c '%n 枚' "$dir/one_ja.ts")"

# --new makes a language's file from the template with its language set, and
# refuses a name that is no locale or a file already there.
"$check" --new "$dir/source.ts" it >/dev/null
echo "new: exit $?, $(grep -c 'language="it"' "$dir/source_it.ts")"
"$check" --new "$dir/source.ts" it >/dev/null; a=$?
"$check" --new "$dir/source.ts" sp >/dev/null; b=$?
echo "new refused: $a $b"
