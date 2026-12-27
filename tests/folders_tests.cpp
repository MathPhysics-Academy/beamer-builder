// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Where the user's files go (deck.engine:folders): each
// platform's defaults, the overrides, and the per-deck build folder.

import std;
import deck.engine;
import deck.test;

namespace fs = std::filesystem;
using deck::engine::detail::FolderEnv;
using deck::engine::detail::Platform;
using deck::engine::detail::user_folders;
using deck::test::check;

int main()
{
  FolderEnv env;
  env.home = "/home/u";

  const auto mac = user_folders(env, Platform::macos);
  check(mac && mac->settings == "/home/u/Library/Application Support/beamer-builder", "macOS settings");
  check(mac && mac->presets == mac->settings, "macOS presets beside settings");
  check(mac && mac->cache == "/home/u/Library/Caches/beamer-builder", "macOS cache");

  const auto linux_default = user_folders(env, Platform::other);
  check(linux_default && linux_default->settings == "/home/u/.config/beamer-builder", "XDG config default");
  check(linux_default && linux_default->presets == "/home/u/.local/share/beamer-builder", "XDG data default");
  check(linux_default && linux_default->cache == "/home/u/.cache/beamer-builder", "XDG cache default");

  FolderEnv xdg = env;
  xdg.xdg_cache = "/fast/cache";
  xdg.xdg_config = "relative/ignored";
  const auto linux_set = user_folders(xdg, Platform::other);
  check(linux_set && linux_set->cache == "/fast/cache/beamer-builder", "XDG_CACHE_HOME");
  check(linux_set && linux_set->settings == "/home/u/.config/beamer-builder", "a relative XDG value is ignored");

  FolderEnv win;
  win.appdata = "C:/Users/u/AppData/Roaming";
  win.local_appdata = "C:/Users/u/AppData/Local";
  const auto windows = user_folders(win, Platform::windows);
  check(windows && windows->settings == fs::path{"C:/Users/u/AppData/Roaming/beamer-builder"}, "Windows settings");
  check(windows && windows->cache == fs::path{"C:/Users/u/AppData/Local/beamer-builder/cache"}, "Windows cache");
  check(!user_folders(env, Platform::windows), "Windows without APPDATA");
  check(!user_folders(FolderEnv{}, Platform::macos), "no home");

  FolderEnv moved = env;
  moved.home_override = "/data/bb";
  const auto over = user_folders(moved, Platform::macos);
  check(over && over->settings == "/data/bb/settings" && over->presets == "/data/bb/presets" &&
          over->cache == "/data/bb/cache",
        "BEAMER_BUILDER_HOME puts all three under one folder");

  // A moved data folder: the pointer comes after the variable.
  const auto pointed = user_folders(env, Platform::macos, fs::path{"/moved"});
  check(pointed && pointed->settings == "/moved/settings" && pointed->cache == "/moved/cache",
        "the pointer puts all three under the folder it names");
  const auto both = user_folders(moved, Platform::macos, fs::path{"/moved"});
  check(both && both->settings == "/data/bb/settings", "BEAMER_BUILDER_HOME comes before the pointer");
  const auto located = deck::engine::detail::locate(env, Platform::macos, fs::path{"/moved"});
  check(located && located->from == deck::engine::FoldersFrom::pointer && located->defaults == mac,
        "where they came from, and the defaults the pointer is kept in");

  // The pointer file itself.
  {
    const fs::path dir = fs::temp_directory_path() /
                         std::format("deck-folders-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    const deck::engine::Folders defaults = deck::engine::folders_under(dir / "default");
    const fs::path file = deck::engine::pointer_file(defaults);
    check(deck::engine::resolve_folders(defaults) == defaults, "no pointer: the defaults");
    fs::create_directories(file.parent_path());
    check(deck::engine::write_file(file, (dir / "elsewhere").string() + "\r\n").has_value(), "a pointer written");
    check(deck::engine::resolve_folders(defaults) == deck::engine::folders_under(dir / "elsewhere"),
          "the pointer read, its line end dropped");
    check(deck::engine::write_file(file, "relative/path\n").has_value(), "a relative pointer written");
    check(deck::engine::resolve_folders(defaults) == defaults, "a relative pointer is not followed");
    check(deck::engine::write_file(file, "").has_value(), "an empty pointer written");
    check(deck::engine::resolve_folders(defaults) == defaults, "an empty pointer is not followed");
    std::error_code ec;
    fs::remove_all(dir, ec);
  }

  const fs::path a = deck::engine::deck_build_folder("/c", "/decks/one/talk.tex");
  const fs::path b = deck::engine::deck_build_folder("/c", "/decks/two/talk.tex");
  check(a != b, "two decks never share a build folder");
  check(a == deck::engine::deck_build_folder("/c", "/decks/one/./talk.tex"), "the same deck finds its folder again");
  check(a.parent_path() == "/c/builds" && a.filename().string().starts_with("talk-"),
        "named after the deck, under builds");
  // FNV-1a's published test value for "a".
  check(deck::engine::stable_hash("a") == 0xaf63dc4c8601ec8cull, "the hash is FNV-1a");
  return deck::test::finish();
}
