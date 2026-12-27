# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Homebrew's LLVM: its Clang and libc++, the compiler this project is
# built with on macOS (Apple's Clang does not build it). The mac-*
# presets in CMakePresets.json use this file; from a command line, pass
# -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/homebrew-llvm.cmake.
#
# Homebrew is in /opt/homebrew on Apple silicon and in /usr/local on an
# Intel Mac. The file looks where HOMEBREW_PREFIX says, then in both, so
# the same presets serve either Mac. Nothing else differs between them:
# the compiler and its flags are the same.
#
# CMake reads a toolchain file several times while it configures, so
# every value here is set, never appended to.

if(DEFINED ENV{HOMEBREW_PREFIX} AND EXISTS "$ENV{HOMEBREW_PREFIX}/opt/llvm/bin/clang++")
  set(_deck_brew "$ENV{HOMEBREW_PREFIX}")
elseif(EXISTS "/opt/homebrew/opt/llvm/bin/clang++")
  set(_deck_brew "/opt/homebrew")
elseif(EXISTS "/usr/local/opt/llvm/bin/clang++")
  set(_deck_brew "/usr/local")
else()
  message(FATAL_ERROR "Homebrew's LLVM is not in /opt/homebrew or /usr/local: install it with brew install llvm")
endif()
set(_deck_llvm "${_deck_brew}/opt/llvm")

set(CMAKE_C_COMPILER "${_deck_llvm}/bin/clang")
set(CMAKE_CXX_COMPILER "${_deck_llvm}/bin/clang++")

if(NOT CMAKE_OSX_SYSROOT)
  execute_process(COMMAND xcrun --show-sdk-path OUTPUT_VARIABLE _deck_sdk OUTPUT_STRIP_TRAILING_WHITESPACE)
  set(CMAKE_OSX_SYSROOT "${_deck_sdk}" CACHE PATH "The macOS SDK")
endif()

# Homebrew's libc++ in place of Apple's, and its libunwind linked by name
# (libc++ re-exports it, and without -lunwind ld warns that its
# install name does not match where it is).
set(CMAKE_CXX_FLAGS_INIT "-stdlib=libc++ -nostdinc++ -I${_deck_llvm}/include/c++/v1")
set(_deck_link "-L${_deck_llvm}/lib/c++ -L${_deck_llvm}/lib/unwind -lunwind")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_deck_link}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_deck_link}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_deck_link}")

# The programs in the build folder load Homebrew's libc++; an installed
# app carries its own copy.
set(CMAKE_BUILD_RPATH "${_deck_llvm}/lib/c++;${_deck_llvm}/lib/unwind")

# CMake does not find Homebrew's libc++ `std` module by itself.
set(CMAKE_CXX_STDLIB_MODULES_JSON "${_deck_llvm}/lib/c++/libc++.modules.json"
    CACHE FILEPATH "libc++'s description of its std module")

# Homebrew's OpenSSL 3, unless OPENSSL_ROOT_DIR already names one.
if(NOT OPENSSL_ROOT_DIR AND EXISTS "${_deck_brew}/opt/openssl@3")
  set(OPENSSL_ROOT_DIR "${_deck_brew}/opt/openssl@3" CACHE PATH "OpenSSL's prefix")
endif()
