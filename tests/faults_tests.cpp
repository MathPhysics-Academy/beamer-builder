// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Failures made on purpose with deck.engine:faults, and what the user is left
// with after each. Saves fail at every step, a deck cannot be read, TeX cannot
// start, and the app stops with unsaved edits, which must be offered back.
//
// Usage: deck_faults_tests
//        deck_faults_tests stop-with <exception|rule> <talk.tex> <bin> <builds>
//            (run by the tests themselves: a session with an unsaved edit
//            that then stops unexpectedly)

import std;
import deck.core;
import deck.engine;
import deck.session;
import deck.test;

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using deck::engine::Fault;
using deck::session::Snapshot;
using deck::session::State;
using deck::test::check;

namespace
{

/// A fresh folder, removed at the end.
struct Scratch
{
  fs::path dir;
  Scratch()
  {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    dir = (fs::temp_directory_path() / std::format("deck-faults-tests-{}", stamp)).lexically_normal();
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
{ check(deck::engine::write_file(p, bytes).has_value(), p.string()); }

[[nodiscard]] std::string got(const fs::path& p) { return deck::engine::read_file(p).value_or("(unreadable)"); }

/// Every snapshot a session sends, kept for the test to wait on.
class Recorder
{
public:
  void operator()(std::shared_ptr<const Snapshot> s)
  {
    {
      const std::scoped_lock lock{mutex_};
      seen_.push_back(std::move(s));
    }
    changed_.notify_all();
  }

  /// The first snapshot after the `from`th that satisfies `pred`.
  std::shared_ptr<const Snapshot> wait(std::size_t from, const std::function<bool(const Snapshot&)>& pred,
                                       std::chrono::milliseconds limit = 60s)
  {
    std::unique_lock lock{mutex_};
    std::shared_ptr<const Snapshot> found;
    changed_.wait_for(lock, limit, [&] {
      for (std::size_t i = from; i < seen_.size(); ++i)
        if (pred(*seen_[i]))
        {
          found = seen_[i];
          return true;
        }
      return false;
    });
    return found;
  }

  [[nodiscard]] std::size_t count()
  {
    const std::scoped_lock lock{mutex_};
    return seen_.size();
  }

private:
  std::mutex mutex_;
  std::condition_variable changed_;
  std::vector<std::shared_ptr<const Snapshot>> seen_;
};

[[nodiscard]] std::string deck_with(std::string_view body)
{
  return std::format("\\documentclass{{beamer}}\n\\begin{{document}}\n\\begin{{frame}}{{One}}\n"
                     "{}\n\\end{{frame}}\n\\end{{document}}\n",
                     body);
}

// Writes a "PDF" naming the REV<n> tag of the root file.
constexpr std::string_view fake_tex = R"sh(#!/bin/sh
for a in "$@"; do
  last=$a
  case $a in -output-directory=*) out=${a#-output-directory=} ;; esac
done
name=${last%.tex}
printf '%%PDF-fake %s\n' "$(grep -o 'REV[0-9]*' "$last")" > "$out/$name.pdf"
printf '%s\n' "[1] Output written on $name.pdf (1 page)" > "$out/$name.log"
)sh";

/// A deck folder with talk.tex, and a fake TeX to build it.
struct Deck
{
  Scratch s;
  fs::path bin = s.dir / "bin";
  fs::path root = s.dir / "deck" / "talk.tex";
  Deck()
  {
    bin = deck::test::fake_tex(bin, fake_tex);
    fs::create_directories(root.parent_path());
    put(root, deck_with("REV1"));
  }
};

[[nodiscard]] deck::session::Options options(const fs::path& bin, const fs::path& builds)
{
  deck::session::Options opt;
  opt.compile.engine = "pdflatex";
  opt.compile.tools.chosen = {bin};
  opt.compile.tools.search_path = "";
  opt.compile.tools.install_folders = false;
  opt.compile.folder = builds;
  opt.compile.limit = 60s;
  opt.locate = false;
  opt.autosave = 0ms;
  return opt;
}

/// The change that turns REV<from> into REV<to> in the reading `x`.
[[nodiscard]] deck::Change bump(const Snapshot& x, const fs::path& root, std::string_view from, std::string_view to)
{
  const std::string& bytes = x.source->deck.files.at(root).bytes;
  const std::size_t at = bytes.find(from);
  return deck::Change{{root, {deck::Splice{{at, at + from.size()}, std::string{to}}}}};
}

[[nodiscard]] auto built(std::string_view rev)
{
  return [rev](const Snapshot& x) {
    return x.state == State::ready && x.shown && x.shown->pdf && x.shown->pdf->contains(rev);
  };
}

[[nodiscard]] bool holds(const Snapshot& x, const fs::path& root, std::string_view text)
{ return x.source && x.source->deck.files.contains(root) && x.source->deck.files.at(root).bytes.contains(text); }

[[nodiscard]] std::string_view fault_name(Fault f)
{
  switch (f)
  {
    case Fault::read:
      return "read";
    case Fault::create:
      return "create";
    case Fault::write:
      return "write";
    case Fault::flush:
      return "flush";
    case Fault::rename:
      return "rename";
    case Fault::start:
      return "start";
  }
  return "?";
}

// When any step of writing a file fails, the old bytes stay, nothing is left
// beside them, the message names the file, and the next write works.
void test_write_steps()
{
  const Scratch s;
  const fs::path file = s.dir / "talk.tex";
  fs::path temp = file;
  temp += ".deck-new";
  for (const Fault f : {Fault::create, Fault::write, Fault::flush, Fault::rename})
  {
    const std::string name{fault_name(f)};
    put(file, "old");
    deck::engine::fail(f);
    const auto written = deck::engine::write_file(file, "new");
    check(!written, name + ": the write is refused");
    check(!written && written.error().contains("talk.tex") && !written.error().contains("deck-new"),
          name + ": the message names the file: " + (written ? std::string{} : written.error()));
    check(got(file) == "old", name + ": the old bytes stay");
    check(!fs::exists(temp), name + ": nothing is left beside the file");
    check(deck::engine::write_file(file, "new").has_value() && got(file) == "new", name + ": the next write works");
  }

  put(file, "old");
  deck::engine::fail(Fault::read);
  check(!deck::engine::read_file(file), "read: refused");
  check(got(file) == "old", "read: the next read works");

  // A save that fails to write is a failure, not a change made outside.
  deck::engine::fail(Fault::write, 1, file);
  const auto saved = deck::engine::save(file, "old", "new");
  check(!saved && saved.error().reason == deck::engine::SaveRefused::Reason::failed,
        "a save whose write fails says it failed");
  check(got(file) == "old", "a failed save leaves the file");

  // Turned off, and counted: the second write from now fails.
  deck::engine::fail(Fault::write, 2);
  check(deck::engine::write_file(file, "a").has_value(), "the first write of two goes");
  check(!deck::engine::write_file(file, "b"), "the second fails");
  deck::engine::fail(Fault::write, 1, file);
  deck::engine::fail(Fault::write, 0);
  check(deck::engine::write_file(file, "c").has_value(), "turned off, writes go");

  // Only on one file: others are written meanwhile.
  const fs::path other = s.dir / "other.tex";
  deck::engine::fail(Fault::write, 1, other);
  check(deck::engine::write_file(file, "d").has_value(), "only on another file: this one is written");
  check(!deck::engine::write_file(other, "d"), "only on another file: that one fails");
}

// When the session's saves fail, the edit stays unsaved and is not taken for
// an outside change. Saved again, it goes. The session's rules hold
// throughout, or a debug build would stop.
void test_session_saves()
{
  const Deck d;
  Recorder rec;
  deck::session::Session session{options(d.bin, d.s.dir / "builds"), std::ref(rec)};
  session.open(d.root);
  auto a = rec.wait(0, built("REV1"));
  check(a != nullptr, "opened");
  if (!a)
    return;

  // Saving everything (⌘S), the write failing.
  std::size_t n = rec.count();
  session.edit(a->source->revision, bump(*a, d.root, "REV1", "REV2"));
  auto b = rec.wait(n, built("REV2"));
  check(b != nullptr && b->unsaved.size() == 1, "edited: one file unsaved");
  if (!b)
    return;
  n = rec.count();
  deck::engine::fail(Fault::write, 1, d.root);
  session.save_all();
  auto c = rec.wait(n, [](const Snapshot& x) { return !x.refused.empty(); });
  check(c != nullptr, "save all: refused");
  if (!c)
    return;
  check(c->refused.front().why.reason == deck::engine::SaveRefused::Reason::failed, "save all: failed, said so");
  check(c->conflicts.empty(), "save all: not taken for a change made outside");
  check(c->unsaved.size() == 1, "save all: the edit stays unsaved");
  check(got(d.root).contains("REV1"), "save all: the file is as it was");
  n = rec.count();
  session.save_all();
  auto e = rec.wait(n, [](const Snapshot& x) { return x.unsaved.empty(); });
  check(e != nullptr && e->refused.empty(), "save all again: saved");
  check(got(d.root).contains("REV2"), "save all again: written");

  // Saving the file from the source pane, the rename failing, then saved.
  const std::string held = e ? e->source->deck.files.at(d.root).bytes : std::string{};
  std::string edited = held;
  edited.replace(edited.find("REV2"), 4, "REV3");
  n = rec.count();
  deck::engine::fail(Fault::rename, 1, d.root);
  session.save(d.root, held, edited);
  auto f = rec.wait(n, [](const Snapshot& x) { return !x.refused.empty(); });
  check(f != nullptr && f->conflicts.empty() && f->unsaved.size() == 1, "save: refused, kept unsaved, no conflict");
  check(got(d.root).contains("REV2"), "save: the file is as it was");
  n = rec.count();
  session.save(d.root, edited, edited);
  auto g = rec.wait(n, [](const Snapshot& x) { return x.unsaved.empty() && x.refused.empty(); });
  check(g != nullptr && g->conflicts.empty(), "save again: saved, no conflict left");
  check(got(d.root).contains("REV3"), "save again: written");
}

// Autosave whose write fails tries again on its own.
void test_autosave_retries()
{
  const Deck d;
  deck::session::Options opt = options(d.bin, d.s.dir / "builds");
  opt.autosave = 2s;
  Recorder rec;
  deck::session::Session session{opt, std::ref(rec)};
  session.open(d.root);
  auto a = rec.wait(0, built("REV1"));
  check(a != nullptr, "autosave: opened");
  if (!a)
    return;
  const std::size_t n = rec.count();
  session.edit(a->source->revision, bump(*a, d.root, "REV1", "REV2"));
  // After the build, whose own writes would meet the failure first.
  check(rec.wait(n, built("REV2")) != nullptr, "autosave: edited and built");
  deck::engine::fail(Fault::flush, 1, d.root);
  auto b = rec.wait(n, [](const Snapshot& x) { return !x.refused.empty(); });
  check(b != nullptr && b->conflicts.empty() && !b->unsaved.empty(), "autosave: the write fails, the edit kept");
  auto c = rec.wait(n, [](const Snapshot& x) { return x.unsaved.empty(); });
  check(c != nullptr, "autosave: tried again, and saved");
  check(got(d.root).contains("REV2"), "autosave: written");
}

// A deck that cannot be read and TeX that cannot start are reported, and all
// is well once the trouble is gone.
void test_open_and_build()
{
  const Deck d;
  Recorder rec;
  deck::session::Session session{options(d.bin, d.s.dir / "builds"), std::ref(rec)};
  deck::engine::fail(Fault::read, 1, d.root);
  session.open(d.root);
  auto a = rec.wait(0, [](const Snapshot& x) { return x.state == State::closed && !x.error.empty(); });
  check(a != nullptr && a->error.contains("talk.tex"), "unreadable: said, naming the file");
  std::size_t n = rec.count();
  session.reload();
  check(rec.wait(n, built("REV1")) != nullptr, "unreadable: read again, opened and built");

  n = rec.count();
  deck::engine::fail(Fault::start);
  session.reload();
  auto b = rec.wait(n, [](const Snapshot& x) { return x.state == State::failed; });
  check(b != nullptr, "TeX not started: the build failed");
  if (b)
  {
    const std::string why = b->error + (b->latest && b->latest->truth ? b->latest->truth->run.error : std::string{});
    check(why.contains("pdflatex"), "TeX not started: said, naming it: " + why);
  }
  n = rec.count();
  session.reload();
  check(rec.wait(n, built("REV1")) != nullptr, "TeX not started: built when started again");
}

// The child: a session with an unsaved edit, which then stops.
int stop_with(std::string_view how, const fs::path& root, const fs::path& bin, const fs::path& builds)
{
  deck::stop_on_uncaught();
  Recorder rec;
  deck::session::Session session{options(bin, builds), std::ref(rec)};
  session.open(root);
  auto a = rec.wait(0, built("REV1"));
  if (!a)
    return 2;
  const std::size_t n = rec.count();
  session.edit(a->source->revision, bump(*a, root, "REV1", "REV2"));
  if (!rec.wait(n, [](const Snapshot& x) { return !x.unsaved.empty(); }))
    return 3;
  // An exit of our own after the session's last words tells the parent they
  // ran, in place of the abort that would leave a crash report.
  const std::uint64_t ours = deck::add_last_words([] { std::_Exit(70); });
  (void)ours;
  if (how == "rule")
    deck::require(false, "a rule broken on purpose");
  if (how == "exception")
    std::thread{[] { throw std::runtime_error{"thrown on purpose"}; }}.join();
  return 4;
}

// An app stopped with an unsaved edit keeps the edit beside the file and
// offers it back on the next open. Restored, it can be undone; discarded, it
// is gone.
void test_rescue(const char* self)
{
  std::vector<std::string> hows{"exception"};
  if (deck::config::is_debug)
    hows.emplace_back("rule");
  for (const std::string& how : hows)
  {
    const Deck d;
    const fs::path rescued = deck::session::rescue_path(d.root);
    const std::string child = std::format("\"{}\" stop-with {} \"{}\" \"{}\" \"{}\"", self, how, d.root.string(),
                                          d.bin.string(), (d.s.dir / "builds").string());
#if defined(_WIN32)
    // cmd.exe drops the first and last quote of its line, so the line gets
    // an extra pair for it to drop. It returns the exit code itself.
    const int status = std::system(std::format("\"{} 2>NUL\"", child).c_str());
    const int code = status;
#else
    const int status = std::system(std::format("{} 2>/dev/null", child).c_str());
    const int code = status >> 8;
#endif
    check(status != -1 && code == 70, std::format("{}: stopped, after its last words ({})", how, status));
    check(got(d.root).contains("REV1"), how + ": the file itself is as it was");
    check(fs::exists(rescued) && got(rescued).contains("REV2"), how + ": the unsaved edit is kept beside it");

    Recorder rec;
    deck::session::Session session{options(d.bin, d.s.dir / "builds"), std::ref(rec)};
    session.open(d.root);
    auto a = rec.wait(0, [&](const Snapshot& x) { return x.source != nullptr; });
    check(a != nullptr && a->rescued == std::vector{d.root}, how + ": offered back on opening");
    if (!a)
      continue;
    const bool keep = how == "exception";
    std::size_t n = rec.count();
    session.restore(d.root, keep);
    auto b = rec.wait(n, [](const Snapshot& x) { return x.rescued.empty(); });
    check(b != nullptr, how + ": answered");
    check(!fs::exists(rescued), how + ": the kept copy is removed");
    check(got(d.root).contains("REV1"), how + ": nothing is written to the file");
    if (!keep)
    {
      check(b && b->unsaved.empty() && holds(*b, d.root, "REV1"), "discarded: the deck as it was");
      continue;
    }
    auto c = rec.wait(n, [&](const Snapshot& x) { return holds(x, d.root, "REV2"); });
    check(c != nullptr && c->unsaved == std::vector{d.root} && c->can_undo, "restored: an unsaved edit, undoable");
    n = rec.count();
    session.undo();
    check(rec.wait(n, [&](const Snapshot& x) { return x.unsaved.empty() && holds(x, d.root, "REV1"); }) != nullptr,
          "restored: undone");
  }
}

} // namespace

int main(int argc, char** argv)
{
  if (argc == 6 && std::string_view{argv[1]} == "stop-with")
    return stop_with(argv[2], argv[3], argv[4], argv[5]);
  test_write_steps();
  test_session_saves();
  test_autosave_retries();
  test_open_and_build();
  test_rescue(argv[0]);
  return deck::test::finish();
}
