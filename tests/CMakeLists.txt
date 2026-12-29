# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# deck.test: helpers shared by every test program.
add_library(deck_test STATIC)
target_sources(deck_test
  PUBLIC
  FILE_SET CXX_MODULES
  BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/support
  FILES support/deck.test.cppm)
target_link_libraries(deck_test PUBLIC deck::beamer deck::engine)
# Tells the tests whether a font is installed, so they can skip one macOS
# would offer to download (support/system-fonts.cpp).
target_sources(deck_test PRIVATE support/system-fonts.cpp)
if(APPLE)
  target_link_libraries(deck_test PUBLIC "-framework CoreText" "-framework CoreFoundation")
endif()
deck_warnings(deck_test)
# Windows: a failed debug check is written out, not shown in a window.
if(WIN32)
  target_sources(deck_test INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/support/no-dialogs.cpp)
  # The fake TeX for the session and faults tests. Windows runs no shell
  # script, so there it is this program, built as pdflatex.exe in its own
  # folder.
  add_executable(deck_faketex support/faketex.cpp)
  deck_warnings(deck_faketex)
  set_target_properties(deck_faketex PROPERTIES
    OUTPUT_NAME pdflatex
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/faketex)
  target_compile_definitions(deck_test PRIVATE DECK_FAKETEX="$<TARGET_FILE_DIR:deck_faketex>")
  add_dependencies(deck_test deck_faketex)
endif()

set(DECK_TEST_PROGRAMS "")

# deck_add_test(<name> LABELS <label>... [TIMEOUT <seconds>] [TEST <test name>]
#               [ARGS <arg>...])
#
# One program, <name>_tests.cpp, and one CTest test, named <name> unless
# TEST names it. Run a group with `ctest -L <label>`:
#   unit       small hand-written cases, no files
#   corpus     real decks read from tests/corpus
#   random     generated input
#   needs-tex  compares against the TeX installed on this machine
#   install    the app installed into a scratch folder and checked there
function(deck_add_test name)
  cmake_parse_arguments(arg "" "TIMEOUT;TEST" "LABELS;ARGS" ${ARGN})
  if(NOT arg_TEST)
    set(arg_TEST ${name})
  endif()
  add_executable(deck_${name}_tests ${name}_tests.cpp)
  target_link_libraries(deck_${name}_tests PRIVATE deck_test)
  deck_warnings(deck_${name}_tests)
  add_test(NAME ${arg_TEST} COMMAND deck_${name}_tests ${arg_ARGS})
  if(NOT arg_TIMEOUT)
    set(arg_TIMEOUT 60)
  endif()
  set_tests_properties(${arg_TEST} PROPERTIES
    LABELS "${arg_LABELS}"
    TIMEOUT ${arg_TIMEOUT})
  set(DECK_TEST_PROGRAMS ${DECK_TEST_PROGRAMS} deck_${name}_tests PARENT_SCOPE)
endfunction()

deck_add_test(core    LABELS unit)
deck_add_test(reader  LABELS unit)
deck_add_test(catalog LABELS unit)
deck_add_test(views   LABELS unit)
deck_add_test(corpus  LABELS corpus TIMEOUT 300
  ARGS ${CMAKE_CURRENT_SOURCE_DIR}/corpus)
# Under MSVC's address sanitizer this takes 100 to 144 s, against 19 s
# without, and has passed 300 s with other tests running.
if(MSVC AND DECK_SANITIZE)
  set_tests_properties(corpus PROPERTIES TIMEOUT 900)
endif()
deck_add_test(random  LABELS random TIMEOUT 300)
deck_add_test(edits   LABELS corpus TIMEOUT 300
  ARGS ${CMAKE_CURRENT_SOURCE_DIR}/corpus)
deck_add_test(results LABELS unit)
deck_add_test(format  LABELS unit)
deck_add_test(theme   LABELS unit)
deck_add_test(compile LABELS unit)
target_link_libraries(deck_compile_tests PRIVATE deck::compile)
deck_add_test(folders LABELS unit)
deck_add_test(settings LABELS unit)
deck_add_test(moving LABELS unit)
deck_add_test(fetch LABELS unit)
# Real hosts: run with DECK_NETWORK_TESTS=1; otherwise reported as skipped.
add_test(NAME fetch_network COMMAND deck_fetch_tests network)
set_tests_properties(fetch_network PROPERTIES LABELS network TIMEOUT 300 SKIP_RETURN_CODE 77)
# Certificates checked against a local openssl server. The openssl beside
# the OpenSSL the build found comes first, since on Windows it is not on
# the search path.
find_program(DECK_OPENSSL_PROGRAM openssl
  HINTS "${OPENSSL_ROOT_DIR}/bin" "${OPENSSL_INCLUDE_DIR}/../bin" NO_DEFAULT_PATH)
find_program(DECK_OPENSSL_PROGRAM openssl)
if(DECK_OPENSSL_PROGRAM)
  add_test(NAME fetch_local COMMAND deck_fetch_tests local ${DECK_OPENSSL_PROGRAM})
  set_tests_properties(fetch_local PROPERTIES LABELS unit TIMEOUT 120)
