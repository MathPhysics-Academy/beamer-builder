// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The parts of deck.engine that run on Capy and Corosio: running a program
// for :process and the download for :fetch. They are declared in
// deck.engine-process.cppm and deck.engine-fetch.cppm.
//
// Both live in one implementation unit because of GCC 16. Capy's
// buffers.hpp has namespace-scope objects of unnamed type, such as
// buffer_sequence_begin, which a module interface may not expose. And two
// units that include Corosio each define its thread_local scheduler
// pointer, so the link fails on the duplicate.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text


#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
// The trusted roots for :fetch. It comes before OpenSSL's headers, which
// undefine the macros it defines, such as X509_NAME.
#include <wincrypt.h>
// Internet Options' proxy, for `proxy_for`.
#include <winhttp.h>
#elif defined(__linux__) && !defined(_GNU_SOURCE)
// glibc declares `environ` in <unistd.h> only with _GNU_SOURCE, which must
// come before the first system header.
#define _GNU_SOURCE
#endif

#include <boost/capy/buffers.hpp>
#include <boost/capy/concept/read_stream.hpp>
#include <boost/capy/concept/write_stream.hpp>
#include <boost/capy/cond.hpp>
#include <boost/capy/ex/this_coro.hpp>
#include <boost/capy/task.hpp>
#include <boost/corosio/delay.hpp>
#include <boost/corosio/timeout.hpp>

#if defined(_WIN32)
#include <boost/corosio/win_object_handle.hpp>
#include <boost/corosio/win_stream_handle.hpp>
#else
#include <boost/corosio/posix_stream_descriptor.hpp>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <Availability.h>
#include <libproc.h>
#include <mach/mach_time.h>
// The process's environment comes from a system header because GCC rejects
// a hand-written declaration in a global module fragment.
#include <crt_externs.h>
#define DECK_ENVIRON (*_NSGetEnviron())
#else
#define DECK_ENVIRON environ
#endif
#endif

// :fetch
#include <boost/corosio/openssl_stream.hpp>
#include <boost/corosio/resolver.hpp>
#include <boost/corosio/tcp_socket.hpp>
#include <boost/corosio/tls_context.hpp>

#include <openssl/evp.h>

#if defined(__APPLE__)
#include <Security/Security.h>
// The network settings' proxy, for `proxy_for`.
#include <SystemConfiguration/SystemConfiguration.h>
#endif

module deck.engine;

import std;
import deck.core;

// ---- :process ------------------------------------------------------------

namespace deck::engine
{

Outcome run(const Command& cmd, std::stop_token stop) { return run_blocking(run_task(cmd), std::move(stop)); }

namespace
{

namespace capy = boost::capy;
namespace corosio = boost::corosio;

/// Read the child's output from `pipe` until the child closes it, the time
/// limit passes, or the child has been idle for `cmd.idle_limit`, neither
/// printing nor using CPU. `cpu_time()` returns the CPU time used so far,
/// if it can. `out` is taken by value because a coroutine owns its arguments.
template<capy::ReadStream Pipe, std::invocable CpuTime>
  requires std::convertible_to<std::invoke_result_t<CpuTime&>, std::optional<std::chrono::nanoseconds>>
capy::task<Outcome> pump(Pipe pipe, Command cmd, CpuTime cpu_time, Outcome out)
{
  using clock = std::chrono::steady_clock;
  const auto deadline = clock::now() + cmd.limit;
  std::array<char, 16384> chunk{};
  // When it last printed or used the CPU, and how much it had used then.
  clock::time_point busy = clock::now();
  std::optional<std::chrono::nanoseconds> used = cpu_time();
  constexpr auto look = std::chrono::milliseconds{500};
  const bool watch = cmd.idle_limit > std::chrono::milliseconds::zero();
  for (;;)
  {
    const auto left = std::max(deadline - clock::now(), clock::duration::zero());
    const clock::duration wait = watch ? std::min<clock::duration>(left, look) : left;
    auto [ec, n] = co_await corosio::timeout(pipe.read_some(capy::mutable_buffer(chunk.data(), chunk.size())), wait);
    const std::size_t room = cmd.max_output > out.output.size() ? cmd.max_output - out.output.size() : 0;
    out.output.append(chunk.data(), std::min(n, room));
    if (n > 0 && cmd.on_output)
      cmd.on_output(std::string_view{chunk.data(), n});
    if (n > 0)
      busy = clock::now();
    if (!ec)
      continue;
    if (ec == capy::cond::timeout && watch && clock::now() < deadline)
    {
      // A millisecond of CPU since the last look counts as work, and so does
      // a CPU time that cannot be read.
      const std::optional<std::chrono::nanoseconds> now_used = cpu_time();
      if (!now_used || !used || *now_used - *used >= std::chrono::milliseconds{1})
        busy = clock::now();
      used = now_used;
      if (clock::now() - busy < cmd.idle_limit)
        continue;
      // A system dialog waiting on the person does not count as idle.
      if (cmd.waiting_on_person && cmd.waiting_on_person())
      {
        busy = clock::now();
        continue;
      }
      out.idle = true;
      break;
    }
    // The stop callback has already ended the child and what it started.
    if (ec == capy::cond::canceled)
      break;
    if (ec == capy::cond::timeout)
      out.timed_out = true;
    else if (ec != capy::cond::eof)
      out.error = std::format(QT_TRANSLATE_NOOP("Messages", "reading output: {}"), ec.message());
    break;
  }
  pipe.close();
  co_return out;
}

} // namespace

#if defined(_WIN32)

// On Windows the child writes into a named pipe opened for overlapped
// reads, since an anonymous pipe cannot be read through the completion
// port. The child joins a job object before it runs, so stopping it ends
// everything it started, as a process group does on POSIX. Closing the job
// ends whatever is still running once the child exits.

namespace
{

/// A handle, closed when it goes.
class Handle
{
public:
  Handle() = default;
  explicit Handle(HANDLE h) : h_(h) {}
  Handle(Handle&& other) noexcept : h_(std::exchange(other.h_, nullptr)) {}
  Handle& operator=(Handle&& other) noexcept
  {
    if (this != &other)
    {
      reset();
      h_ = std::exchange(other.h_, nullptr);
    }
    return *this;
  }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  ~Handle() { reset(); }

