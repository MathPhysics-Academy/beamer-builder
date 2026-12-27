#!/bin/sh
# A TeX that ends by a signal on every run, as XeTeX does with SIGPIPE when
# xdvipdfmx stops. beambu runs it once more, then says why the build failed.
#   crash-build.sh <beambu> <scratch folder>
beambu=$1
dir=$2
rm -rf "$dir"
mkdir -p "$dir/bin" "$dir/deck"
printf '#!/bin/sh\nkill -SEGV $$\n' > "$dir/bin/xelatex"
chmod +x "$dir/bin/xelatex"
printf '\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{A}x\\end{frame}\n\\end{document}\n' \
  > "$dir/deck/talk.tex"
"$beambu" build "$dir/deck/talk.tex" --engine xelatex --tex-dir "$dir/bin" --out "$dir/out" 2>&1
