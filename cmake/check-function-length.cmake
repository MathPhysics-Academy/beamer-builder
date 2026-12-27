# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Fails when a function in src/ or tools/ is longer than LIMIT lines,
# counted from the first line of its signature to its closing brace. Run
# as the test `function_length`:
#
#   cmake -DROOT=<source folder> [-DLIMIT=60] -P cmake/check-function-length.cmake
#
# It relies on .clang-format's Allman braces: a body opens with a lone `{`
# at its signature's indent and closes with `}` or `};` there. A lambda's
# lines count toward the function it is in.

if(NOT ROOT)
  message(FATAL_ERROR "ROOT is the source folder")
endif()
if(NOT LIMIT)
  set(LIMIT 60)
endif()

file(GLOB_RECURSE files
  "${ROOT}/src/*.cpp" "${ROOT}/src/*.cppm" "${ROOT}/src/*.hpp" "${ROOT}/src/*.in" "${ROOT}/src/*.mm"
  "${ROOT}/tools/*.cpp" "${ROOT}/tools/*.cppm" "${ROOT}/tools/*.hpp")
list(SORT files)

set(found 0)
set(over "")
foreach(path IN LISTS files)
  file(READ "${path}" text)
  # CMake lists split on `;` and pair brackets, so those are renamed while
  # the lines are read.
  string(REPLACE ";" "<semicolon>" text "${text}")
  string(REPLACE "[" "<open>" text "${text}")
  string(REPLACE "]" "<close>" text "${text}")
  string(REPLACE "\\" "<backslash>" text "${text}")
  string(REPLACE "\n" ";" lines "${text}")
  list(LENGTH lines count)
  set(i 0)
  foreach(line IN LISTS lines)
    if(line MATCHES "^( *){ *$" AND i GREATER 0)
      set(indent "${CMAKE_MATCH_1}")
      string(LENGTH "${indent}" width)
      # The signature, from the line above back to where it starts.
      math(EXPR j "${i} - 1")
      list(GET lines ${j} above)
      string(SUBSTRING "${above}" 0 ${width} above_indent)
      if(above_indent STREQUAL indent)
        set(head "${above}")
        while(j GREATER 0)
          math(EXPR p "${j} - 1")
          list(GET lines ${p} prev)
          string(SUBSTRING "${prev}" 0 ${width} prev_indent)
          string(STRIP "${prev}" prev_stripped)
          string(LENGTH "${prev}" prev_length)
          if(NOT prev_indent STREQUAL indent OR prev_stripped STREQUAL "" OR prev_length EQUAL width
             OR prev_stripped MATCHES "^(//|#|})" OR prev_stripped MATCHES "(<semicolon>|{|})$")
            break()
          endif()
          set(j ${p})
          set(head "${prev_stripped} ${head}")
        endwhile()
        string(STRIP "${head}" head)
        set(is_function TRUE)
        if(NOT head MATCHES "\\("
           OR head MATCHES "^(if|for|while|switch|else|do|catch|return|case|try)( |\\(|$)"
           OR head MATCHES "^(struct|class|enum|namespace|union)( |$)"
           OR head MATCHES "= *<open>")
          set(is_function FALSE)
        endif()
        if(is_function)
          # Its closing brace at the same indent.
          set(k ${i})
          set(closed FALSE)
          while(k LESS count)
            math(EXPR k "${k} + 1")
            if(k EQUAL count)
              break()
            endif()
            list(GET lines ${k} below)
            if(below STREQUAL "${indent}}" OR below STREQUAL "${indent}}<semicolon>")
              set(closed TRUE)
              break()
            endif()
          endwhile()
          if(closed)
            math(EXPR length "${k} - ${j} + 1")
            math(EXPR found "${found} + 1")
            if(length GREATER LIMIT)
              string(REGEX MATCH "([A-Za-z_0-9:~]+) *\\(" name "${head}")
              file(RELATIVE_PATH where "${ROOT}" "${path}")
              math(EXPR at "${j} + 1")
              list(APPEND over "${where}:${at}: ${CMAKE_MATCH_1} is ${length} lines")
            endif()
          endif()
        endif()
      endif()
    endif()
    math(EXPR i "${i} + 1")
  endforeach()
endforeach()

list(LENGTH over too_long)
if(too_long GREATER 0)
  list(JOIN over "\n" listed)
  message(FATAL_ERROR "${too_long} of ${found} functions are longer than ${LIMIT} lines:\n${listed}")
endif()
message(STATUS "function length: all ${found} functions are ${LIMIT} lines or fewer")