  [[nodiscard]] HANDLE get() const { return h_; }
  [[nodiscard]] bool valid() const { return h_ != nullptr && h_ != INVALID_HANDLE_VALUE; }
  /// Give the handle up without closing it.
  HANDLE release() { return std::exchange(h_, nullptr); }
  void reset()
  {
    if (valid())
      ::CloseHandle(h_);
    h_ = nullptr;
  }

private:
  HANDLE h_{nullptr};
};

std::wstring widen(std::string_view s)
{
  if (s.empty())
    return {};
  const int size = static_cast<int>(s.size());
  const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), size, nullptr, 0);
  std::wstring w(static_cast<std::size_t>(n), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, s.data(), size, w.data(), n);
  return w;
}

std::string narrow(std::wstring_view w)
{
  if (w.empty())
    return {};
  const int size = static_cast<int>(w.size());
  const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.data(), size, nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<std::size_t>(n), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, w.data(), size, s.data(), n, nullptr, nullptr);
  return s;
}

std::string system_error(std::string_view what, DWORD code)
{ return std::format("{}: {}", what, std::system_category().message(static_cast<int>(code))); }

/// Append `arg` to a command line so the C runtime and CommandLineToArgvW
/// parse it back unchanged. Backslashes are doubled only before a quote.
void append_argument(std::wstring& line, std::wstring_view arg)
{
  if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring_view::npos)
  {
    line += arg;
    return;
  }
  line += L'"';
  std::size_t backslashes = 0;
  for (const wchar_t c : arg)
  {
    if (c == L'\\')
    {
      ++backslashes;
      continue;
    }
    line.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
    backslashes = 0;
    line += c;
  }
  line.append(backslashes * 2, L'\\');
  line += L'"';
}

/// The parent's environment with `changes` applied, as the block
/// CreateProcessW takes. Names are compared without case, as Windows does.
std::wstring child_environment(std::span<const std::pair<std::string, std::string>> changes)
{
  std::vector<std::wstring> names;
  for (const auto& change : changes)
    names.push_back(widen(change.first));
  auto changed = [&](std::wstring_view name) {
    return std::ranges::any_of(names, [&](const std::wstring& n) {
      return ::CompareStringOrdinal(n.data(), static_cast<int>(n.size()), name.data(), static_cast<int>(name.size()),
                                    TRUE) == CSTR_EQUAL;
    });
  };
  std::wstring block;
  if (wchar_t* env = ::GetEnvironmentStringsW())
  {
    for (const wchar_t* e = env; *e != L'\0'; e += std::wcslen(e) + 1)
    {
      const std::wstring_view entry{e};
      // "=C:=C:\dir" records a drive's folder; such names start with '='.
      const std::wstring_view name = entry.substr(0, entry.find(L'=', 1));
      if (changed(name))
        continue;
      block += entry;
      block += L'\0';
    }
    ::FreeEnvironmentStringsW(env);
  }
  for (const auto& [name, value] : changes)
  {
    block += widen(name);
    block += L'=';
    block += widen(value);
    block += L'\0';
  }
  if (block.empty())
    block += L'\0';
  block += L'\0';
  return block;
}

/// User and kernel CPU time used by the job's processes, ended ones
/// included, if it can be read.
std::optional<std::chrono::nanoseconds> cpu_time(HANDLE job)
{
  JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info{};
  if (!::QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &info, sizeof info, nullptr))
    return std::nullopt;
  // In units of 100 ns.
  return std::chrono::nanoseconds{(info.TotalUserTime.QuadPart + info.TotalKernelTime.QuadPart) * 100};
}

struct Pipe
{
  /// Overlapped and not inherited, for this process.
  Handle read;
  /// Synchronous and inherited, for the child.
  Handle write;
};

/// A uniquely named pipe whose first instance is ours and which only this
/// machine may open.
std::expected<Pipe, std::string> make_pipe()
{
  static std::atomic<unsigned> serial{0};
  const std::wstring name =
    std::format(L"\\\\.\\pipe\\deck-{}-{}-{}", ::GetCurrentProcessId(), serial.fetch_add(1), ::GetTickCount64());
  Pipe p;
  p.read = Handle{::CreateNamedPipeW(
    name.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
    PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 1u << 16, 0, nullptr)};
  if (!p.read.valid())
    return std::unexpected(system_error("pipe", ::GetLastError()));
  SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
  p.write =
    Handle{::CreateFileW(name.c_str(), GENERIC_WRITE, 0, &inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
  if (!p.write.valid())
    return std::unexpected(system_error("pipe", ::GetLastError()));
  return p;
}

/// Whether Windows runs `program` itself, as it does an .exe or .com. A
/// batch file runs through cmd.exe, which parses arguments differently.
bool runs_directly(const std::filesystem::path& program)
{
  std::wstring ext = program.extension().native();
  for (wchar_t& c : ext)
    c = static_cast<wchar_t>(std::towlower(c));
  return ext == L".exe" || ext == L".com";
}

/// The command line that runs `cmd`, refusing programs Windows does not run
/// itself and arguments that hold a NUL.
std::expected<std::wstring, std::string> command_line(const Command& cmd)
{
  const std::wstring program = cmd.program.native();
  if (!runs_directly(cmd.program))
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "{}: only an .exe program is run"), narrow(program)));
  std::wstring line = L"\"" + program + L"\"";
  for (const std::string& a : cmd.args)
  {
    if (a.find('\0') != std::string::npos)
      return std::unexpected(
        std::format(QT_TRANSLATE_NOOP("Messages", "{}: an argument holds a NUL"), narrow(program)));
    line += L' ';
    append_argument(line, widen(a));
  }
  return line;
}

/// A job object that ends what it holds when it is closed.
std::expected<Handle, std::string> make_job()
{
  Handle job{::CreateJobObjectW(nullptr, nullptr)};
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  if (!job.valid() || !::SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof limits))
    return std::unexpected(system_error("job", ::GetLastError()));
  return job;
}

