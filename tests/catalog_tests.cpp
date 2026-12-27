// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The construct catalog: the table is well formed and the lookups agree
// with it.

import std;
import deck.core;
import deck.beamer;
import deck.test;

using namespace deck::beamer;
using deck::test::check;

int main()
{
  std::set<std::string_view> ids;
  // (shape group, host, name) must be unique, or a lookup would be a guess.
  std::set<std::tuple<int, std::string_view, std::string_view>> spellings;

  for (const Entry& e : catalog())
  {
    check(!e.id.empty(), "entry has an id");
    check(ids.insert(e.id).second, std::format("id {} is used once", e.id));

    const std::vector<std::string_view> names = names_of(e);
    check(!names.empty(), std::format("{} has at least one name", e.id));

    const bool keyed = e.shape == Shape::option_key || e.shape == Shape::class_option;
    check(keyed == !e.host.empty(), std::format("{}: only option keys name a host", e.id));
    check(!keyed || e.signature.empty(), std::format("{}: option keys take no arguments", e.id));
    check(!keyed || e.role == Role::none, std::format("{}: option keys build nothing", e.id));
    check(e.signature.find_first_not_of("*<[{") == std::string_view::npos,
          std::format("{}: signature uses only * < [ {{", e.id));
    check(std::ranges::count_if(e.signature, [](char c) { return c != '*'; }) <= 6,
          std::format("{}: at most six arguments", e.id));

    const int group = e.shape == Shape::command ? 0 : e.shape == Shape::environment ? 1 : 2;
    for (const std::string_view name : names)
    {
      check(spellings.insert({group, e.host, name}).second,
            std::format("{}: name {} is not claimed twice", e.id, name));
      const Entry* found = e.shape == Shape::command       ? find_command(name)
                           : e.shape == Shape::environment ? find_environment(name)
                                                           : find_option(e.host, name);
      check(found == &e, std::format("{}: looking up {} finds this entry", e.id, name));
    }

    // A choice with listed values offers nothing the entry cannot spell.
    if (e.control == Control::choice && !e.values.empty() && !keyed && e.shape == Shape::environment)
    {
      for (const auto part : std::views::split(e.values, ' '))
      {
        const std::string_view value{part.begin(), part.end()};
        check(std::ranges::contains(names, value), std::format("{}: value {} is one of its names", e.id, value));
      }
    }
  }

  // Lookups that the reader depends on.
  check(find_command("frametitle") && find_command("frametitle")->role == Role::frame_title,
        "\\frametitle is the frame title");
  check(find_command("uncover") && find_command("uncover")->role == Role::wrapper, "\\uncover is an overlay wrapper");
  check(find_environment("itemize") && find_environment("itemize")->role == Role::list, "itemize is a list");
  check(find_environment("alertblock") && find_environment("alertblock")->id == "block.kind",
        "alertblock is a kind of block");
  check(find_option("frame", "plain") && find_option("frame", "plain")->control == Control::toggle,
        "plain is a frame toggle");
  check(find_option("frame", "c") && find_option("documentclass", "c") &&
          find_option("frame", "c") != find_option("documentclass", "c"),
        "the same key under two hosts is two entries");
  check(find_option("documentclass", "aspectratio") != nullptr, "aspectratio is a class option");
  check(find_command("nosuchcommand") == nullptr, "unknown command");
  check(find_environment("tikzpicture") == nullptr, "unknown environment");
  check(find_option("frame", "width") == nullptr, "key under the wrong host");

  std::println("{} entries", catalog().size());
  return deck::test::finish();
}
