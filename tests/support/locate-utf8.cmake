# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# `beambu locate` names a block by its first 40 bytes, cut without splitting
# a character. An item of one "a" and 25 "é" puts byte 40 inside an "é",
# where a plain byte cut would print invalid UTF-8. A CMake script, so it
# runs where there is no /bin/sh.
#   cmake -DBEAMBU=<beambu> -DOUT=<out folder> -P locate-utf8.cmake

if(NOT BEAMBU OR NOT OUT)
  message(FATAL_ERROR "usage: cmake -DBEAMBU=<beambu> -DOUT=<out folder> -P locate-utf8.cmake")
endif()

file(REMOVE_RECURSE "${OUT}")
string(REPEAT "é" 25 accents)
file(WRITE "${OUT}/talk.tex"
  "\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{Accents}\n"
  "  \\begin{itemize}\n    \\item a${accents}\n  \\end{itemize}\n\\end{frame}\n\\end{document}\n")
execute_process(
  COMMAND "${BEAMBU}" locate "${OUT}/talk.tex" --words 1 --out "${OUT}/build"
  OUTPUT_VARIABLE said
  ERROR_VARIABLE said
  RESULT_VARIABLE status)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "beambu locate failed (${status}): ${said}")
endif()
string(REPEAT "é" 19 kept)
string(FIND "${said}" "block 1.1.1 (a${kept}...)" at)
if(at EQUAL -1)
  message(FATAL_ERROR "the block's text not cut at a whole character:\n${said}")
endif()
message(STATUS "cut at a whole character")
