# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Signs, notarizes and staples a `cpack` disk image so macOS opens it
# without a warning:
#
#   cmake -DDMG=<…/beamer-builder-…dmg> -DIDENTITY="Developer ID Application: …"
#         -DPROFILE=<notarytool keychain profile> -P cmake/notarize-mac.cmake
#
# The install must have signed the app with the same identity, through
# DECK_CODESIGN_IDENTITY. PROFILE names credentials stored with
# `xcrun notarytool store-credentials`.
cmake_minimum_required(VERSION 4.4)

foreach(_v DMG IDENTITY PROFILE)
  if(NOT ${_v})
    message(FATAL_ERROR "-D${_v}=… is required (see the top of this file)")
  endif()
endforeach()
if(IDENTITY STREQUAL "-")
  message(FATAL_ERROR "an ad hoc signature cannot be notarized: give a Developer ID Application identity")
endif()

function(_deck_run what)
  execute_process(COMMAND ${ARGN}
    RESULT_VARIABLE _result
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _err)
  message(STATUS "${what}:\n${_out}${_err}")
  if(NOT _result EQUAL 0)
    message(FATAL_ERROR "${what} failed (${_result})")
  endif()
  set(_deck_out "${_out}" PARENT_SCOPE)
endfunction()

_deck_run("Signing the disk image" codesign --force --timestamp --sign "${IDENTITY}" "${DMG}")
# Waits for Apple's answer, usually minutes. For a rejection's reasons, run
# `xcrun notarytool log <id> --keychain-profile <profile>`.
_deck_run("Notarizing" xcrun notarytool submit "${DMG}" --keychain-profile "${PROFILE}" --wait)
if(NOT _deck_out MATCHES "status: Accepted")
  message(FATAL_ERROR "Apple did not accept the disk image (above)")
endif()
_deck_run("Stapling the ticket" xcrun stapler staple "${DMG}")
_deck_run("Checking the ticket" xcrun stapler validate "${DMG}")
_deck_run("Gatekeeper's assessment" spctl --assess --type open --context context:primary-signature --verbose=2 "${DMG}")
