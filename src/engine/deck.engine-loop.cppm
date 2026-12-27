// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:loop
//
// One event loop for work that waits, such as running programs, the
// download and a session's builds. The loop is a Corosio `io_context` run
// on one thread, so its tasks never run at the same time.
//
// Capy's and Corosio's headers stay in the global module fragment, so other
// modules can `co_await` tasks without including either library.
module;

#include <boost/capy/ex/async_waker.hpp>
#include <boost/capy/ex/run.hpp>
#include <boost/capy/ex/run_async.hpp>
#include <boost/capy/ex/this_coro.hpp>
#include <boost/capy/task.hpp>
#include <boost/corosio/io_context.hpp>
#include <boost/corosio/timeout.hpp>

export module deck.engine:loop;

import std;

export namespace deck::engine
{

/// A piece of work that can wait without holding a thread. It starts when
/// awaited, or when started on a `Loop`. A stop request on the token it
/// was started with reaches what it awaits.
template<class T = void>
using Task = boost::capy::task<T>;

/// An event loop, run by one thread at a time.
class Loop
{
public:
  Loop();
  ~Loop();
  Loop(const Loop&) = delete;
  Loop& operator=(const Loop&) = delete;

  /// Start `task` on this loop, with `stop` as its stop token. Callable
  /// from any thread; the task runs on the thread in `run`.
  void start(Task<void> task, std::stop_token stop = {});

  /// Run until there is no work left.
  void run();

private:
  boost::corosio::io_context ioc_{1};
};

/// Run `task` to its end on a loop of its own, on the calling thread, for
/// callers that block.
template<class T>
  requires std::is_void_v<T> || std::move_constructible<T>
T run_blocking(Task<T> task, std::stop_token stop = {})
{
  boost::corosio::io_context ioc{1};
  if constexpr (std::is_void_v<T>)
  {
    boost::capy::run_async(ioc.get_executor(), std::move(stop))(std::move(task));
    ioc.run();
  }
  else
  {
    std::optional<T> out;
    boost::capy::run_async(ioc.get_executor(), std::move(stop),
                           [&out](T v) { out.emplace(std::move(v)); })(std::move(task));
    ioc.run();
    return std::move(*out);
  }
}

/// The stop token the awaiting task was started with.
inline Task<std::stop_token> stop_token() { co_return co_await boost::capy::this_coro::stop_token; }

/// Await `task` with `stop` as its stop token instead of the awaiting
/// task's, so only `stop` ends it.
template<class T>
  requires std::is_void_v<T> || std::move_constructible<T>
Task<T> with_stop(std::stop_token stop, Task<T> task)
{
  if constexpr (std::is_void_v<T>)
    co_await boost::capy::run(std::move(stop))(std::move(task));
  else
    co_return co_await boost::capy::run(std::move(stop))(std::move(task));
}

/// Wakes one waiting task from any thread. Wakes that come before the wait,
/// or several at once, count as one.
class Waker
{
public:
  Waker() = default;
  Waker(const Waker&) = delete;
  Waker& operator=(const Waker&) = delete;

  /// Callable from any thread.
  void wake() { waker_.wake(); }

  /// Wait for a wake, at most until `deadline`. False when the deadline
  /// passed or the task was stopped.
  Task<bool> wait(std::optional<std::chrono::steady_clock::time_point> deadline = {})
  {
    if (!deadline)
    {
      auto [ec] = co_await waker_.wait();
      co_return !ec;
    }
    auto [ec] = co_await boost::corosio::timeout(waker_.wait(), *deadline);
    co_return !ec;
  }

private:
  boost::capy::async_waker waker_;
};

} // namespace deck::engine

namespace deck::engine
{

// Not `= default`: MSVC emits a defaulted out-of-class constructor in every
// module that constructs a Loop, and the link fails on the duplicates.
Loop::Loop() {}

Loop::~Loop() { ioc_.stop(); }

void Loop::start(Task<void> task, std::stop_token stop)
{ boost::capy::run_async(ioc_.get_executor(), std::move(stop))(std::move(task)); }

void Loop::run() { ioc_.run(); }

} // namespace deck::engine
