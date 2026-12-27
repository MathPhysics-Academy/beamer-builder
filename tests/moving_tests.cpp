// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Moving the data folder (deck.engine:moving). A move copies and checks
// everything before it switches the pointer, so a failure part-way leaves the
// old folder in use.

import std;
import deck.engine;
import deck.test;

namespace fs = std::filesystem;
using deck::engine::DataItem;
using deck::engine::Folders;
using deck::engine::MoveChoice;
using deck::engine::MovePlan;
using deck::test::check;

namespace
{

struct Scratch
{
  fs::path dir;
  Scratch()
  {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    dir = fs::temp_directory_path() / std::format("deck-moving-tests-{}", stamp);
    fs::create_directories(dir);
  }
  ~Scratch()
  {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  Scratch(const Scratch&) = delete;
  Scratch& operator=(const Scratch&) = delete;
};

void put(const fs::path& p, std::string_view bytes)
{
  fs::create_directories(p.parent_path());
  check(deck::engine::write_file(p, bytes).has_value(), std::format("{} written", p.string()));
}

[[nodiscard]] std::string text(const fs::path& p)
{
  const auto bytes = deck::engine::read_file(p);
  return bytes ? *bytes : std::string{};
}

[[nodiscard]] std::vector<std::string> tex_folders(const fs::path& settings)
{
  const deck::engine::Loaded l = deck::engine::load_settings(settings);
  return l.settings.tools.tex_folders;
}

} // namespace

int main()
{
  const Scratch s;
  // As on macOS: settings and presets in one folder, the cache apart.
  const Folders defaults{s.dir / "support", s.dir / "support", s.dir / "caches"};
  const fs::path tinytex = defaults.presets / "tex" / "TinyTeX-1" / "bin" / "x";
  deck::engine::Settings settings;
  settings.tools.tex_folders = {deck::engine::to_utf8(tinytex), "/Library/TeX/texbin"};
  settings.compile.engine = "xelatex";
  check(deck::engine::save_settings(defaults.settings, settings).has_value(), "settings saved");
  put(defaults.presets / "themes" / "mine.toml", "name = \"mine\"\n");
  put(tinytex / "pdflatex", "#!/bin/sh\necho fake\n");
  fs::permissions(tinytex / "pdflatex", fs::perms::owner_all);
  // Windows lets only an administrator, or Developer Mode, make a link:
  // without either, the link's checks are skipped.
  std::error_code link_error;
  fs::create_symlink("x/pdflatex", tinytex.parent_path() / "link", link_error);
  const bool linked = !link_error;
  if (!linked)
    std::println("skipped: the link's checks ({})", link_error.message());
  put(defaults.settings / "notes.txt", "the user's own\n");
  put(defaults.cache / "builds" / "talk-1" / "talk.pdf", "%PDF-");

  // 1. What is there.
  const deck::engine::DataSurvey here = deck::engine::survey(defaults);
  auto item = [&](const deck::engine::DataSurvey& sv, std::string_view name) -> const DataItem* {
    const auto it = std::ranges::find_if(sv.items, [&](const DataItem& i) { return i.path.filename() == name; });
    return it == sv.items.end() ? nullptr : &*it;
  };
  check(here.has_settings, "the settings are found");
  check(item(here, "tex") != nullptr && item(here, "tex")->ours && item(here, "tex")->copied &&
          item(here, "tex")->bytes == 20,
        "the downloaded TeX is ours, copied, and its size its files' (the link not followed)");
  check(item(here, "themes") != nullptr && item(here, "themes")->copied, "the themes are copied");
  check(item(here, "builds") != nullptr && item(here, "builds")->ours && !item(here, "builds")->copied,
        "the builds are ours but not copied");
  check(item(here, "notes.txt") != nullptr && !item(here, "notes.txt")->ours, "a file not ours is listed as such");
  check(here.copied_bytes ==
          item(here, "tex")->bytes + item(here, "themes")->bytes + item(here, "settings.toml")->bytes,
        "what a move copies, added up");

  // 2. Moves that cannot be.
  check(deck::engine::refuse_move({defaults, defaults, std::nullopt, MoveChoice::move}).has_value(),
        "to where it already is");
  check(deck::engine::refuse_move({defaults, defaults, defaults.settings / "inner", MoveChoice::move}).has_value(),
        "into a folder inside the old one");
  check(!deck::engine::refuse_move({defaults, defaults, s.dir, MoveChoice::move}).has_value(),
        "into the folder the old one is in: beside it, so allowed");
  check(deck::engine::refuse_move({defaults, defaults, s.dir / "nothing", MoveChoice::use_existing}).has_value(),
        "using what is in a folder holding none of ours");

  // 3. A move stopped part-way: nothing left in the new place, the old in use.
  const fs::path moved_to = s.dir / "moved";
  const fs::path pointer = deck::engine::pointer_file(defaults);
  {
    std::stop_source stopped;
    stopped.request_stop();
    const auto r = deck::engine::move_data({defaults, defaults, moved_to, MoveChoice::move}, {}, stopped.get_token());
    check(!r.has_value(), "a stopped move fails");
    check(!fs::exists(moved_to), "and leaves nothing behind");
    check(!fs::exists(pointer) && deck::engine::resolve_folders(defaults) == defaults, "the old folder still in use");
  }
  // One that cannot write there: the same.
  put(s.dir / "a-file", "x");
  check(
    !deck::engine::move_data({defaults, defaults, s.dir / "a-file" / "under", MoveChoice::move}, {}, {}).has_value(),
    "a move under a file fails");
  check(!fs::exists(pointer), "and the pointer is not written");

  // 4. The move.
  std::uintmax_t last_done = 0;
  std::uintmax_t last_total = 0;
  const auto moved = deck::engine::move_data({defaults, defaults, moved_to, MoveChoice::move},
                                             [&](std::uintmax_t done, std::uintmax_t total) {
                                               last_done = done;
                                               last_total = total;
                                             },
                                             {});
  check(moved.has_value(), std::format("moved: {}", moved ? "" : moved.error()));
  const Folders now = deck::engine::folders_under(moved_to);
  check(moved && *moved == now, "all three under the new folder");
  check(deck::engine::resolve_folders(defaults) == now, "the pointer names it");
  check(text(pointer) == deck::engine::to_utf8(moved_to) + "\n", "one line, the folder");
  check(last_total == here.copied_bytes && last_done >= here.copied_bytes - item(here, "settings.toml")->bytes,
        std::format("progress told: {} of {}", last_done, last_total));
  check(text(now.presets / "themes" / "mine.toml") == "name = \"mine\"\n", "the theme copied");
  const fs::path new_tinytex = now.presets / "tex" / "TinyTeX-1" / "bin" / "x";
  check(text(new_tinytex / "pdflatex") == "#!/bin/sh\necho fake\n", "the TeX copied");
  check((fs::status(new_tinytex / "pdflatex").permissions() & fs::perms::owner_exec) != fs::perms::none,
        "and still runnable");
  if (linked)
    check(fs::is_symlink(new_tinytex.parent_path() / "link") &&
            fs::read_symlink(new_tinytex.parent_path() / "link") == "x/pdflatex",
          "a link copied as the same link");
  const auto folders = tex_folders(now.settings);
  check(folders.size() == 2 && folders[0] == deck::engine::to_utf8(new_tinytex) && folders[1] == "/Library/TeX/texbin",
        std::format("the TeX folder under the old folder now under the new, the other kept: {}",
                    folders.empty() ? "" : folders[0]));
  check(deck::engine::load_settings(now.settings).settings.compile.engine == "xelatex", "the rest of the settings");
  check(!fs::exists(now.settings / "notes.txt") && !fs::exists(now.cache / "builds"),
        "not ours, and the cache: not copied");
  check(fs::exists(defaults.settings / "settings.toml") && fs::exists(tinytex / "pdflatex"),
        "the old folder untouched");

  // 5. Into a folder that holds ours: only to use it.
  check(deck::engine::refuse_move({defaults, defaults, moved_to, MoveChoice::move}).has_value(),
        "a move does not write over data there");
  check(!deck::engine::refuse_move({defaults, defaults, moved_to, MoveChoice::use_existing}).has_value(),
        "but it can be used");

  // 6. The old folder's files of ours removed; the rest, and the pointer, stay.
  check(!deck::engine::remove_old_data(now, now, defaults).has_value(), "the folder in use is not removed");
  const auto left = deck::engine::remove_old_data(defaults, now, defaults);
  check(left.has_value(), std::format("removed: {}", left ? "" : left.error()));
  check(left && left->size() == 1 && left->front().filename() == "notes.txt", "the file not ours is listed");
  check(fs::exists(defaults.settings / "notes.txt") && fs::exists(pointer), "and stays, with the pointer");
  check(!fs::exists(defaults.settings / "settings.toml") && !fs::exists(defaults.presets / "tex") &&
          !fs::exists(defaults.presets / "themes"),
        "ours are gone");
  check(!fs::exists(defaults.cache), "the cache folder, left empty, too");

  // 7. Back to the platform's folders.
  put(now.cache / "builds" / "talk-1" / "talk.pdf", "%PDF-");
  const auto back = deck::engine::move_data({now, defaults, std::nullopt, MoveChoice::move}, {}, {});
  check(back.has_value() && *back == defaults, std::format("moved back: {}", back ? "" : back.error()));
  check(!fs::exists(pointer) && deck::engine::resolve_folders(defaults) == defaults, "the pointer removed");
  const auto back_folders = tex_folders(defaults.settings);
  check(!back_folders.empty() && back_folders[0] == deck::engine::to_utf8(tinytex), "the TeX folder back too");
  const auto gone = deck::engine::remove_old_data(now, defaults, defaults);
  check(gone && gone->empty() && !fs::exists(moved_to),
        "the moved-to folder removed whole, nothing of the user's in it");

  // 8. Starting empty somewhere else.
  const fs::path fresh = s.dir / "fresh";
  const auto empty = deck::engine::move_data({defaults, defaults, fresh, MoveChoice::start_empty}, {}, {});
  check(empty && fs::is_directory(fresh / "settings") && !fs::exists(fresh / "settings" / "settings.toml"),
        "an empty start: the folders made, nothing copied");
  check(deck::engine::resolve_folders(defaults) == deck::engine::folders_under(fresh), "and in use");
  check(fs::exists(defaults.settings / "settings.toml"), "the old settings left where they were");
  return deck::test::finish();
}
