// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:shadow
//
// The copy of a deck's folder that TeX compiles, so unsaved edits can be
// built. Each file appears at the same relative place, as a link to the
// original or, if it has unsaved edits, as a real file with the edited
// bytes. Relative names such as `\import{../frame2/}{…}` then resolve as in
// the original; TeX's search path cannot help, since it skips names that
// start with `./` or `../`.
//
// Links are symbolic where the system allows, otherwise hard links, and
// copies as the last resort.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.engine:shadow;

import std;
import deck.core;

export namespace deck::engine
{

struct Shadow
{
  /// The deck's folder, absolute. Every file below it is mirrored.
  std::filesystem::path source;
  /// The copy, absolute. Nothing else writes there.
  std::filesystem::path dir;
};

struct ShadowSync
{
  std::size_t files{0};   // files in the copy
  std::size_t changed{0}; // entries created, replaced or removed
};

/// The folder that holds all of `files` (absolute, normalized).
[[nodiscard]] std::filesystem::path common_folder(std::span<const std::filesystem::path> files)
{
  std::filesystem::path out;
  bool first = true;
  for (const auto& f : files)
  {
    const std::filesystem::path dir = std::filesystem::absolute(f).lexically_normal().parent_path();
    if (first)
    {
      out = dir;
      first = false;
      continue;
    }
    std::filesystem::path common;
    auto a = out.begin();
    auto b = dir.begin();
    for (; a != out.end() && b != dir.end() && *a == *b; ++a, ++b)
      common /= *a;
    out = common;
  }
  return out;
}

/// Where a file of the deck's folder sits in the copy.
[[nodiscard]] std::filesystem::path in_shadow(const Shadow& s, const std::filesystem::path& p)
{ return s.dir / std::filesystem::absolute(p).lexically_normal().lexically_relative(s.source); }

namespace detail
{

namespace fs = std::filesystem;

/// Whether `rel`, a path made relative to a folder, names something in it.
[[nodiscard]] bool inside(const fs::path& rel) { return !rel.empty() && *rel.begin() != ".."; }

/// Whether the walk skips the entry at `it`: hidden entries, and the copy
/// with everything in it. A skipped folder is not entered.
[[nodiscard]] bool not_mirrored(const Shadow& s, fs::recursive_directory_iterator& it, std::error_code& ec)
{
  const fs::path& p = it->path();
  if (!p.filename().string().starts_with('.') && !inside(p.lexically_relative(s.dir)) && p != s.dir)
    return false;
  if (it->is_directory(ec))
    it.disable_recursion_pending();
  return true;
}

/// The error for a deck folder with more than `max_files` files.
[[nodiscard]] std::string too_many_files(const Shadow& s, std::size_t max_files)
{
  return std::format(QT_TRANSLATE_NOOP("Messages", "{} holds more than {} files, too many to mirror for a build"),
                     s.source.string(), max_files);
}

[[nodiscard]] bool same_bytes(const fs::path& a, std::string_view bytes)
{
  std::error_code ec;
  if (fs::file_size(a, ec) != bytes.size() || ec)
    return false;
  std::ifstream in(a, std::ios::binary);
  const std::string have{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  return have == bytes;
}

[[nodiscard]] bool same_file_bytes(const fs::path& a, const fs::path& b)
{
  std::ifstream in(b, std::ios::binary);
  const std::string have{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  return same_bytes(a, have);
}

/// Make `dst` show `src`. True if anything changed.
[[nodiscard]] std::expected<bool, std::string> place_link(const fs::path& src, const fs::path& dst, bool directory)
{
  std::error_code ec;
  const fs::file_status here = fs::symlink_status(dst, ec);
  if (fs::is_symlink(here))
  {
    if (fs::read_symlink(dst, ec) == src && !ec)
      return false;
  }
  else if (!directory && fs::is_regular_file(here))
  {
    if (fs::equivalent(src, dst, ec) && !ec)
      return false; // hard link
    if (same_file_bytes(dst, src))
      return false; // a copy that is current
  }
  if (fs::exists(here))
    fs::remove_all(dst, ec);
  if (directory)
  {
    fs::create_directory_symlink(src, dst, ec);
  }
  else
  {
    fs::create_symlink(src, dst, ec);
    if (ec)
      fs::create_hard_link(src, dst, ec);
    if (ec)
      fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
  }
  if (ec)
    return std::unexpected(std::format("{}: {}", dst.string(), ec.message()));
  return true;
}

/// Make `dst` a real file holding `bytes`. True if anything changed.
[[nodiscard]] std::expected<bool, std::string> place_bytes(const fs::path& dst, std::string_view bytes)
{
  std::error_code ec;
  const fs::file_status here = fs::symlink_status(dst, ec);
  if (fs::is_regular_file(here) && same_bytes(dst, bytes))
  {
    // Writing through a hard link would change the original, so replace it.
    if (fs::hard_link_count(dst, ec) == 1)
      return false;
  }
  if (fs::exists(here))
    fs::remove_all(dst, ec);
  fs::create_directories(dst.parent_path(), ec);
  std::ofstream out(dst, std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  out.close();
  if (!out)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "{}: write failed"), dst.string()));
  return true;
}

} // namespace detail

/// The original of a file in the copy, if it is in the copy. TeX may give
/// the resolved path, such as /private/var for /var on macOS, so links are
/// resolved when the names do not match as written.
[[nodiscard]] std::optional<std::filesystem::path> to_source(const Shadow& s, const std::filesystem::path& p)
{
  namespace fs = std::filesystem;
  fs::path rel = fs::absolute(p).lexically_normal().lexically_relative(s.dir);
  if (!detail::inside(rel))
  {
    std::error_code ec;
    const fs::path real_dir = fs::weakly_canonical(s.dir, ec);
    if (ec)
      return std::nullopt;
    rel = fs::absolute(p).lexically_normal().lexically_relative(real_dir);
    if (!detail::inside(rel))
    {
      const fs::path real_p = fs::weakly_canonical(p, ec);
      if (ec)
        return std::nullopt;
      rel = real_p.lexically_relative(real_dir);
    }
  }
  if (!detail::inside(rel))
    return std::nullopt;
  return (s.source / rel).lexically_normal();
}

} // namespace deck::engine