endif()
deck_add_test(render  LABELS unit)
target_link_libraries(deck_render_tests PRIVATE deck::pdf)
if(WIN32)
  # Running programs on Windows, with a helper program for /bin/sh.
  add_executable(deck_child support/child.cpp)
  deck_add_test(process LABELS unit TIMEOUT 120 ARGS $<TARGET_FILE:deck_child>)
  add_dependencies(deck_process_tests deck_child)
  # The rest of the engine's tests, with deck_child and deck_faketex in
  # place of /bin/sh.
  deck_add_test(engine  LABELS unit ARGS $<TARGET_FILE:deck_child>)
  add_dependencies(deck_engine_tests deck_child)
else()
  deck_add_test(engine  LABELS unit)
endif()
# The engine thread, with a fake TeX.
deck_add_test(session LABELS unit TIMEOUT 120)
target_link_libraries(deck_session_tests PRIVATE deck::session)
# Failures made on purpose, and unsaved edits kept through a stop.
deck_add_test(faults LABELS unit TIMEOUT 120)
target_link_libraries(deck_faults_tests PRIVATE deck::session)

# The command-line tool, end to end, on the sample deck.
add_test(NAME beambu_outline
  COMMAND beambu outline ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex)
set_tests_properties(beambu_outline PROPERTIES
  LABELS corpus
  TIMEOUT 60
  PASS_REGULAR_EXPRESSION "Frames:    13, slides: 51")

add_test(NAME beambu_edit_diff
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          10 title "Multiplying vectors")
set_tests_properties(beambu_edit_diff PROPERTIES
  LABELS corpus
  TIMEOUT 60
  PASS_REGULAR_EXPRESSION "\\+[ \t]*\\\\frametitle\\{Multiplying vectors\\}")

add_test(NAME beambu_edit_refused
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          10 content 1 x)
set_tests_properties(beambu_edit_refused PROPERTIES
  LABELS corpus
  TIMEOUT 60
  WILL_FAIL TRUE)

# What a deck's TeX may run is one of three; anything else is refused.
add_test(NAME beambu_programs_refused
  COMMAND beambu build ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          --programs every)
set_tests_properties(beambu_programs_refused PROPERTIES
  LABELS corpus
  TIMEOUT 60
  PASS_REGULAR_EXPRESSION "--programs none\\|safe\\|any needs a value")

# A handout is 1, 2 or 4 a sheet; anything else is refused.
add_test(NAME beambu_export_refused
  COMMAND beambu export ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          --handout=3 --to unused.pdf)
set_tests_properties(beambu_export_refused PROPERTIES
  LABELS corpus
  TIMEOUT 60
  PASS_REGULAR_EXPRESSION "--handout=1\\|2\\|4")

# --write, on a copy of the sample deck in the build folder.
set(_deck_copy ${CMAKE_CURRENT_BINARY_DIR}/edit-copy)
add_test(NAME beambu_edit_copy
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck ${_deck_copy})
add_test(NAME beambu_edit_write
  COMMAND beambu edit ${_deck_copy}/all/all.tex 10 title "Multiplying vectors"
          --write)
add_test(NAME beambu_edit_written
  COMMAND beambu outline ${_deck_copy}/all/all.tex)
set_tests_properties(beambu_edit_copy PROPERTIES FIXTURES_SETUP deck_copy)
set_tests_properties(beambu_edit_write PROPERTIES
  FIXTURES_SETUP deck_written FIXTURES_REQUIRED deck_copy)
set_tests_properties(beambu_edit_written PROPERTIES
  FIXTURES_REQUIRED "deck_copy;deck_written"
  PASS_REGULAR_EXPRESSION "Frame 10 \"Multiplying vectors\"")
set_tests_properties(beambu_edit_copy beambu_edit_write beambu_edit_written
  PROPERTIES LABELS corpus TIMEOUT 60)

# A block's alignment set, changed and removed, and refused for an item,
# where the sidebar offers none.
add_test(NAME beambu_edit_align_wrap
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          2 align 1 center)
set_tests_properties(beambu_edit_align_wrap PROPERTIES
  PASS_REGULAR_EXPRESSION "\\+[ \t]*\\\\begin\\{center\\}\n\\+[ \t]*Math/Physics Academy[^\n]*\n\\+[ \t]*\\\\end\\{center\\}")
add_test(NAME beambu_edit_align_rename
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/decks/metropolis/demo/demo.tex
          21 align 2.1 right)
set_tests_properties(beambu_edit_align_rename PROPERTIES
  PASS_REGULAR_EXPRESSION "\\+[ \t]*\\\\begin\\{flushright\\}\\\\url\\{github.com/matze/mtheme\\}\\\\end\\{flushright\\}")
add_test(NAME beambu_edit_align_default
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/decks/metropolis/demo/demo.tex
          21 align 2 default)
set_tests_properties(beambu_edit_align_default PROPERTIES
  PASS_REGULAR_EXPRESSION "-[ \t]*\\\\begin\\{center\\}\\\\url[^\n]*\n\\+[ \t]*\\\\url\\{github.com/matze/mtheme\\}\n")
add_test(NAME beambu_edit_align_refused
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          2 align 2.1 left)
set_tests_properties(beambu_edit_align_refused PROPERTIES
  PASS_REGULAR_EXPRESSION "beambu: this cannot be aligned")

# A new block inserted before or after another, as the Insert menu does.
# An item goes only in a list.
add_test(NAME beambu_edit_insert_before
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          2 insert-before 2 table)
set_tests_properties(beambu_edit_insert_before PROPERTIES
  PASS_REGULAR_EXPRESSION "frame-2.tex:46 @@\n\\+\n\\+[ \t]*\\\\begin\\{tabular\\}\\{lll\\}\n")
