// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The language macOS draws its own windows in for this run (mac_language.m).
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

  /// Sets macOS's own windows to `locale`, such as "pt_BR", for this run
  /// unless the command line chose one. Call before QApplication exists.
  void deck_prefer_mac_language(const char* locale);

#ifdef __cplusplus
}
#endif