/// Start `program` in `job` with input from `nul` and output to `pipe`, then
/// close our copies of both handles.
std::expected<Handle, std::string> start_in_job(const std::wstring& program, std::wstring& line, std::wstring& env,
                                                const std::wstring& cwd, Handle& nul, Pipe& pipe, HANDLE job)
{
  // Only these two, not the pipe of a program another thread is starting.
  std::array<HANDLE, 2> inherited{nul.get(), pipe.write.get()};
  // Starting suspended and joining the job afterwards would strand the child
  // if this process died between the two.
  HANDLE in_job = job;
  SIZE_T size = 0;
  ::InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
  std::vector<std::byte> storage(size);
  auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
  if (!::InitializeProcThreadAttributeList(attributes, 2, 0, &size))
    return std::unexpected(system_error("starting", ::GetLastError()));
  BOOL created = ::UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited.data(),
                                             sizeof inherited, nullptr, nullptr);
  if (created)
    created = ::UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &in_job, sizeof in_job,
                                          nullptr, nullptr);
  STARTUPINFOEXW si{};
  si.StartupInfo.cb = sizeof si;
  si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  si.StartupInfo.hStdInput = nul.get();
  si.StartupInfo.hStdOutput = pipe.write.get();
  si.StartupInfo.hStdError = pipe.write.get();
  si.lpAttributeList = attributes;
  PROCESS_INFORMATION pi{};
  // No console window of its own.
  if (created)
    created = ::CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE,
                               CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, env.data(),
                               cwd.empty() ? nullptr : cwd.c_str(), &si.StartupInfo, &pi);
  const DWORD create_error = ::GetLastError();
  ::DeleteProcThreadAttributeList(attributes);
  pipe.write.reset();
  nul.reset();
  if (!created)
    return std::unexpected(system_error(narrow(program), create_error));
  Handle process{pi.hProcess};
  Handle thread{pi.hThread};
  thread.reset();
  return process;
}

/// Read the child's output through `pump`, using the job's CPU time to tell
/// whether it is idle.
capy::task<Outcome> read_output(Command cmd, Handle read, HANDLE job_handle, Outcome out)
{
  const capy::executor_ref ex = co_await capy::this_coro::executor;
  corosio::win_stream_handle reader(ex.context());
  if (const std::error_code ec = reader.assign(reinterpret_cast<std::uintptr_t>(read.get())); ec)
  {
    out.error = std::format(QT_TRANSLATE_NOOP("Messages", "reading output: {}"), ec.message());
    co_return out;
  }
  read.release();
  co_return co_await pump(
    std::move(reader), std::move(cmd), [job_handle] { return cpu_time(job_handle); }, std::move(out));
}

/// Wait for `process` to exit without blocking the loop. Once stopped, the
/// job has been ended, so a blocking wait is short.
capy::task<void> wait_for_exit(HANDLE process, std::stop_token stop)
{
  const capy::executor_ref ex = co_await capy::this_coro::executor;
  bool exited = false;
  HANDLE waitable = nullptr;
  if (!stop.stop_requested() &&
      ::DuplicateHandle(::GetCurrentProcess(), process, ::GetCurrentProcess(), &waitable, SYNCHRONIZE, FALSE, 0))
  {
    corosio::win_object_handle waiter(ex.context());
    if (waiter.assign(reinterpret_cast<std::uintptr_t>(waitable)))
    {
      ::CloseHandle(waitable);
    }
    else
    {
      auto [ec] = co_await waiter.wait();
      exited = !ec;
    }
  }
  if (!exited)
    ::WaitForSingleObject(process, INFINITE);
}

/// A child started in a job of its own.
struct Started
{
  Pipe pipe;
  Handle job;
  Handle process;
};

/// Start `cmd` in a job of its own, with its output into a pipe.
std::expected<Started, std::string> start_child(const Command& cmd)
{
  std::expected<std::wstring, std::string> line = command_line(cmd);
  if (!line)
    return std::unexpected(line.error());
  std::wstring env = child_environment(cmd.env);
  const std::wstring cwd = cmd.cwd.native();

  std::expected<Pipe, std::string> pipe = make_pipe();
  if (!pipe)
    return std::unexpected(pipe.error());
  SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
  Handle nul{
    ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr)};
  if (!nul.valid())
    return std::unexpected(system_error("NUL", ::GetLastError()));
  std::expected<Handle, std::string> job = make_job();
  if (!job)
    return std::unexpected(job.error());
  std::expected<Handle, std::string> process =
    start_in_job(cmd.program.native(), *line, env, cwd, nul, *pipe, job->get());
  if (!process)
    return std::unexpected(process.error());
  return Started{std::move(*pipe), std::move(*job), std::move(*process)};
}

} // namespace

Task<Outcome> run_task(Command cmd)
{
  const std::stop_token stop = co_await capy::this_coro::stop_token;
  Outcome out;
  const auto start = std::chrono::steady_clock::now();
  auto finish = [&]() -> Outcome {
    out.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    return std::move(out);
  };

  if (failing(Fault::start, cmd.program))
  {
    out.error = system_error(narrow(cmd.program.native()), ERROR_ACCESS_DENIED);
    co_return finish();
  }
  std::expected<Started, std::string> child = start_child(cmd);
  if (!child)
  {
    out.error = child.error();
    co_return finish();
  }

  // Stopping ends the job, which closes the pipe and ends the read. The
  // callback may run on any thread.
  std::atomic<bool> stopped{false};
  const HANDLE job_handle = child->job.get();
  auto end_job = [&stopped, job_handle] {
    stopped = true;
    ::TerminateJobObject(job_handle, 1);
  };
  std::optional<std::stop_callback<decltype(end_job)>> on_stop;
  on_stop.emplace(stop, end_job);

  out = co_await read_output(cmd, std::move(child->pipe.read), job_handle, std::move(out));
  if (out.timed_out || out.idle || !out.error.empty())
    ::TerminateJobObject(child->job.get(), 1);
  co_await wait_for_exit(child->process.get(), stop);
  on_stop.reset();
  out.stopped = stopped;
  DWORD code = 0;
  if (::GetExitCodeProcess(child->process.get(), &code) && !out.stopped && !out.timed_out && !out.idle &&
      out.error.empty())
    out.exit_code = static_cast<int>(code);
  co_return finish();
}

#else

