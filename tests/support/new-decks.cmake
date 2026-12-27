# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Each layout of `beambu new` makes a deck that TeX builds: three pages,
# the title page and two frames. A CMake script, so that it runs where
# there is no /bin/sh.
#   cmake -DBEAMBU=<beambu> -DOUT=<out folder> -P new-decks.cmake

if(NOT BEAMBU OR NOT OUT)
  message(FATAL_ERROR "usage: cmake -DBEAMBU=<beambu> -DOUT=<out folder> -P new-decks.cmake")
endif()

file(REMOVE_RECURSE "${OUT}")

foreach(layout single sections frames)
  execute_process(
    COMMAND "${BEAMBU}" new "${OUT}/${layout}" --layout ${layout} --title "A ${layout} deck"
            --author Someone --theme Madrid --name a-single-deck
    RESULT_VARIABLE made
    OUTPUT_QUIET)
  if(NOT made EQUAL 0)
    message(FATAL_ERROR "${layout}: not made")
  endif()
  set(root "${OUT}/${layout}/main.tex")
  if(layout STREQUAL "single")
    set(root "${OUT}/${layout}/a-single-deck.tex")
  endif()
  execute_process(
    COMMAND "${BEAMBU}" build "${root}" --out "${OUT}/build-${layout}"
    OUTPUT_VARIABLE built
    ERROR_VARIABLE built)
  string(FIND "${built}" "(3 pages)" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${layout}: not built\n${built}")
  endif()
endforeach()

# A theme the app carries: its files and license beside the root file, so
# it builds with no theme of that name installed.
execute_process(
  COMMAND "${BEAMBU}" new "${OUT}/carried" --theme Notebook
  RESULT_VARIABLE made
  OUTPUT_QUIET)
if(NOT made EQUAL 0)
  message(FATAL_ERROR "carried: not made")
endif()
if(NOT EXISTS "${OUT}/carried/beamerthemeNotebook.sty" OR NOT EXISTS "${OUT}/carried/LICENSE-kmbeamer.txt")
  message(FATAL_ERROR "carried: the theme's files were not copied")
endif()
execute_process(
  COMMAND "${BEAMBU}" build "${OUT}/carried/talk.tex" --out "${OUT}/build-carried"
  OUTPUT_VARIABLE built
  ERROR_VARIABLE built)
string(FIND "${built}" "pages)" at)
if(at EQUAL -1)
  message(FATAL_ERROR "carried: not built\n${built}")
endif()

# Made again where it already is: refused, nothing written over.
execute_process(
  COMMAND "${BEAMBU}" new "${OUT}/sections" --layout sections
  RESULT_VARIABLE made
  OUTPUT_QUIET
  ERROR_QUIET)
if(made EQUAL 0)
  message(FATAL_ERROR "made over an existing deck")
endif()

execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "all three layouts built")
