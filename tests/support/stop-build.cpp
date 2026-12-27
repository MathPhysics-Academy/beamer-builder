// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck_stop_build: what tests/support/stop-build.sh checks, on Windows.
// beambu stopped part way by Ctrl-Break exits 130, and TeX, which it runs
// in a job of its own without a console, is not left running.
//
//   deck_stop_build <beambu.exe> <deck.tex> <out folder>
//
// beambu starts in its own console and process group, so the Ctrl-Break
// reaches it alone, not this program or whatever started it.

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <tlhelp32.h>

#include <chrono>
#include <cstdio>
#include <cwctype>
#include <string>
#include <thread>
#include <vector>

namespace
{

std::wstring wide(const char* s)
{
  const int size = ::MultiByteToWideChar(CP_ACP, 0, s, -1, nullptr, 0);
  std::wstring out(static_cast<std::size_t>(size > 0 ? size - 1 : 0), L'\0');
  if (size > 1)
    ::MultiByteToWideChar(CP_ACP, 0, s, -1, out.data(), size);
  return out;
}

struct Running
{
  DWORD id;
  HANDLE handle;
  std::wstring name;
};

/// The running descendants of `parent` whose name holds "tex", so TeX is found
/// under whatever name it ran as.
std::vector<Running> tex_under(DWORD parent)
{
  std::vector<Running> found;
  const HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snapshot == INVALID_HANDLE_VALUE)
    return found;
  std::vector<PROCESSENTRY32W> all;
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof entry;
  for (BOOL more = ::Process32FirstW(snapshot, &entry); more != 0; more = ::Process32NextW(snapshot, &entry))
    all.push_back(entry);
  ::CloseHandle(snapshot);
  std::vector<DWORD> family{parent};
  for (std::size_t k = 0; k < family.size(); ++k)
    for (const PROCESSENTRY32W& p : all)
    {
      if (p.th32ParentProcessID != family[k] || p.th32ProcessID == 0)
        continue;
      bool known = false;
      for (const DWORD id : family)
        known = known || id == p.th32ProcessID;
      if (known)
        continue;
      family.push_back(p.th32ProcessID);
      std::wstring name = p.szExeFile;
      for (wchar_t& c : name)
        c = static_cast<wchar_t>(std::towlower(c));
      if (name.find(L"tex") == std::wstring::npos)
        continue;
      // Held open, so that its id is not given to another program
      // before it is asked about.
      const HANDLE handle = ::OpenProcess(SYNCHRONIZE, FALSE, p.th32ProcessID);
      if (handle != nullptr)
        found.push_back({p.th32ProcessID, handle, name});
    }
  return found;
}

} // namespace

int main(int argc, char** argv)
{
  if (argc != 4)
  {
    std::puts("usage: deck_stop_build <beambu.exe> <deck.tex> <out folder>");
    return 2;
  }
  std::wstring line = L"\"" + wide(argv[1]) + L"\" build \"" + wide(argv[2]) + L"\" --out \"" + wide(argv[3]) + L"\"";

  // beambu gets a hidden console of its own; its output is not wanted.
  STARTUPINFOW si{};
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION pi{};
  if (::CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE | CREATE_NEW_PROCESS_GROUP,
                       nullptr, nullptr, &si, &pi) == 0)
  {
    std::printf("beambu was not started (%lu)\n", ::GetLastError());
    return 1;
  }
  ::CloseHandle(pi.hThread);

  // Until TeX is running on the deck.
  std::vector<Running> tex;
  for (int i = 0; i < 300 && tex.empty(); ++i)
  {
    if (::WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0)
    {
      std::puts("beambu ended before TeX started");
      return 1;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{100});
    tex = tex_under(pi.dwProcessId);
  }
  if (tex.empty())
  {
    std::puts("TeX did not start");
    ::TerminateProcess(pi.hProcess, 1);
    return 1;
  }

  // Ctrl-Break, from beambu's own console, to its group alone.
  ::FreeConsole();
  if (::AttachConsole(pi.dwProcessId) == 0 || ::GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, pi.dwProcessId) == 0)
  {
    std::printf("Ctrl-Break was not sent (%lu)\n", ::GetLastError());
    ::TerminateProcess(pi.hProcess, 1);
    return 1;
  }
  ::FreeConsole();

  if (::WaitForSingleObject(pi.hProcess, 30000) != WAIT_OBJECT_0)
  {
    std::puts("beambu did not end within 30 s of Ctrl-Break");
    ::TerminateProcess(pi.hProcess, 1);
    return 1;
  }
  DWORD status = 0;
  ::GetExitCodeProcess(pi.hProcess, &status);
  if (status != 130)
  {
    std::printf("beambu exited %lu, not 130\n", status);
    return 1;
  }
  std::this_thread::sleep_for(std::chrono::milliseconds{500});
  bool left = false;
  for (const Running& p : tex)
    if (::WaitForSingleObject(p.handle, 0) != WAIT_OBJECT_0)
    {
      std::printf("TeX was left running: %ls (%lu)\n", p.name.c_str(), p.id);
      left = true;
    }
  if (left)
    return 1;
  std::puts("stopped, nothing left running");
  return 0;
}
