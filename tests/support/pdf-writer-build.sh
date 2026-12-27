#!/bin/sh
# TeX's programs run others from TeX's folder by name, as xdvipdfmx runs
# `rungs` for an EPS picture, but an app opened from the Finder lacks that
# folder on its PATH. A stand-in XeTeX that needs a program beside it runs
# with a PATH without its folder.
#   1. With the program there, it finds it, because TeX's folder is put on PATH.
#   2. Without it, it fails as XeTeX does, and the build reports what the PDF
#      writer said.
#   pdf-writer-build.sh <beambu> <scratch folder>
beambu=$1
dir=$2
rm -rf "$dir"
mkdir -p "$dir/bin" "$dir/deck"
cat > "$dir/bin/xelatex" <<'EOF'
#!/bin/sh
if command -v deck-helper >/dev/null 2>&1; then
  echo "helper found"
  exit 1
fi
echo "xdvipdfmx:fatal: pdf_link_obj(): passed invalid object."
kill -PIPE $$
EOF
printf '#!/bin/sh\nexit 0\n' > "$dir/bin/deck-helper"
chmod +x "$dir/bin/xelatex" "$dir/bin/deck-helper"
printf '\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{A}x\\end{frame}\n\\end{document}\n' \
  > "$dir/deck/talk.tex"
build() {
  env -i HOME="$HOME" PATH=/usr/bin:/bin \
    "$beambu" build "$dir/deck/talk.tex" --engine xelatex --tex-dir "$dir/bin" --out "$dir/out" 2>&1
}
if build | grep -q -E 'PDF writer|signal'; then
  echo "case 1: TeX did not find the program beside it"
else
  echo "case 1: found"
fi
rm "$dir/bin/deck-helper"
echo "case 2:"
build