namespace
{

/// The parent's environment with `changes` applied.
std::vector<std::string> child_environment(std::span<const std::pair<std::string, std::string>> changes)
{
  std::vector<std::string> out;
  for (char** e = DECK_ENVIRON; e != nullptr && *e != nullptr; ++e)
  {
    const std::string_view entry{*e};
    const std::string_view name = entry.substr(0, entry.find('='));
    if (std::ranges::any_of(changes, [&](const auto& c) { return c.first == name; }))
      continue;
    out.emplace_back(entry);
  }
  for (const auto& [name, value] : changes)
    out.push_back(std::format("{}={}", name, value));
  return out;
}

/// User and system CPU time used by `pid`, if it can be read.
std::optional<std::chrono::nanoseconds> cpu_time(pid_t pid)
{
#if defined(__APPLE__)
  rusage_info_v0 ri{};
  if (::proc_pid_rusage(pid, RUSAGE_INFO_V0, reinterpret_cast<rusage_info_t*>(&ri)) != 0)
    return std::nullopt;
  // In Mach time units, which are nanoseconds on some Macs only.
  mach_timebase_info_data_t base{};
  ::mach_timebase_info(&base);
  if (base.denom == 0)
    return std::nullopt;
  // ticks * numer / denom in two parts to avoid overflow. numer and denom
  // are small, 125 and 3 on Apple silicon and 1 and 1 on Intel.
  const std::uint64_t ticks = ri.ri_user_time + ri.ri_system_time;
  const std::uint64_t ns = ticks / base.denom * base.numer + ticks % base.denom * base.numer / base.denom;
  return std::chrono::nanoseconds{static_cast<std::int64_t>(ns)};
#elif defined(__linux__)
  std::ifstream in{std::format("/proc/{}/stat", pid)};
  const std::string stat{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
  // After the parenthesized name come the state, 10 more fields, then user
  // and system time in clock ticks.
  const std::size_t close = stat.rfind(')');
  if (close == std::string::npos)
    return std::nullopt;
  std::istringstream fields{stat.substr(close + 1)};
  std::string skip;
  for (int i = 0; i < 11; ++i)
    fields >> skip;
  long long user = 0;
  long long system = 0;
  if (!(fields >> user >> system))
    return std::nullopt;
  const long tick = ::sysconf(_SC_CLK_TCK);
  if (tick <= 0)
    return std::nullopt;
  return std::chrono::nanoseconds{(user + system) * 1'000'000'000LL / tick};
#else
  (void)pid;
  return std::nullopt;
#endif
}

/// Wait without blocking the loop until `pid` exits, but leave it unreaped
/// so its id stays taken and a late stop callback cannot signal another
/// process. The pipe has closed, so exit is near; polling backs off up to
/// 50 ms. Once stopped, the group is dead and a blocking wait is short.
capy::task<void> exited(pid_t pid, std::stop_token stop)
{
  using std::chrono::milliseconds;
  milliseconds pause{1};
  for (;;)
  {
    siginfo_t info{};
    const int flags = WEXITED | WNOWAIT | (stop.stop_requested() ? 0 : WNOHANG);
    if (::waitid(P_PID, static_cast<id_t>(pid), &info, flags) != 0)
    {
      if (errno == EINTR)
        continue;
      co_return;
    }
    if (info.si_pid == pid)
      co_return;
    (void)co_await corosio::delay(pause);
    pause = std::min(pause * 2, milliseconds{50});
  }
}

/// A started child and the read end of the pipe it writes to.
struct Child
{
  pid_t pid{0};
  int output{-1};
};

/// Give the child /dev/null as input and `write_end` as fds 1 and 2, and
/// run it in `cwd` if one is given.
void set_up_files(posix_spawn_file_actions_t& actions, int write_end, const std::filesystem::path& cwd)
{
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_adddup2(&actions, write_end, 1);
  posix_spawn_file_actions_adddup2(&actions, write_end, 2);
  if (cwd.empty())
    return;
  // macOS 26 has POSIX 2024's posix_spawn_file_actions_addchdir and
  // deprecates the _np name, which older macOS and glibc still need.
#if defined(__MAC_26_0)
  if (__builtin_available(macOS 26.0, *))
  {
    posix_spawn_file_actions_addchdir(&actions, cwd.c_str());
  }
  else
  {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    posix_spawn_file_actions_addchdir_np(&actions, cwd.c_str());
#pragma clang diagnostic pop
  }
#else
  posix_spawn_file_actions_addchdir_np(&actions, cwd.c_str());
#endif
}

/// Start `cmd` with its output into a pipe, in a process group of its own so
/// stopping it also stops what it started.
std::expected<Child, std::string> spawn(const Command& cmd)
{
  std::array<int, 2> fds{-1, -1};
  if (::pipe(fds.data()) != 0)
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "pipe: {}"), std::generic_category().message(errno)));
  // Neither end may leak into other processes started meanwhile. The child
  // gets the write end only as fds 1 and 2.
  ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
  ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);

  posix_spawn_file_actions_t actions;
  set_up_files(actions, fds[1], cmd.cwd);
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
  posix_spawnattr_setpgroup(&attr, 0);

  // posix_spawn takes char*, so hand it copies.
  std::string program = cmd.program.string();
  std::vector<std::string> args = cmd.args;
  std::vector<char*> argv;
  argv.push_back(program.data());
  for (std::string& a : args)
    argv.push_back(a.data());
  argv.push_back(nullptr);
  std::vector<std::string> env = child_environment(cmd.env);
  std::vector<char*> envp;
  for (std::string& e : env)
    envp.push_back(e.data());
  envp.push_back(nullptr);

  pid_t pid = 0;
  const int rc = ::posix_spawn(&pid, program.c_str(), &actions, &attr, argv.data(), envp.data());
  posix_spawn_file_actions_destroy(&actions);
  posix_spawnattr_destroy(&attr);
  ::close(fds[1]);
  if (rc != 0)
  {
    ::close(fds[0]);
    return std::unexpected(std::format("{}: {}", program, std::generic_category().message(rc)));
  }
  return Child{pid, fds[0]};
}

/// Read the child's output through `pump`.
capy::task<Outcome> read_output(Command cmd, Child child, Outcome out)
{
  const capy::executor_ref ex = co_await capy::this_coro::executor;
  corosio::posix_stream_descriptor pipe(ex.context());
  if (const std::error_code ec = pipe.assign(child.output); ec)
  {
    ::close(child.output);
    out.error = std::format(QT_TRANSLATE_NOOP("Messages", "reading output: {}"), ec.message());
    co_return out;
  }
  const pid_t pid = child.pid;
  co_return co_await pump(std::move(pipe), std::move(cmd), [pid] { return cpu_time(pid); }, std::move(out));
}

/// Reap the exited child and record its exit code or signal, unless it was
/// stopped, ran out of time or sat idle.
void reap(pid_t pid, bool stopped, Outcome& out)
{
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
  out.stopped = stopped;
  if (WIFEXITED(status) && !out.stopped && !out.timed_out && !out.idle)
    out.exit_code = WEXITSTATUS(status);
  if (WIFSIGNALED(status) && !out.stopped && !out.timed_out && !out.idle)
    out.signal = WTERMSIG(status);
}

} // namespace

