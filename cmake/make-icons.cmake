# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Makes the app's icon files from its two drawings. They are kept in the
# source so a build needs no drawing tools:
#
#   cmake -P cmake/make-icons.cmake
#
# beamer-builder.svg is drawn for 64 px and up, beamer-builder-small.svg
# for 16 and 32 px. Each size is rendered from its drawing, not shrunk.
#
#   beamer-builder.icns   macOS bundle icon
#   beamer-builder.ico    Windows program and installer icon
#   png/<n>.png           Linux menu and the window's own icon
#
# Needs rsvg-convert, ImageMagick's magick, and iconutil on macOS for the
# .icns. Elsewhere the .icns is left as it is.
cmake_minimum_required(VERSION 4.4)

get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(_icons "${_root}/resources/icons")
find_program(RSVG rsvg-convert REQUIRED)
find_program(MAGICK magick REQUIRED)

set(_work "${_icons}/.work")
file(REMOVE_RECURSE "${_work}")
file(MAKE_DIRECTORY "${_work}" "${_icons}/png")

# One square PNG of `size` pixels, from the drawing for that size.
function(_deck_draw size out)
  if(size LESS_EQUAL 32)
    set(_svg "${_icons}/beamer-builder-small.svg")
  else()
    set(_svg "${_icons}/beamer-builder.svg")
  endif()
  execute_process(COMMAND "${RSVG}" -w ${size} -h ${size} "${_svg}" -o "${out}"
    RESULT_VARIABLE _result)
  if(NOT _result EQUAL 0)
    message(FATAL_ERROR "rsvg-convert failed for ${size} px")
  endif()
endfunction()

# The usual sizes of an icon theme's folders.
foreach(_size 16 32 48 64 128 256 512)
  _deck_draw(${_size} "${_icons}/png/${_size}.png")
endforeach()

# Windows: one .ico holding each size Windows asks for, 256 the largest.
set(_ico_parts)
foreach(_size 16 24 32 48 64 128 256)
  _deck_draw(${_size} "${_work}/ico-${_size}.png")
  list(APPEND _ico_parts "${_work}/ico-${_size}.png")
endforeach()
execute_process(COMMAND "${MAGICK}" ${_ico_parts} "${_icons}/beamer-builder.ico" RESULT_VARIABLE _result)
if(NOT _result EQUAL 0)
  message(FATAL_ERROR "magick could not make the .ico")
endif()

# macOS: an .iconset folder of Apple's names, made into an .icns.
find_program(ICONUTIL iconutil)
if(ICONUTIL)
  set(_set "${_work}/beamer-builder.iconset")
  file(MAKE_DIRECTORY "${_set}")
  foreach(_pair 16:16 16@2x:32 32:32 32@2x:64 128:128 128@2x:256 256:256 256@2x:512 512:512 512@2x:1024)
    string(REPLACE ":" ";" _pair "${_pair}")
    list(GET _pair 0 _name)
    list(GET _pair 1 _size)
    string(REGEX REPLACE "^([0-9]+)(@2x)?$" "icon_\\1x\\1\\2.png" _file "${_name}")
    _deck_draw(${_size} "${_set}/${_file}")
  endforeach()
  execute_process(COMMAND "${ICONUTIL}" -c icns "${_set}" -o "${_icons}/beamer-builder.icns"
    RESULT_VARIABLE _result)
  if(NOT _result EQUAL 0)
    message(FATAL_ERROR "iconutil could not make the .icns")
  endif()
else()
  message(STATUS "no iconutil (macOS only): beamer-builder.icns left as it is")
endif()

file(REMOVE_RECURSE "${_work}")
message(STATUS "Icons made in ${_icons}")
