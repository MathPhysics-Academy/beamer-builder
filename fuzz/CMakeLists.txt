# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Fuzz targets for the readers of bytes we did not write:
#
#   reader   .tex files and the edits on them
#   results  what TeX and its tools write
#   http     what the download reads, and the archive check
#   text     settings, presets, theme files and other text the app reads
#
# With DECK_FUZZ (the fuzz preset, Clang) each is a libFuzzer program:
#   build/fuzz/bin/fuzz_reader -print_funcs=0 -max_total_time=300 build/fuzz/work-reader fuzz/corpus/reader
# -print_funcs=0 avoids a leak in the sanitizer's symbolizer that would stop
# the leak check. Otherwise each target replays its corpus once, as the
# test fuzz_<name>_corpus.
foreach(name reader results http text)
  if(DECK_FUZZ)
    add_executable(fuzz_${name} ${name}.cpp)
    target_link_options(fuzz_${name} PRIVATE -fsanitize=fuzzer)
    # On Linux, LLVM's packaged libFuzzer is built with libstdc++, which a
    # libc++ build does not link by itself. --no-as-needed keeps it: the
    # linker reads libFuzzer after it, and would have dropped it as unused.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      target_link_options(fuzz_${name} PRIVATE "LINKER:--no-as-needed,-lstdc++,--as-needed")
    endif()
    add_test(NAME fuzz_${name}_corpus
      COMMAND fuzz_${name} -runs=0 ${CMAKE_CURRENT_SOURCE_DIR}/corpus/${name})
  else()
    add_executable(fuzz_${name} ${name}.cpp replay.cpp)
    add_test(NAME fuzz_${name}_corpus
      COMMAND fuzz_${name} ${CMAKE_CURRENT_SOURCE_DIR}/corpus/${name})
  endif()
  target_link_libraries(fuzz_${name} PRIVATE deck_test)
  deck_warnings(fuzz_${name})
  set_tests_properties(fuzz_${name}_corpus PROPERTIES LABELS "unit;fuzz" TIMEOUT 120)
endforeach()
target_link_libraries(fuzz_text PRIVATE deck::session)
