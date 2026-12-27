// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:os
//
// The few operating-system calls the standard library does not offer, for
// this module's own units only. The system headers stay in this unit's
// global module fragment, so no other unit sees them.
module;

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

export module deck.engine:os;

import std;
import deck.core;

namespace deck::engine::os
{

/// Flush a file's contents to the disk. Directories too, on POSIX, so a
/// rename inside them is durable.
bool flush_to_disk(const std::filesystem::path& path)
{
#if defined(_WIN32)
  HANDLE h = ::CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    return false;
  const bool ok = ::FlushFileBuffers(h) != 0;
  ::CloseHandle(h);
  return ok;
#else
  const int fd = ::open(path.c_str(), O_RDONLY);
  if (fd < 0)
    return false;
  const bool ok = ::fsync(fd) == 0;
  ::close(fd);
  return ok;
#endif
}

/// What separates the folders of a list of them, as in PATH.
#if defined(_WIN32)
inline constexpr char path_separator = ';';
#else
inline constexpr char path_separator = ':';
#endif

/// The first line of `text`, without the carriage returns and spaces that
/// end it.
[[nodiscard]] std::string_view first_line(std::string_view text)
{
  text = text.substr(0, text.find('\n'));
  while (!text.empty() && (text.back() == '\r' || text.back() == ' '))
    text.remove_suffix(1);
  return text;
}

/// The value of an environment variable, if set.
std::optional<std::string> env(const char* name) { return deck::environment(name); }

} // namespace deck::engine::os
