# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Makes the docs site's reference pages from the man pages, so each man
# page stays the one source:
#
#   cmake -P cmake/docs-man.cmake
#
# mandoc lays each page out as an HTML fragment inside a Markdown page,
# since its Markdown output takes only mdoc(7), not man(7). The made pages
# are not committed. The docs CI job runs this with the runner's own CMake,
# hence 3.20.
cmake_minimum_required(VERSION 3.20)

get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
# Without mandoc, as on Windows, each page points to its man page instead
# so the site still builds.
find_program(_mandoc mandoc)
if(NOT _mandoc)
  message(WARNING "mandoc not found: the man pages' pages say where the man pages are instead "
                  "(macOS has mandoc; on Linux, apt install mandoc)")
endif()

file(STRINGS "${_root}/CMakeLists.txt" _project REGEX "^project\\(.* VERSION [0-9.]+")
string(REGEX REPLACE ".* VERSION ([0-9.]+).*" "\\1" PROJECT_VERSION "${_project}")
if(NOT PROJECT_VERSION)
  message(FATAL_ERROR "no VERSION in CMakeLists.txt's project()")
endif()

# A man page `source` (docs/man/<name>.in) as the page `page`, titled
# `title`, with `intro` before it.
function(_man_page source page title intro)
  if(NOT _mandoc)
    file(WRITE "${_root}/docs/${page}"
      "<!-- Made by cmake/docs-man.cmake without mandoc: edit the man page, not this. -->\n"
      "# ${title}\n\n${intro}\n\n!!! note \"Not laid out here\"\n"
      "    This copy of the site was built without mandoc. The page is the manual page "
      "[`docs/man/${source}`](https://github.com/MathPhysics-Academy/beamer-builder/blob/main/docs/man/${source}).\n")
    message(STATUS "docs/${page}: written without mandoc")
    return()
  endif()
  string(MAKE_C_IDENTIFIER "${title}" _id)
  set(_filled "${_root}/build/docs-man/${_id}.1")
  configure_file("${_root}/docs/man/${source}" "${_filled}" @ONLY)
  execute_process(COMMAND "${_mandoc}" -T html -O fragment "${_filled}"
    OUTPUT_VARIABLE _html
    ERROR_VARIABLE _error
    RESULT_VARIABLE _result)
  if(NOT _result EQUAL 0)
    message(FATAL_ERROR "mandoc ${source}: ${_error}")
  endif()
  # Drop the man page's header and footer, since the site page has its own
  # title, and move its headings one level down.
  string(REGEX REPLACE "<table class=\"head\">.*</table>[\r\n ]*<div class=\"manual-text\">" "<div class=\"manual-text\">" _html "${_html}")
  string(REGEX REPLACE "<table class=\"foot\">.*</table>" "" _html "${_html}")
  string(REPLACE "<h2 " "<h3 " _html "${_html}")
  string(REPLACE "</h2>" "</h3>" _html "${_html}")
  string(REPLACE "<h1 " "<h2 " _html "${_html}")
  string(REPLACE "</h1>" "</h2>" _html "${_html}")
  file(WRITE "${_root}/docs/${page}"
    "<!-- Made from docs/man/${source} by cmake/docs-man.cmake: edit the man page, not this. -->\n"
    "# ${title}\n\n${intro}\n\n<div class=\"man-page\" markdown=\"0\">\n${_html}</div>\n")
  message(STATUS "docs/${page} made from docs/man/${source} (version ${PROJECT_VERSION})")
endfunction()

_man_page(beambu.1.in beambu/reference.md "beambu reference"
  "The manual page, as `man beambu` shows it. For a first look, see the [overview](index.md).")
_man_page(beamer-builder.1.in guide/command-line.md "Starting from a terminal"
  "The app's manual page, as `man beamer-builder` shows it: its options, and the files it reads.")
