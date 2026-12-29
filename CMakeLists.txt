# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 4.4)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeckCxxModuleStd.cmake)

# The oldest macOS the app supports, whichever Mac builds it. It must be set
# before project(), which reads it. An empty value counts as unset, since
# `set(CACHE)` alone would leave an empty cached value in place.
if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "macOS: the oldest version the app runs on" FORCE)
endif()

project(beamer_builder VERSION 0.1.0 LANGUAGES CXX)

# The source is UTF-8, but MSVC reads it in the Windows code page unless told.
# Otherwise a string such as tr("Building…") compiles to bytes lupdate never
# saw, and its translation is not found. The flag goes on every target,
# including CMake's `import std` module, so the two agree.
if(MSVC)
  string(APPEND CMAKE_CXX_FLAGS " /utf-8")
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeckModule.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeckInstrument.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeckWarnings.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeckDependencies.cmake)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# deck.core: source bytes, the lossless tree, splices. No I/O, no third-party.
add_library(deck_core STATIC)
add_library(deck::core ALIAS deck_core)
target_sources(deck_core
  PUBLIC
  FILE_SET CXX_MODULES
  BASE_DIRS ${PROJECT_SOURCE_DIR}/src
  FILES src/core/deck.core.cppm
        src/core/deck.core-source.cppm
        src/core/deck.core-view.cppm
        src/core/deck.core-history.cppm
        src/core/deck.core-diagnose.cppm)
deck_add_config_partition(deck_core
  TEMPLATE src/core/deck.core-config.cppm.in)

# deck.beamer: reads Beamer .tex into a deck.core tree.
add_library(deck_beamer STATIC)
add_library(deck::beamer ALIAS deck_beamer)
target_sources(deck_beamer
  PUBLIC
  FILE_SET CXX_MODULES
  BASE_DIRS ${PROJECT_SOURCE_DIR}/src
  FILES src/beamer/deck.beamer.cppm
        src/beamer/deck.beamer-tokens.cppm
        src/beamer/deck.beamer-syntax.cppm
        src/beamer/deck.beamer-regions.cppm
        src/beamer/deck.beamer-catalog.cppm
        src/beamer/deck.beamer-views.cppm
        src/beamer/deck.beamer-outline.cppm
        src/beamer/deck.beamer-edits.cppm
        src/beamer/deck.beamer-sections.cppm
        src/beamer/deck.beamer-align.cppm
        src/beamer/deck.beamer-format.cppm
        src/beamer/deck.beamer-results.cppm
        src/beamer/deck.beamer-synctex.cppm
        src/beamer/deck.beamer-starter.cppm
        src/beamer/deck.beamer-theme.cppm
        src/beamer/deck.beamer-furniture.cppm
        src/beamer/deck.beamer-bib.cppm)
target_link_libraries(deck_beamer PUBLIC deck::core)

# deck.engine: files, finding and running TeX, and the copy builds compile
# from. Capy, Corosio and OpenSSL stay inside :loop, :process and :fetch;
# Glaze inside :settings and :presets.
add_library(deck_engine STATIC)
add_library(deck::engine ALIAS deck_engine)
target_sources(deck_engine
  PUBLIC
  FILE_SET CXX_MODULES
  BASE_DIRS ${PROJECT_SOURCE_DIR}/src
  FILES src/engine/deck.engine.cppm
        src/engine/deck.engine-os.cppm
        src/engine/deck.engine-faults.cppm
        src/engine/deck.engine-files.cppm
        src/engine/deck.engine-loop.cppm
        src/engine/deck.engine-process.cppm
        src/engine/deck.engine-tools.cppm
        src/engine/deck.engine-shadow.cppm
        src/engine/deck.engine-build.cppm
        src/engine/deck.engine-folders.cppm
        src/engine/deck.engine-settings.cppm
        src/engine/deck.engine-http.cppm
        src/engine/deck.engine-fetch.cppm
        src/engine/deck.engine-tinytex.cppm
        src/engine/deck.engine-moving.cppm
        src/engine/deck.engine-presets.cppm)
# Coroutines GCC rejects in a module interface live in implementation units.
target_sources(deck_engine
  PRIVATE src/engine/deck.engine-io.cpp
          src/engine/deck.engine-build.cpp)