namespace deck::engine::detail
{

/// Count a placement in `out.changed` if it changed anything.
[[nodiscard]] std::expected<void, std::string> counted(std::expected<bool, std::string> r, ShadowSync& out)
{
  if (!r)
    return std::unexpected(r.error());
  if (*r)
    ++out.changed;
  return {};
}

/// Mirror the folder `p` at `dst`, as a link if it is one, else as a real
/// folder.
[[nodiscard]] std::expected<void, std::string> mirror_subfolder(const fs::path& p, const fs::path& dst, bool link,
                                                                ShadowSync& out)
{
  std::error_code ec;
  if (link)
    return counted(place_link(p, dst, true), out);
  if (!fs::is_directory(fs::symlink_status(dst, ec)))
  {
    fs::remove_all(dst, ec);
    fs::create_directory(dst, ec);
    ++out.changed;
  }
  return {};
}

/// Mirror the deck's folder, adding each path it places to `wanted`.
[[nodiscard]] std::expected<void, std::string> mirror_deck_folder(const Shadow& s, const Files& edited,
                                                                  std::size_t max_files, ShadowSync& out,
                                                                  std::set<fs::path>& wanted)
{
  std::error_code ec;
  fs::recursive_directory_iterator it(s.source, fs::directory_options::skip_permission_denied, ec);
  if (ec)
    return std::unexpected(std::format("{}: {}", s.source.string(), ec.message()));
  for (; it != fs::recursive_directory_iterator(); it.increment(ec))
  {
    if (ec)
      return std::unexpected(std::format("{}: {}", s.source.string(), ec.message()));
    if (not_mirrored(s, it, ec))
      continue;
    const fs::path& p = it->path();
    const fs::path rel = p.lexically_relative(s.source);
    const fs::path dst = s.dir / rel;
    wanted.insert(rel);
    const bool link = it->is_symlink(ec);
    if (it->is_directory(ec))
    {
      if (auto r = mirror_subfolder(p, dst, link, out); !r)
        return std::unexpected(r.error());
      continue;
    }
    if (++out.files > max_files)
      return std::unexpected(too_many_files(s, max_files));
    const auto e = edited.find(p.lexically_normal());
    auto r = e != edited.end() ? place_bytes(dst, e->second) : place_link(p, dst, false);
    if (auto c = counted(std::move(r), out); !c)
      return std::unexpected(c.error());
  }
  return {};
}

/// Write the edited files not yet on disk, adding each path to `wanted`.
[[nodiscard]] std::expected<void, std::string> write_new_files(const Shadow& s, const Files& edited, ShadowSync& out,
                                                               std::set<fs::path>& wanted)
{
  for (const auto& [path, bytes] : edited)
  {
    require(path.is_absolute() && path == path.lexically_normal(), "unsaved files are named by absolute, normal paths");
    const fs::path rel = fs::absolute(path).lexically_normal().lexically_relative(s.source);
    if (!inside(rel))
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "{}: outside the deck's folder {}"),
                                         path.string(), s.source.string()));
    if (wanted.contains(rel))
      continue;
    for (fs::path up = rel.parent_path(); !up.empty(); up = up.parent_path())
      wanted.insert(up);
    wanted.insert(rel);
    ++out.files;
    if (auto c = counted(place_bytes(s.dir / rel, bytes), out); !c)
      return std::unexpected(c.error());
  }
  return {};
}

/// Remove whatever else is in the copy.
void remove_stale(const Shadow& s, const std::set<fs::path>& wanted, ShadowSync& out)
{
  std::error_code ec;
  std::vector<fs::path> stale;
  for (auto in = fs::recursive_directory_iterator(s.dir, ec); in != fs::recursive_directory_iterator();
       in.increment(ec))
  {
    if (ec)
      break;
    const fs::path rel = in->path().lexically_relative(s.dir);
    if (wanted.contains(rel))
      continue;
    stale.push_back(in->path());
    if (in->is_directory(ec) && !in->is_symlink(ec))
      in.disable_recursion_pending();
  }
  for (const fs::path& p : stale)
  {
    fs::remove_all(p, ec);
    ++out.changed;
  }
}

} // namespace deck::engine::detail

