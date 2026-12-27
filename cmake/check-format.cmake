# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Fails when clang-format would change a file in src/, tools/, tests/ or
# fuzz/. The `clang_format` test runs it only with clang-format from the
# project's LLVM major version, since other versions lay out some lines
# differently:
#
#   cmake -DROOT=<source folder> -DCLANG_FORMAT=<clang-format> -P cmake/check-format.cmake

if(NOT ROOT OR NOT CLANG_FORMAT)
  message(FATAL_ERROR "ROOT is the source folder, CLANG_FORMAT the program")
endif()

file(GLOB_RECURSE files
  "${ROOT}/src/*.cpp" "${ROOT}/src/*.cppm" "${ROOT}/src/*.hpp" "${ROOT}/src/*.h"
  "${ROOT}/tools/*.cpp" "${ROOT}/tools/*.hpp"
  "${ROOT}/tests/*.cpp" "${ROOT}/tests/*.cppm" "${ROOT}/tests/*.hpp"
  "${ROOT}/fuzz/*.cpp")
list(SORT files)

set(changed "")
foreach(path IN LISTS files)
  execute_process(COMMAND "${CLANG_FORMAT}" --dry-run --Werror "${path}"
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET)
  if(NOT status EQUAL 0)
    file(RELATIVE_PATH shown "${ROOT}" "${path}")
    list(APPEND changed "${shown}")
  endif()
endforeach()

list(LENGTH files count)
if(changed)
  list(JOIN changed "\n  " named)
  message(FATAL_ERROR "clang-format would change:\n  ${named}\nRun: clang-format -i on each.")
endif()
message(STATUS "format: all ${count} files as clang-format lays them out")