target_link_libraries(deck_engine
  PUBLIC deck::core
  PRIVATE Boost::corosio
          Boost::corosio_openssl OpenSSL::Crypto
          glaze::glaze)
# Downloads take their trusted roots and proxy setting from the system:
# the certificate store and WinHTTP on Windows, the keychain and
# SystemConfiguration on macOS.
if(WIN32)
  target_link_libraries(deck_engine PRIVATE crypt32 winhttp)
endif()
# GCC 16 defines Corosio's thread_local scheduler pointer a second time in
# deck.engine-io.cpp, a module unit, and the linker refuses the copy in
# Corosio's own library. Both name the one variable, so the first is kept.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(deck_engine INTERFACE "LINKER:-z,muldefs")
endif()
if(APPLE)
  target_link_libraries(deck_engine PRIVATE "-framework Security" "-framework CoreFoundation"
                                            "-framework SystemConfiguration")
endif()

# deck.pdf: PDFium behind a small interface. PDFium_DIR or
# CMAKE_PREFIX_PATH names the unpacked package.
find_package(PDFium REQUIRED)
add_library(deck_pdf STATIC)
add_library(deck::pdf ALIAS deck_pdf)
target_sources(deck_pdf
  PUBLIC
  FILE_SET CXX_MODULES
  BASE_DIRS ${PROJECT_SOURCE_DIR}/src
  FILES src/pdf/deck.pdf.cppm)
