# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Builds and installs Capy, Corosio and Glaze into a prefix outside the
# repository, like Qt and PDFium.
#
#   cmake (-DCAPY=<capy clone> -DCOROSIO=<corosio clone> -DGLAZE=<glaze clone>
#          | -DCLONE=<folder>)
#         -DPREFIX=<install dir>
#         [-DSANITIZE="address;undefined"] [-DHARDEN=debug]
#         [-DBUILD_TYPE=Release]
#         [-DCMAKE_ARGS="-DCMAKE_TOOLCHAIN_FILE=…;…"]
#         -P cmake/build-dependencies.cmake
#
# SANITIZE and HARDEN match the project's DECK_SANITIZE and DECK_HARDEN, so
# the libraries are instrumented like the app. BUILD_TYPE defaults to Debug
# and should match the project's, since MSVC can't link Debug libraries into
# a Release program. The commits built are written to
# <PREFIX>/deck-dependencies.cmake for the project's configure to check.

cmake_minimum_required(VERSION 4.4)

# With -DCLONE=<folder>, clone each library into it at the tested commit.
if(CLONE)
  include("${CMAKE_CURRENT_LIST_DIR}/DeckDependencyCommits.cmake")
  get_filename_component(CLONE "${CLONE}" ABSOLUTE)
  set(_url_capy https://github.com/cppalliance/capy.git)
  set(_url_corosio https://github.com/cppalliance/corosio.git)
  set(_url_glaze https://github.com/stephenberry/glaze.git)
  foreach(lib capy corosio glaze)
    string(TOUPPER ${lib} _var)
    set(_dir "${CLONE}/${lib}")
    if(NOT EXISTS "${_dir}/.git")
      execute_process(
        COMMAND git clone --quiet ${_url_${lib}} "${_dir}"
        RESULT_VARIABLE rc)
      if(rc)
        message(FATAL_ERROR "cloning ${lib} failed")
      endif()
    endif()
    execute_process(
      COMMAND git -C "${_dir}" checkout --quiet ${DECK_${_var}_COMMIT}
      RESULT_VARIABLE rc)
    if(rc)
      message(FATAL_ERROR "${lib}: commit ${DECK_${_var}_COMMIT} not found")
    endif()
    set(${_var} "${_dir}")
  endforeach()
endif()

foreach(v CAPY COROSIO GLAZE PREFIX)
  if(NOT ${v})
    message(FATAL_ERROR "-D${v}=… is required (see the top of this file)")
  endif()
endforeach()
if(NOT DEFINED SANITIZE)
  set(SANITIZE "")
endif()
if(NOT DEFINED HARDEN)
  set(HARDEN none)
endif()
if(NOT BUILD_TYPE)
  set(BUILD_TYPE Debug)
endif()
string(TOUPPER "${BUILD_TYPE}" _config)

get_filename_component(PREFIX "${PREFIX}" ABSOLUTE)
get_filename_component(_here "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)

# The same instrumentation flags as the project's own code.
include("${_here}/DeckInstrumentFlags.cmake")
# Flag style follows the compiler CMAKE_ARGS names, else GCC and Clang's.
set(_style gnu)
foreach(_arg IN LISTS CMAKE_ARGS)
  if(_arg MATCHES "^-DCMAKE_CXX_COMPILER(:[A-Z]+)?=(.+)$")
    deck_flag_style("${CMAKE_MATCH_2}" _style)
  endif()
endforeach()
deck_instrument_flags("${SANITIZE}" "${HARDEN}" OFF ${_style} _flags _link)
# Setting the build type's flags below replaces CMake's defaults, so restore
# them. cl has no -g; its /Zi comes with the sanitizer flags.
if(_config STREQUAL "DEBUG")
  if(_style STREQUAL "msvc")
    set(_type_flags "")
  else()
    set(_type_flags "-g")
  endif()
elseif(_style STREQUAL "msvc")
  set(_type_flags "/O2 /Ob2 /DNDEBUG")
else()
  set(_type_flags "-O3 -DNDEBUG")
endif()

# Gives Corosio the installed Capy under the target name it looks for.
set(_inject "${PREFIX}/build/deck-inject.cmake")
file(WRITE "${_inject}"
  "if(PROJECT_NAME STREQUAL \"boost_corosio\")\n"
  "  find_package(boost_capy CONFIG REQUIRED GLOBAL)\n"
  "  add_library(boost_capy ALIAS Boost::capy)\n"
  "endif()\n")

set(_common
  -G Ninja
  "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}"
  "-DCMAKE_INSTALL_PREFIX=${PREFIX}"
  "-DCMAKE_PREFIX_PATH=${PREFIX}"
  "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=${_inject}"
  # Not CMAKE_CXX_FLAGS, which would replace a toolchain file's
  # CMAKE_CXX_FLAGS_INIT.
  "-DCMAKE_CXX_FLAGS_${_config}=${_type_flags} ${_flags}"
  "-DCMAKE_EXE_LINKER_FLAGS_${_config}=${_link}"
  "-DCMAKE_SHARED_LINKER_FLAGS_${_config}=${_link}"
  -DBUILD_TESTING=OFF
  -DBOOST_CAPY_BUILD_TESTS=OFF
  -DBOOST_CAPY_BUILD_EXAMPLES=OFF
  -DBOOST_CAPY_BUILD_BENCH=OFF
  -DBOOST_COROSIO_BUILD_TESTS=OFF
  -DBOOST_COROSIO_BUILD_EXAMPLES=OFF
  -DBOOST_COROSIO_BUILD_BENCH=OFF
  # Capy adds -fexperimental-library on Apple, which Homebrew's libc++
  # doesn't need and which breaks importing the project's std module.
  -DBOOST_CAPY_HAS_EXPERIMENTAL_LIBRARY=OFF
  # TLS through OpenSSL 3.5 or newer, not WolfSSL. Pass
  # -DOPENSSL_ROOT_DIR=… in CMAKE_ARGS if CMake can't find it.
  -DCMAKE_REQUIRE_FIND_PACKAGE_OpenSSL=ON
  # Overrides an old build folder that had OpenSSL switched off.
  -DCMAKE_DISABLE_FIND_PACKAGE_OpenSSL=OFF
  -DCMAKE_DISABLE_FIND_PACKAGE_WolfSSL=ON
  ${CMAKE_ARGS})

function(_run)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE rc)
  if(rc)
    message(FATAL_ERROR "failed (${rc}): ${ARGN}")
  endif()
endfunction()

foreach(lib capy corosio)
  string(TOUPPER ${lib} _var)
  set(_src "${${_var}}")
  set(_bin "${PREFIX}/build/${lib}")
  message(STATUS "${lib}: ${_src} -> ${PREFIX}")
  _run(${CMAKE_COMMAND} -S "${_src}" -B "${_bin}" ${_common})
  _run(${CMAKE_COMMAND} --build "${_bin}")
  _run(${CMAKE_COMMAND} --install "${_bin}")
  execute_process(COMMAND git -C "${_src}" rev-parse HEAD
    OUTPUT_VARIABLE _commit_${lib} OUTPUT_STRIP_TRAILING_WHITESPACE)
endforeach()

# Glaze: headers only, nothing to build or instrument.
message(STATUS "glaze: ${GLAZE} -> ${PREFIX}")
_run(${CMAKE_COMMAND} -S "${GLAZE}" -B "${PREFIX}/build/glaze" -G Ninja
  "-DCMAKE_INSTALL_PREFIX=${PREFIX}" -Dglaze_DEVELOPER_MODE=OFF -Dglaze_BUILD_EXAMPLES=OFF
  -DBUILD_TESTING=OFF ${CMAKE_ARGS})
_run(${CMAKE_COMMAND} --install "${PREFIX}/build/glaze")

file(WRITE "${PREFIX}/deck-dependencies.cmake"
  "set(DECK_INSTALLED_CAPY_COMMIT \"${_commit_capy}\")\n"
  "set(DECK_INSTALLED_COROSIO_COMMIT \"${_commit_corosio}\")\n"
  "set(DECK_INSTALLED_SANITIZE \"${SANITIZE}\")\n"
  "set(DECK_INSTALLED_HARDEN \"${HARDEN}\")\n"
  "set(DECK_INSTALLED_BUILD_TYPE \"${BUILD_TYPE}\")\n")
message(STATUS "installed into ${PREFIX}")