add_test(NAME beambu_edit_insert_after
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          2 insert-after 2.1 item)
set_tests_properties(beambu_edit_insert_after PROPERTIES
  PASS_REGULAR_EXPRESSION "frame-2.tex:49 @@\n\\+[ \t]*\\\\uncover<2->\\{\\\\item New item\\}\n")
add_test(NAME beambu_edit_insert_refused
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          2 insert-after 1 item)
set_tests_properties(beambu_edit_insert_refused PROPERTIES
  PASS_REGULAR_EXPRESSION "beambu: select a list or one of its items")
set_tests_properties(beambu_edit_align_wrap beambu_edit_align_rename beambu_edit_align_default
  beambu_edit_align_refused beambu_edit_insert_before beambu_edit_insert_after beambu_edit_insert_refused
  PROPERTIES LABELS corpus TIMEOUT 60)

# Both written, one after the other, on a copy of the sample deck.
set(_blocks_copy ${CMAKE_CURRENT_BINARY_DIR}/edit-blocks-copy)
add_test(NAME beambu_edit_blocks_copy
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck ${_blocks_copy})
add_test(NAME beambu_edit_align_write
  COMMAND beambu edit ${_blocks_copy}/all/all.tex 2 align 1 center --write)
add_test(NAME beambu_edit_insert_write
  COMMAND beambu edit ${_blocks_copy}/all/all.tex 2 insert-before 2 table --write)
add_test(NAME beambu_edit_blocks_written
  COMMAND beambu outline --paths ${_blocks_copy}/all/all.tex)
set_tests_properties(beambu_edit_blocks_copy PROPERTIES FIXTURES_SETUP blocks_copy)
set_tests_properties(beambu_edit_align_write PROPERTIES
  FIXTURES_SETUP blocks_aligned FIXTURES_REQUIRED blocks_copy)
set_tests_properties(beambu_edit_insert_write PROPERTIES
  FIXTURES_SETUP blocks_inserted FIXTURES_REQUIRED "blocks_copy;blocks_aligned")
set_tests_properties(beambu_edit_blocks_written PROPERTIES
  FIXTURES_REQUIRED "blocks_copy;blocks_aligned;blocks_inserted"
  PASS_REGULAR_EXPRESSION "\n +1 +center\n +1\\.1 +text +Math/Physics Academy[^\n]*\n +2 +tabular")
set_tests_properties(beambu_edit_blocks_copy beambu_edit_align_write beambu_edit_insert_write
  beambu_edit_blocks_written PROPERTIES LABELS corpus TIMEOUT 60)

# Sections made, renamed and deleted by the numbers beambu outline --paths
# prints. A section without a title is refused.
add_test(NAME beambu_outline_sections
  COMMAND beambu outline --paths ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex)
set_tests_properties(beambu_outline_sections PROPERTIES
  PASS_REGULAR_EXPRESSION "\nsection 2: A personal anecdote\n.*\n  subsection 3: The dreaded 8 axioms\n")
add_test(NAME beambu_edit_section
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          2 section Overview)
set_tests_properties(beambu_edit_section PROPERTIES
  PASS_REGULAR_EXPRESSION "frame-2.tex:43 @@\n\\+[ \t]*\\\\section\\{Overview\\}\n\\+\n")
add_test(NAME beambu_edit_subsection
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          4 subsection Axioms)
set_tests_properties(beambu_edit_subsection PROPERTIES
  PASS_REGULAR_EXPRESSION "frame-4.tex:44 @@\n\\+[ \t]*\\\\subsection\\{Axioms\\}\n")
add_test(NAME beambu_edit_section_rename
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          --section 1 rename Curriculum)
set_tests_properties(beambu_edit_section_rename PROPERTIES
  PASS_REGULAR_EXPRESSION "-\\\\section\\{A new math and physics curriculum\\}\n\\+\\\\section\\{Curriculum\\}\n")
add_test(NAME beambu_edit_section_delete
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          --section 2 delete)
set_tests_properties(beambu_edit_section_delete PROPERTIES
  PASS_REGULAR_EXPRESSION "frame-3.tex:42 @@\n-\\\\section\\{A personal anecdote\\}\n")
add_test(NAME beambu_edit_section_refused
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          5 section "")
set_tests_properties(beambu_edit_section_refused PROPERTIES
  PASS_REGULAR_EXPRESSION "beambu: a section needs a title")
add_test(NAME beambu_edit_section_rename_refused
  COMMAND beambu edit ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
          --section 3 rename "")
set_tests_properties(beambu_edit_section_rename_refused PROPERTIES
  PASS_REGULAR_EXPRESSION "beambu: a section needs a title")
set_tests_properties(beambu_outline_sections beambu_edit_section beambu_edit_subsection beambu_edit_section_rename
  beambu_edit_section_delete beambu_edit_section_refused beambu_edit_section_rename_refused
  PROPERTIES LABELS corpus TIMEOUT 60)

# The same edits written in turn to a copy of the sample deck. The new
# section is the fourth, so the last becomes the ninth.
set(_sections_copy ${CMAKE_CURRENT_BINARY_DIR}/edit-sections-copy)
add_test(NAME beambu_edit_sections_copy
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck ${_sections_copy})
add_test(NAME beambu_edit_section_write
  COMMAND beambu edit ${_sections_copy}/all/all.tex 5 section Haphazard --write)
