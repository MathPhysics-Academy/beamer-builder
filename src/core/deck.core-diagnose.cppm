// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.core:diagnose: tracing, rule checks, and a last chance to save when
// the program stops unexpectedly.
//
// `trace` writes a line to stderr for each step in the areas `DECK_TRACE`
// names ("session,compile" or "all"). It shows where a stuck build stopped,
// in tests and on a user's machine, and costs one flag test when off.
//
// `require` checks a rule the code depends on. Debug builds stop at a broken
// rule and say where; release builds skip the check but still evaluate the
// condition, so keep it cheap.
//
// When the program stops unexpectedly, the registered "last words" run
// first, so the session can save unsaved edits beside the deck's files.
//
// This is deck.core's only output, and it goes to stderr.
module;
// SIGABRT and SIG_DFL are macros, which `import std` does not give.
#if defined(_WIN32)
#include <csignal>
#endif

export module deck.core:diagnose;

import std;
import :config;

export namespace deck
{

/// The value of the environment variable `name`, if set. Every reader of
/// the environment goes through here.
[[nodiscard]] std::optional<std::string> environment(const char* name);

/// Whether `DECK_TRACE` names `area` (or says "all" or "1").
[[nodiscard]] bool tracing(std::string_view area);

namespace detail
{
void trace_line(std::string_view area, std::string_view text);
[[noreturn]] void broken_rule(std::string_view rule, const std::source_location& where);
} // namespace detail

/// Run `words` if the program stops unexpectedly, on whichever thread stops
/// it. Other threads may be anywhere, so `words` should take only its own
/// locks and give up on one it cannot get. `forget_last_words` removes them.
[[nodiscard]] std::uint64_t add_last_words(std::function<void()> words);
void forget_last_words(std::uint64_t id);

/// Say `why` on stderr, run the last words, and stop the program. If two
/// threads stop at once, the second waits for the first.
[[noreturn]] void stop_unexpectedly(std::string_view why);

/// An exception nothing caught, or anything else that ends in
/// `std::terminate`, stops the program through `stop_unexpectedly`.
void stop_on_uncaught();

/// One line on stderr for `area` when `DECK_TRACE` names it.
template<class... Args>
  requires(std::formattable<std::remove_cvref_t<Args>, char> && ...)
void trace(std::string_view area, std::format_string<Args...> form, Args&&... args)
{
  if (!tracing(area))
    return;
  detail::trace_line(area, std::format(form, std::forward<Args>(args)...));
}

/// Stop the program, in a debug build, when `rule` does not hold.
inline void require([[maybe_unused]] bool holds, [[maybe_unused]] std::string_view rule,
                    [[maybe_unused]] const std::source_location& where = std::source_location::current())
{
  if constexpr (config::is_debug)
  {
    if (!holds)
      detail::broken_rule(rule, where);
  }
}

} // namespace deck

namespace deck
{

namespace
{

/// The areas `DECK_TRACE` names, read once.
const std::vector<std::string>& traced_areas()
{
  static const std::vector<std::string> areas = [] {
    std::vector<std::string> out;
    const std::optional<std::string> value = environment("DECK_TRACE");
    if (!value)
      return out;
    for (auto part : std::string_view{*value} | std::views::split(','))
    {
      std::string area{part.begin(), part.end()};
      if (!area.empty())
        out.push_back(std::move(area));
    }
    return out;
  }();
  return areas;
}

/// A small number for the calling thread, in the order threads first trace.
int thread_number()
{
  static std::atomic<int> next{1};
  thread_local const int number = next.fetch_add(1);
  return number;
}

const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

struct LastWords
{
  std::timed_mutex mutex;
  std::uint64_t next{1};
  std::map<std::uint64_t, std::function<void()>> words;
};

LastWords& last_words()
{
  static LastWords l;
  return l;
}

} // namespace

std::optional<std::string> environment(const char* name)
{
  // getenv is safe while nothing changes the environment, and nothing here
  // does: there is no setenv, putenv or qputenv in src/ or tools/.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996) // MSVC calls getenv unsafe for the same reason
#endif
  if (const char* v = std::getenv(name)) // NOLINT(concurrency-mt-unsafe)
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
    return std::string{v};
  return std::nullopt;
}

bool tracing(std::string_view area)
{
  return std::ranges::any_of(traced_areas(), [&](const std::string& a) { return a == area || a == "all" || a == "1"; });
}

std::uint64_t add_last_words(std::function<void()> words)
{
  LastWords& l = last_words();
  const std::scoped_lock lock{l.mutex};
  const std::uint64_t id = l.next++;
  l.words.emplace(id, std::move(words));
  return id;
}

void forget_last_words(std::uint64_t id)
{
  LastWords& l = last_words();
  const std::scoped_lock lock{l.mutex};
  l.words.erase(id);
}

namespace
{

/// End the program. The SIGABRT handler goes first, or abort would come
/// back here through it on Windows.
[[noreturn]] void end_program()
{
#if defined(_WIN32)
  std::signal(SIGABRT, SIG_DFL);
#endif
  std::abort();
}

} // namespace

void stop_unexpectedly(std::string_view why)
{
  static std::atomic_flag stopping;
  if (stopping.test_and_set())
  {
    // Another thread is saying its last words; it stops the program.
    std::this_thread::sleep_for(std::chrono::seconds{30});
    end_program();
  }
  std::cerr << std::format("deck: stopped unexpectedly: {}\n", why) << std::flush;
  LastWords& l = last_words();
  std::vector<std::function<void()>> words;
  if (std::unique_lock lock{l.mutex, std::defer_lock}; lock.try_lock_for(std::chrono::seconds{1}))
    for (const auto& [id, w] : l.words)
      words.push_back(w);
  for (const std::function<void()>& w : words)
  {
    try
    {
      w();
    }
    catch (...)
    {
      // Nothing more can be done for this one; the others still run.
      continue;
    }
  }
  end_program();
}

void stop_on_uncaught()
{
  std::set_terminate([] {
    std::string why = "std::terminate was called";
    if (const std::exception_ptr e = std::current_exception())
    {
      try
      {
        std::rethrow_exception(e);
      }
      catch (const std::exception& x)
      {
        why = std::format("an exception nothing caught: {}", x.what());
      }
      catch (...)
      {
        why = "an exception nothing caught";
      }
    }
    stop_unexpectedly(why);
  });
#if defined(_WIN32)
  // MSVC keeps a terminate handler per thread, so threads started after this
  // would skip the last words. Terminate ends in abort, and the SIGABRT
  // handler covers the whole process.
  std::signal(SIGABRT, [](int) { stop_unexpectedly("the program was aborted"); });
#endif
}

namespace detail
{

void trace_line(std::string_view area, std::string_view text)
{
  const auto since = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started);
  // One write per line, so lines from several threads do not interleave.
  const std::string line = std::format("[deck {}.{:03}s t{} {}] {}\n", since.count() / 1000, since.count() % 1000,
                                       thread_number(), area, text);
  std::cerr << line << std::flush;
}

void broken_rule(std::string_view rule, const std::source_location& where)
{
  const std::string line = std::format("deck: a rule is broken: {}\n  at {}:{} in {}\n", rule, where.file_name(),
                                       where.line(), where.function_name());
  std::cerr << line << std::flush;
  stop_unexpectedly("a rule is broken");
}

} // namespace detail

} // namespace deck
