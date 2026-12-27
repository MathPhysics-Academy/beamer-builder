# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Takes the docs site's pictures of the window by running the window tests
# on a Mac's real display. Offscreen, Qt would draw its plain Fusion look
# instead of the system's.
#
#   cmake -DTESTS=<build>/bin/deck_app_tests -P cmake/docs-shots.cmake
#
# -DAGAIN=ON remakes the pictures from the last run's shots without running
# the tests.
#
# Leave the Mac alone while the test windows are on screen. The pictures
# follow the system's light or dark appearance. A check that fails because
# another window took the keyboard doesn't matter here.
cmake_minimum_required(VERSION 3.20)

if(NOT CMAKE_HOST_APPLE)
  message(FATAL_ERROR "the docs' pictures are taken on a Mac: they show the Mac app")
endif()
if(NOT AGAIN AND (NOT TESTS OR NOT EXISTS "${TESTS}"))
  message(FATAL_ERROR "-DTESTS=<build>/bin/deck_app_tests is required")
endif()
# ImageMagick, since sips crops only around the middle.
find_program(_magick magick)
if(NOT _magick)
  message(FATAL_ERROR "ImageMagick's magick is needed to crop and scale the pictures (brew install imagemagick)")
endif()
get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(_shots "${_root}/build/docs-shots")
set(_assets "${_root}/docs/assets")

# Each picture is shot:asset, optionally with the percent of its height to
# keep from the top. Cropping leaves out paths that name the user or a
# scratch folder.
set(_parts menu_bar new progress panes slide_menu align sections blocks present export programs fonts
           uplatex themes)
set(_pictures
  menu-bar-shapes:window-parts
  new-deck:new-deck-themes:76
  build-progress:build-progress
  panes-error:problems-pane
  slide-menu:slide-menu
  align-menu-choices:align-menu
  align-sidebar-centre:format-slide-alignment
  menu-bar-find:find-bar
  sections-rename:new-section-rename
  equation-in-place:equation-in-place
  listing-in-place:listing-in-place
  presenter:presenter-view
  export-building:export-handout-bar:95
  programs-bar:programs-bar
  fonts-not-downloaded:fonts-bar
  uplatex-guess:engine-guess-bar
  theme-picker:choose-a-theme
  theme-group:theme-tab-theme-group)

if(NOT AGAIN)
  file(REMOVE_RECURSE "${_shots}")
  file(MAKE_DIRECTORY "${_shots}")
  list(JOIN _parts "," _only)
  message(STATUS "Running the window's tests on the display (${_only}); leave the Mac alone until done")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "DECK_APP_SHOTS=${_shots}" "DECK_APP_ONLY=${_only}" QT_QPA_PLATFORM=cocoa
            QTEST_DISABLE_STACK_DUMP=1 "${TESTS}" "${_root}/tests/corpus"
    OUTPUT_VARIABLE _said
    ERROR_VARIABLE _said
    RESULT_VARIABLE _result)
  string(REGEX MATCH "[0-9]+ checks, [0-9]+ failed" _summary "${_said}")
  message(STATUS "The tests: ${_summary}")
endif()

# At most 1600 pixels across stays sharp on a high-resolution display at
# the page's width, at a fraction of the shot's size.
set(_missing)
foreach(_pair IN LISTS _pictures)
  string(REPLACE ":" ";" _pair "${_pair}")
  list(GET _pair 0 _from)
  list(GET _pair 1 _to)
  if(NOT EXISTS "${_shots}/${_from}.png")
    list(APPEND _missing "${_from}")
    continue()
  endif()
  set(_crop)
  list(LENGTH _pair _fields)
  if(_fields GREATER 2)
    list(GET _pair 2 _keep)
    set(_crop -gravity North -crop "100%x${_keep}%+0+0" +repage)
  endif()
  execute_process(COMMAND "${_magick}" "${_shots}/${_from}.png" ${_crop} -resize "1600x1600>" -strip
                          "${_assets}/${_to}.png"
    RESULT_VARIABLE _made ERROR_VARIABLE _error)
  if(NOT _made EQUAL 0)
    message(FATAL_ERROR "magick ${_from}: ${_error}")
  endif()
  message(STATUS "docs/assets/${_to}.png from ${_from}")
endforeach()
if(_missing)
  list(JOIN _missing ", " _list)
  message(WARNING "not taken by this run: ${_list} (a part that failed early, or a shot renamed in tests/app_tests.cpp)")
endif()