target_link_libraries(deck_pdf PUBLIC deck_core PRIVATE pdfium)
# On Windows the DLL must sit beside the programs that use it.
if(WIN32)
  add_custom_target(deck_pdfium_dll ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:pdfium>
            ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
  add_dependencies(deck_pdf deck_pdfium_dll)
endif()

# deck.compile: building a deck and reading the results back onto it.
add_library(deck_compile STATIC)
add_library(deck::compile ALIAS deck_compile)
target_sources(deck_compile
  PUBLIC
  FILE_SET CXX_MODULES
  BASE_DIRS ${PROJECT_SOURCE_DIR}/src
  FILES src/compile/deck.compile.cppm)
target_link_libraries(deck_compile PUBLIC deck::beamer deck::engine)

# deck.session: the engine thread. It reads, saves and builds one deck off
# the window's thread and hands out immutable snapshots.
add_library(deck_session STATIC)
add_library(deck::session ALIAS deck_session)
target_sources(deck_session
  PUBLIC
  FILE_SET CXX_MODULES
  BASE_DIRS ${PROJECT_SOURCE_DIR}/src
  FILES src/session/deck.session.cppm)
target_link_libraries(deck_session PUBLIC deck::compile)

# beambu: the reader on the command line.
add_executable(beambu tools/beambu/main.cpp)
target_link_libraries(beambu PRIVATE deck::beamer deck::engine deck::compile deck::pdf deck::session)
target_compile_definitions(beambu PRIVATE
  DECK_SOURCE_TEMPLATES="${PROJECT_SOURCE_DIR}/resources/templates")

deck_warnings(deck_core deck_beamer deck_engine deck_pdf deck_compile deck_session beambu)

# The manual pages, with the project's version in their headers.
foreach(_page beambu.1 beamer-builder.1)
  configure_file(docs/man/${_page}.in ${PROJECT_BINARY_DIR}/man/${_page} @ONLY)
endforeach()

# The window, built when Qt 6 is found. It needs Widgets only.
find_package(Qt6 6.8 COMPONENTS Widgets)
# Qt's functions that take or return standard types link only when Qt was
# built with the same C++ library. Our Qt uses libc++, so a GCC build with
# libstdc++ leaves the window out.
if(Qt6_FOUND)
  include(CheckCXXSourceCompiles)
  set(CMAKE_REQUIRED_LIBRARIES Qt6::Core)
  check_cxx_source_compiles(
    "#include <QString>
     int main() { return static_cast<int>(QString{}.toStdString().size()); }"
    DECK_QT_SAME_CXX_LIBRARY)
  unset(CMAKE_REQUIRED_LIBRARIES)
endif()
if(Qt6_FOUND AND NOT DECK_QT_SAME_CXX_LIBRARY)
  message(STATUS "Qt 6 was built with another C++ library: the window is not built")
elseif(Qt6_FOUND)
  add_library(deck_app STATIC src/app/window.cpp src/app/tex-jobs.cpp src/app/settings-dialog.cpp src/app/theme-previews.cpp
    src/app/new-deck.cpp src/app/look-import.cpp src/app/format-part.cpp src/app/export-part.cpp src/app/notice-bars.cpp
    src/app/present-part.cpp src/app/present.cpp src/app/problems-part.cpp src/app/recent-part.cpp
    src/app/source-pane.cpp src/app/find-bar.cpp src/app/fonts.cpp src/app/check.cpp src/app/frames-list.cpp
    src/app/slide-editing.cpp src/app/slide-geometry.cpp src/app/slide-in-place.cpp
    src/app/command-tool.cpp)
  target_include_directories(deck_app PUBLIC ${PROJECT_SOURCE_DIR}/src/app)
  target_link_libraries(deck_app
    PUBLIC Qt6::Widgets
    PRIVATE deck::session deck::pdf)
  # macOS downloads some fonts only on request; CoreText fetches the ones a
  # deck names.
  if(APPLE)
    target_link_libraries(deck_app PRIVATE "-framework CoreText" "-framework ApplicationServices")
    set_source_files_properties(src/app/fonts.cpp PROPERTIES COMPILE_OPTIONS "-fblocks")
  endif()
  # Where a program run from its build folder finds the licenses and
  # templates. An installed one reads the copies installed beside it.
  target_compile_definitions(deck_app PRIVATE
    DECK_SOURCE_LICENSES="${PROJECT_SOURCE_DIR}/licenses"
    DECK_SOURCE_TEMPLATES="${PROJECT_SOURCE_DIR}/resources/templates")
  # WIN32 keeps Windows from opening an empty console beside the window.
  add_executable(beamer-builder WIN32 MACOSX_BUNDLE src/app/main.cpp)
  # The Finder and Dock show the bundle's name. Folders and settings keep
  # the name beamer-builder.
  if(APPLE)
    set_target_properties(beamer-builder PROPERTIES OUTPUT_NAME "Beamer Builder")
  endif()
  set(DECK_APP_BUNDLE "Beamer Builder.app")
  target_link_libraries(beamer-builder PRIVATE deck_app)
  target_compile_definitions(beamer-builder PRIVATE DECK_VERSION="${PROJECT_VERSION}")
  if(APPLE)
    # macOS draws its open and save panels only in languages the bundle
    # lists, and in the app's chosen language only if told before AppKit
    # starts, which mac_language.m does.
    enable_language(OBJC)
    target_sources(beamer-builder PRIVATE src/app/mac_language.m)
    target_link_libraries(beamer-builder PRIVATE "-framework Foundation")
    # List the app's languages and Qt's, so the panels match Qt's words.
    # Apple names Chinese by its script.
    file(GLOB _deck_bundle_ts CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/translations/beamer-builder_*.ts"
         "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}/qtbase_*.qm")
    set(_deck_bundle_langs)
    foreach(_ts IN LISTS _deck_bundle_ts)
      get_filename_component(_name ${_ts} NAME_WE)
      string(REGEX REPLACE "^(beamer-builder|qtbase)_" "" _lang ${_name})
      string(REPLACE "_" "-" _lang ${_lang})
      string(REPLACE "zh-CN" "zh-Hans" _lang ${_lang})
      string(REPLACE "zh-TW" "zh-Hant" _lang ${_lang})
      list(APPEND _deck_bundle_langs ${_lang})
    endforeach()
    list(REMOVE_DUPLICATES _deck_bundle_langs)
    list(SORT _deck_bundle_langs)
    set(DECK_BUNDLE_LOCALIZATIONS "")
    foreach(_lang IN LISTS _deck_bundle_langs)
      string(APPEND DECK_BUNDLE_LOCALIZATIONS "\t\t<string>${_lang}</string>\n")
    endforeach()
    string(STRIP "${DECK_BUNDLE_LOCALIZATIONS}" DECK_BUNDLE_LOCALIZATIONS)
    set_target_properties(beamer-builder PROPERTIES
      MACOSX_BUNDLE_INFO_PLIST ${PROJECT_SOURCE_DIR}/cmake/Info.plist.in)
  endif()
  set_target_properties(beamer-builder PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Beamer Builder"
    MACOSX_BUNDLE_GUI_IDENTIFIER app.beamer-builder
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})

  # The app's icon, made by cmake/make-icons.cmake. The PNGs are built in
  # for the window icon, which Linux's taskbar and the About box show.
  if(APPLE)
    set(_deck_icns ${PROJECT_SOURCE_DIR}/resources/icons/beamer-builder.icns)
    target_sources(beamer-builder PRIVATE ${_deck_icns})
    set_source_files_properties(${_deck_icns} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(beamer-builder PROPERTIES MACOSX_BUNDLE_ICON_FILE beamer-builder.icns)
  elseif(WIN32)
    target_sources(beamer-builder PRIVATE ${PROJECT_SOURCE_DIR}/resources/icons/beamer-builder.rc)
  endif()
  set(_deck_icon_pngs)
  foreach(_size 16 32 48 64 128 256 512)
    list(APPEND _deck_icon_pngs ${PROJECT_SOURCE_DIR}/resources/icons/png/${_size}.png)
  endforeach()
  qt_add_resources(deck_app deck_icon
    PREFIX "/icons"
    BASE ${PROJECT_SOURCE_DIR}/resources/icons/png
    FILES ${_deck_icon_pngs})
  deck_warnings(deck_app beamer-builder)

  # Theme previews are made once with TeX by
  # `theme-shots resources/theme-previews` and kept in the source, so the
  # theme grid shows them at once.
  find_package(Qt6 COMPONENTS Gui REQUIRED)
  add_executable(theme-shots tools/theme-shots/main.cpp)
  target_link_libraries(theme-shots PRIVATE Qt6::Gui deck::session deck::pdf)
  target_compile_definitions(theme-shots PRIVATE
    DECK_SOURCE_TEMPLATES="${PROJECT_SOURCE_DIR}/resources/templates")
  deck_warnings(theme-shots)
  file(GLOB _deck_theme_previews CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/resources/theme-previews/*.png")
  if(_deck_theme_previews)
    qt_add_resources(deck_app deck_theme_previews
      PREFIX "/theme-previews"
      BASE "${PROJECT_SOURCE_DIR}/resources/theme-previews"
      FILES ${_deck_theme_previews})
  endif()

  # Translations, when this Qt has its Linguist tools; without them the app
  # is English only. lupdate reads `.cppm` only when told to. The `.ts`
  # files are kept without line numbers, so unrelated edits don't touch
  # them.
  find_package(Qt6 QUIET COMPONENTS LinguistTools)
  if(Qt6LinguistTools_FOUND)
    file(GLOB_RECURSE _deck_translated_sources CONFIGURE_DEPENDS
      "${PROJECT_SOURCE_DIR}/src/*.cppm" "${PROJECT_SOURCE_DIR}/src/*.cpp" "${PROJECT_SOURCE_DIR}/src/*.hpp")
    set(_deck_lupdate_options -extensions cpp,cppm,hpp -locations none -no-obsolete)
    # Adding a `translations/beamer-builder_<locale>.ts` file adds a
    # language. English, the source language, has only its plurals.
    file(GLOB _deck_language_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/translations/beamer-builder_*.ts")
    list(FILTER _deck_language_files EXCLUDE REGEX "_en\\.ts$")
    qt_add_translations(deck_app
      TS_FILES ${_deck_language_files}
      PLURALS_TS_FILE ${PROJECT_SOURCE_DIR}/translations/beamer-builder_en.ts
      TS_FILES_OUTPUT_VARIABLE _deck_ts_files
      SOURCES ${_deck_translated_sources}
      LUPDATE_OPTIONS ${_deck_lupdate_options}
      RESOURCE_PREFIX /i18n)

    # The translators' starter file, kept in the source so translators need
    # nothing built. It is made afresh because merging puts new words at
    # the end of their context, and the `translations` test compares it
    # with a fresh scan.
  add_custom_target(update_translation_template
      COMMAND ${CMAKE_COMMAND} -E rm -f ${PROJECT_SOURCE_DIR}/translations/beamer-builder.ts
      COMMAND Qt6::lupdate -silent ${_deck_lupdate_options} ${_deck_translated_sources}
              -ts ${PROJECT_SOURCE_DIR}/translations/beamer-builder.ts
      COMMENT "The translators' starter file, translations/beamer-builder.ts"
      VERBATIM)
    # qt_add_translations defers creating `update_translations`, so this
    # waits until the end of the directory scope.
    cmake_language(DEFER DIRECTORY ${PROJECT_SOURCE_DIR}
      CALL add_dependencies update_translations update_translation_template)

    # The test language, `pseudo`, marks every word and makes it a third
    # longer. The window tests use it to find untranslated words and
    # truncated labels.
    add_executable(pseudo-ts tools/pseudo-ts/main.cpp)
    target_link_libraries(pseudo-ts PRIVATE Qt6::Core)
    deck_warnings(pseudo-ts)
    set(_deck_i18n_sources ${_deck_translated_sources})
    set(_deck_pseudo_dir ${CMAKE_CURRENT_BINARY_DIR}/pseudo)
    # Counts how far each language is translated and reviewed, and checks
    # the libraries' `{}` placeholders, which lcheck does not know.
    add_executable(translation-check tools/translation-check/main.cpp)
    target_link_libraries(translation-check PRIVATE Qt6::Core)
    deck_warnings(translation-check)
    # One lupdate pass also gives the library message forms the window
    # matches messages against, and the word list each language is counted
    # against.
    add_custom_command(
      OUTPUT ${_deck_pseudo_dir}/beamer-builder_pseudo.qm ${_deck_pseudo_dir}/messages.txt
             ${_deck_pseudo_dir}/languages.txt
      COMMAND ${CMAKE_COMMAND} -E make_directory ${_deck_pseudo_dir}
      COMMAND Qt6::lupdate -silent -extensions cpp,cppm,hpp -locations none ${_deck_i18n_sources}
              -ts ${_deck_pseudo_dir}/source.ts
      COMMAND pseudo-ts ${_deck_pseudo_dir}/source.ts ${_deck_pseudo_dir}/beamer-builder_pseudo.ts
      COMMAND pseudo-ts --forms Messages ${_deck_pseudo_dir}/source.ts ${_deck_pseudo_dir}/messages.txt
      COMMAND Qt6::lrelease -silent ${_deck_pseudo_dir}/beamer-builder_pseudo.ts
              -qm ${_deck_pseudo_dir}/beamer-builder_pseudo.qm
      COMMAND translation-check --counts ${_deck_pseudo_dir}/source.ts ${_deck_pseudo_dir}/languages.txt
              ${_deck_ts_files}
      DEPENDS ${_deck_i18n_sources} ${_deck_ts_files} pseudo-ts translation-check
      COMMENT "The test language, the libraries' message forms, and how far each language is translated"
      VERBATIM)
    set_source_files_properties(${_deck_pseudo_dir}/beamer-builder_pseudo.qm ${_deck_pseudo_dir}/messages.txt
      ${_deck_pseudo_dir}/languages.txt
      PROPERTIES GENERATED TRUE)
    qt_add_resources(deck_app deck_pseudo_language
      PREFIX "/i18n"
      BASE ${_deck_pseudo_dir}
      FILES ${_deck_pseudo_dir}/beamer-builder_pseudo.qm ${_deck_pseudo_dir}/messages.txt
            ${_deck_pseudo_dir}/languages.txt)

    # Qt's own words, such as standard buttons, in every language Qt has.
    # The test language version is made from Qt's German file, whose
    # source strings are Qt's English.
    set(_deck_qt_translations "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}")
    file(GLOB _deck_qt_qm CONFIGURE_DEPENDS "${_deck_qt_translations}/qtbase_*.qm")
    if(EXISTS "${_deck_qt_translations}/qtbase_de.qm")
      add_custom_command(
        OUTPUT ${_deck_pseudo_dir}/qtbase_pseudo.qm
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_deck_pseudo_dir}
        COMMAND Qt6::lconvert -i ${_deck_qt_translations}/qtbase_de.qm -o ${_deck_pseudo_dir}/qtbase_source.ts
        COMMAND pseudo-ts ${_deck_pseudo_dir}/qtbase_source.ts ${_deck_pseudo_dir}/qtbase_pseudo.ts
        COMMAND Qt6::lrelease -silent ${_deck_pseudo_dir}/qtbase_pseudo.ts -qm ${_deck_pseudo_dir}/qtbase_pseudo.qm
        DEPENDS ${_deck_qt_translations}/qtbase_de.qm pseudo-ts
        COMMENT "Qt's words in the test language"
        VERBATIM)
      set_source_files_properties(${_deck_pseudo_dir}/qtbase_pseudo.qm PROPERTIES GENERATED TRUE)
      qt_add_resources(deck_app deck_qt_pseudo_language
        PREFIX "/i18n"
        BASE ${_deck_pseudo_dir}
        FILES ${_deck_pseudo_dir}/qtbase_pseudo.qm)
    endif()
    if(_deck_qt_qm)
      qt_add_resources(deck_app deck_qt_languages
        PREFIX "/i18n"
        BASE ${_deck_qt_translations}
        FILES ${_deck_qt_qm})
    else()
      message(STATUS "Qt's translations not found: Qt's own words stay English")
    endif()
  else()
    message(STATUS "Qt's LinguistTools not found: the app is built in English only")
  endif()

  # `cmake --install` copies Qt, its plugins, PDFium and the C++ runtime
  # beside the program with Qt's deploy tool.
  include(GNUInstallDirs)
  # On Windows, non-system DLLs such as PDFium's and OpenSSL's are copied
  # from where the build found them. OpenSSL must be 3.5 or newer for the
  # download's key exchange.
  set(_deck_runtime_set)
  if(WIN32)
    set(_deck_runtime_set RUNTIME_DEPENDENCY_SET deck_runtime)
  endif()
  # beambu ships beside the app's program, inside the bundle on macOS, so
  # it finds the templates the same way.
  if(APPLE)
    install(TARGETS beamer-builder BUNDLE DESTINATION .)
    install(TARGETS beambu RUNTIME DESTINATION "${DECK_APP_BUNDLE}/Contents/MacOS")
  else()
    install(TARGETS beamer-builder beambu ${_deck_runtime_set}
      RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  endif()
  if(WIN32)
    cmake_path(GET OPENSSL_INCLUDE_DIR PARENT_PATH _deck_openssl_root)
    install(RUNTIME_DEPENDENCY_SET deck_runtime
      DESTINATION ${CMAKE_INSTALL_BINDIR}
      PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
      POST_EXCLUDE_REGEXES "[Ww][Ii][Nn][Dd][Oo][Ww][Ss][/\\\\][Ss]ystem32"
      DIRECTORIES $<TARGET_FILE_DIR:pdfium> "${_deck_openssl_root}/bin" "${QT6_INSTALL_PREFIX}/bin")
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
    include(InstallRequiredSystemLibraries)
  endif()
  # The deploy tool finds PDFium through this rpath, copies it in, and
  # leaves only the bundle's own rpath.
  if(APPLE)
    set_property(TARGET beamer-builder beambu APPEND PROPERTY INSTALL_RPATH "$<TARGET_FILE_DIR:pdfium>")
  endif()
  # The third-party license texts go with every copy of the app.
  if(APPLE)
    install(DIRECTORY licenses/ DESTINATION "${DECK_APP_BUNDLE}/Contents/Resources/licenses")
    install(FILES LICENSE DESTINATION "${DECK_APP_BUNDLE}/Contents/Resources/licenses")
    install(DIRECTORY resources/templates/ DESTINATION "${DECK_APP_BUNDLE}/Contents/Resources/templates")
  else()
    install(DIRECTORY licenses/ DESTINATION ${CMAKE_INSTALL_DATADIR}/beamer-builder/licenses)
    install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/beamer-builder/licenses)
    install(DIRECTORY resources/templates/ DESTINATION ${CMAKE_INSTALL_DATADIR}/beamer-builder/templates)
  endif()
  if(APPLE)
    # The deploy tool picks only Cocoa, so the offscreen plugin is added to
    # let the installed app be checked without a window. beambu is handed
    # to the tool too, so it loads the bundle's libraries, not the build
    # machine's.
    set(_deck_offscreen "${DECK_APP_BUNDLE}/Contents/PlugIns/platforms")
    install(FILES $<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin> DESTINATION ${_deck_offscreen})
    qt_generate_deploy_script(
      TARGET beamer-builder
      OUTPUT_SCRIPT deck_deploy_script
      CONTENT "qt_deploy_runtime_dependencies(EXECUTABLE \"${DECK_APP_BUNDLE}\"
        ADDITIONAL_EXECUTABLES \"${DECK_APP_BUNDLE}/Contents/MacOS/beambu\"
        ADDITIONAL_LIBRARIES \"${_deck_offscreen}/$<TARGET_FILE_NAME:Qt6::QOffscreenIntegrationPlugin>\")")
  else()
    if(NOT WIN32)
      # Linux keeps everything under one prefix. PDFium goes in lib, where
      # the rpath finds it, and the deploy tool copies in Qt and other
      # libraries in its folder, such as ICU.
      set_property(TARGET beamer-builder beambu APPEND PROPERTY INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
      install(FILES $<TARGET_FILE:pdfium> DESTINATION ${CMAKE_INSTALL_LIBDIR})
      # The deploy tool copies only what is in Qt's folder. A GCC newer than
      # the system's has its own C++ runtime, which the system's cannot
      # stand in for, so it goes in too.
      if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        foreach(_deck_runtime libstdc++.so.6 libgcc_s.so.1 libatomic.so.1)
          execute_process(COMMAND ${CMAKE_CXX_COMPILER} -print-file-name=${_deck_runtime}
            OUTPUT_VARIABLE _deck_runtime_path OUTPUT_STRIP_TRAILING_WHITESPACE)
          if(IS_ABSOLUTE "${_deck_runtime_path}")
            file(REAL_PATH "${_deck_runtime_path}" _deck_runtime_path)
            if(NOT _deck_runtime_path MATCHES "^/(usr/)?lib(64)?/")
              install(FILES "${_deck_runtime_path}" DESTINATION ${CMAKE_INSTALL_LIBDIR} RENAME ${_deck_runtime})
              # PDFium asks for libatomic and has no rpath of its own, so the
              # programs ask first, and theirs finds this copy.
              if(_deck_runtime STREQUAL "libatomic.so.1")
                foreach(_deck_program beamer-builder beambu)
                  target_link_options(${_deck_program} PRIVATE "LINKER:--no-as-needed,-latomic,--as-needed")
                endforeach()
              endif()
            endif()
          endif()
        endforeach()
      endif()
      # The deploy tool is sure to pick only xcb, so the offscreen plugin is
      # added, to let the installed app be checked without a display.
      if(TARGET Qt6::QOffscreenIntegrationPlugin)
        install(FILES $<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin> DESTINATION plugins/platforms)
      endif()
    endif()
    qt_generate_deploy_app_script(
      TARGET beamer-builder
      OUTPUT_SCRIPT deck_deploy_script
      NO_UNSUPPORTED_PLATFORM_ERROR)
  endif()
  install(SCRIPT ${deck_deploy_script})
  if(APPLE)
    # Signed with the hardened runtime once everything is in, ad hoc unless
    # a release gives an identity.
    set(DECK_CODESIGN_IDENTITY "-" CACHE STRING
      "macOS: the identity the installed app is signed with (Developer ID Application: …); - for ad hoc")
    install(CODE "
      set(DECK_CHECK_APP \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${DECK_APP_BUNDLE}\")
      set(DECK_CHECK_MINIMUM \"${CMAKE_OSX_DEPLOYMENT_TARGET}\")
      include(\"${PROJECT_SOURCE_DIR}/cmake/check-mac-minimum.cmake\")
      set(DECK_SIGN_APP \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${DECK_APP_BUNDLE}\")
      set(DECK_SIGN_IDENTITY \"${DECK_CODESIGN_IDENTITY}\")
      include(\"${PROJECT_SOURCE_DIR}/cmake/sign-mac.cmake\")")
  endif()

  # `cpack` packages the installed app in each platform's usual form.
  set(CPACK_PACKAGE_NAME "beamer-builder")
  set(CPACK_PACKAGE_VENDOR "Math/Physics Academy")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "An editor for LaTeX Beamer decks")
  set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
  set(CPACK_PACKAGE_INSTALL_DIRECTORY "Beamer Builder")
  set(CPACK_PACKAGE_DIRECTORY ${PROJECT_BINARY_DIR}/packages)
  if(APPLE)
    set(CPACK_GENERATOR DragNDrop)
    set(CPACK_DMG_VOLUME_NAME "Beamer Builder")
    set(CPACK_DMG_FORMAT UDZO)
    set(CPACK_PACKAGE_ICON ${PROJECT_SOURCE_DIR}/resources/icons/beamer-builder.icns)
    # Named for the target architecture, which may differ from this Mac's.
    set(_deck_mac_arch "${CMAKE_SYSTEM_PROCESSOR}")
    if(CMAKE_OSX_ARCHITECTURES)
      string(REPLACE ";" "-" _deck_mac_arch "${CMAKE_OSX_ARCHITECTURES}")
    endif()
    set(CPACK_SYSTEM_NAME "macOS-${_deck_mac_arch}")
  elseif(WIN32)
    # An unsigned NSIS installer that removes any earlier copy first.
    set(CPACK_GENERATOR NSIS)
    set(CPACK_SYSTEM_NAME "Windows-x64")
    set(CPACK_NSIS_PACKAGE_NAME "Beamer Builder")
    set(CPACK_NSIS_DISPLAY_NAME "Beamer Builder")
    set(CPACK_PACKAGE_EXECUTABLES "beamer-builder" "Beamer Builder")
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY ${CMAKE_INSTALL_BINDIR})
    set(CPACK_NSIS_INSTALLED_ICON_NAME "${CMAKE_INSTALL_BINDIR}\\\\beamer-builder.exe")
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN "beamer-builder.exe")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_IGNORE_LICENSE_PAGE ON)
    set(CPACK_NSIS_MUI_ICON ${PROJECT_SOURCE_DIR}/resources/icons/beamer-builder.ico)
    set(CPACK_NSIS_MUI_UNIICON ${PROJECT_SOURCE_DIR}/resources/icons/beamer-builder.ico)
    # Offers to put bin on the PATH for beambu. packaging/windows rewords
    # the page to name beambu.
    set(CPACK_NSIS_MODIFY_PATH ON)
    # The same page offers a desktop icon, which CPack makes only for the
    # programs named here.
    set(CPACK_CREATE_DESKTOP_LINKS beamer-builder)
    set(CPACK_MODULE_PATH ${PROJECT_SOURCE_DIR}/packaging/windows)
  else()
    # A .deb and an .rpm, everything under /opt/beamer-builder including
    # Qt. The postinst script links it onto the path and into the menu.
    # Built on Debian 13, so it needs glibc 2.41 or newer.
    install(FILES packaging/linux/beamer-builder.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES ${PROJECT_BINARY_DIR}/man/beamer-builder.1 ${PROJECT_BINARY_DIR}/man/beambu.1
      DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
    # Icon themes don't look in /opt, so the menu entry names the largest
    # icon by its path.
    foreach(_size 16 32 48 64 128 256 512)
      install(FILES resources/icons/png/${_size}.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${_size}x${_size}/apps
        RENAME beamer-builder.png)
    endforeach()
    install(FILES resources/icons/beamer-builder.svg
      DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    set(CPACK_GENERATOR DEB RPM)
    set(CPACK_PACKAGING_INSTALL_PREFIX /opt/beamer-builder)
    set(CPACK_SYSTEM_NAME "Linux-${CMAKE_SYSTEM_PROCESSOR}")
    set(CPACK_PACKAGE_CONTACT "Math/Physics Academy <https://github.com/MathPhysics-Academy/beamer-builder>")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_SECTION tex)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS
      ${CPACK_PACKAGING_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR})
    set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA
      ${PROJECT_SOURCE_DIR}/packaging/linux/postinst ${PROJECT_SOURCE_DIR}/packaging/linux/prerm)
    set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
    set(CPACK_RPM_PACKAGE_LICENSE "Apache-2.0")
    set(CPACK_RPM_PACKAGE_GROUP "Applications/Publishing")
    set(CPACK_RPM_POST_INSTALL_SCRIPT_FILE ${PROJECT_SOURCE_DIR}/packaging/linux/postinst)
    set(CPACK_RPM_PRE_UNINSTALL_SCRIPT_FILE ${PROJECT_SOURCE_DIR}/packaging/linux/prerm)
    # The bundled libraries in lib satisfy what the program and Qt need.
    set(CPACK_RPM_PACKAGE_AUTOREQPROV ON)
  endif()
  include(CPack)
else()
  message(STATUS "Qt 6 not found: the window is not built")
endif()

option(DECK_BUILD_TESTS "Build tests" ON)
if(DECK_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
  add_subdirectory(fuzz)
endif()
