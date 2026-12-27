# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# deck_instrument_flags(<sanitize> <harden> <coverage> <style>
#                       <compile var> <link var>)
#
# Compiler and linker flags for sanitizers, standard library hardening and
# coverage. The project and build-dependencies.cmake share this, so Capy and
# Corosio are built to match. <style> is `msvc` for cl and `gnu` for Clang
# and GCC.

# deck_flag_style(<compiler> <var>): `msvc` when <compiler> is cl, else
# `gnu`.
function(deck_flag_style compiler out)
  get_filename_component(name "${compiler}" NAME_WE)
  string(TOLOWER "${name}" name)
  if(name STREQUAL "cl")
    set(${out} msvc PARENT_SCOPE)
  else()
    set(${out} gnu PARENT_SCOPE)
  endif()
endfunction()

function(deck_instrument_flags sanitize harden coverage style out_compile out_link)
  set(compile "")
  set(link "")
  if(NOT style MATCHES "^(msvc|gnu)$")
    message(FATAL_ERROR "deck_instrument_flags: style is msvc or gnu, not '${style}'")
  endif()
  if(sanitize AND style STREQUAL "msvc")
    if(NOT "${sanitize}" STREQUAL "address")
      message(FATAL_ERROR "MSVC has the address sanitizer only: '${sanitize}' cannot be used")
    endif()
    # Without /Zi the sanitizer's reports name no lines. The linker needs
    # no flag.
    string(APPEND compile " /fsanitize=address /Zi")
  elseif(sanitize)
    if("thread" IN_LIST sanitize AND
       ("address" IN_LIST sanitize OR "leak" IN_LIST sanitize))
      message(FATAL_ERROR "thread cannot be combined with address or leak")
    endif()
    list(JOIN sanitize "," san)
    string(APPEND compile
      " -fsanitize=${san} -fno-omit-frame-pointer -fno-sanitize-recover=all")
    string(APPEND link " -fsanitize=${san}")
  endif()
  # The mode is libc++'s; libstdc++ and MSVC's library have a single level,
  # on for any mode but none. Each library ignores the others' macros, so
  # all three go in. None changes the ABI.
  if(harden AND NOT harden STREQUAL "none")
    string(TOUPPER "${harden}" mode)
    string(APPEND compile
      " -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_${mode}"
      " -D_GLIBCXX_ASSERTIONS"
      " -D_MSVC_STL_HARDENING=1")
  endif()
  if(coverage)
    if(style STREQUAL "msvc")
      message(FATAL_ERROR "coverage is Clang's: it cannot be used with MSVC")
    endif()
    string(APPEND compile " -fprofile-instr-generate -fcoverage-mapping")
    string(APPEND link " -fprofile-instr-generate")
  endif()
  set(${out_compile} "${compile}" PARENT_SCOPE)
  set(${out_link} "${link}" PARENT_SCOPE)
endfunction()