add_test(NAME beambu_edit_section_rename_write
  COMMAND beambu edit ${_sections_copy}/all/all.tex --section 2 rename Anecdote --write)
add_test(NAME beambu_edit_section_delete_write
  COMMAND beambu edit ${_sections_copy}/all/all.tex --section 9 delete --write)
add_test(NAME beambu_edit_sections_written
  COMMAND beambu outline --paths ${_sections_copy}/all/all.tex)
set_tests_properties(beambu_edit_sections_copy PROPERTIES FIXTURES_SETUP sections_copy)
set_tests_properties(beambu_edit_section_write PROPERTIES
  FIXTURES_SETUP sections_made FIXTURES_REQUIRED sections_copy)
set_tests_properties(beambu_edit_section_rename_write PROPERTIES
  FIXTURES_SETUP sections_renamed FIXTURES_REQUIRED "sections_copy;sections_made")
set_tests_properties(beambu_edit_section_delete_write PROPERTIES
  FIXTURES_SETUP sections_deleted FIXTURES_REQUIRED "sections_copy;sections_made;sections_renamed")
set_tests_properties(beambu_edit_sections_written PROPERTIES
  FIXTURES_REQUIRED "sections_copy;sections_made;sections_renamed;sections_deleted"
  PASS_REGULAR_EXPRESSION "\nsection 2: Anecdote\n.*\nsection 4: Haphazard\n.*\n  subsection 8: VPython step\n"
  FAIL_REGULAR_EXPRESSION "That's all for now")
set_tests_properties(beambu_edit_sections_copy beambu_edit_section_write beambu_edit_section_rename_write
  beambu_edit_section_delete_write beambu_edit_sections_written PROPERTIES LABELS corpus TIMEOUT 60)

add_test(NAME beambu_catalog COMMAND beambu catalog)
set_tests_properties(beambu_catalog PROPERTIES
  LABELS unit
  TIMEOUT 60
  PASS_REGULAR_EXPRESSION "[0-9]+ entries")

