// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// On Windows, a test program that fails a debug check reports it on standard
// error and exits, instead of opening a dialog nobody will close and sitting
// out CTest's timeout. It is compiled into each test program through
// deck_test's INTERFACE sources, so the linker keeps it.
#if defined(_WIN32)

#include <crtdbg.h>
#include <stdlib.h>
#include <windows.h>

namespace
{

const int quiet = [] {
  ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  const int kinds[] = {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT};
  // Unused in a release build, where the two calls are empty macros.
  for ([[maybe_unused]] const int kind : kinds)
  {
    _CrtSetReportMode(kind, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
  }
  return 0;
}();

} // namespace

#endif