Task<Outcome> run_task(Command cmd)
{
  const std::stop_token stop = co_await capy::this_coro::stop_token;
  Outcome out;
  const auto start = std::chrono::steady_clock::now();
  auto finish = [&]() -> Outcome {
    out.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    return std::move(out);
  };

  if (failing(Fault::start, cmd.program))
  {
    out.error = std::format("{}: {}", cmd.program.string(), std::generic_category().message(EACCES));
    co_return finish();
  }
  const std::expected<Child, std::string> child = spawn(cmd);
  if (!child)
  {
    out.error = child.error();
    co_return finish();
  }
  const pid_t pid = child->pid;

  trace("process", "started {} (pid {})", cmd.program.filename().string(), pid);
  // kill(-0) would be this app's own group.
  require(pid > 0 && child->output >= 0, "a started program has a real pid and a pipe to read");
  // Stopping kills the group, which closes the pipe and ends the read. The
  // callback may run on any thread.
  std::atomic<bool> stopped{false};
  auto kill_group = [&] {
    stopped = true;
    ::kill(-pid, SIGKILL);
  };
  std::optional<std::stop_callback<decltype(kill_group)>> on_stop;
  on_stop.emplace(stop, kill_group);

  out = co_await read_output(cmd, *child, std::move(out));

  trace("process", "pid {}: its output ended{}{}", pid,
        out.timed_out ? ", out of time"
        : out.idle    ? ", idle"
                      : "",
        stop.stop_requested() ? ", stopped" : "");
  if (out.timed_out || out.idle || !out.error.empty())
    ::kill(-pid, SIGKILL);
  co_await exited(pid, stop);
  trace("process", "pid {} exited", pid);
  // Once the child is reaped its id can be reused, so no stop may signal
  // the group after that. This waits for a callback already running.
  on_stop.reset();
  reap(pid, stopped, out);
  co_return finish();
}

#endif

} // namespace deck::engine

// ---- :fetch --------------------------------------------------------------

namespace deck::engine
{

std::string pem_certificate(std::span<const unsigned char> der)
{
  static constexpr std::string_view digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string b64;
  std::size_t i = 0;
  for (; i + 2 < der.size(); i += 3)
  {
    const std::uint32_t v =
      (std::uint32_t{der[i]} << 16u) | (std::uint32_t{der[i + 1]} << 8u) | std::uint32_t{der[i + 2]};
    for (const unsigned shift : {18u, 12u, 6u, 0u})
      b64.push_back(digits[(v >> shift) & 63u]);
  }
  if (i + 1 == der.size())
  {
    const std::uint32_t v = std::uint32_t{der[i]} << 16u;
    b64.push_back(digits[(v >> 18u) & 63u]);
    b64.push_back(digits[(v >> 12u) & 63u]);
    b64.append("==");
  }
  else if (i + 2 == der.size())
  {
    const std::uint32_t v = (std::uint32_t{der[i]} << 16u) | (std::uint32_t{der[i + 1]} << 8u);
    b64.push_back(digits[(v >> 18u) & 63u]);
    b64.push_back(digits[(v >> 12u) & 63u]);
    b64.push_back(digits[(v >> 6u) & 63u]);
    b64.push_back('=');
  }
  std::string out = "-----BEGIN CERTIFICATE-----\n";
  for (std::size_t k = 0; k < b64.size(); k += 64)
  {
    out.append(b64, k, 64);
    out.push_back('\n');
  }
  out.append("-----END CERTIFICATE-----\n");
  return out;
}

namespace
{

namespace capy = boost::capy;
namespace corosio = boost::corosio;

/// OpenSSL's SHA-256, fed as the file arrives.
class Sha256
{
public:
  Sha256() : ctx_{EVP_MD_CTX_new()}
  {
    if (ctx_ != nullptr)
      EVP_DigestInit_ex(ctx_, EVP_sha256(), nullptr);
  }
  Sha256(const Sha256&) = delete;
  Sha256& operator=(const Sha256&) = delete;
  ~Sha256() { EVP_MD_CTX_free(ctx_); }
  void update(std::string_view b)
  {
    if (ctx_ != nullptr)
      EVP_DigestUpdate(ctx_, b.data(), b.size());
  }
  [[nodiscard]] std::string hex()
  {
    std::array<unsigned char, EVP_MAX_MD_SIZE> md{};
    unsigned int n = 0;
    if (ctx_ == nullptr || EVP_DigestFinal_ex(ctx_, md.data(), &n) != 1)
      return {};
    std::string out;
    for (unsigned int k = 0; k < n; ++k)
      out += std::format("{:02x}", md[k]);
    return out;
  }

private:
  EVP_MD_CTX* ctx_;
};

/// Load the system's trusted roots into `ctx`.
[[nodiscard]] std::optional<std::string> trust_system_roots(corosio::tls_context& ctx)
{
#if defined(__APPLE__)
  CFArrayRef anchors = nullptr;
  if (SecTrustCopyAnchorCertificates(&anchors) != errSecSuccess || anchors == nullptr)
    return QT_TRANSLATE_NOOP("Messages", "the keychain's trusted roots could not be read");
  std::string pem;
  const CFIndex n = CFArrayGetCount(anchors);
  for (CFIndex k = 0; k < n; ++k)
  {
    auto cert = static_cast<SecCertificateRef>(const_cast<void*>(CFArrayGetValueAtIndex(anchors, k)));
    CFDataRef data = SecCertificateCopyData(cert);
    if (data == nullptr)
      continue;
    pem += pem_certificate({CFDataGetBytePtr(data), static_cast<std::size_t>(CFDataGetLength(data))});
    CFRelease(data);
  }
  CFRelease(anchors);
  if (pem.empty())
    return QT_TRANSLATE_NOOP("Messages", "the keychain has no trusted roots");
  if (const auto ec = ctx.add_certificate_authority(pem); ec)
    return std::format(QT_TRANSLATE_NOOP("Messages", "trusted roots: {}"), ec.message());
  return std::nullopt;
#elif defined(_WIN32)
  // OpenSSL's default paths hold nothing on Windows, so use the ROOT store,
  // which opens the user's and the machine's roots together.
  const HCERTSTORE store = ::CertOpenSystemStoreW(0, L"ROOT");
  if (store == nullptr)
    return QT_TRANSLATE_NOOP("Messages", "Windows' trusted roots could not be read");
  std::string pem;
  for (PCCERT_CONTEXT cert = ::CertEnumCertificatesInStore(store, nullptr); cert != nullptr;
       cert = ::CertEnumCertificatesInStore(store, cert))
  {
    if (cert->dwCertEncodingType != X509_ASN_ENCODING || cert->pbCertEncoded == nullptr)
      continue;
    pem += pem_certificate({cert->pbCertEncoded, static_cast<std::size_t>(cert->cbCertEncoded)});
  }
  ::CertCloseStore(store, 0);
  if (pem.empty())
    return QT_TRANSLATE_NOOP("Messages", "Windows has no trusted roots");
  if (const auto ec = ctx.add_certificate_authority(pem); ec)
    return std::format(QT_TRANSLATE_NOOP("Messages", "trusted roots: {}"), ec.message());
  return std::nullopt;
#else
  if (const auto ec = ctx.set_default_verify_paths(); ec)
    return std::format(QT_TRANSLATE_NOOP("Messages", "trusted roots: {}"), ec.message());
  return std::nullopt;
#endif
}

#if defined(__APPLE__)

/// The number at `key` in the network settings, or 0.
int proxy_number(CFDictionaryRef settings, CFStringRef key)
{
  int value = 0;
  const auto n = static_cast<CFNumberRef>(CFDictionaryGetValue(settings, key));
  if (n != nullptr && CFGetTypeID(n) == CFNumberGetTypeID())
    CFNumberGetValue(n, kCFNumberIntType, &value);
  return value;
}

/// `s` as UTF-8 if it is a string, else empty.
std::string proxy_text(CFTypeRef s)
{
  std::array<char, 1024> buf{};
  if (s == nullptr || CFGetTypeID(s) != CFStringGetTypeID() ||
      !CFStringGetCString(static_cast<CFStringRef>(s), buf.data(), static_cast<CFIndex>(buf.size()),
                          kCFStringEncodingUTF8))
    return std::string{};
  return std::string{buf.data()};
}

#elif defined(_WIN32)

/// `w` as UTF-8. Frees `w`, since the caller owns each string of the proxy
/// configuration.
std::string take_proxy_string(LPWSTR w)
{
  if (w == nullptr)
    return {};
  std::string s = narrow(w);
  ::GlobalFree(w);
  return s;
}

#endif

/// The system's HTTPS proxy and its exceptions, if one is set. PAC scripts
/// and automatic detection are not supported.
[[nodiscard]] std::optional<SystemProxy> system_proxy()
{
#if defined(__APPLE__)
  CFDictionaryRef settings = SCDynamicStoreCopyProxies(nullptr);
  if (settings == nullptr)
    return std::nullopt;
  std::optional<SystemProxy> out;
  const std::string host = proxy_text(CFDictionaryGetValue(settings, kSCPropNetProxiesHTTPSProxy));
  if (proxy_number(settings, kSCPropNetProxiesHTTPSEnable) != 0 && !host.empty())
  {
    const int port = proxy_number(settings, kSCPropNetProxiesHTTPSPort);
    SystemProxy p;
    p.proxy = port > 0 ? std::format("{}:{}", host, port) : host;
    const auto list = static_cast<CFArrayRef>(CFDictionaryGetValue(settings, kSCPropNetProxiesExceptionsList));
    if (list != nullptr && CFGetTypeID(list) == CFArrayGetTypeID())
      for (CFIndex k = 0; k < CFArrayGetCount(list); ++k)
        p.exceptions += proxy_text(CFArrayGetValueAtIndex(list, k)) + ",";
    out = std::move(p);
  }
  CFRelease(settings);
  return out;
#elif defined(_WIN32)
  WINHTTP_CURRENT_USER_IE_PROXY_CONFIG config{};
  if (!::WinHttpGetIEProxyConfigForCurrentUser(&config))
    return std::nullopt;
  const std::string proxy = take_proxy_string(config.lpszProxy);
  const std::string bypass = take_proxy_string(config.lpszProxyBypass);
  (void)take_proxy_string(config.lpszAutoConfigUrl);
  // Either "host:port" for all schemes or per scheme, "http=a:1;https=b:2".
  std::string chosen = proxy.contains('=') ? std::string{} : proxy;
  for (const auto part : std::views::split(std::string_view{proxy}, ';'))
  {
    const std::string_view entry{part.begin(), part.end()};
    if (entry.starts_with("https="))
      chosen = std::string{entry.substr(6)};
  }
  if (chosen.empty())
    return std::nullopt;
  return SystemProxy{chosen, bypass};
#else
  return std::nullopt;
#endif
}

/// One request and its response. The steps are member coroutines that share
/// the job's connection instead of taking references, so what they use
/// lives as long as the job, which the caller of `request` holds.
struct Job
{
  Url url;
  std::optional<Proxy> proxy;
  const FetchRules& rules;
  const FetchProgress& progress;
  std::ofstream& out;
  Sha256& sha;
  std::chrono::steady_clock::time_point deadline;
  // The result.
  std::uint64_t size{0};
  std::optional<Url> next{}; // a redirect to follow
  std::string error{};
  // Members are destroyed in reverse order, so TLS goes before the socket
  // it runs over.
  std::unique_ptr<corosio::tcp_socket> socket{};
  corosio::tls_context tls{};
  std::unique_ptr<corosio::openssl_stream> secure{};

