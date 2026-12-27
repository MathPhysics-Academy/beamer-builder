// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck_child: a program for process_tests and engine_tests to run, doing
// what the POSIX engine tests ask of /bin/sh. Windows only, for now.
//
//   deck_child streams <code>   "out" to stdout, "err" to stderr, exit <code>
//   deck_child env <name>       the variable's value, or "(unset)"
//   deck_child stdin            how many bytes standard input held
//   deck_child sleep <ms>       "started", then sleep
//   deck_child grandchild       start `deck_child sleep 30000` sharing the
//                               output, print its process id, sleep 30 s
//   deck_child busy <ms>        use the CPU without printing
//   deck_child tick             print 0 to 7, 300 ms apart
//   deck_child lines <n>        n lines of 40 characters
//   deck_child args <arg>...    each argument as [arg], one per line
//   deck_child after <ms> [<word>]     sleep, then the word and a newline
//   deck_child pieces <ms> <piece>...  each piece as given, <ms> apart

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <fcntl.h>
#include <io.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

namespace
{

void say(const char* s)
{
  std::fputs(s, stdout);
  std::fflush(stdout);
}

int grandchild()
{
  wchar_t self[MAX_PATH];
  if (::GetModuleFileNameW(nullptr, self, MAX_PATH) == 0)
    return 2;
  std::wstring line = std::wstring{L"\""} + self + L"\" sleep 30000";
  STARTUPINFOW si{};
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
  si.hStdOutput = ::GetStdHandle(STD_OUTPUT_HANDLE);
  si.hStdError = ::GetStdHandle(STD_ERROR_HANDLE);
  PROCESS_INFORMATION pi{};
  if (!::CreateProcessW(self, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi))
    return 2;
  std::printf("%lu\n", pi.dwProcessId);
  std::fflush(stdout);
  ::CloseHandle(pi.hThread);
  ::CloseHandle(pi.hProcess);
  std::this_thread::sleep_for(std::chrono::seconds{30});
  return 0;
}

} // namespace

int main(int argc, char** argv)
{
  // As written: no "\r\n" for "\n".
  (void)_setmode(_fileno(stdout), _O_BINARY);
  (void)_setmode(_fileno(stderr), _O_BINARY);
  (void)_setmode(_fileno(stdin), _O_BINARY);
  if (argc < 2)
    return 2;
  const std::string mode = argv[1];
  const int n = argc > 2 ? std::atoi(argv[2]) : 0;
  if (mode == "streams")
  {
    say("out\n");
    std::fputs("err\n", stderr);
    std::fflush(stderr);
    return n;
  }
  if (mode == "env")
  {
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, argv[2]) == 0 && value != nullptr)
    {
      std::printf("%s\n", value);
      std::free(value);
    }
    else
    {
      say("(unset)\n");
    }
    return 0;
  }
  if (mode == "stdin")
  {
    std::size_t total = 0;
    char buffer[4096];
    while (const std::size_t got = std::fread(buffer, 1, sizeof buffer, stdin))
      total += got;
    std::printf("%zu\n", total);
    return 0;
  }
  if (mode == "sleep")
  {
    say("started\n");
    std::this_thread::sleep_for(std::chrono::milliseconds{n});
    return 0;
  }
  if (mode == "grandchild")
    return grandchild();
  if (mode == "busy")
  {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds{n};
    volatile unsigned spin = 0;
    while (std::chrono::steady_clock::now() < until)
      spin = spin + 1;
    return 0;
  }
  if (mode == "tick")
  {
    for (int i = 0; i < 8; ++i)
    {
      std::printf("%d\n", i);
      std::fflush(stdout);
      std::this_thread::sleep_for(std::chrono::milliseconds{300});
    }
    return 0;
  }
  if (mode == "lines")
  {
    for (int i = 0; i < n; ++i)
      std::fputs("0123456789012345678901234567890123456789\n", stdout);
    return 0;
  }
  if (mode == "args")
  {
    for (int i = 2; i < argc; ++i)
      std::printf("[%s]\n", argv[i]);
    return 0;
  }
  if (mode == "after")
  {
    std::this_thread::sleep_for(std::chrono::milliseconds{n});
    if (argc > 3)
    {
      say(argv[3]);
      say("\n");
    }
    return 0;
  }
  if (mode == "pieces")
  {
    for (int i = 3; i < argc; ++i)
    {
      if (i > 3)
        std::this_thread::sleep_for(std::chrono::milliseconds{n});
      say(argv[i]);
    }
    return 0;
  }
  return 2;
}