export namespace deck::engine
{

/// Bring the copy up to date with the deck's folder and the unsaved bytes
/// in `edited`, keyed by absolute path. Hidden entries such as `.git` are
/// not mirrored, nor is the copy if it lies inside the folder. More than
/// `max_files` files means the folder is too broad, such as a home folder.
[[nodiscard]] std::expected<ShadowSync, std::string> sync_shadow(const Shadow& s, const Files& edited,
                                                                 std::size_t max_files = 20000)
{
  namespace fs = std::filesystem;
  ShadowSync out;
  std::error_code ec;
  // If the copy were the deck's folder or above it, clearing stale entries
  // would delete the deck.
  const fs::path from_copy = s.source.lexically_normal().lexically_relative(s.dir.lexically_normal());
  require(s.dir.is_absolute() && s.source.is_absolute() && !detail::inside(from_copy),
          "the copy is never the deck's folder or a folder above it");
  fs::create_directories(s.dir, ec);
  if (ec)
    return std::unexpected(std::format("{}: {}", s.dir.string(), ec.message()));

  std::set<fs::path> wanted; // relative paths that belong in the copy
  if (auto r = detail::mirror_deck_folder(s, edited, max_files, out, wanted); !r)
    return std::unexpected(r.error());
  if (auto r = detail::write_new_files(s, edited, out, wanted); !r)
    return std::unexpected(r.error());
  detail::remove_stale(s, wanted, out);
  return out;
}

/// 64-bit FNV-1a, stable across runs and machines, unlike `std::hash`.
[[nodiscard]] constexpr std::uint64_t stable_hash(std::string_view bytes, std::uint64_t h = 14695981039346656037ULL)
{
  for (const char c : bytes)
  {
    h ^= static_cast<unsigned char>(c);
    h *= 1099511628211ULL;
  }
  return h;
}

} // namespace deck::engine

namespace deck::engine::detail
{

/// One hash of `entries` in order, followed by their count.
[[nodiscard]] std::string entries_fingerprint(const std::map<fs::path, std::string>& entries)
{
  std::uint64_t h = stable_hash("");
  for (const auto& [rel, what] : entries)
  {
    h = stable_hash(rel.generic_string(), h);
    h = stable_hash(std::string_view{"\0", 1}, h);
    h = stable_hash(what, h);
    h = stable_hash(std::string_view{"\n", 1}, h);
  }
  return std::format("{:016x} {}", h, entries.size());
}

} // namespace deck::engine::detail

export namespace deck::engine
{

/// A hash of what a build of the copy would read, over the same files
/// `sync_shadow` mirrors. Files in `known` count by their bytes, others by
/// size and modification time, so touching one counts as a change. A
/// linked folder counts by its target, not its contents.
[[nodiscard]] std::expected<std::string, std::string> folder_fingerprint(const Shadow& s, const Files& known,
                                                                         std::size_t max_files = 20000)
{
  namespace fs = std::filesystem;
  std::error_code ec;
  // Sorted, so listing order does not matter.
  std::map<fs::path, std::string> entries;
  fs::recursive_directory_iterator it(s.source, fs::directory_options::skip_permission_denied, ec);
  if (ec)
    return std::unexpected(std::format("{}: {}", s.source.string(), ec.message()));
  for (; it != fs::recursive_directory_iterator(); it.increment(ec))
  {
    if (ec)
      return std::unexpected(std::format("{}: {}", s.source.string(), ec.message()));
    if (detail::not_mirrored(s, it, ec))
      continue;
    const fs::path& p = it->path();
    const fs::path rel = p.lexically_relative(s.source);
    if (it->is_symlink(ec))
    {
      entries.emplace(rel, "link " + fs::read_symlink(p, ec).string());
      continue;
    }
    if (it->is_directory(ec))
      continue;
    if (entries.size() >= max_files)
      return std::unexpected(detail::too_many_files(s, max_files));
    if (const auto e = known.find(p.lexically_normal()); e != known.end())
    {
      entries.emplace(rel, std::format("bytes {:x}", stable_hash(e->second)));
      continue;
    }
    const auto size = it->file_size(ec);
    const auto changed = it->last_write_time(ec).time_since_epoch().count();
    entries.emplace(rel, std::format("{} {}", size, changed));
  }
  // Unsaved new files, not on disk yet.
  for (const auto& [path, bytes] : known)
  {
    const fs::path rel = fs::absolute(path).lexically_normal().lexically_relative(s.source);
    if (detail::inside(rel))
      entries.try_emplace(rel, std::format("bytes {:x}", stable_hash(bytes)));
  }
  return detail::entries_fingerprint(entries);
}

} // namespace deck::engine
