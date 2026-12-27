# Copyright 2026 Math/Physics Academy
# SPDX-License-Identifier: Apache-2.0

# Downloads Qt's own build of Qt 6.12.1 for this platform and unpacks it
# into a prefix, checking each archive against a pinned SHA-256. The app
# uses no QML, but lupdate and lrelease fail to start without QtQml, so
# qtdeclarative comes too.
#
#   cmake -DPREFIX=<dir> [-DPLATFORM=windows|linux|linux-arm64|mac] -P cmake/install-qt.cmake
#
# Pass the prefix to the project in CMAKE_PREFIX_PATH. Qt's builds use each
# platform's own C++ library, so the project must be built with the same
# one: MSVC's on Windows, libstdc++ on Linux, libc++ on macOS.

cmake_minimum_required(VERSION 4.4)

if(NOT PREFIX)
  message(FATAL_ERROR "-DPREFIX=… is required (see the top of this file)")
endif()
get_filename_component(PREFIX "${PREFIX}" ABSOLUTE)

if(NOT PLATFORM)
  if(CMAKE_HOST_WIN32)
    set(PLATFORM windows)
  elseif(CMAKE_HOST_APPLE)
    set(PLATFORM mac)
  elseif(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(PLATFORM linux-arm64)
  else()
    set(PLATFORM linux)
  endif()
endif()

# An archive's name is <_version><module>-<_end>.7z, in the folder _where.
set(_qt download.qt.io/online/qtsdkrepository)
if(PLATFORM STREQUAL "windows")
  set(_where "${_qt}/windows_x86/desktop/qt6_6121/qt6_6121_msvc2022_64/qt.qt6.6121.win64_msvc2022_64")
  set(_version 6.12.1-0-202611180427)
  set(_end Windows-Windows_11_24H2-MSVC2022-Windows-Windows_11_24H2-X86_64)
  set(_sha256_qtbase 7e96dac9569f350c4e328be9f4a53ed18175ebfeec3e997cdd16832582ceb71e)
  set(_sha256_qtsvg a45551f4e5876ad1b2cd8d969967f78f5040f3c31cf9991892a3da130b8ee739)
  set(_sha256_qttools 38870d9905d612d6801d2b2e0d2a1e48dc84a641f0674ee7106df3a80f820215)
  set(_sha256_qttranslations 716a4c98a0a9db9f1ef043be44eac7a711e165f19e7b882625ba311617298a3e)
  set(_sha256_qtdeclarative 00e0c3b59893fdb19379a50d695a795ba0264c5038c99b6f291f5b42752ebbe1)
elseif(PLATFORM STREQUAL "linux")
  set(_where "${_qt}/linux_x64/desktop/qt6_6121/qt6_6121/qt.qt6.6121.linux_gcc_64")
  set(_version 6.12.1-0-202611180427)
  set(_end Linux-RHEL_9_6-GCC-Linux-RHEL_9_6-X86_64)
  set(_sha256_qtbase 4d788ab11c38af56f0d6fead23cf6e133e5fb9c8c31ffe41bfc1df2a21c1dc39)
  set(_sha256_qtsvg 7f1be015cf4adb403e671410931605da3ec4d446cd18407fdac16199dab2e75e)
  set(_sha256_qttools a1933d2e769cb6492fb175f12bbf4541b7adcd205366108e1d1c37614c58bd98)
  set(_sha256_qttranslations 08a80343d60079d763e92d12a8be58240a35677ccdcfc1beabe41164fef69546)
  set(_sha256_qtdeclarative f1099a9debf5c610ea4d59504dda85b62536febc62e68f47e47cb65c870f08d5)
  # Qt Core needs ICU 73, which comes in its own archive and goes in Qt's
  # lib folder. Distributions ship other versions; Debian's is 76.
  set(_icu_name 6.12.1-0-202611180427icu-linux-Rhel8.6-x86_64.7z)
  set(_icu_sha256 5e2f2e0016e4c3264a2eb38073e65f4a39b7aea8d48424e205551b3ac44c5937)
elseif(PLATFORM STREQUAL "linux-arm64")
  set(_where "${_qt}/linux_arm64/desktop/qt6_6121/qt6_6121/qt.qt6.6121.linux_gcc_arm64")
  set(_version 6.12.1-0-202611180427)
  set(_end Linux-Ubuntu_24_04-GCC-Linux-Ubuntu_24_04-AARCH64)
  set(_sha256_qtbase 3d8b0545a35d1fc7f247efabbdc596163b8b78c2414a618eba00e3d92d49434b)
  set(_sha256_qtsvg 1f833f8f27dcea5257fb172839c78890bdb34c84d1a002bb26c738bddab27a39)
  set(_sha256_qttools c3edea527de797e29500974338f642b0ab8175932aa6dacc457320cbb8cae5ba)
  set(_sha256_qttranslations ee4c33727787ea42797aa3b52769f5e4d75d59fe95b76086c079742e1ecd585b)
  set(_sha256_qtdeclarative fd9f4351c6d8968ec1d9e6a9502f3b381f4f59170c8875660a22456f1bb0326d)
  set(_icu_name 6.12.1-0-202611180427icu-linux-Debian11.6-arm64.7z)
  set(_icu_sha256 8a40af7bcdb6965c1de0a37b3d5ed6dad95760307ace80b192edb996e46d8799)
elseif(PLATFORM STREQUAL "mac")
  set(_where "${_qt}/mac_x64/desktop/qt6_6121/qt6_6121/qt.qt6.6121.clang_64")
  set(_version 6.12.1-0-202611180803)
  set(_end MacOS-MacOS_26-Clang-MacOS-MacOS_26-X86_64-ARM64)
  set(_sha256_qtbase e62976c77ce878b1aa04eac204a5e77eafe08cba7aae7fbf545f00b7df12978c)
  set(_sha256_qtsvg ea786535052c13deea2a54124572df363a5c29d4de0908995f13ce2130df3860)
  set(_sha256_qttools 779177796274ab02f296dfed1b79bb1cb78ef6e678ba156c04b6bf48673f4bec)
  set(_sha256_qttranslations 9a7ad0eafc1d81580d1bf13cbc722560a850f3fb266bee04dcafb4dea9219bd9)
  set(_sha256_qtdeclarative 08f53c1a370e2f86f9bc5f7c6b4987b385069f1573fc20555208b54040415106)
else()
  message(FATAL_ERROR "PLATFORM is windows, linux, linux-arm64 or mac, not ${PLATFORM}")
endif()

set(_downloads "${PREFIX}-downloads")
file(MAKE_DIRECTORY "${PREFIX}" "${_downloads}")

# Downloads `name`, checks it against `sha256` and unpacks it into `into`.
# download.qt.io redirects to mirrors, which can fail, so it tries three
# times.
function(_qt_archive what name sha256 into)
  set(_file "${_downloads}/${what}.7z")
  foreach(_try 1 2 3)
    file(DOWNLOAD "https://${_where}/${name}" "${_file}"
      EXPECTED_HASH SHA256=${sha256}
      TLS_VERIFY ON
      STATUS _status)
    list(GET _status 0 _code)
    if(_code EQUAL 0)
      break()
    endif()
    message(STATUS "${what}: try ${_try} failed: ${_status}")
    file(REMOVE "${_file}")
  endforeach()
  if(NOT _code EQUAL 0)
    message(FATAL_ERROR "${what}: not downloaded: ${_status}")
  endif()
  file(ARCHIVE_EXTRACT INPUT "${_file}" DESTINATION "${into}")
  message(STATUS "${what} ${_version}: in ${into}")
endfunction()

# Each module's archive holds the prefix's folders at its top.
foreach(_module qtbase qtsvg qttools qttranslations qtdeclarative)
  _qt_archive(${_module} "${_version}${_module}-${_end}.7z" ${_sha256_${_module}} "${PREFIX}")
endforeach()
if(DEFINED _icu_name)
  _qt_archive(icu ${_icu_name} ${_icu_sha256} "${PREFIX}/lib")
endif()
file(REMOVE_RECURSE "${_downloads}")
