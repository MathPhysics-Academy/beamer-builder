// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:moving
//
// Moving the data folder. Each copy is checked before the pointer file
// switches, so a failure part-way leaves the old folder whole and in use.
// Removing the old folder's files is a separate step, and files the app did
// not make are left and listed. Caches are not copied; they are rebuilt.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.engine:moving;

import std;
import :files;
import :folders;
import :settings;
import :shadow;
import deck.core;

export namespace deck::engine
{

/// One thing found in a data folder.
struct DataItem
{
  std::filesystem::path path;
  /// Total size of its files, not following links.
  std::uintmax_t bytes{0};
  /// Made by the app, so removed with the old folder.
  bool ours{false};
  /// Taken along by a move, as settings and presets are but the cache is not.
  bool copied{false};
};

struct DataSurvey
{
  std::vector<DataItem> items;
  /// What a move copies, in bytes.
  std::uintmax_t copied_bytes{0};
  /// A settings file is there.
  bool has_settings{false};
};

enum class MoveChoice : std::uint8_t
{
  /// Copy what is there into the new place.
  move,
  /// Leave it, and start with nothing in the new place.
  start_empty,
  /// The new place already holds our data: use that.
  use_existing,
};

struct MovePlan
{
  Folders from;
  /// The platform's folders, where the pointer file is kept.
  Folders defaults;
  /// The new folder, or empty to go back to the platform's folders.
  std::optional<std::filesystem::path> to;
  MoveChoice choice{MoveChoice::move};
};

namespace detail
{

namespace fs = std::filesystem;

/// What the app makes in each of its folders.
struct Known
{
  fs::path Folders::* folder;
  std::string_view name;
  bool copied;
};
inline constexpr std::array<Known, 4> known{{
  {&Folders::settings, "settings.toml", true},
  {&Folders::presets, "themes", true},
  {&Folders::presets, "tex", true},
  {&Folders::cache, "builds", false},
}};

[[nodiscard]] std::uintmax_t size_of(const fs::path& p)
{
  std::error_code ec;
  if (fs::is_symlink(p, ec))
    return 0;
  if (fs::is_regular_file(p, ec))
    return fs::file_size(p, ec);
  std::uintmax_t total = 0;
  for (auto it = fs::recursive_directory_iterator{p, ec}; !ec && it != fs::recursive_directory_iterator{};
       it.increment(ec))
    if (it->is_regular_file(ec) && !it->is_symlink(ec))
      total += it->file_size(ec);
  return total;
}

/// Whether `inner` is `outer` or inside it, comparing names only.
[[nodiscard]] bool within(const fs::path& inner, const fs::path& outer)
{ return inside(inner.lexically_normal().lexically_relative(outer.lexically_normal())); }

[[nodiscard]] std::vector<fs::path> distinct(const Folders& f)
{
  std::vector<fs::path> out;
  for (const fs::path& p : {f.settings, f.presets, f.cache})
    if (std::ranges::find(out, p.lexically_normal()) == out.end())
      out.push_back(p.lexically_normal());
  return out;
}

/// The same bytes in both files.
[[nodiscard]] bool same_bytes(const fs::path& a, const fs::path& b)
{
  std::ifstream x{a, std::ios::binary};
  std::ifstream y{b, std::ios::binary};
  if (!x || !y)
    return false;
  std::array<char, std::size_t{1} << 16u> p{};
  std::array<char, std::size_t{1} << 16u> q{};
  while (true)
  {
    x.read(p.data(), p.size());
    y.read(q.data(), q.size());
    const std::streamsize n = x.gcount();
    if (n != y.gcount() || !std::equal(p.begin(), p.begin() + n, q.begin()))
      return false;
    if (n == 0)
      return x.eof() && y.eof();
  }
}

/// Copy the file or folder `from` to `to`, which must not exist yet. Links
/// stay links, and each file is checked byte for byte once written.
[[nodiscard]] std::expected<void, std::string> copy_checked(const fs::path& from, const fs::path& to,
                                                            const std::function<void(std::uintmax_t)>& copied,
                                                            const std::stop_token& stop)
{
  std::error_code ec;
  auto one = [&](const fs::path& src, const fs::path& dst) -> std::expected<void, std::string> {
    if (stop.stop_requested())
      return std::unexpected(std::string{"stopped"});
    const fs::file_status st = fs::symlink_status(src, ec);
    if (ec)
      return std::unexpected(std::format("{}: {}", src.string(), ec.message()));
    if (fs::is_symlink(st))
    {
      const fs::path target = fs::read_symlink(src, ec);
      if (!ec)
        fs::create_symlink(target, dst, ec);
      if (!ec && fs::read_symlink(dst, ec) != target)
        return std::unexpected(
          std::format(QT_TRANSLATE_NOOP("Messages", "{}: the link was not copied as it is"), dst.string()));
    }
    else if (fs::is_directory(st))
    {
      fs::create_directory(dst, ec);
    }
    else if (fs::is_regular_file(st))
    {
      fs::copy_file(src, dst, fs::copy_options::none, ec);
      if (!ec)
      {
        fs::permissions(dst, st.permissions(), ec);
        if (!same_bytes(src, dst))
          return std::unexpected(
            std::format(QT_TRANSLATE_NOOP("Messages", "{}: the copy differs from {}"), dst.string(), src.string()));
        copied(fs::file_size(src, ec));
      }
    }
    if (ec)
      return std::unexpected(std::format("{}: {}", dst.string(), ec.message()));
    return {};
  };
  if (auto r = one(from, to); !r)
    return r;
  if (!fs::is_directory(fs::symlink_status(from, ec)))
    return {};
  for (auto it = fs::recursive_directory_iterator{from, ec}; it != fs::recursive_directory_iterator{}; it.increment(ec))
  {
    if (ec)
      return std::unexpected(std::format("{}: {}", from.string(), ec.message()));
    if (auto r = one(it->path(), to / it->path().lexically_relative(from)); !r)
      return r;
  }
  if (ec)
    return std::unexpected(std::format("{}: {}", from.string(), ec.message()));
  return {};
}

} // namespace detail

/// Where a plan puts the folders.
[[nodiscard]] Folders destination(const MovePlan& plan) { return plan.to ? folders_under(*plan.to) : plan.defaults; }

/// The app's own files in `f`, and anything else at the top of its folders
/// except the pointer file.
[[nodiscard]] DataSurvey survey(const Folders& f)
{
  namespace fs = std::filesystem;
  DataSurvey out;
  std::error_code ec;
  std::vector<fs::path> named;
  for (const detail::Known& k : detail::known)
  {
    const fs::path p = (f.*k.folder) / k.name;
    named.push_back(p.lexically_normal());
    if (!fs::exists(fs::symlink_status(p, ec)))
      continue;
    DataItem item{p, detail::size_of(p), true, k.copied};
    if (k.copied)
      out.copied_bytes += item.bytes;
    if (k.name == "settings.toml")
      out.has_settings = true;
    out.items.push_back(std::move(item));
  }
  const std::vector<fs::path> dirs = detail::distinct(f);
  for (const fs::path& dir : dirs)
    for (auto it = fs::directory_iterator{dir, ec}; !ec && it != fs::directory_iterator{}; it.increment(ec))
    {
      const fs::path p = it->path().lexically_normal();
      if (std::ranges::find(named, p) != named.end() || p.filename() == "data-folder.txt")
        continue;
      // One of our folders, nested when all three share a parent.
      if (std::ranges::contains(dirs, p))
        continue;
      out.items.push_back({p, detail::size_of(p), false, false});
    }
  return out;
}

/// Why `plan` cannot be carried out, if it cannot.
[[nodiscard]] std::optional<std::string> refuse_move(const MovePlan& plan)
{
  namespace fs = std::filesystem;
  const Folders to = destination(plan);
  if (to == plan.from)
    return QT_TRANSLATE_NOOP("Messages", "The data is already there.");
  for (const fs::path& a : detail::distinct(plan.from))
    for (const fs::path& b : detail::distinct(to))
      if (a != b && (detail::within(a, b) || detail::within(b, a)))
        return std::format(
          QT_TRANSLATE_NOOP("Messages", "{} and {} are inside one another; choose a folder apart from the old one."),
          b.string(), a.string());
  const DataSurvey there = survey(to);
  const bool holds = std::ranges::any_of(there.items, [](const DataItem& i) { return i.ours && i.copied; });
  switch (plan.choice)
  {
    case MoveChoice::move:
      if (holds)
        return std::format(
          QT_TRANSLATE_NOOP("Messages",
                            "{} already holds settings or themes of this app: use them, or choose another folder."),
          plan.to ? plan.to->string() : to.settings.string());
      break;
    case MoveChoice::use_existing:
    {
      if (!there.has_settings)
        return std::format(QT_TRANSLATE_NOOP("Messages", "There are no settings in {}."), to.settings.string());
      if (const Loaded l = load_settings(to.settings); l.problem)
        return *l.problem;
      break;
    }
    case MoveChoice::start_empty:
      break;
  }
  return std::nullopt;
}

} // namespace deck::engine

