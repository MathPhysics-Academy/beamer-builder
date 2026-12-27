# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# C++23 modules with `import std`. Include before project().
#
# `import std` is still experimental in CMake and is switched on by a UUID
# that changes between CMake releases. If CMake can't find the standard
# library's module description, as with Homebrew LLVM, pass
# -DCMAKE_CXX_STDLIB_MODULES_JSON=<path>/libc++.modules.json.

if(_DECK_CXX_MODULE_STD_INCLUDED)
  return()
endif()
set(_DECK_CXX_MODULE_STD_INCLUDED TRUE)

if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.4.0)
  set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "f35a9ac6-8463-4d38-8eec-5d6008153e7d")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_MODULE_STD ON)
set(CMAKE_CXX_SCAN_FOR_MODULES ON)
