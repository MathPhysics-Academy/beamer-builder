# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Installs the app afresh into a scratch folder for the `installed_app`
# test:
#
#   cmake -DBUILD=<build folder> -DPREFIX=<scratch folder> [-DCONFIG=<config>] -P cmake/install-scratch.cmake
#
# The folder is emptied first, so a stale file can't make the check pass.
cmake_minimum_required(VERSION 4.4)

if(NOT BUILD OR NOT PREFIX)
  message(FATAL_ERROR "-DBUILD=… and -DPREFIX=… are required")
endif()
file(REMOVE_RECURSE "${PREFIX}")
set(_config)
if(CONFIG)
  set(_config --config "${CONFIG}")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" --install "${BUILD}" --prefix "${PREFIX}" ${_config}
  RESULT_VARIABLE _result)
if(NOT _result EQUAL 0)
  message(FATAL_ERROR "the install into ${PREFIX} failed (${_result})")
endif()