namespace deck::engine::detail
{

/// Make the folders of `to`, recording the topmost folder each creates in
/// `made` so a failure can remove it. Returns the error, if any.
[[nodiscard]] std::optional<std::string> make_folders(const Folders& to, std::vector<fs::path>& made)
{
  std::error_code ec;
  for (const fs::path& dir : distinct(to))
  {
    fs::path first;
    for (fs::path p = dir; !p.empty() && !fs::exists(p, ec); p = p.parent_path())
    {
      first = p;
      if (p == p.parent_path())
        break;
    }
    fs::create_directories(dir, ec);
    if (ec)
      return std::format("{}: {}", dir.string(), ec.message());
    if (!first.empty())
      made.push_back(first);
  }
  return std::nullopt;
}

/// The settings with TeX folders under the old folder moved to the new one.
/// A file that does not parse is kept as it is.
[[nodiscard]] std::string moved_settings(const std::string& bytes, const MovePlan& plan, const Folders& to)
{
  std::string out = bytes;
  if (auto s = read_settings(bytes))
  {
    bool changed = false;
    const fs::path old_tex = plan.from.presets / "tex";
    for (std::string& f : s->tools.tex_folders)
    {
      const fs::path p = from_utf8(f);
      if (!within(p, old_tex))
        continue;
      f = to_utf8(to.presets / "tex" / p.lexically_normal().lexically_relative(old_tex.lexically_normal()));
      changed = true;
    }
    if (changed)
      out = write_settings(*s);
  }
  return out;
}

/// Copy the settings file through `moved_settings` and check the copy.
/// Returns the error, if any.
[[nodiscard]] std::optional<std::string> copy_settings(const fs::path& src, const fs::path& dst, const MovePlan& plan,
                                                       const Folders& to,
                                                       const std::function<void(std::uintmax_t)>& copied)
{
  const auto bytes = read_file(src);
  if (!bytes)
    return bytes.error();
  const std::string out = moved_settings(*bytes, plan, to);
  if (auto w = write_file(dst, out); !w)
    return w.error();
  const auto back = read_file(dst);
  if (!back || *back != out)
    return std::format(QT_TRANSLATE_NOOP("Messages", "{}: the copy differs"), dst.string());
  copied(bytes->size());
  return std::nullopt;
}

/// Copy what a move takes along into `to`, checking each copy and recording
/// it in `made`. Returns the error, if any.
[[nodiscard]] std::optional<std::string> copy_data(const MovePlan& plan, const Folders& to, std::vector<fs::path>& made,
                                                   const std::function<void(std::uintmax_t, std::uintmax_t)>& progress,
                                                   const std::stop_token& stop)
{
  std::error_code ec;
  const DataSurvey here = survey(plan.from);
  std::uintmax_t done = 0;
  const std::function<void(std::uintmax_t)> copied = [&](std::uintmax_t n) {
    done += n;
    if (progress)
      progress(done, here.copied_bytes);
  };
  for (const Known& k : known)
  {
    if (!k.copied)
      continue;
    const fs::path src = (plan.from.*k.folder) / k.name;
    const fs::path dst = (to.*k.folder) / k.name;
    if (!fs::exists(fs::symlink_status(src, ec)))
      continue;
    // Undoing the move removes what it made, so it must not overwrite.
    require(!fs::exists(fs::symlink_status(dst, ec)), "a move copies only into places that were empty");
    made.push_back(dst);
    if (k.name != "settings.toml")
    {
      if (auto r = copy_checked(src, dst, copied, stop); !r)
        return r.error();
      continue;
    }
    if (auto bad = copy_settings(src, dst, plan, to, copied))
      return bad;
  }
  return std::nullopt;
}

/// Point the pointer file at the plan's folder, or remove it to go back to
/// the platform's folders. Returns the error, if any.
[[nodiscard]] std::optional<std::string> switch_pointer(const MovePlan& plan)
{
  std::error_code ec;
  const fs::path pointer = pointer_file(plan.defaults);
  if (plan.to)
  {
    fs::create_directories(pointer.parent_path(), ec);
    const std::string utf8 = to_utf8(plan.to->lexically_normal());
    if (auto w = write_file(pointer, utf8 + "\n"); !w)
      return w.error();
    if (read_pointer(pointer) != plan.to->lexically_normal())
    {
      fs::remove(pointer, ec);
      return std::format(QT_TRANSLATE_NOOP("Messages", "{}: written, but does not read back"), pointer.string());
    }
  }
  else if (fs::remove(pointer, ec); ec)
  {
    return std::format("{}: {}", pointer.string(), ec.message());
  }
  return std::nullopt;
}

} // namespace deck::engine::detail

