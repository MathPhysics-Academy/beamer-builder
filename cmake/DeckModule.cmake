# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# deck_add_config_partition(<target> TEMPLATE <file.cppm.in>)
#
# Generates a :config partition from TEMPLATE at build time and adds it to
# <target>'s CXX_MODULES file set. The command depends on .git/logs/HEAD,
# so the git hash refreshes whenever HEAD moves, without a reconfigure.

if(_DECK_MODULE_INCLUDED)
  return()
endif()
set(_DECK_MODULE_INCLUDED TRUE)

function(deck_add_config_partition target)
  cmake_parse_arguments(PARSE_ARGV 1 _arg "" "TEMPLATE" "")
  if(NOT _arg_TEMPLATE)
    message(FATAL_ERROR "deck_add_config_partition: TEMPLATE is required")
  endif()
  get_filename_component(_arg_TEMPLATE "${_arg_TEMPLATE}"
    ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

  get_filename_component(_name "${_arg_TEMPLATE}" NAME)
  string(REGEX REPLACE "\\.in$" "" _name "${_name}")
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/generated/${_name}")

  # `--git-path` also handles worktrees and submodules, where .git is a file.
  set(_deps "${_arg_TEMPLATE}" "${PROJECT_SOURCE_DIR}/cmake/GenerateDeckConfig.cmake")
  execute_process(
    COMMAND git -C "${PROJECT_SOURCE_DIR}" rev-parse --git-path logs/HEAD
    OUTPUT_VARIABLE _git_logs_head
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  if(_git_logs_head)
    get_filename_component(_git_logs_head "${_git_logs_head}"
      ABSOLUTE BASE_DIR "${PROJECT_SOURCE_DIR}")
    if(EXISTS "${_git_logs_head}")
      list(APPEND _deps "${_git_logs_head}")
    endif()
  endif()

  if(CMAKE_BUILD_TYPE MATCHES "^[Dd][Ee][Bb][Uu][Gg]$")
    set(_is_debug "true")
  else()
    set(_is_debug "false")
  endif()

  add_custom_command(
    OUTPUT ${_out}
    COMMAND ${CMAKE_COMMAND}
            -DTEMPLATE=${_arg_TEMPLATE}
            -DOUTPUT=${_out}
            -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
            -DPROJECT_VERSION=${PROJECT_VERSION}
            -DPROJECT_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
            -DPROJECT_VERSION_MINOR=${PROJECT_VERSION_MINOR}
            -DPROJECT_VERSION_PATCH=${PROJECT_VERSION_PATCH}
            -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
            -DIS_DEBUG=${_is_debug}
            -DCMAKE_CXX_COMPILER_ID=${CMAKE_CXX_COMPILER_ID}
            -DCMAKE_CXX_COMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}
            -DCMAKE_SYSTEM_NAME=${CMAKE_SYSTEM_NAME}
            -DCMAKE_SYSTEM_PROCESSOR=${CMAKE_SYSTEM_PROCESSOR}
            -P ${PROJECT_SOURCE_DIR}/cmake/GenerateDeckConfig.cmake
    DEPENDS ${_deps}
    COMMENT "Generating ${_name}"
    VERBATIM)

  target_sources(${target} PUBLIC
    FILE_SET CXX_MODULES
    BASE_DIRS ${CMAKE_CURRENT_BINARY_DIR}/generated
    FILES ${_out})
endfunction()