# Checks against the installed Beamer, when there is one.
find_program(DECK_KPSEWHICH kpsewhich)
if(DECK_KPSEWHICH)
  execute_process(COMMAND ${DECK_KPSEWHICH} beamer.cls
    OUTPUT_VARIABLE _deck_beamer_cls OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  execute_process(COMMAND ${DECK_KPSEWHICH} -var-value TEXMFDIST
    OUTPUT_VARIABLE _deck_texmfdist OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
endif()
if(_deck_beamer_cls)
  # The user guide's sources feed the coverage report when installed.
  # Without them, as on CI, the names are still checked.
  get_filename_component(_deck_beamer_dir "${_deck_beamer_cls}" DIRECTORY)
  set(_deck_beamer_guide)
  if(EXISTS "${_deck_texmfdist}/doc/latex/beamer")
    set(_deck_beamer_guide "${_deck_texmfdist}/doc/latex/beamer")
  endif()
  deck_add_test(installed_beamer LABELS needs-tex TIMEOUT 120
    ARGS ${_deck_beamer_dir} ${_deck_beamer_guide})
else()
  message(STATUS "Beamer not found: the needs-tex tests are not registered")
endif()

# Building decks, when pdflatex is installed. The planted errors need only
# Beamer; the sample deck needs the packages it uses.
find_program(DECK_PDFLATEX pdflatex PATHS /Library/TeX/texbin)
set(_deck_sample_packages TRUE)
foreach(_sty standalone import dsfont mathrsfs bm listings)
  set(_found "")
  if(DECK_KPSEWHICH)
    execute_process(COMMAND ${DECK_KPSEWHICH} ${_sty}.sty
      OUTPUT_VARIABLE _found OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  endif()
  if(NOT _found)
    message(STATUS "${_sty}.sty not found: the sample deck is not built")
    set(_deck_sample_packages FALSE)
  endif()
endforeach()
if(DECK_PDFLATEX AND _deck_beamer_cls)
  deck_add_test(build LABELS needs-tex TIMEOUT 300 TEST build_planted
    ARGS ${CMAKE_CURRENT_SOURCE_DIR}/corpus planted)
  add_test(NAME build_bib COMMAND deck_build_tests ${CMAKE_CURRENT_SOURCE_DIR}/corpus bib)
  set_tests_properties(build_bib PROPERTIES LABELS needs-tex TIMEOUT 300)
  # Handouts and notes, on each engine; PDFium reads their pages.
  target_link_libraries(deck_build_tests PRIVATE deck::compile deck::pdf)
  add_test(NAME build_variants COMMAND deck_build_tests ${CMAKE_CURRENT_SOURCE_DIR}/corpus variants)
  set_tests_properties(build_variants PROPERTIES LABELS needs-tex TIMEOUT 600)
  # Writing systems under the engines meant for them, read back from the
  # PDF; each case skips itself without its engine, packages or fonts.
  add_test(NAME build_scripts COMMAND deck_build_tests ${CMAKE_CURRENT_SOURCE_DIR}/corpus scripts)
  set_tests_properties(build_scripts PROPERTIES LABELS needs-tex TIMEOUT 900)
  # The Tsinghua template, where all its packages are installed. It runs
  # with the PATH an app opened from the Finder gets, which lacks TeX's and
  # Ghostscript's folders.
  set(_deck_tsinghua_packages TRUE)
  foreach(_sty ctex pstricks stackengine calligra listings multicol booktabs)
    set(_found "")
    if(DECK_KPSEWHICH)
      execute_process(COMMAND ${DECK_KPSEWHICH} ${_sty}.sty
        OUTPUT_VARIABLE _found OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
    if(NOT _found)
      message(STATUS "${_sty}.sty not found: the Tsinghua template is not built")
      set(_deck_tsinghua_packages FALSE)
    endif()
  endforeach()
  find_program(DECK_XELATEX xelatex PATHS /Library/TeX/texbin)
  if(_deck_tsinghua_packages AND DECK_XELATEX)
    add_test(NAME build_tsinghua COMMAND deck_build_tests ${CMAKE_CURRENT_SOURCE_DIR}/corpus tsinghua)
    set_tests_properties(build_tsinghua PROPERTIES LABELS needs-tex TIMEOUT 600)
    if(APPLE)
      set_tests_properties(build_tsinghua PROPERTIES ENVIRONMENT "PATH=/usr/bin:/bin:/usr/sbin:/sbin")
    endif()
  else()
    message(STATUS "a package of its or xelatex not found: the Tsinghua template is not built")
  endif()
  # The SYSU template as written and with TeX Live's Chinese fonts, under
  # the Finder's PATH. Each Windows font it names that is missing must be
  # reported, and nothing else.
  set(_deck_sysu_packages TRUE)
  foreach(_file ctex.sty xltxtra.sty xunicode.sty algorithm2e.sty multirow.sty utopia.sty FandolSong-Regular.otf)
    set(_found "")
    if(DECK_KPSEWHICH)
      execute_process(COMMAND ${DECK_KPSEWHICH} ${_file}
        OUTPUT_VARIABLE _found OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
    if(NOT _found)
      message(STATUS "${_file} not found: the SYSU template is not built")
      set(_deck_sysu_packages FALSE)
    endif()
  endforeach()
  if(_deck_sysu_packages AND DECK_XELATEX)
    add_test(NAME build_sysu COMMAND deck_build_tests ${CMAKE_CURRENT_SOURCE_DIR}/corpus sysu)
    set_tests_properties(build_sysu PROPERTIES LABELS needs-tex TIMEOUT 600)
    if(APPLE)
      set_tests_properties(build_sysu PROPERTIES ENVIRONMENT "PATH=/usr/bin:/bin:/usr/sbin:/sbin")
    endif()
  endif()
else()
  message(STATUS "pdflatex or Beamer not found: the build tests are not registered")
endif()
# The window, on Qt's offscreen platform, where pdflatex and Beamer are
# installed. Parts that build the sample deck are listed but not run where
# its packages are missing, as on CI.
if(DECK_PDFLATEX AND _deck_beamer_cls AND TARGET deck_app)
  find_package(Qt6 COMPONENTS Test REQUIRED)
  add_executable(deck_app_tests app_tests.cpp)
  target_link_libraries(deck_app_tests PRIVATE deck_test deck_app deck::pdf Qt6::Test)
  deck_warnings(deck_app_tests)
  # One test per part, `app.<part>`, read from `deck_app_tests --list` when
  # CTest starts, as gtest_discover_tests does. Each part gets its own time
  # limit and result, so a hang is named and `ctest -j` runs them side by
  # side. Run one with `ctest -R app.fonts-bar`, all with `ctest -L app`.
  # Under asan, memory macOS's frameworks keep is not reported (see the file).
  set(DECK_APP_CORPUS ${CMAKE_CURRENT_SOURCE_DIR}/corpus)
  if(_deck_sample_packages)
    set(DECK_APP_SAMPLE TRUE)
  else()
    set(DECK_APP_SAMPLE FALSE)
  endif()
  set(DECK_APP_LSAN ${CMAKE_CURRENT_SOURCE_DIR}/support/lsan-macos-frameworks.supp)
  set(_deck_app_parts ${CMAKE_CURRENT_BINARY_DIR}/app-parts.cmake)
  # CMAKE_TEST_LAUNCHER (support/stall-report.sh, say) reaches only tests
  # named by target, so it is handed to these.
  set(DECK_APP_LAUNCHER "${CMAKE_TEST_LAUNCHER}")
  string(CONFIGURE [=[
set(_launcher "@DECK_APP_LAUNCHER@")
execute_process(COMMAND "$<TARGET_FILE:deck_app_tests>" --list
  OUTPUT_VARIABLE _parts RESULT_VARIABLE _listed ERROR_VARIABLE _said)
if(NOT _listed EQUAL 0)
  # If the program cannot list its parts, one failing test says so instead.
  add_test(app.list "$<TARGET_FILE:deck_app_tests>" --list)
  set_tests_properties(app.list PROPERTIES LABELS "needs-tex;app")
  return()
endif()
string(REPLACE "\n" ";" _parts "${_parts}")
foreach(_line IN LISTS _parts)
  if(_line STREQUAL "")
    continue()
  endif()
  separate_arguments(_fields UNIX_COMMAND "${_line}")
  list(GET _fields 0 _name)
  list(GET _fields 1 _seconds)
  # A part listed without a third field does not build the sample deck.
  set(_needs "-")
  list(LENGTH _fields _count)
  if(_count GREATER 2)
    list(GET _fields 2 _needs)
  endif()
  add_test(app.${_name} ${_launcher} "$<TARGET_FILE:deck_app_tests>" "@DECK_APP_CORPUS@")
  set_tests_properties(app.${_name} PROPERTIES
    LABELS "needs-tex;app"
    TIMEOUT ${_seconds}
    ENVIRONMENT "DECK_APP_ONLY=${_name};LSAN_OPTIONS=suppressions=@DECK_APP_LSAN@")
  if(_needs STREQUAL "sample" AND NOT @DECK_APP_SAMPLE@)
    set_tests_properties(app.${_name} PROPERTIES DISABLED TRUE)
  endif()
endforeach()
]=] _deck_app_parts_script @ONLY)
  file(GENERATE OUTPUT ${_deck_app_parts} CONTENT "${_deck_app_parts_script}")
  set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES ${_deck_app_parts})
  # On Windows, the same test on the real display, where the layout is
  # checked; the offscreen platform lacks Windows 11's style and fonts. Its
  # windows must be left alone for minutes, so it runs only on request.
  option(DECK_APP_NATIVE_TEST "Windows: also run the app test on the real display" OFF)
  if(WIN32 AND DECK_APP_NATIVE_TEST)
    add_test(NAME app_native COMMAND deck_app_tests ${CMAKE_CURRENT_SOURCE_DIR}/corpus)
    set_tests_properties(app_native PROPERTIES
      LABELS needs-tex
      TIMEOUT 900
      RUN_SERIAL TRUE
      ENVIRONMENT "QT_QPA_PLATFORM=windows")
  endif()
endif()

# The app installed into a scratch folder and run there with `--check`.
# The check fails if the install is missing files, PDFium does not draw, a
# library loads from outside the app and the system, or, with TeX, a deck
# will not build.
if(TARGET beamer-builder)
  set(_deck_installed ${CMAKE_CURRENT_BINARY_DIR}/installed)
  add_test(NAME installed_app_install
    COMMAND ${CMAKE_COMMAND} -DBUILD=${PROJECT_BINARY_DIR} -DPREFIX=${_deck_installed} -DCONFIG=$<CONFIG>
            -P ${PROJECT_SOURCE_DIR}/cmake/install-scratch.cmake)
  if(APPLE)
    set(_deck_installed_program "${_deck_installed}/${DECK_APP_BUNDLE}/Contents/MacOS/Beamer Builder")
  else()
    set(_deck_installed_program ${_deck_installed}/bin/beamer-builder${CMAKE_EXECUTABLE_SUFFIX})
  endif()
  add_test(NAME installed_app COMMAND "${_deck_installed_program}" --check)
  set_tests_properties(installed_app_install PROPERTIES
    LABELS install
    TIMEOUT 300
    FIXTURES_SETUP deck_installed)
  set_tests_properties(installed_app PROPERTIES
    LABELS install
    TIMEOUT 300
    FIXTURES_REQUIRED deck_installed)
  if(NOT WIN32)
    set_tests_properties(installed_app PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
endif()

if(DECK_PDFLATEX AND _deck_beamer_cls AND _deck_sample_packages)
  # Locating needs the sample deck too, and PDFium to read its PDF.
  deck_add_test(locate LABELS needs-tex TIMEOUT 300
    ARGS ${CMAKE_CURRENT_SOURCE_DIR}/corpus)
  target_link_libraries(deck_locate_tests PRIVATE deck::compile deck::pdf)
  add_test(NAME session_sample
    COMMAND deck_session_tests ${CMAKE_CURRENT_SOURCE_DIR}/corpus)
  set_tests_properties(session_sample PROPERTIES LABELS needs-tex TIMEOUT 300)
  add_test(NAME build_sample
    COMMAND deck_build_tests ${CMAKE_CURRENT_SOURCE_DIR}/corpus sample)
  set_tests_properties(build_sample PROPERTIES LABELS needs-tex TIMEOUT 300)
  add_test(NAME beambu_build
    COMMAND beambu build ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
            --out ${CMAKE_CURRENT_BINARY_DIR}/beambu-build)
  # Stopped part way, by a signal or on Windows by Ctrl-Break: TeX is not
  # left running.
  if(WIN32)
    add_executable(deck_stop_build support/stop-build.cpp)
    deck_warnings(deck_stop_build)
    add_test(NAME beambu_stop
      COMMAND deck_stop_build $<TARGET_FILE:beambu>
              ${CMAKE_CURRENT_SOURCE_DIR}/corpus/long-build/long-build-to-stop.tex
              ${CMAKE_CURRENT_BINARY_DIR}/beambu-stop)
  else()
    add_test(NAME beambu_stop
      COMMAND /bin/sh ${CMAKE_CURRENT_SOURCE_DIR}/support/stop-build.sh $<TARGET_FILE:beambu>
              ${CMAKE_CURRENT_SOURCE_DIR}/corpus/long-build/long-build-to-stop.tex
              ${CMAKE_CURRENT_BINARY_DIR}/beambu-stop)
  endif()
  set_tests_properties(beambu_stop PROPERTIES
    LABELS needs-tex
    TIMEOUT 60
    PASS_REGULAR_EXPRESSION "stopped, nothing left running")
  # TeX ended by a signal: run once more, then the build says so.
  if(NOT WIN32)
    add_test(NAME beambu_crash
      COMMAND /bin/sh ${CMAKE_CURRENT_SOURCE_DIR}/support/crash-build.sh $<TARGET_FILE:beambu>
              ${CMAKE_CURRENT_BINARY_DIR}/beambu-crash)
    set_tests_properties(beambu_crash PROPERTIES
      TIMEOUT 60
      PASS_REGULAR_EXPRESSION "2 runs.*TeX ended unexpectedly \\(signal 11\\), twice")
  endif()
  # TeX's folder on its PATH; the PDF writer's own words when it stops.
  if(NOT WIN32)
    add_test(NAME beambu_pdf_writer
      COMMAND /bin/sh ${CMAKE_CURRENT_SOURCE_DIR}/support/pdf-writer-build.sh $<TARGET_FILE:beambu>
              ${CMAKE_CURRENT_BINARY_DIR}/beambu-pdf-writer)
    set_tests_properties(beambu_pdf_writer PROPERTIES
      TIMEOUT 60
      PASS_REGULAR_EXPRESSION "case 1: found.*case 2:.*The PDF writer, xdvipdfmx, stopped: pdf_link_obj\\(\\): passed invalid object\\.")
  endif()
  # File ▸ New Deck's layouts, made by beambu new and built. A CMake
  # script: it runs on Windows too.
  add_test(NAME beambu_new
    COMMAND ${CMAKE_COMMAND} -DBEAMBU=$<TARGET_FILE:beambu> -DOUT=${CMAKE_CURRENT_BINARY_DIR}/beambu-new
            -P ${CMAKE_CURRENT_SOURCE_DIR}/support/new-decks.cmake)
  set_tests_properties(beambu_new PROPERTIES
    LABELS needs-tex
    TIMEOUT 300
    PASS_REGULAR_EXPRESSION "all three layouts built")
  # A block named by its text cut at a whole character, not a byte.
  add_test(NAME beambu_locate_utf8
    COMMAND ${CMAKE_COMMAND} -DBEAMBU=$<TARGET_FILE:beambu> -DOUT=${CMAKE_CURRENT_BINARY_DIR}/beambu-locate-utf8
            -P ${CMAKE_CURRENT_SOURCE_DIR}/support/locate-utf8.cmake)
  set_tests_properties(beambu_locate_utf8 PROPERTIES
    LABELS needs-tex
    TIMEOUT 120
    PASS_REGULAR_EXPRESSION "cut at a whole character")
  # The themes TeX can load, from its file databases.
  add_test(NAME beambu_themes COMMAND beambu themes)
  set_tests_properties(beambu_themes PROPERTIES
    LABELS needs-tex
    TIMEOUT 60
    PASS_REGULAR_EXPRESSION "Madrid.*Warsaw")
  # The options each theme line takes, from the theme files TeX finds.
  add_test(NAME beambu_options
    COMMAND beambu options ${CMAKE_CURRENT_SOURCE_DIR}/support/options-deck/deck.tex)
  set_tests_properties(beambu_options PROPERTIES
    LABELS needs-tex
    TIMEOUT 60
    PASS_REGULAR_EXPRESSION "width +=value.*progressbar +one of none head frametitle foot")
  add_test(NAME beambu_options_all
    COMMAND beambu options ${CMAKE_CURRENT_SOURCE_DIR}/support/options-deck/deck.tex --all)
  set_tests_properties(beambu_options_all PROPERTIES
    LABELS needs-tex
    TIMEOUT 60
    PASS_REGULAR_EXPRESSION "blocks +\\[rounded\\] \\[default\\].*section page +\\[default\\] \\[simple\\] \\[progressbar\\].*framesubtitle")
  add_test(NAME beambu_locate
    COMMAND beambu locate ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
            49 74.8 107.6 --out ${CMAKE_CURRENT_BINARY_DIR}/beambu-locate)
  set_tests_properties(beambu_locate PROPERTIES
    LABELS needs-tex
    TIMEOUT 120
    PASS_REGULAR_EXPRESSION "frame-12.tex:47, frame 12, block 1.1.1")
  set_tests_properties(beambu_build PROPERTIES
    LABELS needs-tex
    TIMEOUT 120
    PASS_REGULAR_EXPRESSION "\\(51 pages\\).*Frames: 13, slides as the reader counted")
  # Its 13 frames, 4 a sheet.
  add_test(NAME beambu_export
    COMMAND beambu export ${CMAKE_CURRENT_SOURCE_DIR}/corpus/sample-deck/all/all.tex
            --handout=4 --to ${CMAKE_CURRENT_BINARY_DIR}/beambu-export/handout.pdf
            --out ${CMAKE_CURRENT_BINARY_DIR}/beambu-export)
  set_tests_properties(beambu_export PROPERTIES
    LABELS needs-tex
    TIMEOUT 120
    PASS_REGULAR_EXPRESSION "handout.pdf: 4 pages")
endif()

# With DECK_COVERAGE=ON: `cmake --build --preset coverage --target
# deck_coverage` runs the tests and prints line and branch coverage of src/.
if(DECK_COVERAGE)
  get_filename_component(_deck_llvm_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
  find_program(DECK_LLVM_PROFDATA llvm-profdata HINTS "${_deck_llvm_bin}" REQUIRED)
  find_program(DECK_LLVM_COV llvm-cov HINTS "${_deck_llvm_bin}" REQUIRED)
  set(_deck_prof "${CMAKE_BINARY_DIR}/profiles")
  set(_deck_objects "")
  foreach(program IN LISTS DECK_TEST_PROGRAMS)
    list(APPEND _deck_objects -object $<TARGET_FILE:${program}>)
  endforeach()
  add_custom_target(deck_coverage
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${_deck_prof}"
    COMMAND ${CMAKE_COMMAND} -E env "LLVM_PROFILE_FILE=${_deck_prof}/%p.profraw"
            ${CMAKE_CTEST_COMMAND} --test-dir "${CMAKE_BINARY_DIR}" --output-on-failure
    COMMAND ${DECK_LLVM_PROFDATA} merge -o "${CMAKE_BINARY_DIR}/deck.profdata" "${_deck_prof}"
    COMMAND ${DECK_LLVM_COV} report $<TARGET_FILE:beambu> ${_deck_objects}
            -instr-profile=${CMAKE_BINARY_DIR}/deck.profdata
            "${PROJECT_SOURCE_DIR}/src"
    COMMAND ${DECK_LLVM_COV} show $<TARGET_FILE:beambu> ${_deck_objects}
            -instr-profile=${CMAKE_BINARY_DIR}/deck.profdata
            -format=html -output-dir=${CMAKE_BINARY_DIR}/coverage-html
            "${PROJECT_SOURCE_DIR}/src"
    DEPENDS beambu ${DECK_TEST_PROGRAMS}
    USES_TERMINAL
    COMMENT "Running tests and writing coverage to ${CMAKE_BINARY_DIR}/coverage-html")
endif()

# No function in src/ or tools/ longer than 60 lines, counted as
# .clang-format lays the code out.
add_test(NAME function_length
  COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR} -DLIMIT=60 -P ${PROJECT_SOURCE_DIR}/cmake/check-function-length.cmake)
set_tests_properties(function_length PROPERTIES
  LABELS unit
  TIMEOUT 300)

# Every source file laid out as .clang-format says. Another LLVM major
# version lays some lines out differently, so the test is registered only
# with the LLVM the project builds with.
find_program(DECK_CLANG_FORMAT NAMES clang-format-23 clang-format
  HINTS "$ENV{LLVM_ROOT}/bin" /usr/local/opt/llvm/bin /opt/homebrew/opt/llvm/bin)
if(DECK_CLANG_FORMAT)
  execute_process(COMMAND "${DECK_CLANG_FORMAT}" --version OUTPUT_VARIABLE _format_version ERROR_QUIET)
  if(_format_version MATCHES "version 23\\.")
    add_test(NAME clang_format
      COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR} -DCLANG_FORMAT=${DECK_CLANG_FORMAT}
              -P ${PROJECT_SOURCE_DIR}/cmake/check-format.cmake)
    set_tests_properties(clang_format PROPERTIES LABELS unit TIMEOUT 300)
  endif()
endif()

# The translation checks in support/translations.sh.
if(NOT WIN32 AND TARGET Qt6::lupdate AND TARGET Qt6::lcheck AND TARGET translation-check)
  set(_deck_language_ts ${_deck_ts_files})
  list(FILTER _deck_language_ts EXCLUDE REGEX "_en\\.ts$")
  add_test(NAME translations
    COMMAND /bin/sh ${CMAKE_CURRENT_SOURCE_DIR}/support/translations.sh $<TARGET_FILE:Qt6::lupdate>
            $<TARGET_FILE:Qt6::lcheck> $<TARGET_FILE:translation-check>
            ${PROJECT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/translations
            "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}"
            ${_deck_language_ts} -- ${_deck_translated_sources})
  set_tests_properties(translations PROPERTIES
    LABELS unit
    TIMEOUT 120
    PASS_REGULAR_EXPRESSION "translations all right")
  # One step after changing a window's words: the language files brought
  # up to the source, then the same check as the test.
  #   cmake --build <build> --target refresh_translations
  add_custom_target(refresh_translations
    COMMAND /bin/sh ${CMAKE_CURRENT_SOURCE_DIR}/support/translations.sh $<TARGET_FILE:Qt6::lupdate>
            $<TARGET_FILE:Qt6::lcheck> $<TARGET_FILE:translation-check>
            ${PROJECT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/translations
            "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}"
            ${_deck_language_ts} -- ${_deck_translated_sources}
    COMMENT "The language files brought up to the source, and checked"
    VERBATIM)
  add_dependencies(refresh_translations translation-check)
  # update_translations is made at the end of the project's scope.
  cmake_language(DEFER DIRECTORY ${PROJECT_SOURCE_DIR}
    CALL add_dependencies refresh_translations update_translations)
endif()

# translation-check itself, on small hand-made files.
if(NOT WIN32 AND TARGET translation-check)
  add_test(NAME translation_check
    COMMAND /bin/sh ${CMAKE_CURRENT_SOURCE_DIR}/support/translation-check.sh $<TARGET_FILE:translation-check>
            ${CMAKE_CURRENT_BINARY_DIR}/translation-check)
  set_tests_properties(translation_check PROPERTIES
    LABELS unit
    TIMEOUT 60
    PASS_REGULAR_EXPRESSION "counts: de 4 2 1.*reordered: kept.*2 translation\\(s\\) of the libraries' messages lose or invent a value.*bad: exit 1.*languages: in order.*language=\"es\".*\"sp\" is not a locale.*good_fr.ts: behind the source \\(3 word.*note: good_fr.ts.*3 problem\\(s\\) with the language files.*languages bad: exit 1.*exported: 5 rows, 1 verb, 1 escaped.*imported: 1 reviewed, 1 draft, 2 forms.*stray: exit 1, unchanged.*one form: exported form 0, imported without: exit 0, 1.*new: exit 0, 1.*new refused: 1 1")
endif()