  /// Ask for `url` and write the response's body to `out`.
  capy::task<void> request();

private:
  capy::task<bool> connect_to(std::vector<corosio::endpoint> endpoints, std::string host);
  capy::task<std::error_code> write_all(bool secured, std::string bytes);
  capy::task<bool> open_tunnel();
  capy::task<void> read_response();
};

[[nodiscard]] std::chrono::steady_clock::duration left(const Job& j)
{
  const auto overall =
    std::max(j.deadline - std::chrono::steady_clock::now(), std::chrono::steady_clock::duration::zero());
  return std::min<std::chrono::steady_clock::duration>(overall, j.rules.idle);
}

[[nodiscard]] std::string why(std::error_code ec, std::string_view doing)
{
  if (ec == capy::cond::timeout)
    return std::format(QT_TRANSLATE_NOOP("Messages", "{}: no answer in time"), doing);
  if (ec == capy::cond::canceled)
    return QT_TRANSLATE_NOOP("Messages", "stopped");
  return std::format("{}: {}", doing, ec.message());
}

/// Connect the socket to the first of `endpoints` that answers, or set
/// `error` and return false.
capy::task<bool> Job::connect_to(std::vector<corosio::endpoint> endpoints, std::string host)
{
  Job& j = *this;
  std::error_code connected = std::make_error_code(std::errc::host_unreachable);
  for (const corosio::endpoint& ep : endpoints)
  {
    auto [cec] = co_await corosio::timeout(socket->connect(ep), left(j));
    connected = cec;
    if (!cec)
      break;
    socket->close();
  }
  if (connected)
  {
    j.error = why(connected, j.proxy ? std::format(QT_TRANSLATE_NOOP("Messages", "connecting to the proxy {}"), host)
                                     : std::format(QT_TRANSLATE_NOOP("Messages", "connecting to {}"), host));
    co_return false;
  }
  co_return true;
}

/// Write all of `bytes`, through TLS when `secured`. This loops on
/// write_some because GCC 16 refuses capy::write in a module unit, where it
/// "exposes TU-local entity".
capy::task<std::error_code> Job::write_all(bool secured, std::string bytes)
{
  for (std::size_t sent = 0; sent < bytes.size();)
  {
    const capy::const_buffer piece(bytes.data() + sent, bytes.size() - sent);
    auto [wec, n] = secured ? co_await corosio::timeout(secure->write_some(piece), left(*this))
                            : co_await corosio::timeout(socket->write_some(piece), left(*this));
    if (wec)
      co_return wec;
    sent += n;
  }
  co_return std::error_code{};
}

/// Ask the proxy for a tunnel to the server. The answer is read a byte at a
/// time so nothing past it is consumed, since the next bytes are the
/// server's TLS. Sets `error` and returns false on failure.
capy::task<bool> Job::open_tunnel()
{
  Job& j = *this;
  const std::string ask = connect_request(j.url);
  if (const std::error_code wec = co_await write_all(false, ask); wec)
  {
    j.error = why(wec, QT_TRANSLATE_NOOP("Messages", "asking the proxy for a tunnel"));
    co_return false;
  }
  std::string answer;
  std::array<char, 1> byte{};
  while (!head_end(answer))
  {
    auto [rec2, n] =
      co_await corosio::timeout(socket->read_some(capy::mutable_buffer(byte.data(), byte.size())), left(j));
    if (rec2 || n == 0)
    {
      j.error = rec2 ? why(rec2, QT_TRANSLATE_NOOP("Messages", "the proxy's answer"))
                     : std::string{QT_TRANSLATE_NOOP("Messages", "the proxy closed the connection")};
      co_return false;
    }
    answer.push_back(byte[0]);
    if (answer.size() > std::size_t{16} * 1024)
    {
      j.error = QT_TRANSLATE_NOOP("Messages", "the proxy's answer is too long");
      co_return false;
    }
  }
  auto head = parse_head(answer);
  if (!head)
  {
    j.error = std::format(QT_TRANSLATE_NOOP("Messages", "the proxy: {}"), head.error());
    co_return false;
  }
  if (auto opened = tunnel_opened(*head); !opened)
  {
    j.error = opened.error();
    co_return false;
  }
  co_return true;
}

/// Require TLS 1.3 and check the server against the system's trusted roots
/// and any the rules add. Sets `j.error` and returns false on failure.
bool set_up_tls(corosio::tls_context& tls, Job& j)
{
  if (auto ec = tls.set_min_protocol_version(corosio::tls_version::tls_1_3); ec)
  {
    j.error = std::format(QT_TRANSLATE_NOOP("Messages", "TLS 1.3: {}"), ec.message());
    return false;
  }
  if (const auto bad = trust_system_roots(tls))
  {
    j.error = *bad;
    return false;
  }
  if (!j.rules.extra_roots.empty())
    if (auto ec = tls.add_certificate_authority(j.rules.extra_roots); ec)
    {
      j.error = std::format(QT_TRANSLATE_NOOP("Messages", "trusted roots: {}"), ec.message());
      return false;
    }
  if (auto ec = tls.set_verify_mode(corosio::tls_verify_mode::peer); ec)
  {
    j.error = std::format(QT_TRANSLATE_NOOP("Messages", "TLS: {}"), ec.message());
    return false;
  }
  return true;
}

/// How much of the response has been read.
struct Reading
{
  /// The head, until it is whole.
  std::string pending;
  std::optional<Head> head;
  std::optional<std::uint64_t> total;
  bool chunks{false};
  Unchunk unchunk;
};

/// Write, hash and count a piece of the body. Sets `j.error` and returns
/// false if the file grows too large or cannot be written.
bool keep(Job& j, const std::optional<std::uint64_t>& total, std::string_view body)
{
  if (body.empty())
    return true;
  if (j.size + body.size() > j.rules.max_bytes)
  {
    j.error = std::format(QT_TRANSLATE_NOOP("Messages", "larger than {} bytes"), j.rules.max_bytes);
    return false;
  }
  j.out.write(body.data(), static_cast<std::streamsize>(body.size()));
  if (!j.out)
  {
    j.error = QT_TRANSLATE_NOOP("Messages", "the file could not be written");
    return false;
  }
  j.sha.update(body);
  j.size += body.size();
  if (j.progress)
    j.progress(j.size, total);
  return true;
}

/// Take a piece of the body, decoding chunks if needed. Returns false when
/// reading ends here.
bool take_body(Job& j, Reading& r, std::string_view got)
{
  if (!r.chunks)
    return keep(j, r.total, got);
  auto body = r.unchunk.feed(got);
  if (!body)
  {
    j.error = body.error();
    return false;
  }
  return keep(j, r.total, *body);
}

/// Whether to read the body after `head`, recording its length and chunking
/// in `r`. A redirect sets `j.next`; a status other than 200 or a body
/// too large sets `j.error`.
bool body_wanted(Job& j, Reading& r, const Head& head)
{
  auto to = redirect(head, j.url, j.rules.hosts);
  if (!to)
  {
    j.error = to.error();
    return false;
  }
  if (*to)
  {
    j.next = std::move(**to);
    return false;
  }
  if (head.status != 200)
  {
    j.error = std::format(QT_TRANSLATE_NOOP("Messages", "the server answered {}"), head.status);
    return false;
  }
  r.total = content_length(head);
  r.chunks = chunked(head);
  if (r.total && *r.total > j.rules.max_bytes)
  {
    j.error = std::format(QT_TRANSLATE_NOOP("Messages", "{} bytes, more than {}"), *r.total, j.rules.max_bytes);
    return false;
  }
  return true;
}

/// Add `got` to the head. Once the head is whole, parse it and take what
/// follows as the body. Returns false when reading ends here.
bool read_head(Job& j, Reading& r, std::string_view got)
{
  r.pending.append(got);
  if (const auto end = head_end(r.pending))
  {
    auto parsed = parse_head(std::string_view{r.pending}.substr(0, *end));
    if (!parsed)
    {
      j.error = parsed.error();
      return false;
    }
    const Head& head = r.head.emplace(std::move(*parsed));
    if (!body_wanted(j, r, head))
      return false;
    if (!take_body(j, r, std::string_view{r.pending}.substr(*end)))
      return false;
    r.pending.clear();
  }
  else if (r.pending.size() > std::size_t{64} * 1024)
  {
    j.error = QT_TRANSLATE_NOOP("Messages", "a response head too long");
    return false;
  }
  return true;
}

/// Read the head, then write the body to the file.
capy::task<void> Job::read_response()
{
  Job& j = *this;
  Reading r;
  std::array<char, std::size_t{1} << 16u> buf{};
  for (;;)
  {
    auto [ec, n] = co_await corosio::timeout(secure->read_some(capy::mutable_buffer(buf.data(), buf.size())), left(j));
    const std::string_view got{buf.data(), n};
    if (!r.head)
    {
      if (!read_head(j, r, got))
        co_return;
    }
    else if (!take_body(j, r, got))
    {
      co_return;
    }
    if (r.head && r.chunks && r.unchunk.done())
      break;
    if (r.head && r.total && j.size >= *r.total)
      break;
    if (ec)
    {
      if (ec == capy::cond::eof && r.head && !r.chunks && !r.total)
        break; // ends with the connection
      j.error = ec == capy::cond::eof ? std::string{QT_TRANSLATE_NOOP("Messages", "the connection ended early")}
                                      : why(ec, QT_TRANSLATE_NOOP("Messages", "reading the file"));
      co_return;
    }
  }
  if (r.total && j.size != *r.total)
    j.error = std::format(QT_TRANSLATE_NOOP("Messages", "{} bytes of {}"), j.size, *r.total);
}

capy::task<void> Job::request()
{
  Job& j = *this;
  const capy::executor_ref ex = co_await capy::this_coro::executor;
  // Connect to the proxy if there is one, else to the host.
  const std::string host = j.proxy ? j.proxy->host : j.url.host;
  const std::uint16_t port = j.proxy ? j.proxy->port : j.url.port;
  corosio::resolver resolver(ex.context());
  auto [rec, endpoints] = co_await corosio::timeout(resolver.resolve(host, std::to_string(port)), left(j));
  if (rec)
  {
    j.error = why(rec, j.proxy ? std::format(QT_TRANSLATE_NOOP("Messages", "looking up the proxy {}"), host)
                               : std::format(QT_TRANSLATE_NOOP("Messages", "looking up {}"), host));
    co_return;
  }
  socket = std::make_unique<corosio::tcp_socket>(ex.context());
  if (!co_await connect_to(std::move(endpoints), host))
    co_return;
  if (j.proxy && !co_await open_tunnel())
    co_return;

  if (!set_up_tls(tls, j))
    co_return;
  secure = std::make_unique<corosio::openssl_stream>(socket.get(), tls);
  secure->set_hostname(j.url.host);
  if (auto [hec] = co_await corosio::timeout(secure->handshake(corosio::tls_role::client), left(j)); hec)
  {
    j.error = why(hec, std::format(QT_TRANSLATE_NOOP("Messages", "a secure connection to {}"), j.url.host));
    co_return;
  }

  const std::string ask = std::format("GET {} HTTP/1.1\r\nHost: {}\r\nUser-Agent: beamer-builder\r\nAccept: */*\r\n"
                                      "Accept-Encoding: identity\r\nConnection: close\r\n\r\n",
                                      j.url.target, j.url.host);
  if (const std::error_code wec = co_await write_all(true, ask); wec)
  {
    j.error = why(wec, QT_TRANSLATE_NOOP("Messages", "sending the request"));
    co_return;
  }
  co_await read_response();
}

/// The proxy for `at`: the rules' own, where empty means none, or else the
/// one `proxy_for` chooses.
std::expected<std::optional<Proxy>, std::string> proxy_through(const FetchRules& rules, const Url& at)
{
  if (!rules.proxy)
    return proxy_for(at);
  if (rules.proxy->empty())
    return std::nullopt;
  auto p = parse_proxy(*rules.proxy);
  if (!p)
    return std::unexpected(p.error());
  return std::optional<Proxy>{std::move(*p)};
}

} // namespace

std::string sha256_hex(std::string_view bytes)
{
  Sha256 s;
  s.update(bytes);
  return s.hex();
}

Task<std::expected<Fetched, std::string>> fetch_task(std::string url, std::filesystem::path to, FetchRules rules,
                                                     FetchProgress progress)
{
  const std::stop_token stop = co_await capy::this_coro::stop_token;
  auto first = parse_url(url);
  if (!first)
    co_return std::unexpected(first.error());
  if (!std::ranges::contains(rules.hosts, first->host))
    co_return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "{} is not a host we download from"), first->host));
  const auto deadline = std::chrono::steady_clock::now() + rules.limit;
  Url at = std::move(*first);
  auto fail = [&](std::string why) -> std::expected<Fetched, std::string> {
    std::error_code ec;
    std::filesystem::remove(to, ec);
    return std::unexpected(std::move(why));
  };
  for (int hop = 0; hop <= rules.max_redirects; ++hop)
  {
    std::ofstream out{to, std::ios::binary | std::ios::trunc};
    if (!out)
      co_return fail(std::format(QT_TRANSLATE_NOOP("Messages", "{}: cannot be written"), to.string()));
    Sha256 sha;
    // Chosen per hop, since a redirect may lead to a host the exceptions name.
    auto p = proxy_through(rules, at);
    if (!p)
      co_return fail(p.error());
    Job j{.url = at,
          .proxy = std::move(*p),
          .rules = rules,
          .progress = progress,
          .out = out,
          .sha = sha,
          .deadline = deadline};
    co_await j.request();
    out.close();
    if (stop.stop_requested())
      co_return fail(QT_TRANSLATE_NOOP("Messages", "stopped"));
    if (!j.error.empty())
      co_return fail(std::format("{}: {}", at.host, j.error));
    if (j.next)
    {
      at = std::move(*j.next);
      continue;
    }
    if (!out)
      co_return fail(std::format(QT_TRANSLATE_NOOP("Messages", "{}: cannot be written"), to.string()));
    co_return Fetched{j.size, sha.hex(), std::format("https://{}{}", at.host, at.target)};
  }
  co_return fail(QT_TRANSLATE_NOOP("Messages", "too many redirects"));
}

std::expected<std::optional<Proxy>, std::string> proxy_for(const Url& to)
{
  return choose_proxy(to, [](std::string_view name) { return os::env(std::string{name}.c_str()); }, system_proxy());
}

std::expected<Fetched, std::string> fetch(std::string_view url, const std::filesystem::path& to,
                                          const FetchRules& rules, const FetchProgress& progress, std::stop_token stop)
{ return run_blocking(fetch_task(std::string{url}, to, rules, progress), std::move(stop)); }

} // namespace deck::engine
