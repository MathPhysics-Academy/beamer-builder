# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Fills in a :config partition's template at build time, run by
# DeckModule.cmake. Only the git hash is read here; other @VARS@ come in
# with -D.

set(GIT_HASH "unknown")
if(EXISTS "${SOURCE_DIR}/.git")
  execute_process(
    COMMAND git -C "${SOURCE_DIR}" rev-parse --short HEAD
    OUTPUT_VARIABLE GIT_HASH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  if(NOT GIT_HASH)
    set(GIT_HASH "unknown")
  endif()
endif()

configure_file("${TEMPLATE}" "${OUTPUT}" @ONLY)
