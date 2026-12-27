# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Signs the installed app bundle with the hardened runtime. The install
# runs it after Qt's deploy tool:
#
#   DECK_SIGN_APP       the bundle (…/Beamer Builder.app)
#   DECK_SIGN_IDENTITY  a keychain identity such as
#                       "Developer ID Application: …", or - for ad hoc
#
# codesign requires signing inside out, the bundle last. A real identity
# adds the secure timestamp notarizing needs. No entitlements are needed;
# TeX runs as a child process under the hardened runtime without any.
cmake_minimum_required(VERSION 4.4)

if(NOT DECK_SIGN_APP OR NOT DECK_SIGN_IDENTITY)
  message(FATAL_ERROR "DECK_SIGN_APP and DECK_SIGN_IDENTITY are required")
endif()

set(_options --force --options runtime --sign "${DECK_SIGN_IDENTITY}")
if(NOT DECK_SIGN_IDENTITY STREQUAL "-")
  list(APPEND _options --timestamp)
endif()

function(_deck_sign path)
  execute_process(COMMAND codesign ${_options} "${path}"
    RESULT_VARIABLE _result
    ERROR_VARIABLE _error)
  if(NOT _result EQUAL 0)
    message(FATAL_ERROR "codesign ${path}: ${_error}")
  endif()
endfunction()

file(GLOB_RECURSE _libraries
  "${DECK_SIGN_APP}/Contents/Frameworks/*.dylib"
  "${DECK_SIGN_APP}/Contents/PlugIns/*.dylib")
file(GLOB _frameworks LIST_DIRECTORIES true "${DECK_SIGN_APP}/Contents/Frameworks/*.framework")
# Signing the bundle signs only its main program, and notarizing refuses
# an unsigned one, so beambu is signed separately.
file(GLOB _helpers "${DECK_SIGN_APP}/Contents/MacOS/*")
get_filename_component(_main "${DECK_SIGN_APP}" NAME_WE)
list(FILTER _helpers EXCLUDE REGEX "/${_main}$")
foreach(_path IN LISTS _libraries _frameworks _helpers)
  _deck_sign("${_path}")
endforeach()
_deck_sign("${DECK_SIGN_APP}")

execute_process(COMMAND codesign --verify --deep --strict "${DECK_SIGN_APP}"
  RESULT_VARIABLE _result
  ERROR_VARIABLE _error)
if(NOT _result EQUAL 0)
  message(FATAL_ERROR "the signed bundle does not verify: ${_error}")
endif()
list(LENGTH _libraries _nlibraries)
list(LENGTH _frameworks _nframeworks)
list(LENGTH _helpers _nhelpers)
message(STATUS "Signed ${DECK_SIGN_APP} (${DECK_SIGN_IDENTITY}, hardened runtime): "
               "${_nlibraries} libraries, ${_nframeworks} frameworks, ${_nhelpers} more programs")
