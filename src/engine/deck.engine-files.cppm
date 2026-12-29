// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:files
//
// Reading and saving the deck's own files, whole and as bytes. Nothing is
// re-encoded and line endings are left alone.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.engine:files;

import std;
import :os;
import :faults;

export namespace deck::engine
{

/// The whole file as bytes, exactly as stored.
[[nodiscard]] std::expected<std::string, std::string> read_file(const std::filesystem::path& path)
{
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "{}: not a file"), path.string()));
  std::ifstream in(path, std::ios::binary);
  if (failing(Fault::read, path))
    in.setstate(std::ios::failbit);
  if (!in)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "{}: cannot open"), path.string()));
  std::string bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  if (in.bad())
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "{}: read failed"), path.string()));
  return bytes;
}

/// `read_file`, or nothing if it cannot be read.
[[nodiscard]] std::optional<std::string> read_or_none(const std::filesystem::path& path)
{
  auto bytes = read_file(path);
  if (!bytes)
    return std::nullopt;
  return std::move(*bytes);
}

/// Paths to and from UTF-8. On Windows a plain string would be read in the
/// system's code page.
[[nodiscard]] std::filesystem::path from_utf8(std::string_view s)
{ return std::filesystem::path{std::u8string{s.begin(), s.end()}}; }
[[nodiscard]] std::string to_utf8(const std::filesystem::path& p)
{
  const std::u8string u = p.u8string();
  return std::string{u.begin(), u.end()};
}

/// Rename `temp` over `target`. Windows refuses while another program has
/// `target` open, as a reader or a virus scanner does for a moment, so the
/// rename is tried again for up to a second.
void rename_over(const std::filesystem::path& temp, const std::filesystem::path& target, std::error_code& ec)
{
  std::filesystem::rename(temp, target, ec);
#if defined(_WIN32)
  for (int tries = 0; ec == std::errc::permission_denied && tries < 50; ++tries)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
    std::filesystem::rename(temp, target, ec);
  }
#endif
}

/// Replace a file's contents by writing a new file beside it and renaming
/// it over the old one, so a failure never leaves half a file. A symbolic
/// link is written through and stays a link.
[[nodiscard]] std::expected<void, std::string> write_file(const std::filesystem::path& path, std::string_view bytes)
{
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::path target = path;
  if (fs::is_symlink(path, ec))
  {
    target = fs::canonical(path, ec);
    if (ec)
      return std::unexpected(
        std::format(QT_TRANSLATE_NOOP("Messages", "{}: broken link: {}"), path.string(), ec.message()));
  }
  fs::path temp = target;
  temp += ".deck-new";
  auto fail = [&](std::string why) -> std::expected<void, std::string> {
    std::error_code ignored;
    fs::remove(temp, ignored);
    return std::unexpected(std::move(why));
  };
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    // Closed before `fail` removes it: Windows does not remove a file
    // that is open, and the temporary file would be left.
    if (failing(Fault::create, target))
      out.setstate(std::ios::failbit);
    if (!out)
    {
      out.close();
      return fail(std::format(QT_TRANSLATE_NOOP("Messages", "{}: cannot create"), target.string()));
    }
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.flush();
    if (failing(Fault::write, target))
      out.setstate(std::ios::badbit);
    if (!out)
    {
      out.close();
      return fail(std::format(QT_TRANSLATE_NOOP("Messages", "{}: write failed"), target.string()));
    }
  }
  if (failing(Fault::flush, target) || !os::flush_to_disk(temp))
    return fail(std::format(QT_TRANSLATE_NOOP("Messages", "{}: flush failed"), target.string()));
  const fs::file_status old = fs::status(target, ec);
  if (!ec && fs::exists(old))
  {
    fs::permissions(temp, old.permissions(), ec);
    if (ec)
      return fail(std::format(QT_TRANSLATE_NOOP("Messages", "{}: permissions: {}"), temp.string(), ec.message()));
  }
  if (failing(Fault::rename, target))
    ec = std::make_error_code(std::errc::permission_denied);
  else
    rename_over(temp, target, ec);
  if (ec)
    return fail(std::format("{}: {}", target.string(), ec.message()));
  // On POSIX the rename survives a crash only once the folder is flushed.
  os::flush_to_disk(target.parent_path());
  return {};
}

/// Write new files and folders into `folder`, with paths relative to it.
/// Nothing is written if any of the files is already there, so a new deck
/// never replaces one.
[[nodiscard]] std::expected<void, std::string>
create_files(const std::filesystem::path& folder, std::span<const std::pair<std::filesystem::path, std::string>> files,
             std::span<const std::filesystem::path> folders = {})
{
  namespace fs = std::filesystem;
  std::error_code ec;
  for (const auto& [path, bytes] : files)
  {
    if (path.is_absolute() || path.lexically_normal().string().starts_with(".."))
      return std::unexpected(
        std::format(QT_TRANSLATE_NOOP("Messages", "{}: not inside the deck's folder"), path.string()));
    if (fs::exists(folder / path, ec))
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "{} is already there; nothing was written"),
                                         (folder / path).string()));
  }
  for (const fs::path& f : folders)
  {
    fs::create_directories(folder / f, ec);
    if (ec)
      return std::unexpected(std::format("{}: {}", (folder / f).string(), ec.message()));
  }
  for (const auto& [path, bytes] : files)
  {
    fs::create_directories((folder / path).parent_path(), ec);
    if (ec)
      return std::unexpected(std::format("{}: {}", (folder / path).parent_path().string(), ec.message()));
    if (auto written = write_file(folder / path, bytes); !written)
      return std::unexpected(written.error());
  }
  return {};
}

/// Why a save did not happen.
struct SaveRefused
{
  enum class Reason : std::uint8_t
  {
    changed_outside, // the file on disk is not what was read
    failed,          // reading or writing failed
  };
  Reason reason{Reason::failed};
  std::string message;
};

/// Save `bytes` to `path` only if the file still holds `as_read`, the bytes
/// the deck read. Otherwise it was changed outside the app, and the user
/// decides. Unchanged bytes are not written.
[[nodiscard]] std::expected<void, SaveRefused> save(const std::filesystem::path& path, std::string_view as_read,
                                                    std::string_view bytes)
{
  using Reason = SaveRefused::Reason;
  auto on_disk = read_file(path);
  if (!on_disk)
    return std::unexpected(SaveRefused{Reason::failed, on_disk.error()});
  if (*on_disk != as_read)
    return std::unexpected(
      SaveRefused{Reason::changed_outside,
                  std::format(QT_TRANSLATE_NOOP("Messages", "{}: changed on disk since it was read"), path.string())});
  if (bytes == as_read)
    return {};
  if (auto written = write_file(path, bytes); !written)
    return std::unexpected(SaveRefused{Reason::failed, written.error()});
  return {};
}

/// The files of `as_read` that changed on disk or are gone. Watching files
/// relies on this check, and on it alone when no notification arrives.
[[nodiscard]] std::vector<std::filesystem::path>
changed_on_disk(const std::map<std::filesystem::path, std::string>& as_read)
{
  std::vector<std::filesystem::path> out;
  for (const auto& [path, bytes] : as_read)
  {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size != bytes.size())
    {
      out.push_back(path);
      continue;
    }
    const auto now = read_file(path);
    if (!now || *now != bytes)
      out.push_back(path);
  }
  return out;
}

} // namespace deck::engine