export namespace deck::engine
{

/// Carry out `plan`, copying for `move`, then switch the pointer. On any
/// failure the copies are removed and the old folder stays in use.
/// `progress` gets the bytes copied and the total.
[[nodiscard]] std::expected<Folders, std::string>
move_data(const MovePlan& plan, const std::function<void(std::uintmax_t, std::uintmax_t)>& progress,
          const std::stop_token& stop)
{
  namespace fs = std::filesystem;
  if (const auto no = refuse_move(plan))
    return std::unexpected(*no);
  const Folders to = destination(plan);
  // What this move made, newest last, so a failure takes it away again.
  std::vector<fs::path> made;
  auto undo = [&](std::string why) -> std::expected<Folders, std::string> {
    std::error_code ignored;
    for (auto it = made.rbegin(); it != made.rend(); ++it)
      fs::remove_all(*it, ignored);
    return std::unexpected(std::move(why));
  };
  if (auto bad = detail::make_folders(to, made))
    return undo(std::move(*bad));
  if (plan.choice == MoveChoice::move)
    if (auto bad = detail::copy_data(plan, to, made, progress, stop))
      return undo(std::move(*bad));

  // The switch: after this, the new place is the one in use.
  if (stop.stop_requested())
    return undo("stopped");
  if (auto bad = detail::switch_pointer(plan))
    return undo(std::move(*bad));
  return to;
}

/// Remove the app's own files from `old`, which `now` has replaced, and the
/// folders left empty except the one holding the pointer file. Returns what
/// was left, to be listed.
[[nodiscard]] std::expected<std::vector<std::filesystem::path>, std::string>
remove_old_data(const Folders& old, const Folders& now, const Folders& defaults)
{
  namespace fs = std::filesystem;
  if (old == now)
    return std::unexpected(std::string{QT_TRANSLATE_NOOP("Messages", "That folder is still in use.")});
  for (const fs::path& a : detail::distinct(old))
    for (const fs::path& b : detail::distinct(now))
      if (detail::within(a, b) || detail::within(b, a))
        return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "{} is still in use."), a.string()));
  std::error_code ec;
  for (const DataItem& item : survey(old).items)
  {
    if (!item.ours)
      continue;
    fs::remove_all(item.path, ec);
    if (ec)
      return std::unexpected(std::format("{}: {}", item.path.string(), ec.message()));
  }
  std::vector<fs::path> left;
  for (const DataItem& item : survey(old).items)
    left.push_back(item.path);
  const fs::path keep = defaults.settings.lexically_normal();
  for (const fs::path& dir : detail::distinct(old))
  {
    if (dir == keep)
      continue;
    if (fs::is_empty(dir, ec) && !ec)
      fs::remove(dir, ec);
  }
  // The parent all three shared, once they are gone.
  if (old == folders_under(old.settings.parent_path()) && old.settings.parent_path() != keep)
  {
    const fs::path top = old.settings.parent_path();
    if (fs::is_empty(top, ec) && !ec)
      fs::remove(top, ec);
  }
  return left;
}

} // namespace deck::engine
