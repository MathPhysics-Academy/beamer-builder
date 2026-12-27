// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.core: splices, the tiling check, the view check, build configuration.

import std;
import deck.core;
import deck.test;

using deck::Node;
using deck::Span;
using deck::test::check;

namespace
{

void test_splices()
{
  const std::string_view s = "0123456789";
  {
    const std::array sp{deck::Splice{{2, 4}, "ab"}, deck::Splice{{7, 7}, "X"}};
    const auto r = deck::apply(s, sp);
    check(r && *r == "01ab456X789", "two splices");
  }
  {
    const std::array sp{deck::Splice{{4, 6}, ""}, deck::Splice{{5, 7}, ""}};
    check(!deck::apply(s, sp), "overlap rejected");
  }
  {
    const std::array sp{deck::Splice{{8, 11}, ""}};
    check(!deck::apply(s, sp), "out of range rejected");
  }
  {
    const std::array sp{deck::Splice{{6, 4}, ""}};
    check(!deck::apply(s, sp), "backwards range rejected");
  }
  {
    const std::array sp{deck::Splice{{0, 10}, ""}};
    check(deck::apply(s, sp).value_or("x").empty(), "delete everything");
  }
  check(deck::apply(s, {}).value_or("") == s, "no splices is identity");
}

void test_tiling()
{
  const Node leaf_a{1, {0, 3}, {}};
  const Node leaf_b{1, {3, 5}, {}};
  {
    const Node root{0, {0, 5}, {leaf_a, leaf_b}};
    check(!deck::check_tiling(root, 5), "two leaves tile");
    check(deck::print(root, "abcde") == "abcde", "print gives the bytes back");
    check(deck::check_tiling(root, 6).has_value(), "root shorter than the file");
  }
  {
    const Node root{0, {0, 5}, {leaf_a, Node{1, {4, 5}, {}}}};
    check(deck::check_tiling(root, 5).has_value(), "gap between children");
  }
  {
    const Node root{0, {0, 5}, {leaf_a, Node{1, {2, 5}, {}}}};
    check(deck::check_tiling(root, 5).has_value(), "overlapping children");
  }
  {
    const Node root{0, {0, 5}, {leaf_a, Node{1, {3, 3}, {}}, leaf_b}};
    check(deck::check_tiling(root, 5).has_value(), "empty child");
  }
  {
    const Node root{0, {0, 5}, {leaf_a}};
    check(deck::check_tiling(root, 5).has_value(), "children stop short");
  }
}

void test_view_check()
{
  deck::FrameView v;
  v.span = {10, 50};
  v.body = {20, 40};
  v.options_insert = 20;
  check(!deck::check_view(v, 60), "empty view is fine");
  check(deck::check_view(v, 40).has_value(), "frame beyond the file");

  deck::Block a;
  a.span = {20, 30};
  a.content = {22, 28};
  deck::Block b;
  b.span = {30, 40};
  b.content = {30, 40};
  v.blocks = {a, b};
  check(!deck::check_view(v, 60), "two blocks in order");

  v.blocks = {b, a};
  check(deck::check_view(v, 60).has_value(), "blocks out of order");

  a.content = {15, 28};
  v.blocks = {a};
  check(deck::check_view(v, 60).has_value(), "content outside its block");

  a.content = {22, 28};
  a.overlay.form = deck::OverlayForm::on_command;
  a.overlay.evaluated = true;
  v.blocks = {a};
  check(deck::check_view(v, 60).has_value(), "evaluated with no ranges");

  a.overlay.ranges = {deck::SlideRange{3, 2}};
  v.blocks = {a};
  check(deck::check_view(v, 60).has_value(), "range runs backwards");

  a.overlay.ranges = {deck::SlideRange{2, std::nullopt}};
  v.blocks = {a};
  check(!deck::check_view(v, 60), "open range is fine");
}

// A broken rule stops a debug build and names the rule; a release build goes
// on. The test runs this program again, asking it to break one.
/// English for a message with a count: %n the count, "(s)" by it.
void test_counted()
{
  check(deck::counted("the list has %n item(s)", 1) == "the list has 1 item", "one: no s");
  check(deck::counted("the list has %n item(s)", 3) == "the list has 3 items", "three: an s");
  check(deck::counted("the list has %n item(s)", 0) == "the list has 0 items", "none: an s");
  check(deck::counted("%n page(s), the slides 4", 1) == "1 page, the slides 4", "other values left as they are");
}

void test_rules(const char* self)
{
#if defined(_WIN32)
  const char* quiet = " 2>NUL";
#else
  const char* quiet = " 2>/dev/null";
#endif
  const int status = std::system(std::format("\"{}\" break-a-rule{}", self, quiet).c_str());
#if defined(_WIN32)
  const bool stopped = status == 70;
#else
  const bool stopped = status != -1 && (status >> 8) == 70;
#endif
  check(deck::config::is_debug ? stopped : status == 0,
        std::format("a broken rule {} ({})", deck::config::is_debug ? "stops the program" : "is not checked", status));
}

} // namespace

int main(int argc, char** argv)
{
  if (argc > 1 && std::string_view{argv[1]} == "break-a-rule")
  {
    // An exit of our own after the last words, in place of the abort
    // that would leave a crash report; it also shows they ran.
    (void)deck::add_last_words([] { std::_Exit(70); });
    deck::require(false, "a rule broken on purpose");
    return 0;
  }
  test_rules(argv[0]);
  test_counted();
  check(!deck::config::version_string.empty() && !deck::config::git_hash.empty(), "build configuration is filled in");
  test_splices();
  test_tiling();
  test_view_check();
  std::println("beamer-builder {} ({}, {} {}, {})", deck::config::version_string, deck::config::git_hash,
               deck::config::compiler_id, deck::config::compiler_version, deck::config::build_type);
  return deck::test::finish();
}
