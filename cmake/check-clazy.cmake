# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Fails when clazy finds, in src/app, one of the Qt mistakes the code has
# been cleaned of. Run by the target `clazy`:
#
#   cmake -DCLAZY=<clazy-standalone> -DBUILD=<build folder> -DROOT=<source folder>
#         -DRESOURCE_DIR=<clang -print-resource-dir> -P cmake/check-clazy.cmake

if(NOT CLAZY OR NOT BUILD OR NOT ROOT)
  message(FATAL_ERROR "CLAZY, BUILD and ROOT are needed")
endif()
if(NOT EXISTS "${BUILD}/compile_commands.json")
  message(FATAL_ERROR "clazy reads ${BUILD}/compile_commands.json: configure with CMAKE_EXPORT_COMPILE_COMMANDS=ON")
endif()

set(checks "qstring-arg,range-loop-detach,range-loop-reference,use-static-qregularexpression,detaching-temporary,lambda-in-connect,connect-3arg-lambda,connect-non-signal,connect-not-normalized,container-anti-pattern,temporary-iterator")
file(GLOB files "${ROOT}/src/app/*.cpp")
list(SORT files)

set(found "")
foreach(path IN LISTS files)
  set(extra "")
  if(RESOURCE_DIR)
    set(extra "--extra-arg=-resource-dir=${RESOURCE_DIR}")
  endif()
  execute_process(COMMAND "${CLAZY}" -p "${BUILD}" "--checks=${checks}" ${extra} --extra-arg=-Wno-error
                          "--header-filter=.*/src/app/.*" "${path}"
    OUTPUT_VARIABLE out ERROR_VARIABLE err)
  string(REGEX MATCHALL "[^\n]*warning: [^\n]*\\[-Wclazy-[^\n]*" lines "${out}${err}")
  list(APPEND found ${lines})
endforeach()

list(REMOVE_DUPLICATES found)
list(LENGTH files count)
if(found)
  list(JOIN found "\n" named)
  message(FATAL_ERROR "clazy:\n${named}")
endif()
message(STATUS "clazy: none of the kept-out mistakes in ${count} files")
