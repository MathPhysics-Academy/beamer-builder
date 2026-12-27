// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:folders
//
// Where the user's settings, presets and build cache live. This is here
// rather than in Qt so that the command-line tool and the window agree.
// `BEAMER_BUILDER_HOME` wins, then the pointer file a moved data folder
// left at the platform's default, then that default.
export module deck.engine:folders;

import std;
import :os;
import :files;
import :shadow;

export namespace deck::engine
{

struct Folders
{
  std::filesystem::path settings;
  std::filesystem::path presets;
  /// Can be wiped at any time.
  std::filesystem::path cache;
};

// Written out: GCC 16 crashes on a defaulted one here.
[[nodiscard]] bool operator==(const Folders& a, const Folders& b)
{ return a.settings == b.settings && a.presets == b.presets && a.cache == b.cache; }

/// All three under one folder, as `BEAMER_BUILDER_HOME` and a moved data
/// folder lay them out.
[[nodiscard]] Folders folders_under(const std::filesystem::path& top)
{ return {top / "settings", top / "presets", top / "cache"}; }

/// Where the folders were found.
enum class FoldersFrom : std::uint8_t
{
  variable,
  pointer,
  platform
};

/// The pointer file of a moved data folder. It stays in the default
/// settings folder, since it cannot be inside the folder it names.
[[nodiscard]] std::filesystem::path pointer_file(const Folders& defaults)
{ return defaults.settings / "data-folder.txt"; }

/// The absolute UTF-8 path on a pointer file's first line, if there is one.
[[nodiscard]] std::optional<std::filesystem::path> read_pointer(const std::filesystem::path& file)
{
  const auto bytes = read_file(file);
  if (!bytes)
    return std::nullopt;
  const std::string_view line = os::first_line(*bytes);
  if (line.empty())
    return std::nullopt;
  const std::filesystem::path p = from_utf8(line);
  if (!p.is_absolute())
    return std::nullopt;
  return p.lexically_normal();
}

/// The folders under `defaults`: where its pointer file says, else there.
[[nodiscard]] Folders resolve_folders(const Folders& defaults)
{
  if (const auto to = read_pointer(pointer_file(defaults)))
    return folders_under(*to);
  return defaults;
}

/// What the lookup found. `defaults` is where a move writes its pointer,
/// empty when the environment names no home.
struct Located
{
  Folders folders;
  std::optional<Folders> defaults;
  FoldersFrom from{FoldersFrom::platform};
};

namespace detail
{

/// The environment, passed in so tests can give their own.
struct FolderEnv
{
  std::optional<std::string> home_override; // BEAMER_BUILDER_HOME
  std::optional<std::string> home;          // HOME
  std::optional<std::string> appdata;       // APPDATA
  std::optional<std::string> local_appdata; // LOCALAPPDATA
  std::optional<std::string> xdg_config;    // XDG_CONFIG_HOME
  std::optional<std::string> xdg_data;      // XDG_DATA_HOME
  std::optional<std::string> xdg_cache;     // XDG_CACHE_HOME
};

enum class Platform : std::uint8_t
{
  macos,
  windows,
  other
};

[[nodiscard]] FolderEnv folder_env()
{
  return {os::env("BEAMER_BUILDER_HOME"), os::env("HOME"),          os::env("APPDATA"),       os::env("LOCALAPPDATA"),
          os::env("XDG_CONFIG_HOME"),     os::env("XDG_DATA_HOME"), os::env("XDG_CACHE_HOME")};
}

[[nodiscard]] constexpr Platform this_platform()
{
#if defined(__APPLE__)
  return Platform::macos;
#elif defined(_WIN32)
  return Platform::windows;
#else
  return Platform::other;
#endif
}

/// The platform's folders for `env`, as if nothing moved them.
[[nodiscard]] std::optional<Folders> platform_folders(const FolderEnv& env, Platform platform)
{
  namespace fs = std::filesystem;
  constexpr std::string_view app = "beamer-builder";
  auto given = [](const std::optional<std::string>& v) -> std::optional<std::string_view> {
    if (v && !v->empty())
      return std::string_view{*v};
    return std::nullopt;
  };
  switch (platform)
  {
    case Platform::macos:
    {
      const auto home = given(env.home);
      if (!home)
        return std::nullopt;
      const fs::path library = fs::path{*home} / "Library";
      const fs::path support = library / "Application Support" / app;
      return Folders{support, support, library / "Caches" / app};
    }
    case Platform::windows:
    {
      const auto appdata = given(env.appdata);
      const auto local_appdata = given(env.local_appdata);
      if (!appdata || !local_appdata)
        return std::nullopt;
      const fs::path roaming = fs::path{*appdata} / app;
      return Folders{roaming, roaming, fs::path{*local_appdata} / app / "cache"};
    }
    case Platform::other:
    {
      auto xdg = [&](const std::optional<std::string>& v, std::string_view fallback) -> std::optional<fs::path> {
        // XDG ignores a relative value. Absolute means a leading '/', not
        // is_absolute(), which on Windows wants a drive.
        if (const auto value = given(v); value && value->starts_with('/'))
          return fs::path{*value} / app;
        const auto home = given(env.home);
        if (!home)
          return std::nullopt;
        return fs::path{*home} / fallback / app;
      };
      const auto config = xdg(env.xdg_config, ".config");
      const auto data = xdg(env.xdg_data, ".local/share");
      const auto cache = xdg(env.xdg_cache, ".cache");
      if (!config || !data || !cache)
        return std::nullopt;
      return Folders{*config, *data, *cache};
    }
  }
  return std::nullopt;
}

/// Where the folders are, given `pointed`, what the caller read from the
/// pointer file.
[[nodiscard]] std::optional<Located> locate(const FolderEnv& env, Platform platform,
                                            const std::optional<std::filesystem::path>& pointed)
{
  const std::optional<Folders> defaults = platform_folders(env, platform);
  if (env.home_override && !env.home_override->empty())
    return Located{folders_under(*env.home_override), defaults, FoldersFrom::variable};
  if (!defaults)
    return std::nullopt;
  if (pointed)
    return Located{folders_under(*pointed), defaults, FoldersFrom::pointer};
  return Located{*defaults, defaults, FoldersFrom::platform};
}

/// The folders, as `locate` finds them.
[[nodiscard]] std::optional<Folders> user_folders(const FolderEnv& env, Platform platform,
                                                  const std::optional<std::filesystem::path>& pointed = std::nullopt)
{
  auto l = locate(env, platform, pointed);
  if (!l)
    return std::nullopt;
  return std::move(l->folders);
}

} // namespace detail

/// Where this user's folders are, and why; nullopt without a home.
[[nodiscard]] std::optional<Located> locate_folders()
{
  const detail::FolderEnv env = detail::folder_env();
  const auto defaults = detail::platform_folders(env, detail::this_platform());
  const std::optional<std::filesystem::path> pointed = defaults ? read_pointer(pointer_file(*defaults)) : std::nullopt;
  return detail::locate(env, detail::this_platform(), pointed);
}

/// This user's folders; nullopt without a home.
[[nodiscard]] std::optional<Folders> user_folders()
{
  auto l = locate_folders();
  if (!l)
    return std::nullopt;
  return std::move(l->folders);
}

/// The cache to use when the user's folders cannot be found, in the
/// system's temporary folder or a fixed one.
[[nodiscard]] std::filesystem::path fallback_cache()
{
  std::error_code ec;
  std::filesystem::path temp = std::filesystem::temp_directory_path(ec);
  if (ec || !temp.is_absolute())
  {
#if defined(_WIN32)
    temp = "C:/Windows/Temp";
#else
    temp = "/tmp";
#endif
  }
  return temp / "beamer-builder";
}

/// The build folder for the deck whose root file is `root`. Its name holds a
/// hash of the full path, so two decks never share one and a deck finds its
/// own again next time.
[[nodiscard]] std::filesystem::path deck_build_folder(const std::filesystem::path& cache,
                                                      const std::filesystem::path& root)
{
  return cache / "builds" /
         std::format("{}-{:016x}", root.stem().string(), stable_hash(root.lexically_normal().generic_string()));
}

} // namespace deck::engine
