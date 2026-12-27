# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Build instrumentation: sanitizers, libc++ hardening, coverage.
#
#   DECK_SANITIZE  list of address, undefined, thread, leak; MSVC has
#                  address only
#   DECK_HARDEN    libc++ hardening mode: none, fast, extensive, debug
#   DECK_COVERAGE  ON for Clang source-based coverage
#   DECK_FUZZ      ON for libFuzzer, with the address and undefined
#                  sanitizers
#
# The flags go into CMAKE_CXX_FLAGS, not add_compile_options, so CMake's
# `import std` module is compiled the same way as our code. Include this
# after project() and before any target.

set(DECK_SANITIZE "" CACHE STRING "Sanitizers: address;undefined;thread;leak")
set(DECK_HARDEN "fast" CACHE STRING "libc++ hardening: none, fast, extensive, debug")
option(DECK_COVERAGE "Clang source-based coverage" OFF)
option(DECK_FUZZ "libFuzzer instrumentation and fuzzers" OFF)

include(${CMAKE_CURRENT_LIST_DIR}/DeckInstrumentFlags.cmake)

if(DECK_SANITIZE AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU|MSVC")
  message(FATAL_ERROR "DECK_SANITIZE is only wired up for Clang, GCC and MSVC")
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
  set(_deck_style msvc)
else()
  set(_deck_style gnu)
endif()
if(DECK_COVERAGE AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "DECK_COVERAGE is only wired up for Clang")
endif()
if(DECK_FUZZ AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "DECK_FUZZ needs Clang (libFuzzer)")
endif()
deck_instrument_flags("${DECK_SANITIZE}" "${DECK_HARDEN}" "${DECK_COVERAGE}"
  ${_deck_style} _deck_flags _deck_link)
# Every unit gets libFuzzer's coverage; only the fuzz targets link its main.
if(DECK_FUZZ)
  string(APPEND _deck_flags " -fsanitize=fuzzer-no-link")
endif()

string(APPEND CMAKE_CXX_FLAGS "${_deck_flags}")
string(APPEND CMAKE_EXE_LINKER_FLAGS "${_deck_link}")
string(APPEND CMAKE_SHARED_LINKER_FLAGS "${_deck_link}")

# Code generation that makes memory errors harder to exploit, for our code
# only. _FORTIFY_SOURCE needs optimization, so it goes in the optimized
# configurations. Off under the sanitizers, which these would get in the
# way of.
option(DECK_HARDEN_CODE "Stack protector, fortify and kin" ON)
if(DECK_HARDEN_CODE AND NOT DECK_SANITIZE AND NOT DECK_FUZZ
   AND CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  string(APPEND CMAKE_CXX_FLAGS " -fstack-protector-strong")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    string(APPEND CMAKE_CXX_FLAGS " -fstack-clash-protection")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
      string(APPEND CMAKE_CXX_FLAGS " -fcf-protection=full")
    endif()
    string(APPEND CMAKE_EXE_LINKER_FLAGS " -Wl,-z,relro,-z,now")
    string(APPEND CMAKE_SHARED_LINKER_FLAGS " -Wl,-z,relro,-z,now")
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  endif()
  foreach(config RELEASE RELWITHDEBINFO MINSIZEREL)
    string(APPEND CMAKE_CXX_FLAGS_${config}
      " -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3 -ftrivial-auto-var-init=zero")
  endforeach()
endif()
# MSVC's counterparts: SDL checks, Control Flow Guard and, on x64, the CET
# shadow stack. ASLR and NX are already the linker's defaults.
if(DECK_HARDEN_CODE AND NOT DECK_SANITIZE AND NOT DECK_FUZZ AND MSVC)
  string(APPEND CMAKE_CXX_FLAGS " /sdl /guard:cf")
  set(_deck_msvc_link " /guard:cf")
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
    string(APPEND _deck_msvc_link " /CETCOMPAT")
  endif()
  string(APPEND CMAKE_EXE_LINKER_FLAGS "${_deck_msvc_link}")
  string(APPEND CMAKE_SHARED_LINKER_FLAGS "${_deck_msvc_link}")
endif()
