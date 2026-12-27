# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Checks that no program or library in the installed bundle needs a newer
# macOS than the app claims. The install runs it after Qt's deploy tool and
# before signing:
#
#   DECK_CHECK_APP      the bundle (…/Beamer Builder.app)
#   DECK_CHECK_MINIMUM  the oldest macOS claimed (CMAKE_OSX_DEPLOYMENT_TARGET)
#
# Homebrew builds libraries for the macOS it runs on, so a bundle made on a
# newer Mac fails here rather than on a user's Mac.
cmake_minimum_required(VERSION 4.4)

if(NOT DECK_CHECK_APP OR NOT DECK_CHECK_MINIMUM)
  message(FATAL_ERROR "DECK_CHECK_APP and DECK_CHECK_MINIMUM are required")
endif()

file(GLOB_RECURSE _files LIST_DIRECTORIES false "${DECK_CHECK_APP}/Contents/*")
set(_checked 0)
set(_newer)
foreach(_file IN LISTS _files)
  if(IS_SYMLINK "${_file}")
    continue()
  endif()
  # Mach-O files only.
  execute_process(COMMAND otool -l "${_file}"
    OUTPUT_VARIABLE _loads
    ERROR_QUIET
    RESULT_VARIABLE _result)
  if(NOT _result EQUAL 0 OR NOT _loads MATCHES "LC_(BUILD_VERSION|VERSION_MIN_MACOSX)")
    continue()
  endif()
  math(EXPR _checked "${_checked} + 1")
  # Read `minos` in LC_BUILD_VERSION and `version` in older files'
  # LC_VERSION_MIN_MACOSX. LC_BUILD_VERSION's own `version` lines are its
  # tools' versions.
  string(REPLACE "\n" ";" _lines "${_loads}")
  set(_command "")
  set(_found)
  foreach(_line IN LISTS _lines)
    if(_line MATCHES "^ *cmd (LC_[A-Z_0-9]+)")
      set(_command "${CMAKE_MATCH_1}")
    elseif(_command STREQUAL "LC_BUILD_VERSION" AND _line MATCHES "^ *minos ([0-9.]+)")
      list(APPEND _found "${CMAKE_MATCH_1}")
    elseif(_command STREQUAL "LC_VERSION_MIN_MACOSX" AND _line MATCHES "^ *version ([0-9.]+)")
      list(APPEND _found "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  foreach(_version IN LISTS _found)
    if(_version VERSION_GREATER DECK_CHECK_MINIMUM)
      file(RELATIVE_PATH _name "${DECK_CHECK_APP}" "${_file}")
      list(APPEND _newer "${_name} (${_version})")
      break()
    endif()
  endforeach()
endforeach()

if(_newer)
  list(JOIN _newer "\n  " _list)
  message(FATAL_ERROR "the bundle claims macOS ${DECK_CHECK_MINIMUM}, but these need a newer one:\n  ${_list}\n"
                      "They were built on a newer macOS than the claim; build them for it (docs/develop/building.md).")
endif()
message(STATUS "Checked ${DECK_CHECK_APP}: ${_checked} programs and libraries run on macOS ${DECK_CHECK_MINIMUM}")
