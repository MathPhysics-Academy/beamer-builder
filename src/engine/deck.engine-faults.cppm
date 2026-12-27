// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:faults
//
// Failures made on purpose, for tests, such as a full disk or a program
// that cannot start. The engine asks `failing` at each step that can fail
// and then takes the same path as a real failure. Off unless a test turns
// it on, it costs one atomic load per step.
export module deck.engine:faults;

import std;

export namespace deck::engine
{

/// The steps that can be made to fail.
enum class Fault : std::uint8_t
{
  read,   // opening a file to read it
  create, // creating the file a save writes first
  write,  // writing its bytes (the disk full)
  flush,  // flushing it to the disk
  rename, // putting it in place of the old file
  start,  // starting a program
};

} // namespace deck::engine

namespace deck::engine::detail
{

inline constexpr std::size_t fault_kinds = 6;

// Per kind, how many steps until one fails, or 0 for off. Constant-
// initialized, so no thread can see it being made.
constinit std::array<std::atomic<int>, fault_kinds> countdown{};

struct Faults
{
  // Per kind, the only file or program whose steps count; empty for any.
  std::mutex mutex;
  std::array<std::filesystem::path, fault_kinds> only;
};

// Made by the first `fail` before it sets a countdown, and read only after
// one is set.
Faults& faults()
{
  static Faults f;
  return f;
}

} // namespace deck::engine::detail

export namespace deck::engine
{

/// Make the `nth` step of `kind` from now on fail once; 0 turns it off.
/// With `only`, only steps on that file or program count.
void fail(Fault kind, int nth = 1, std::filesystem::path only = {})
{
  detail::Faults& f = detail::faults();
  const auto k = std::to_underlying(kind);
  {
    const std::scoped_lock lock{f.mutex};
    f.only[k] = std::move(only).lexically_normal();
  }
  detail::countdown[k].store(std::max(nth, 0));
}

/// Whether this step of `kind` on `path` is to fail.
[[nodiscard]] bool failing(Fault kind, const std::filesystem::path& path)
{
  const auto k = std::to_underlying(kind);
  std::atomic<int>& left = detail::countdown[k];
  int n = left.load();
  if (n <= 0)
    return false;
  detail::Faults& f = detail::faults();
  {
    const std::scoped_lock lock{f.mutex};
    if (!f.only[k].empty() && f.only[k] != path.lexically_normal())
      return false;
  }
  while (n > 0)
  {
    if (left.compare_exchange_weak(n, n - 1))
      return n == 1;
  }
  return false;
}

} // namespace deck::engine
