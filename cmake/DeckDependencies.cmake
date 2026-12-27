# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Third-party libraries, found already installed. They are built once with
# cmake/build-dependencies.cmake and found through CMAKE_PREFIX_PATH.
#
# Capy and Corosio (BSL-1.0) drive the compiler's pipes.

if(_DECK_DEPENDENCIES_INCLUDED)
  return()
endif()
set(_DECK_DEPENDENCIES_INCLUDED TRUE)

include(${CMAKE_CURRENT_LIST_DIR}/DeckDependencyCommits.cmake)

find_package(boost_corosio CONFIG REQUIRED)
# Glaze (MIT, headers only) reads settings.toml.
find_package(glaze CONFIG REQUIRED)
# OpenSSL (Apache-2.0) gives TLS and SHA-256 for downloading TeX. Releases
# ship 3.5 or newer for its post-quantum key exchange; 3.0 builds and tests.
find_package(OpenSSL 3.0 REQUIRED)

# What the prefix was built from, as build-dependencies.cmake recorded it.
get_filename_component(_deck_prefix "${boost_corosio_DIR}/../../.." ABSOLUTE)
if(EXISTS "${_deck_prefix}/deck-dependencies.cmake")
  include("${_deck_prefix}/deck-dependencies.cmake")
  if(NOT DECK_INSTALLED_CAPY_COMMIT STREQUAL DECK_CAPY_COMMIT OR
     NOT DECK_INSTALLED_COROSIO_COMMIT STREQUAL DECK_COROSIO_COMMIT)
    message(WARNING "Capy/Corosio in ${_deck_prefix} were built from "
      "${DECK_INSTALLED_CAPY_COMMIT}/${DECK_INSTALLED_COROSIO_COMMIT}; "
      "tested with ${DECK_CAPY_COMMIT}/${DECK_COROSIO_COMMIT}")
  endif()
  if(NOT "${DECK_INSTALLED_SANITIZE}" STREQUAL "${DECK_SANITIZE}")
    message(WARNING "Capy/Corosio in ${_deck_prefix} were built with "
      "sanitizers '${DECK_INSTALLED_SANITIZE}', this build uses "
      "'${DECK_SANITIZE}'")
  endif()
  # A prefix with no recorded build type was built Debug. MSVC can't link a
  # Debug library into a Release program.
  if(NOT DECK_INSTALLED_BUILD_TYPE)
    set(DECK_INSTALLED_BUILD_TYPE Debug)
  endif()
  set(_deck_theirs release)
  if(DECK_INSTALLED_BUILD_TYPE MATCHES "^[Dd][Ee][Bb][Uu][Gg]$")
    set(_deck_theirs debug)
  endif()
  set(_deck_ours release)
  if(CMAKE_BUILD_TYPE MATCHES "^[Dd][Ee][Bb][Uu][Gg]$")
    set(_deck_ours debug)
  endif()
  if(NOT _deck_theirs STREQUAL _deck_ours)
    set(_deck_level WARNING)
    if(MSVC)
      set(_deck_level FATAL_ERROR)
    endif()
    message(${_deck_level} "Capy/Corosio in ${_deck_prefix} were built "
      "${DECK_INSTALLED_BUILD_TYPE}, this build is ${CMAKE_BUILD_TYPE}: "
      "build them again with -DBUILD_TYPE=${CMAKE_BUILD_TYPE}")
  endif()
else()
  message(WARNING "${_deck_prefix} has no deck-dependencies.cmake: not "
    "built by cmake/build-dependencies.cmake, commits unknown")
endif()
