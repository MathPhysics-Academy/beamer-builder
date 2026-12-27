# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Warnings for our own targets only. Third-party code is not held to them.
#
#   deck_warnings(<target>...)
#
# DECK_WERROR makes them errors. CI sets it; it is off by default so a newer
# compiler's new warning doesn't stop a local build.
#
# DECK_CLANG_TIDY runs clang-tidy on the files of src/ and tools/ as they
# compile.
option(DECK_WERROR "Treat warnings in our own code as errors" OFF)
set(DECK_CLANG_TIDY "" CACHE STRING "clang-tidy to run as our own code compiles (empty: none)")
# DECK_CLAZY adds the target `clazy`, which CI doesn't run since it has no
# clazy.
set(DECK_CLAZY "" CACHE STRING "clazy-standalone for the target clazy (empty: none)")
if(DECK_CLAZY)
  execute_process(COMMAND ${CMAKE_CXX_COMPILER} -print-resource-dir OUTPUT_VARIABLE _deck_resource_dir
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  add_custom_target(clazy
    COMMAND ${CMAKE_COMMAND} -DCLAZY=${DECK_CLAZY} -DBUILD=${CMAKE_BINARY_DIR} -DROOT=${PROJECT_SOURCE_DIR}
            -DRESOURCE_DIR=${_deck_resource_dir} -P ${PROJECT_SOURCE_DIR}/cmake/check-clazy.cmake
    COMMENT "clazy: the Qt mistakes kept out of src/app"
    VERBATIM)
endif()

function(deck_warnings)
  foreach(target IN LISTS ARGN)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
      target_compile_options(${target} PRIVATE
        -Wall -Wextra -Wpedantic
        -Wconversion -Wsign-conversion -Wshadow
        $<$<COMPILE_LANGUAGE:CXX,OBJCXX>:-Wnon-virtual-dtor>
        -Wformat=2 -Wimplicit-fallthrough
        -Wcast-qual)
      if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        # Clang only. GCC 16.2's own std.cc, built with these flags for
        # `import std`, tests macros it leaves undefined; and GCC's
        # -Wnull-dereference fires inside libstdc++ once -O3 inlines it.
        target_compile_options(${target} PRIVATE -Wundef -Wnull-dereference)
      endif()
      if(DECK_WERROR)
        target_compile_options(${target} PRIVATE -Werror)
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
          # Stays a warning: it too fires inside libstdc++ at -O3.
          target_compile_options(${target} PRIVATE -Wno-error=maybe-uninitialized)
        endif()
      endif()
    elseif(MSVC)
      # C4324 (a structure padded for its alignment) is reported on Capy's
      # awaiters wherever our code awaits one.
      target_compile_options(${target} PRIVATE /W4 /wd4324)
      if(DECK_WERROR)
        target_compile_options(${target} PRIVATE /WX)
      endif()
    endif()
    # src/ and tools/ only (the targets of the top CMakeLists.txt): the
    # tests and fuzz targets are not held to clang-tidy.
    get_target_property(_deck_target_dir ${target} SOURCE_DIR)
    if(DECK_CLANG_TIDY AND _deck_target_dir STREQUAL PROJECT_SOURCE_DIR)
      # Named explicitly, since generated sources in the build folder
      # would find no .clang-tidy.
      set_property(TARGET ${target} PROPERTY CXX_CLANG_TIDY
        "${DECK_CLANG_TIDY};--config-file=${PROJECT_SOURCE_DIR}/.clang-tidy")
    endif()
  endforeach()
endfunction()
