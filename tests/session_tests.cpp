// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The engine thread (deck.session): saving, building, and noticing outside
// changes. A failed build keeps the last good PDF, and a newer save stops
// the build under way.
//
// Usage: deck_session_tests                 with a fake TeX, a shell script
//        deck_session_tests <tests/corpus>  the sample deck, with real TeX
//
// The fake TeX writes a "PDF" naming the REV<n> tag found in the root
// file, fails when it finds BROKEN, and sleeps when it finds SLOW, so that
// stopping a build can be seen without depending on how fast TeX is.

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.session;
import deck.test;

namespace fs = std::filesystem;
using namespace std::chrono_literals;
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
    dir = fs::temp_directory_path() / std::format("deck-session-tests-{}", stamp);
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

  /// The first snapshot after the `from`th that satisfies `pred`, waiting
  /// up to `limit`.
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

  [[nodiscard]] std::vector<std::shared_ptr<const Snapshot>> all()
  {
    const std::scoped_lock lock{mutex_};
    return seen_;
  }

private:
  std::mutex mutex_;
  std::condition_variable changed_;
  std::vector<std::shared_ptr<const Snapshot>> seen_;
};

[[nodiscard]] std::string shown_pdf(const Snapshot& s)
{ return s.shown && s.shown->pdf ? *s.shown->pdf : std::string{}; }

[[nodiscard]] std::string deck_with(std::string_view body)
{
  return std::format("\\documentclass{{beamer}}\n\\begin{{document}}\n\\begin{{frame}}{{One}}\n"
                     "{}\n\\end{{frame}}\n\\end{{document}}\n",
                     body);
}

constexpr std::string_view fake_tex = R"sh(#!/bin/sh
for a in "$@"; do
  last=$a
  case $a in -output-directory=*) out=${a#-output-directory=} ;; esac
done
name=${last%.tex}
if grep -q SLOW "$last"; then sleep 30; fi
if grep -q BROKEN "$last"; then
  printf '%s\n' "./$last:4: Undefined control sequence." > "$out/$name.log"
  exit 1
fi
printf '%%PDF-fake %s\n' "$(grep -o 'REV[0-9]*' "$last")" > "$out/$name.pdf"
printf '%s\n' "[1] Output written on $name.pdf (1 page)" > "$out/$name.log"
)sh";

/// Shell that holds for a run on a deck, which names a REV, and not for the
/// run that works out a theme's colors, made whenever the session is idle.
constexpr std::string_view counts_decks = R"sh(for a in "$@"; do f=$a; done; grep -q REV "$f")sh";

void test_fake_tex()
{
  const Scratch s;
  const fs::path bin = deck::test::fake_tex(s.dir / "bin", fake_tex);
  const fs::path deck_dir = s.dir / "deck";
  fs::create_directories(deck_dir);
  const fs::path root = deck_dir / "talk.tex";
  put(root, deck_with("REV1"));

  deck::session::Options opt;
  opt.compile.engine = "pdflatex";
  opt.compile.tools.chosen = {bin};
  opt.compile.tools.search_path = "";
  opt.compile.tools.install_folders = false;
  opt.compile.folder = s.dir / "builds";
  opt.compile.limit = 60s;

  Recorder rec;
  auto ready = [](std::string_view rev) {
    return [rev](const Snapshot& x) { return x.state == State::ready && shown_pdf(x).contains(rev); };
  };
  std::optional<deck::session::Session> owner;
  owner.emplace(opt, std::ref(rec));
  {
    deck::session::Session& session = *owner;
    check(session.latest()->state == State::closed, "closed before opening");

    // Open: read, build, locate.
    session.open(root);
    auto a = rec.wait(0, ready("REV1"));
    check(a != nullptr, "the first build is shown");
    if (a)
    {
      check(a->source && a->source->revision == 1, "first reading is revision 1");
      check(a->source && a->source->outline.frames == 1, "one frame read");
      check(a->latest == a->shown, "the newest build is the one shown");
      check(a->shown->locator != nullptr || !a->shown->locator_error.empty(), "the locator build ran");
    }

    // New settings rebuild the open deck. A missing engine fails, and the
    // deck builds again once the user's engine is back.
    {
      deck::session::Options other = opt;
      other.compile.engine.clear();
      other.compile.default_engine = "xelatex";
      other.compile.folder.clear(); // kept as it was
      std::size_t at = rec.count();
      session.configure(other);
      const auto failed =
        rec.wait(at, [](const Snapshot& x) { return x.state == State::failed && x.error.contains("xelatex"); });
      check(failed != nullptr, "configured: built again with the user's engine, not found here");
      other.compile.default_engine = "pdflatex";
      at = rec.count();
      session.configure(other);
      check(rec.wait(at, ready("REV1")) != nullptr, "and with pdflatex again, built");
    }

    // Save: written, read again, built.
    std::size_t from = rec.count();
    const std::uint64_t read_before = session.latest()->source->revision;
    session.save(root, deck_with("REV1"), deck_with("REV2"));
    auto b = rec.wait(from, ready("REV2"));
    check(b != nullptr, "a save is built");
    check(deck::test::read_file(root) == deck_with("REV2"), "the save is written");
    if (b)
      check(b->source->revision == read_before + 1, "a save makes a new reading");

    // A save whose base is not what the disk holds is refused.
    from = rec.count();
    session.save(root, deck_with("REV1"), deck_with("REV3"));
    auto c = rec.wait(from, [](const Snapshot& x) { return !x.refused.empty(); });
    check(c != nullptr, "a save over an outside change is refused");
    if (c)
      check(c->refused[0].why.reason == deck::engine::SaveRefused::Reason::changed_outside,
            "refused as changed outside");
    check(deck::test::read_file(root) == deck_with("REV2"), "the refused save wrote nothing");

    // The user keeps their version over the outside change.
    from = rec.count();
    session.overwrite(root, deck_with("REV3"));
    check(rec.wait(from, ready("REV3")) != nullptr, "an overwrite is built");
    check(deck::test::read_file(root) == deck_with("REV3"), "an overwrite is written");

    // A failed build keeps the last good PDF on show.
    from = rec.count();
    session.save(root, deck_with("REV3"), deck_with("REV4 BROKEN"));
    auto d = rec.wait(from, [](const Snapshot& x) { return x.state == State::failed; });
    check(d != nullptr, "a broken deck fails");
    if (d)
    {
      check(d->latest && !d->latest->succeeded(), "the newest build made no PDF");
      check(shown_pdf(*d).contains("REV3"), "the last good PDF stays on show");
      check(d->latest && d->latest->truth->errors() == 1, "its error is reported");
    }

    // A newer save stops a slow build.
    from = rec.count();
    session.save(root, deck_with("REV4 BROKEN"), deck_with("REV5 SLOW"));
    auto e = rec.wait(from, [](const Snapshot& x) {
      return x.state == State::building && x.source->deck.files.begin()->second.bytes.contains("SLOW");
    });
    check(e != nullptr, "the slow build starts");
    const auto started = std::chrono::steady_clock::now();
    // A refused save stops it too; the deck is then built again.
    from = rec.count();
    session.save(root, deck_with("stale"), deck_with("REV9"));
    auto refused = rec.wait(from, [](const Snapshot& x) { return !x.refused.empty(); });
    check(refused != nullptr, "refused during a build");
    auto again = rec.wait(from, [&](const Snapshot& x) {
      return x.state == State::building && e && x.source->revision > e->source->revision;
    });
    check(again != nullptr, "a build stopped by a refused save starts again");
    from = rec.count();
    session.save(root, deck_with("REV5 SLOW"), deck_with("REV6"));
    auto f = rec.wait(from, ready("REV6"), 20s);
    check(f != nullptr, "the newer save is built");
    check(std::chrono::steady_clock::now() - started < 15s, "without waiting for the slow build");
    for (const auto& x : rec.all())
      check(!shown_pdf(*x).contains("REV5"), "the stopped build is never shown");

    // An outside change is noticed by the check and built.
    put(root, deck_with("REV7"));
    from = rec.count();
    session.check_disk();
    auto g = rec.wait(from, ready("REV7"));
    check(g != nullptr, "an outside change is built");
    auto h = rec.wait(from, [](const Snapshot& x) { return !x.changed_outside.empty(); });
    check(h != nullptr && h->changed_outside[0] == root.lexically_normal(), "the changed file is named");

    // Nothing changed: the check publishes nothing.
    from = rec.count();
    session.check_disk();
    check(rec.wait(from, [](const Snapshot&) { return true; }, 500ms) == nullptr, "an unchanged deck is left alone");

    // A deck that cannot be read.
    from = rec.count();
    session.open(deck_dir / "missing.tex");
    auto i = rec.wait(from, [](const Snapshot& x) { return x.state == State::closed; });
    check(i != nullptr && !i->error.empty() && i->shown == nullptr, "a missing deck is closed, and nothing is shown");

    // Destroyed during a slow build: the build is stopped.
    put(root, deck_with("REV8 SLOW"));
    from = rec.count();
    session.open(root);
    check(rec.wait(from, [](const Snapshot& x) { return x.state == State::building; }) != nullptr,
          "the last slow build starts");
  }
  const auto closing = std::chrono::steady_clock::now();
  owner.reset();
  check(std::chrono::steady_clock::now() - closing < 10s, "closing the session stops its build");
  const auto all = rec.all();
  for (std::size_t k = 1; k < all.size(); ++k)
    check(all[k]->number == all[k - 1]->number + 1, "snapshots come in order");
}

/// A deck naming a font the system could download isn't built, because TeX
/// would wait while the system offers the download. It builds once the font
/// is there, or without it when the user asks, and that choice holds for
/// later builds. The fonts are stand-ins named in a comment in the deck.
void test_fonts_held()
{
  const Scratch s;
  const fs::path counted = s.dir / "runs";
  std::string script{fake_tex};
  script.insert(script.find('\n') + 1, std::format("{} && echo run >> '{}'\n", counts_decks, counted.string()));
  const fs::path bin = deck::test::fake_tex(s.dir / "bin", script, s.dir / "builds", counted);
  const fs::path deck_dir = s.dir / "deck";
  fs::create_directories(deck_dir);
  const fs::path root = deck_dir / "talk.tex";
  auto deck_naming = [](std::string_view fonts, std::string_view rev) {
    return std::format("% fonts: {}\n{}", fonts, deck_with(rev));
  };
  put(root, deck_naming("Offered Serif", "REV1"));
  auto runs = [&] {
    std::error_code ec;
    if (!fs::exists(counted, ec))
      return std::ptrdiff_t{0};
    const std::string text = deck::test::read_file(counted);
    return std::ranges::count(text, '\n');
  };

  deck::session::Options opt;
  opt.compile.engine = "pdflatex";
  opt.compile.tools.chosen = {bin};
  opt.compile.tools.search_path = "";
  opt.compile.tools.install_folders = false;
  opt.compile.folder = s.dir / "builds";
  opt.compile.limit = 60s;
  opt.locate = false;
  // "Offered Serif" can be downloaded until `here`; "Offered Sans" always.
  std::atomic<bool> here{false};
  opt.fonts_to_download = [&here](std::string_view bytes, const fs::path&) {
    std::vector<std::string> out;
    if (!here && bytes.contains("Offered Serif"))
      out.emplace_back("Offered Serif");
    if (bytes.contains("Offered Sans"))
      out.emplace_back("Offered Sans");
    return out;
  };
  auto waiting_on = [](std::string_view font) {
    return [font](const Snapshot& x) {
      return x.state == State::waiting && x.fonts_held == std::vector<std::string>{std::string{font}};
    };
  };
  auto ready = [](std::string_view rev) {
    return [rev](const Snapshot& x) { return x.state == State::ready && shown_pdf(x).contains(rev); };
  };

  Recorder rec;
  deck::session::Session session{opt, std::ref(rec)};
  session.open(root);
  check(rec.wait(0, waiting_on("Offered Serif")) != nullptr, "fonts held: the build waits, saying on which font");
  check(runs() == 0, "fonts held: TeX did not run");

  // Downloaded: built when read again.
  here = true;
  std::size_t from = rec.count();
  session.reload();
  check(rec.wait(from, ready("REV1")) != nullptr, "fonts held: built once the font is there");
  check(runs() == 1, std::format("fonts held: TeX ran once ({})", runs()));

  // A font a later reading names holds that reading's build.
  put(root, deck_naming("Offered Serif, Offered Sans", "REV2"));
  from = rec.count();
  session.reload();
  check(rec.wait(from, waiting_on("Offered Sans")) != nullptr, "fonts held: a font named later holds the build");
  check(runs() == 1, "fonts held: TeX did not run for it");

  // Without it: built, and later builds do not wait on it.
  from = rec.count();
  session.build_without({"Offered Sans"});
  check(rec.wait(from, ready("REV2")) != nullptr, "fonts held: built without the font");
  put(root, deck_naming("Offered Serif, Offered Sans", "REV3"));
  from = rec.count();
  session.reload();
  check(rec.wait(from, ready("REV3")) != nullptr, "fonts held: a font built without holds no later build");
  check(runs() == 3, std::format("fonts held: TeX ran three times in all ({})", runs()));
}

/// A reopened deck that hasn't changed shows its last build without running
/// TeX. A changed one shows its last build until the new one is done.
/// Reload from disk always runs TeX.
void test_reopen()
{
  const Scratch s;
  const fs::path counted = s.dir / "runs";
  std::string script{fake_tex};
  script.insert(script.find('\n') + 1, std::format("{} && echo run >> '{}'\n", counts_decks, counted.string()));
  const fs::path bin = deck::test::fake_tex(s.dir / "bin", script, s.dir / "builds", counted);
  const fs::path deck_dir = s.dir / "deck";
  fs::create_directories(deck_dir);
  const fs::path root = deck_dir / "talk.tex";
  put(root, deck_with("REV1"));
  auto runs = [&] {
    const std::string text = deck::test::read_file(counted);
    return std::ranges::count(text, '\n');
  };

  deck::session::Options opt;
  opt.compile.engine = "pdflatex";
  opt.compile.tools.chosen = {bin};
  opt.compile.tools.search_path = "";
  opt.compile.tools.install_folders = false;
  opt.compile.folder = s.dir / "builds";
  opt.compile.limit = 60s;
  auto ready = [](std::string_view rev) {
    return [rev](const Snapshot& x) { return x.state == State::ready && shown_pdf(x).contains(rev); };
  };

  // The first time: TeX runs, for the truth and the locator.
  {
    Recorder rec;
    deck::session::Session session{opt, std::ref(rec)};
    session.open(root);
    const auto a = rec.wait(0, ready("REV1"));
    check(a != nullptr && !a->shown->truth->reused, "first open: built");
    check(a != nullptr && !a->shown->earlier, "first open: nothing from before");
  }
  const auto first = runs();
  check(first == 2, std::format("first open: TeX ran for the truth and the locator ({} runs)", first));

  // Again, unchanged: read back, TeX not run, nothing shown early.
  {
    Recorder rec;
    deck::session::Session session{opt, std::ref(rec)};
    session.open(root);
    const auto a = rec.wait(0, ready("REV1"));
    check(a != nullptr && a->shown->truth->reused, "reopened unchanged: read back");
    check(a != nullptr && a->shown->locator && a->shown->locator->built.reused,
          "reopened unchanged: the locator read back too");
    check(runs() == first, "reopened unchanged: TeX did not run");
    for (const auto& x : rec.all())
      check(!(x->shown && x->shown->earlier), "nothing shown from before");

    // Reload from disk runs TeX.
    const std::size_t from = rec.count();
    session.reload();
    // (A snapshot from before the reload is handled may come first.)
    const auto b =
      rec.wait(from, [](const Snapshot& x) { return x.state == State::ready && x.shown && !x.shown->truth->reused; });
    check(b != nullptr && shown_pdf(*b).contains("REV1"), "reload: built");
    // The locator's run follows the truth's, which is all `b` waited for.
    for (int tries = 0; tries < 100 && runs() < first + 2; ++tries)
      std::this_thread::sleep_for(50ms);
    check(runs() == first + 2, std::format("reload: TeX ran again ({} runs, {} before)", runs(), first));
  }

  // Changed while closed: the last build shown, marked, until the new one.
  put(root, deck_with("REV2 changed"));
  {
    Recorder rec;
    deck::session::Session session{opt, std::ref(rec)};
    session.open(root);
    const auto a = rec.wait(0, ready("REV2"));
    check(a != nullptr && !a->shown->earlier && !a->shown->truth->reused, "changed: built anew");
    const auto early = rec.wait(0, [](const Snapshot& x) { return x.state == State::building; });
    check(early != nullptr && early->shown && early->shown->earlier && shown_pdf(*early).contains("REV1"),
          "changed: the last build shown while building");
    check(early != nullptr && early->shown && !early->shown->locator && early->shown->truth->reports.empty(),
          "changed: shown with no locator and no problems");
  }

  // A build that failed is not read back: TeX runs again.
  put(root, deck_with("REV3 BROKEN"));
  {
    Recorder rec;
    deck::session::Session session{opt, std::ref(rec)};
    session.open(root);
    check(rec.wait(0, [](const Snapshot& x) { return x.state == State::failed; }) != nullptr, "broken: failed");
  }
  const auto broken = runs();
  {
    Recorder rec;
    deck::session::Session session{opt, std::ref(rec)};
    session.open(root);
    check(rec.wait(0, [](const Snapshot& x) { return x.state == State::failed; }) != nullptr,
          "broken, reopened: failed again");
    check(runs() == broken + 1, "broken, reopened: TeX ran");
  }
}

/// What the window shows, from a reading made in memory.
/// A frame indented in its file is shown from the pane's left edge, and
/// written back with its indent: byte for byte when unedited.
void test_indented_frames(const fs::path& root)
{
  using deck::session::common_indent;
  using deck::session::dedent;
  using deck::session::reindent;
  check(dedent("\t\ta\n\n\tb\n", "\t") == "\ta\n\nb\n", "the indent off each line that has it");
  check(reindent("\ta\n\nb\n", "\t") == "\t\ta\n\n\tb\n", "and on each line not empty");
  check(common_indent("\t\ta\n\n\tb\n", "\t") == "\t", "every line in, or empty");
  check(common_indent("\ta\nb\n", "\t").empty(), "not when a line stands further out");
  check(common_indent("\ta\n\t\n", "\t").empty(), "not when a line is the indent alone: it would come back empty");
  check(common_indent("  a\n", "\t").empty(), "spaces are not a tab");

  const std::string bytes = "\\begin{document}\n"
                            "\t\\begin{frame}\n"
                            "\t\t\\frametitle{T}\n"
                            "\n"
                            "\t\t\\begin{itemize}\n"
                            "\t\t\t\\item one\n"
                            "\t\t\\end{itemize}\n"
                            "\t\\end{frame}\n"
                            "\t\\begin{frame}\n"
                            "\t\tIn\n"
                            "out\n"
                            "\t\\end{frame}\n"
                            "\\end{document}\n";
  const deck::session::Source s{
    3, deck::beamer::load(root, [&](const fs::path& p) { return p == root ? std::optional{bytes} : std::nullopt; })};
  const auto items = deck::session::frame_items(s, {});
  check(items.size() == 2, "two indented frames");
  if (items.size() != 2)
    return;
  const auto f = deck::session::fence(*items[0].entry);
  check(f && f->body.indent == "\t", "the first shown without its tab");
  if (f)
  {
    const std::string shown = deck::session::shown_text(bytes, f->body);
    check(shown == "\t\\frametitle{T}\n\n\t\\begin{itemize}\n\t\t\\item one\n\t\\end{itemize}",
          std::format("the body from the left edge, its own indents kept: '{}'", shown));
    check(deck::session::splice_back(bytes, f->body, shown) == bytes, "unedited, unchanged");
    std::string typed = shown;
    typed.replace(typed.find("\n\n"), 2, "\n\tNew\n\n");
    std::string expected = bytes;
    expected.replace(expected.find("\n\n"), 2, "\n\t\tNew\n\n");
    check(deck::session::splice_back(bytes, f->body, typed) == expected,
          "a typed line goes back at the frame's indent");
    // A place in the file, found in the pane.
    const std::size_t one = bytes.find("one");
    const std::size_t at = deck::session::shown_offset(bytes, f->body, one);
    check(at < shown.size() && shown.substr(at, 3) == "one",
          std::format("a byte of the file found in the pane: {}", at));
    check(deck::session::shown_offset(bytes, f->body, f->body.span.begin) == 0, "its start");
    // And back: every place of the pane is the file's byte it shows.
    bool round = true;
    for (std::size_t k = 0; k <= shown.size(); ++k)
    {
      const std::size_t back = deck::session::file_offset(bytes, f->body, k);
      if (deck::session::shown_offset(bytes, f->body, back) != k)
        round = false;
    }
    check(round, "a place in the pane found in the file, and back");
    check(deck::session::file_offset(bytes, f->body, at) == one, "the pane's 'one' in the file");
  }
  const auto g = deck::session::fence(*items[1].entry);
  check(g && g->body.indent.empty(), "a frame with a line further out is shown as it is");
  if (g)
    check(deck::session::shown_text(bytes, g->body) == "\t\tIn\nout", "as it is");
  // Past the shown text: its end.
  if (f)
    check(deck::session::shown_offset(bytes, f->body, f->body.span.end) ==
            deck::session::shown_text(bytes, f->body).size(),
          "the closing newline's place is the shown text's end");
}

void test_selection_from_source(const fs::path& root)
{
  using deck::session::Level;
  using deck::session::Selection;
  const std::string bytes = "\\begin{document}\n"
                            "\\begin{frame}{Head}{Under}\n"
                            "Some \\emph{lead} text.\n"
                            "\\begin{itemize}\n"
                            "\\item one\n"
                            "\\item two\n"
                            "\\end{itemize}\n"
                            "\\end{frame}\n"
                            "\\end{document}\n";
  const deck::session::Source s{
    1, deck::beamer::load(root, [&](const fs::path& p) { return p == root ? std::optional{bytes} : std::nullopt; })};
  const auto frames = deck::session::frame_items(s, {});
  check(frames.size() == 1, "one frame");
  if (frames.size() != 1)
    return;
  auto at = [&](std::string_view what, std::size_t plus = 0) {
    return deck::session::selection_at(frames, root, bytes.find(what) + plus);
  };
  check(!deck::session::selection_at(frames, root, 3), "outside every frame: nothing");
  check(at("\\begin{frame}") == Selection{1, Level::frame, {}}, "the frame's opening line");
  check(at("Head", 2) == Selection{1, Level::title, {}}, "in the title");
  check(at("Under", 2) == Selection{1, Level::subtitle, {}}, "in the subtitle");
  check(at("lead") == Selection{1, Level::block, {0}}, "in a paragraph");
  check(at("two", 1) == Selection{1, Level::block, {1, 1}}, "in an item's own text: the item");
  check(at("\\end{itemize}") == Selection{1, Level::block, {1}}, "the list's end: the list");
  check(at("\\end{frame}") == Selection{1, Level::frame, {}}, "the frame's last line");

  // The subtitle is text edited in place, through its own edit.
  const Selection sub{1, Level::subtitle, {}};
  const auto own = deck::session::in_place(frames, sub);
  check(own && own->text == "Under", "the subtitle's text");
  const auto change = deck::session::edit_in_place(frames, sub, "Below");
  check(change && change->size() == 1, "the subtitle changed in one edit");
  if (change && change->size() == 1)
  {
    deck::Files files{{root, bytes}};
    const auto applied = deck::apply(files, *change);
    check(applied.has_value() && files[root].find("{Head}{Below}") != std::string::npos, "written where it was");
  }
}

void test_runs()
{
  using deck::session::read_runs;
  using deck::session::write_runs;
  // Each of these comes back exactly.
  for (const std::string_view s :
       {std::string_view{"plain"}, std::string_view{"a \\emph{b} c"}, std::string_view{"\\emph{a}\\emph{b}"},
        std::string_view{"\\textbf{a \\emph{b} c}"}, std::string_view{"\\textbf{\\emph{b}}"},
        std::string_view{"$x^{2}$ and \\alert{y}"}, std::string_view{"\\emph {a}"}, std::string_view{"\\emph{}"},
        std::string_view{"\\emph{a % c\n}"}, std::string_view{"\\emph{a"}, std::string_view{"\\{\\emph{\\}}"},
        std::string_view{"\\alert<2>{x}"}, std::string_view{"\\\\\\emph{x}\\\\"}})
    check(write_runs(read_runs(s)) == s, std::format("comes back as written: '{}'", s));
  const auto r = read_runs("a \\textbf{b \\emph{c}} d");
  check(r.size() == 4 && r[0].text == "a " && r[0].styles.empty() && r[1].text == "b " && r[1].styles.size() == 1 &&
          r[1].styles[0].command == "textbf" && r[2].text == "c" && r[2].styles.size() == 2 &&
          r[2].styles[1].command == "emph" && r[3].text == " d",
        "runs, styles outermost first");
  check(read_runs("\\emph{}").size() == 1 && read_runs("\\emph{}")[0].styles.empty(), "an empty argument stays TeX");
  // Text styled anew, and text typed into a style.
  std::vector<deck::session::Run> typed = r;
  typed[0].styles.push_back({"emph", 99});
  check(write_runs(typed) == "\\emph{a }\\textbf{b \\emph{c}} d", "a style added");
  typed = r;
  typed[1].text = "bold ";
  check(write_runs(typed) == "a \\textbf{bold \\emph{c}} d", "typed inside a style");
  typed = r;
  typed[2].styles.pop_back();
  check(write_runs(typed) == "a \\textbf{b c} d", "a style taken off part of one");
}

void test_view_logic()
{
  const fs::path root = "/decks/talk.tex";
  const std::string main_bytes = "\\documentclass{beamer}\n"
                                 "\\begin{document}\n"
                                 "\\section{Opening   words}\n"
                                 "\\begin{frame}{First\n  frame}\n"
                                 "\\begin{itemize}\n"
                                 "\\item one\n"
                                 "\\item two\n"
                                 "\\end{itemize}\n"
                                 "\\end{frame}\n"
                                 "\\input{more}\n"
                                 "\\end{document}";
  const std::string more_bytes = "\\begin{frame}\nNo title\n\\end{frame}";
  auto reader = [&](const fs::path& p) -> std::optional<std::string> {
    if (p == root)
      return main_bytes;
    if (p == "/decks/more.tex")
      return more_bytes;
    return std::nullopt;
  };
  const deck::session::Source source{1, deck::beamer::load(root, reader)};

  const std::vector<deck::beamer::FramePages> nav{{1, 3}, {4, 4}};
  const auto frames = deck::session::frame_items(source, nav);
  check(frames.size() == 2, "two frames listed");
  if (frames.size() != 2)
    return;
  check(frames[0].title == "First frame", "a title spread over lines is one line");
  check(frames[0].section == "Opening words", "the frame's section");
  check(frames[1].title.empty(), "a frame without a title");
  check(frames[0].slides() == 3 && frames[1].slides() == 1, "slides per frame from the build");
  check(deck::session::frame_of_page(frames, 3) == 1, "page 3 is frame 1's");
  check(deck::session::frame_of_page(frames, 4) == 2, "page 4 is frame 2's");
  check(!deck::session::frame_of_page(frames, 5), "no frame has page 5");
  const std::vector<deck::beamer::FramePages> short_nav{{1, 3}};
  check(!deck::session::frame_items(source, short_nav)[0].pages, "no pages when the build's frames do not match");

  // Narrowed to the first frame: lines 4 to 10 of the root file.
  const auto n = deck::session::narrow(*frames[0].entry);
  const std::string_view shown = text(n.span, main_bytes);
  check(n.file == root && n.first_line == 4, "narrowed from the frame's first line");
  check(shown.starts_with("\\begin{frame}") && shown.ends_with("\\end{frame}\n"),
        "whole lines, the last newline included");
  check(deck::session::pane_line(n, main_bytes, root, 4) == 0, "file line 4 is pane line 0");
  check(deck::session::pane_line(n, main_bytes, root, 9) == 5, "file line 9 is pane line 5");
  check(deck::session::pane_line(n, main_bytes, root, 10) == 6, "the frame's last line");
  check(!deck::session::pane_line(n, main_bytes, root, 11), "line 11 is not shown");
  check(!deck::session::pane_line(n, main_bytes, root, 3), "line 3 is not shown");
  check(!deck::session::pane_line(n, main_bytes, "/decks/more.tex", 5), "another file");

  // Saving the pane writes it back in place.
  std::string edited{shown};
  edited.replace(edited.find("one"), 3, "uno");
  const std::string saved = deck::session::splice_back(main_bytes, n, edited);
  std::string expected = main_bytes;
  expected.replace(expected.find("one"), 3, "uno");
  check(saved == expected, "the pane's text goes back where it came from");
  check(deck::session::splice_back(main_bytes, n, shown) == main_bytes, "unchanged, the file is unchanged");

  // Fenced: the opening lines (title over two) and `\end{frame}` locked.
  const auto f = deck::session::fence(*frames[0].entry);
  check(f.has_value(), "the first frame can be fenced");
  if (f)
  {
    check(text(f->head, main_bytes) == "\\begin{frame}{First\n  frame}\n", "its head");
    check(text(f->body.span, main_bytes) == "\\begin{itemize}\n\\item one\n\\item two\n\\end{itemize}\n", "its body");
    check(text(f->foot, main_bytes) == "\\end{frame}\n", "its foot");
    check(f->body.first_line == 6, "the body starts on line 6");
    check(deck::session::pane_line(f->body, main_bytes, root, 7) == 1, "line 7 is body line 1");
    check(!deck::session::pane_line(f->body, main_bytes, root, 5), "a head line is not the body's");
    std::string body = deck::session::shown_text(main_bytes, f->body);
    check(body == "\\begin{itemize}\n\\item one\n\\item two\n\\end{itemize}",
          "shown without the newline before \\end{frame}: no empty last line");
    check(deck::session::splice_back(main_bytes, f->body, body) == main_bytes, "and written back with it");
    body.replace(body.find("two"), 3, "dos");
    std::string expected_body = main_bytes;
    expected_body.replace(expected_body.find("two"), 3, "dos");
    check(deck::session::splice_back(main_bytes, f->body, body) == expected_body,
          "the body goes back between the locked lines");
  }
  const auto g = deck::session::fence(*frames[1].entry);
  check(g && text(g->body.span, more_bytes) == "No title\n" && text(g->foot, more_bytes) == "\\end{frame}",
        "a frame ending its file without a newline");
  {
    const std::string inline_bytes = "\\begin{document}\n\\begin{frame}{T} Words\n\\end{frame}\n"
                                     "\\begin{frame}\nMore \\end{frame}\n\\end{document}";
    const deck::session::Source s{2, deck::beamer::load(root, [&](const fs::path& p) {
                                    return p == root ? std::optional{inline_bytes} : std::nullopt;
                                  })};
    const auto items = deck::session::frame_items(s, {});
    check(items.size() == 2 && !deck::session::fence(*items[0].entry) && !deck::session::fence(*items[1].entry),
          "not fenced: words on the opening line, or before \\end{frame}");
  }
  test_indented_frames(root);

  // The last frame ends the file without a newline.
  const auto m = deck::session::narrow(*frames[1].entry);
  check(text(m.span, more_bytes) == more_bytes, "a frame filling its file");
  check(deck::session::pane_line(m, more_bytes, "/decks/more.tex", 3) == 2, "a last line without a newline is shown");
  const auto w = deck::session::whole(root, main_bytes);
  check(deck::session::pane_line(w, main_bytes, root, 11) == 10, "the whole file");

  // Block paths.
  const auto& blocks = frames[0].entry->view.blocks;
  const deck::Block* list = deck::session::block_at(blocks, {0});
  const deck::Block* item = deck::session::block_at(blocks, {0, 1});
  check(list != nullptr && item != nullptr && text(item->content, main_bytes) == "two", "a block found by its path");
  check(deck::session::block_at(blocks, {0, 7}) == nullptr, "a path past the blocks");

  // A click in an item's own text selects the item.
  using deck::beamer::BlockPath;
  check(item != nullptr && !item->children.empty() && deck::session::selectable(blocks, {0, 1, 0}) == BlockPath{0, 1},
        "an item's own paragraph selects the item");
  check(deck::session::selectable(blocks, {0, 1}) == BlockPath{0, 1} &&
          deck::session::selectable(blocks, {0}) == BlockPath{0},
        "anything else selects itself");
  {
    // An item shown in two steps is one bullet: a click on its second part
    // selects the item. A list inside an item is its own.
    const std::string split = "\\begin{document}\n\\begin{frame}\n\\begin{itemize}\n"
                              "\\uncover<3->{\\item Hit commutativity:}\n"
                              "\\uncover<4->{a \\emph{division ring} falls out!}\n"
                              "\\item Nested\n\\begin{itemize}\n\\item inner\n\\end{itemize}\n"
                              "\\end{itemize}\n\\end{frame}\n\\end{document}\n";
    const deck::session::Source s{
      4, deck::beamer::load(root, [&](const fs::path& p) { return p == root ? std::optional{split} : std::nullopt; })};
    const auto items = deck::session::frame_items(s, {});
    check(items.size() == 1, "the split item's frame");
    if (items.size() == 1)
    {
      const auto& b = items[0].entry->view.blocks;
      const deck::Block* first = deck::session::block_at(b, {0, 0});
      int parts = 0;
      bool all_select_item = true;
      if (first != nullptr)
        for (std::size_t k = 0; k < first->children.size(); ++k)
        {
          const deck::Block& c = first->children[k];
          if (c.kind != deck::BlockKind::text && c.kind != deck::BlockKind::group)
            continue;
          ++parts;
          if (deck::session::selectable(b, {0, 0, k}) != BlockPath{0, 0})
            all_select_item = false;
        }
      check(first != nullptr && first->kind == deck::BlockKind::item && parts >= 2 && all_select_item,
            std::format("each text part of the item selects the item ({} parts)", parts));
      // The nested list: a list child of item 2.
      const deck::Block* second = deck::session::block_at(b, {0, 1});
      std::optional<std::size_t> nested;
      if (second != nullptr)
        for (std::size_t k = 0; k < second->children.size(); ++k)
          if (second->children[k].kind == deck::BlockKind::list)
            nested = k;
      check(nested && deck::session::selectable(b, {0, 1, *nested}) == BlockPath{0, 1, *nested},
            "a list inside an item selects itself");
    }
  }

  // The selection: what it stands for, and widening it.
  using deck::session::Level;
  using deck::session::Selection;
  const Selection on_item{1, Level::block, {0, 1}};
  const auto item_src = deck::session::selected_source(frames, on_item);
  check(item_src && item_src->file == root && text(item_src->span, main_bytes) == "\\item two",
        "a selected item is its source");
  const Selection on_list = deck::session::widen(on_item);
  check(on_list == Selection{1, Level::block, {0}}, "an item widens to its list");
  const Selection on_frame = deck::session::widen(on_list);
  check(on_frame == Selection{1, Level::frame, {}}, "a top-level block widens to the frame");
  check(deck::session::widen(on_frame) == on_frame, "a frame stays a frame");
  check(deck::session::widen(Selection{1, Level::title, {}}) == on_frame, "a title widens to its frame");
  const auto title_src = deck::session::selected_source(frames, Selection{1, Level::title, {}});
  check(title_src && text(title_src->span, main_bytes) == "First\n  frame", "the title's text");
  const auto frame_src = deck::session::selected_source(frames, on_frame);
  check(frame_src && text(frame_src->span, main_bytes).starts_with("\\begin{frame}") &&
          text(frame_src->span, main_bytes).ends_with("\\end{frame}"),
        "a frame is all of it");
  check(!deck::session::selected_source(frames, Selection{2, Level::title, {}}), "no title to select");
  check(!deck::session::selected_source(frames, Selection{1, Level::block, {0, 9}}), "a block that is gone");
  check(!deck::session::selected_source(frames, Selection{3, Level::frame, {}}), "a frame that is gone");

  // Editing in place: what the editor starts with, and the edit it makes.
  using deck::session::edit_in_place;
  using deck::session::in_place;
  const auto item_text = in_place(frames, on_item);
  check(item_text && item_text->text == "two" && item_text->file == root, "an item edits its text, without \\item");
  const auto title_text = in_place(frames, Selection{1, Level::title, {}});
  check(title_text && title_text->text == "First\n  frame", "a title edits its text as written");
  check(!in_place(frames, on_list), "a list has no text of its own");
  check(!in_place(frames, on_frame), "nor a frame");
  check(!in_place(frames, Selection{2, Level::title, {}}), "nor a title that is not there");
  auto applied = [&](const deck::Change& c) {
    deck::Files files{{root, main_bytes}};
    return deck::apply(files, c) ? files.at(root) : std::string{"(refused)"};
  };
  const auto new_item = edit_in_place(frames, on_item, "deux");
  check(new_item && applied(*new_item).contains("\\item deux\n") && !applied(*new_item).contains("\\item two"),
        "the item's text replaced");
  const auto new_title = edit_in_place(frames, Selection{1, Level::title, {}}, "Opening");
  check(new_title && applied(*new_title).contains("\\begin{frame}{Opening}\n"),
        "the title replaced in the form it has");
  const auto same = edit_in_place(frames, on_item, "two");
  check(same && same->empty(), "unchanged text, no change");
  check(!edit_in_place(frames, on_item, "  "), "empty text is refused");
  check(!edit_in_place(frames, on_item, "a \\end{itemize} b"), "text that would be read differently is refused");
  check(!edit_in_place(frames, on_frame, "x"), "a frame cannot be edited in place");
}

/// Frames made by \AtBeginSection: listed between the written ones, with
/// their own pages; the written frames keep theirs.
void test_hooked_frames()
{
  using deck::beamer::FramePages;
  const fs::path root = "/decks/hooked.tex";
  const std::string bytes = "\\documentclass{beamer}\n"
                            "\\AtBeginSection[]{\\begin{frame}{Contents}\\tableofcontents\\end{frame}}\n"
                            "\\begin{document}\n"
                            "\\begin{frame}{One}a\\end{frame}\n"
                            "\\section{S}\n"
                            "\\begin{frame}{Two}b\\end{frame}\n"
                            "\\section*{Starred}\n"
                            "\\begin{frame}{Three}c\\end{frame}\n"
                            "\\end{document}\n";
  const deck::session::Source source{1, deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
                                       if (p == root)
                                         return bytes;
                                       return std::nullopt;
                                     })};
  check(source.outline.frames == 3 && source.outline.generated == 1,
        "three frames written, one made (none for the starred section)");

  // TeX's frames: One, Contents, Two, Three.
  const std::vector<FramePages> nav{{1, 1}, {2, 2}, {3, 4}, {5, 5}};
  const auto split = deck::beamer::split_nav(nav, source.outline);
  check(split.written == std::vector<FramePages>{{1, 1}, {3, 4}, {5, 5}} &&
          split.generated == std::vector<FramePages>{{2, 2}},
        "TeX's frames split between written and made");
  const auto odd = deck::beamer::split_nav(std::vector<FramePages>{{1, 1}, {2, 2}}, source.outline);
  check(odd.written.size() == 2 && odd.generated.empty(), "counts that do not add up are left as read");

  const auto frames = deck::session::frame_items(source, split.written);
  const auto made = deck::session::generated_items(source, split.generated);
  check(frames.size() == 3 && frames[1].pages && frames[1].pages->first == 3,
        "frame 2 has pages 3 to 4, not the contents frame's");
  check(made.size() == 1 && made[0].number == 0 && made[0].title == "Contents" && made[0].section == "S" &&
          made[0].pages && made[0].pages->first == 2,
        "the made frame: unnumbered, titled, in its section, with its page");
  check(made[0].entry && made[0].entry->command == "AtBeginSection" && made[0].entry->line == 2,
        "and it points at the hook");
  const auto order = deck::session::listed(source, frames, made);
  check(order.size() == 4 && order[0] == &frames[0] && order[1] == &made[0] && order[2] == &frames[1] &&
          order[3] == &frames[2],
        "listed in presentation order");
  check(deck::session::frame_of_page(frames, 2) == std::nullopt && deck::session::generated_at(made, 2) == &made[0],
        "page 2 is the made frame's, no written frame's");
  check(deck::session::frame_of_page(frames, 4) == 2, "page 4 is frame 2's");
}

/// The Insert menu: each insertion is read where it was put, selects what
/// it made, and undoes to the original bytes.
void test_insert()
{
  using deck::session::Insert;
  using deck::session::Level;
  using deck::session::Selection;
  static const fs::path root = "/decks/insert.tex";
  const std::string bytes = "\\documentclass{beamer}\n"
                            "\\begin{document}\n"
                            "\\begin{frame}{One}\n"
                            "  Intro text.\n"
                            "  \\begin{itemize}\n"
                            "    \\item First\n"
                            "    \\item Second\n"
                            "  \\end{itemize}\n"
                            "\\end{frame}\n"
                            "\n"
                            "\\begin{frame}{Two}\n"
                            "  Last.\n"
                            "\\end{frame}\n"
                            "\\end{document}\n";
  struct Read
  {
    std::unique_ptr<deck::session::Source> source;
    std::vector<deck::session::FrameItem> frames;
    explicit Read(const std::string& b)
      : source{std::make_unique<deck::session::Source>(
          1, deck::beamer::load(root,
                                [&](const fs::path& p) -> std::optional<std::string> {
                                  if (p == root)
                                    return b;
                                  return std::nullopt;
                                }))},
        frames{deck::session::frame_items(*source, {})}
    {}
  };
  const Read before{bytes};

  // `what` with `selection`: the bytes after it, and what it selects there.
  auto run = [&](Insert what, const std::optional<Selection>& selection, std::string_view label,
                 const std::function<void(const Read&, const Selection&)>& look) {
    auto made = deck::session::insert(*before.source, before.frames, selection, what, "pic.png");
    check(made.has_value(), std::format("{}: made{}", label, made ? "" : ": " + made.error()));
    if (!made)
      return;
    deck::Files files{{root, bytes}};
    const auto undo = deck::apply(files, made->change);
    check(undo.has_value(), std::format("{}: applies", label));
    if (!undo)
      return;
    const Read after{files.at(root)};
    look(after, made->select);
    deck::Files back = files;
    check(deck::apply(back, *undo) && back.at(root) == bytes, std::format("{}: undone to the original bytes", label));
  };
  auto selected_text = [](const Read& r, const Selection& s) {
    const auto src = deck::session::selected_source(r.frames, s);
    if (!src)
      return std::string{"(nothing)"};
    return std::string{text(src->span, r.source->deck.files.at(root).bytes)};
  };

  run(Insert::frame, Selection{1, Level::frame, {}}, "a frame after frame 1", [&](const Read& r, const Selection& s) {
    check(r.frames.size() == 3 && r.frames[1].title == "New frame" && s.frame == 2, "a new frame 2, selected");
  });
  run(Insert::frame, std::nullopt, "a frame with nothing selected", [&](const Read& r, const Selection& s) {
    check(r.frames.size() == 3 && r.frames[2].title == "New frame" && s.frame == 3, "goes last");
  });
  // From the Frames list: before, duplicate, delete.
  auto made_ok = [&](std::expected<deck::session::Inserted, std::string> made, std::string_view label,
                     const std::function<void(const Read&, const Selection&)>& look) {
    check(made.has_value(), std::format("{}: made{}", label, made ? "" : ": " + made.error()));
    if (!made)
      return;
    deck::Files files{{root, bytes}};
    const auto undo = deck::apply(files, made->change);
    check(undo.has_value(), std::format("{}: applies", label));
    if (!undo)
      return;
    look(Read{files.at(root)}, made->select);
    deck::Files back = files;
    check(deck::apply(back, *undo) && back.at(root) == bytes, std::format("{}: undone to the original bytes", label));
  };
  const std::string first_title = before.frames[0].title;
  const std::string second_title = before.frames[1].title;
  made_ok(deck::session::insert_frame_before(*before.source, before.frames, 1), "a frame before frame 1",
          [&](const Read& r, const Selection& s) {
            check(r.frames.size() == 3 && r.frames[0].title == "New frame" && r.frames[1].title == first_title &&
                    s.frame == 1,
                  "a new frame 1, selected, the old first after it");
          });
  made_ok(
    deck::session::insert_frame_before(*before.source, before.frames, 2), "a frame before frame 2",
    [&](const Read& r, const Selection& s) {
      check(r.frames.size() == 3 && r.frames[1].title == "New frame" && r.frames[2].title == second_title &&
              s.frame == 2,
            "between the two");
      check(r.source->deck.files.at(root).bytes.contains("\\end{frame}\n\n\\begin{frame}{New frame}\n\n\\end{frame}\n\n"
                                                         "\\begin{frame}{Two}"),
            "on lines of its own, a blank line each side");
    });
  made_ok(deck::session::duplicate_frame(before.frames, 1), "frame 1 duplicated",
          [&](const Read& r, const Selection& s) {
            check(r.frames.size() == 3 && r.frames[0].title == first_title && r.frames[1].title == first_title &&
                    s.frame == 2,
                  "its copy just after it, selected");
          });
  made_ok(deck::session::delete_frame(*before.source, 2, before.frames.size()), "frame 2 deleted",
          [&](const Read& r, const Selection& s) {
            check(r.frames.size() == 1 && r.frames[0].title == first_title && s.frame == 1,
                  "the last frame gone: the one before it selected");
          });
  made_ok(deck::session::delete_frame(*before.source, 1, before.frames.size()), "frame 1 deleted",
          [&](const Read& r, const Selection& s) {
            check(r.frames.size() == 1 && r.frames[0].title == second_title && s.frame == 1,
                  "the next takes its place, selected");
          });
  check(!deck::session::delete_frame(*before.source, 3, before.frames.size()).has_value(), "no frame 3 to delete");
  check(!deck::session::insert_frame_before(*before.source, before.frames, 0).has_value(), "frames count from 1");

  run(Insert::item, Selection{1, Level::block, {1, 0}}, "an item after the first",
      [&](const Read& r, const Selection& s) {
        check(selected_text(r, s).ends_with("New item") && s.block == deck::beamer::BlockPath{1, 1},
              std::format("the new item, selected: '{}'", selected_text(r, s)));
      });
  run(Insert::item, Selection{1, Level::block, {1}}, "an item at the end of a list",
      [&](const Read& r, const Selection& s) {
        check(s.block == deck::beamer::BlockPath{1, 2} && selected_text(r, s).ends_with("New item"),
              "last in the list");
      });
  run(Insert::text, Selection{1, Level::block, {0}}, "a paragraph after a paragraph",
      [&](const Read& r, const Selection& s) {
        check(selected_text(r, s) == "New text." && s.block == deck::beamer::BlockPath{1} &&
                r.frames[0].entry->view.blocks.size() == 3,
              "its own paragraph, not joined to the one above");
      });
  run(Insert::block, Selection{1, Level::block, {1, 1}}, "a block after an item",
      [&](const Read& r, const Selection& s) {
        check(selected_text(r, s).starts_with("\\begin{block}{Title}") && s.block == deck::beamer::BlockPath{2},
              "after the list, not inside it");
      });
  run(Insert::equation, Selection{2, Level::frame, {}}, "an equation in a frame",
      [&](const Read& r, const Selection& s) {
        check(selected_text(r, s).starts_with("\\begin{equation}") && s.block == deck::beamer::BlockPath{1},
              "at the end of the frame");
      });
  run(Insert::columns, Selection{2, Level::frame, {}}, "columns", [&](const Read& r, const Selection& s) {
    check(selected_text(r, s).starts_with("\\begin{columns}"), "two columns");
  });
  run(Insert::image, Selection{2, Level::block, {0}}, "an image", [&](const Read& r, const Selection& s) {
    check(selected_text(r, s) == "\\includegraphics[width=0.8\\textwidth]{pic.png}",
          "the file chosen, at most of the text's width");
  });
  check(!deck::session::insert(*before.source, before.frames, std::nullopt, Insert::text),
        "nothing selected: nowhere to put a block");
  check(!deck::session::insert(*before.source, before.frames, Selection{1, Level::block, {0}}, Insert::item),
        "an item needs a list");
}

/// What an insertion writes into a deck is in the deck's language, from
/// the window's translations, made safe for TeX; English where there are
/// none, or the deck names no language.
void test_deck_words()
{
  using deck::session::Insert;
  using deck::session::Level;
  using deck::session::Selection;
  static const fs::path root = "/decks/words.tex";
  auto deck = [](std::string_view preamble) {
    return std::format("\\documentclass{{beamer}}\n{}\\begin{{document}}\n\\begin{{frame}}{{Eins}}\n"
                       "  Text.\n\\end{{frame}}\n\\end{{document}}\n",
                       preamble);
  };
  std::vector<std::string> asked_in;
  // German for two words; nothing for the rest.
  const deck::session::DeckWords words = [&](std::string_view language, std::string_view english) -> std::string {
    asked_in.emplace_back(language);
    if (language != "de")
      return {};
    if (english == "New frame")
      return "Neuer & Frame";
    if (english == "Title")
      return "Titel";
    return {};
  };
  // `what` into a deck with `preamble`: the root file after it.
  auto after = [&](std::string_view preamble, Insert what, std::optional<Selection> at) -> std::string {
    const std::string bytes = deck(preamble);
    const deck::session::Source source{1,
                                       deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
                                         if (p == root)
                                           return bytes;
                                         return std::nullopt;
                                       })};
    const auto frames = deck::session::frame_items(source, {});
    auto made = deck::session::insert(source, frames, at, what, {}, words);
    if (!made)
      return "refused: " + made.error();
    deck::Files files{{root, bytes}};
    if (!deck::apply(files, made->change))
      return "did not apply";
    return files.at(root);
  };
  const std::string german = after("\\usepackage[ngerman]{babel}\n", Insert::frame, std::nullopt);
  check(german.contains("Neuer \\& Frame"),
        std::format("deck words: a German deck's new frame, its & made safe:\n{}", german));
  check(!asked_in.empty() && asked_in.back() == "de", "deck words: asked in the deck's language");
  const std::string block = after("\\usepackage[ngerman]{babel}\n", Insert::block, Selection{1, Level::frame, {}});
  check(block.contains("\\begin{block}{Titel}") && block.contains("\n    Text.\n"),
        std::format("deck words: a block's title in German, its text in English where there is none:\n{}", block));
  asked_in.clear();
  const std::string plain = after("", Insert::frame, std::nullopt);
  check(plain.contains("New frame") && asked_in.empty(), "deck words: a deck naming no language is written in English");
  const std::string french = after("\\usepackage[french]{babel}\n", Insert::frame, std::nullopt);
  check(french.contains("New frame"), "deck words: a language with no words, in English");
}

/// The deck read from `files` (`root` among them), as the session holds it.
std::unique_ptr<deck::session::Source> source_of(const deck::Files& files, const fs::path& root)
{
  return std::make_unique<deck::session::Source>(
    1, deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
      const auto it = files.find(p);
      return it == files.end() ? std::nullopt : std::optional{it->second};
    }));
}

/// New Section and New Subsection in one file, in the deck's words; the
/// Frames list's rows with the sections between the frames; renaming and
/// deleting one.
void test_sections_in_one_file()
{
  static const fs::path root = "/decks/sections.tex";
  const deck::Files files{{root, "\\documentclass{beamer}\n\\usepackage[ngerman]{babel}\n\\begin{document}\n"
                                 "\\section{Eins}\n\\begin{frame}{A}\nx\n\\end{frame}\n\n"
                                 "\\begin{frame}{B}\ny\n\\end{frame}\n\\end{document}\n"}};
  const auto source = source_of(files, root);
  const deck::session::DeckWords words = [](std::string_view language, std::string_view english) -> std::string {
    return language == "de" && english == "New section" ? "Neuer Abschnitt" : "";
  };
  const auto made = deck::session::insert_section_before(*source, 2, 1, words);
  check(made && made->section == 2 && made->made.select.frame == 2, "sections: the second section, before frame 2");
  deck::Files after = files;
  std::optional<deck::Change> undo;
  if (made)
    if (auto u = deck::apply(after, made->made.change))
      undo = std::move(*u);
  check(undo && after.at(root).contains("\\end{frame}\n\n\\section{Neuer Abschnitt}\n\n\\begin{frame}{B}"),
        "sections: in the deck's language, before frame 2");
  deck::Files back = after;
  check(undo && deck::apply(back, *undo) && back == files, "sections: undone to the bytes before");
  const auto sub = deck::session::insert_section_before(*source, 1, 2, words);
  deck::Files sub_after = files;
  check(sub && sub->section == 2 && deck::apply(sub_after, sub->made.change) &&
          sub_after.at(root).contains("\\section{Eins}\n\\subsection{New subsection}\n\n\\begin{frame}{A}"),
        "sections: a subsection in English where the deck's words have none, after the section");
  check(!deck::session::insert_section_before(*source, 3, 1).has_value() &&
          !deck::session::insert_section_before(*source, 0, 1).has_value(),
        "sections: frames count from 1, and only those there");

  const auto read = source_of(after, root);
  const auto frames = deck::session::frame_items(*read, {});
  const auto rows = deck::session::list_rows(*read, frames, {});
  check(rows.size() == 4 && rows[0].section == 1 && rows[1].frame == &frames[0] && rows[2].section == 2 &&
          rows[2].entry != nullptr && deck::session::entry_title(*rows[2].entry) == "Neuer Abschnitt" &&
          rows[3].frame == &frames[1],
        "sections: the Frames list's rows, each section before its frames");
  const auto renamed = deck::session::rename_section(*read, 2, "Ergebnisse");
  deck::Files named = after;
  check(renamed && deck::apply(named, *renamed) &&
          named.at(root).contains("\\section{Ergebnisse}\n\n\\begin{frame}{B}"),
        "sections: renamed");
  const auto deleted = deck::session::delete_section(*read, 2);
  deck::Files gone = after;
  check(deleted && deck::apply(gone, *deleted) && gone == files, "sections: deleted, its line gone");
  check(!deck::session::rename_section(*read, 0, "x").has_value() &&
          !deck::session::delete_section(*read, 3).has_value(),
        "sections: count from 1, and only those there");
}

/// New Section in a deck with a file per section writes no new file: the
/// `\section` line goes in the root before the section file's include. A
/// subsection goes in the section file.
void test_section_file()
{
  const Scratch scratch;
  const fs::path root = scratch.dir / "main.tex";
  put(root, "\\documentclass{beamer}\n\\usepackage{import}\n\\begin{document}\n\\import{sections/}{01-intro}\n"
            "\\end{document}\n");
  fs::create_directories(scratch.dir / "sections");
  const fs::path intro = scratch.dir / "sections" / "01-intro.tex";
  put(intro, "\\section{Intro}\n\n\\begin{frame}{A}\nx\n\\end{frame}\n");
  const deck::session::Source source{1, deck::beamer::load(root, deck::engine::read_or_none)};
  const auto made = deck::session::insert_section_before(source, 1, 1);
  check(made && made->section == 1 && made->made.select.frame == 1 && made->made.change.size() == 1 &&
          made->made.change.front().file == root,
        std::format("section file: made{}, in the root, frame 1 selected", made ? "" : ": " + made.error()));
  check(std::distance(fs::directory_iterator{scratch.dir / "sections"}, fs::directory_iterator{}) == 1,
        "section file: no new file");
  deck::Files files{{root, deck::engine::read_or_none(root).value_or(std::string{})}};
  check(made && deck::apply(files, made->made.change) &&
          files.at(root).contains("\\begin{document}\n\\section{New section}\n\\import{sections/}{01-intro}\n"),
        "section file: the line before the section file's include");
  const auto sub = deck::session::insert_section_before(source, 1, 2);
  deck::Files sub_files{{intro, deck::engine::read_or_none(intro).value_or(std::string{})}};
  check(sub && sub->section == 2 && deck::apply(sub_files, sub->made.change) &&
          sub_files.at(intro) ==
            "\\section{Intro}\n\n\\subsection{New subsection}\n\n\\begin{frame}{A}\nx\n\\end{frame}\n",
        "section file: a subsection after the file's \\section");
}

/// Insert ▸ Code: the frame made fragile only where it can be, and the
/// code at the start of its line, where listings shows it as typed.
void test_insert_code()
{
  using deck::session::Insert;
  using deck::session::Level;
  using deck::session::Selection;
  static const fs::path root = "/decks/code.tex";
  auto after = [&](std::string_view frame, Selection at = Selection{1, Level::frame, {}}) -> std::string {
    const std::string bytes =
      std::format("\\documentclass{{beamer}}\n\\begin{{document}}\n{}\n\\end{{document}}\n", frame);
    const deck::session::Source source{1,
                                       deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
                                         if (p == root)
                                           return bytes;
                                         return std::nullopt;
                                       })};
    const auto frames = deck::session::frame_items(source, {});
    auto made = deck::session::insert(source, frames, at, Insert::code);
    if (!made)
      return "refused: " + made.error();
    deck::Files files{{root, bytes}};
    if (!deck::apply(files, made->change))
      return "did not apply";
    return files.at(root);
  };
  const std::string plain = after("\\begin{frame}{Code}\n  Text.\n\\end{frame}");
  check(plain.contains("\\begin{frame}[fragile]{Code}") && plain.contains("  \\begin{lstlisting}\nx = 1\n") &&
          plain.contains("\\usepackage{listings}"),
        std::format("insert code: fragile, listings loaded, the code at the start of its line:\n{}", plain));
  const std::string indented = after("\\begin{frame}{Code}\n  Text.\n  \\end{frame}");
  check(indented.contains("[fragile]"), std::format("insert code: an indented \\end{{frame}} is fine:\n{}", indented));
  const std::string command = after("\\frame{\\frametitle{Code}\n  Text.\n}");
  check(command.starts_with("refused: code needs its frame written"),
        std::format("insert code: \\frame{{…}} cannot be fragile: {}", command));
  // After its first block: put in, but \end{frame} follows text.
  const std::string shared =
    after("\\begin{frame}{Code}\n  Text.\n\n  More. \\end{frame}", Selection{1, Level::block, {0}});
  check(shared.starts_with("refused: code needs its frame written"),
        std::format("insert code: nor a frame whose \\end{{frame}} follows text: {}", shared));
  const std::string already = after("\\begin{frame}[fragile]{Code}\n  Text.\n\\end{frame}");
  check(already.contains("[fragile]{Code}") && !already.contains("fragile,fragile"),
        std::format("insert code: a fragile frame stays as it is:\n{}", already));
}

/// A deck of one file held in memory, read as the window reads it.
struct OneFileDeck
{
  fs::path root;
  std::string bytes;
  std::unique_ptr<deck::session::Source> source;
  std::vector<deck::session::FrameItem> frames;
  OneFileDeck(fs::path r, std::string b)
    : root{std::move(r)}, bytes{std::move(b)},
      source{std::make_unique<deck::session::Source>(
        1, deck::beamer::load(root,
                              [this](const fs::path& p) -> std::optional<std::string> {
                                if (p == root)
                                  return bytes;
                                return std::nullopt;
                              }))},
      frames{deck::session::frame_items(*source, {})}
  {}

  /// `made` applied: the bytes after it, checked to undo to these bytes.
  [[nodiscard]] std::optional<std::string> after(const std::expected<deck::session::Inserted, std::string>& made,
                                                 std::string_view label) const
  {
    check(made.has_value(), std::format("{}: made{}", label, made ? "" : ": " + made.error()));
    if (!made)
      return std::nullopt;
    deck::Files files{{root, bytes}};
    const auto undo = deck::apply(files, made->change);
    check(undo.has_value(), std::format("{}: applies", label));
    if (!undo)
      return std::nullopt;
    deck::Files back = files;
    check(deck::apply(back, *undo) && back.at(root) == bytes, std::format("{}: undone to the original bytes", label));
    return files.at(root);
  }
};

/// The source of what `s` selects in `bytes`, read again.
std::string selected_in(const fs::path& root, const std::string& bytes, const deck::session::Selection& s)
{
  const OneFileDeck d{root, bytes};
  const auto src = deck::session::selected_source(d.frames, s);
  return src ? std::string{text(src->span, bytes)} : std::string{"(nothing)"};
}

/// Insert Before, for each thing the slide's menu offers: put just before
/// the selected block (before the list, for anything but an item), and
/// selected there.
void test_insert_before()
{
  using deck::beamer::BlockPath;
  using deck::session::Insert;
  using deck::session::Level;
  using deck::session::Selection;
  const OneFileDeck d{"/decks/before.tex", "\\documentclass{beamer}\n\\begin{document}\n"
                                           "\\begin{frame}{One}\n"
                                           "  Intro text.\n"
                                           "\n"
                                           "  \\begin{itemize}\n"
                                           "    \\item First\n"
                                           "    \\item Second\n"
                                           "  \\end{itemize}\n"
                                           "\\end{frame}\n"
                                           "\\end{document}\n"};
  const Selection list{1, Level::block, {1}};
  const Selection second{1, Level::block, {1, 1}};
  auto put = [&](Insert what, const Selection& at, std::string_view label, std::string_view starts) {
    const auto made = deck::session::insert_before(*d.source, d.frames, at, what, "pic.png");
    const auto bytes = d.after(made, label);
    if (!bytes)
      return;
    const std::string got = selected_in(d.root, *bytes, made->select);
    check(got.starts_with(starts), std::format("{}: selected, '{}'", label, got));
    return;
  };
  put(Insert::item, second, "an item before the second", "\\item New item");
  put(Insert::item, list, "an item at the start of a list", "\\item New item");
  const std::vector<std::tuple<Insert, std::string_view>> blocks{
    {Insert::bullets, "\\begin{itemize}"},
    {Insert::numbers, "\\begin{enumerate}"},
    {Insert::text, "New text."},
    {Insert::block, "\\begin{block}{Title}"},
    {Insert::equation, "\\begin{equation}"},
    {Insert::columns, "\\begin{columns}"},
    {Insert::table, "\\begin{tabular}"},
    {Insert::code, "\\begin{lstlisting}"},
    {Insert::rectangle, "\\begin{tikzpicture}"},
    {Insert::rounded_rectangle, "\\begin{tikzpicture}"},
    {Insert::circle, "\\begin{tikzpicture}"},
    {Insert::arrow, "\\begin{tikzpicture}"},
    {Insert::line, "\\begin{tikzpicture}"},
    {Insert::diagram, "\\begin{tikzpicture}"},
    {Insert::image, "\\includegraphics[width=0.8\\textwidth]{pic.png}"},
  };
  for (const auto& [what, starts] : blocks)
  {
    const std::string label = std::format("{} before an item", starts);
    const auto made = deck::session::insert_before(*d.source, d.frames, second, what, "pic.png");
    const auto bytes = d.after(made, label);
    if (!bytes)
      continue;
    check(made->select.block == BlockPath{1}, std::format("{}: takes the list's place", label));
    check(selected_in(d.root, *bytes, made->select).starts_with(starts), std::format("{}: selected", label));
    check(
      selected_in(d.root, *bytes, Selection{1, Level::block, {2}}).starts_with("\\begin{itemize}\n    \\item First"),
      std::format("{}: the list after it", label));
  }
  const auto code = d.after(deck::session::insert_before(*d.source, d.frames, list, Insert::code), "code before");
  check(code && code->contains("\\begin{frame}[fragile]{One}") && code->contains("\\usepackage{listings}"),
        "code before: the frame fragile, listings loaded");
  put(Insert::text, Selection{1, Level::block, {0}}, "text before the first block", "New text.");
  check(!deck::session::insert_before(*d.source, d.frames, Selection{1, Level::frame, {}}, Insert::text),
        "a frame selected: no block to insert before");
  check(!deck::session::insert_before(*d.source, d.frames, std::nullopt, Insert::text), "nothing selected");
  check(!deck::session::insert_before(*d.source, d.frames, list, Insert::frame), "a frame is not put before a block");
  check(!deck::session::insert_before(*d.source, d.frames, Selection{1, Level::block, {0}}, Insert::item),
        "an item needs a list");
  check(!deck::session::insert_before(*d.source, d.frames, Selection{1, Level::block, {7}}, Insert::text),
        "a selection that is gone");
}

/// Alignment from the window: one edit, the block selected after it inside
/// its environment or where its environment was, and how many blocks an
/// environment changes together.
void test_align()
{
  using deck::beamer::BlockPath;
  using deck::session::Level;
  using deck::session::Selection;
  const OneFileDeck d{"/decks/align.tex", "\\documentclass{beamer}\n\\begin{document}\n"
                                          "\\begin{frame}{One}\n"
                                          "  \\includegraphics{a.pdf}\n"
                                          "\n"
                                          "  \\begin{center}\n"
                                          "    One.\n"
                                          "\n"
                                          "    Two.\n"
                                          "  \\end{center}\n"
                                          "  \\begin{itemize}\n"
                                          "    \\item x\n"
                                          "  \\end{itemize}\n"
                                          "\\end{frame}\n"
                                          "\\end{document}\n"};
  const Selection image{1, Level::block, {0}};
  const auto centred = deck::session::align(*d.source, d.frames, image, "center");
  const auto bytes = d.after(centred, "center the image");
  if (bytes)
  {
    check(centred->select.block == BlockPath{0, 0} &&
            selected_in(d.root, *bytes, centred->select) == "\\includegraphics{a.pdf}",
          "the image selected inside its new environment");
    const OneFileDeck c{d.root, *bytes};
    check(deck::session::aligned_together(*c.source, c.frames, centred->select) == 1, "one block in it");
    const auto back = deck::session::align(*c.source, c.frames, centred->select, std::nullopt);
    const auto again = c.after(back, "and not");
    check(again == d.bytes && back->select.block == BlockPath{0}, "the original bytes, the image selected again");
  }
  const Selection two{1, Level::block, {1, 1}};
  check(deck::session::aligned_together(*d.source, d.frames, two) == 2, "two blocks share the environment");
  check(deck::session::aligned_together(*d.source, d.frames, image) == 0, "the image has no alignment");
  const auto left = deck::session::align(*d.source, d.frames, two, "flushleft");
  const auto lefted = d.after(left, "both to the left");
  check(lefted && lefted->contains("\\begin{flushleft}\n    One.") && left->select.block == two.block,
        "renamed, the same block selected");
  const auto plain = deck::session::align(*d.source, d.frames, two, std::nullopt);
  const auto unwrapped = d.after(plain, "both unaligned");
  check(unwrapped && plain->select.block == BlockPath{2} && selected_in(d.root, *unwrapped, plain->select) == "Two.",
        "the second of the two selected where it now is");
  check(!deck::session::align(*d.source, d.frames, Selection{1, Level::block, {2, 0}}, "center"), "an item");
  check(!deck::session::align(*d.source, d.frames, Selection{1, Level::frame, {}}, "center"), "a frame");
  check(!deck::session::align(*d.source, d.frames, image, std::nullopt), "no alignment to take away");
}

/// Moving frames and items, and an image's width from a new drawn width.
void test_move()
{
  using deck::session::Level;
  using deck::session::Selection;
  static const fs::path root = "/decks/move.tex";
  const std::string bytes = "\\documentclass{beamer}\n"
                            "\\begin{document}\n"
                            "\\begin{frame}{One}\n"
                            "  \\begin{itemize}\n"
                            "    \\item A\n"
                            "    \\item B\n"
                            "    \\item C\n"
                            "  \\end{itemize}\n"
                            "\\end{frame}\n"
                            "\n"
                            "\\begin{frame}{Two}\n"
                            "  \\includegraphics[width=0.5\\textwidth]{pic}\n"
                            "\\end{frame}\n"
                            "\n"
                            "\\begin{frame}{Three}\n"
                            "  \\includegraphics[scale=0.5]{pic}\n"
                            "\\end{frame}\n"
                            "\\end{document}\n";
  const deck::session::Source source{1, deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
                                       if (p == root)
                                         return bytes;
                                       return std::nullopt;
                                     })};
  const auto frames = deck::session::frame_items(source, {});
  auto after = [&](const deck::Change& c) {
    deck::Files files{{root, bytes}};
    return deck::apply(files, c) ? files.at(root) : std::string{"(refused)"};
  };
  auto order = [](const std::string& b, std::initializer_list<std::string_view> words) {
    std::size_t at = 0;
    for (const std::string_view w : words)
    {
      const std::size_t found = b.find(w, at);
      if (found == std::string::npos)
        return false;
      at = found + w.size();
    }
    return true;
  };

  // Frames.
  const auto down = deck::session::move_selected(source, frames, Selection{1, Level::frame, {}}, 1);
  check(down && order(after(down->change), {"{Two}", "{One}", "{Three}"}) && down->select.frame == 2,
        "frame 1 down one: second, still selected");
  const auto up = deck::session::move_selected(source, frames, Selection{3, Level::title, {}}, -1);
  check(up && order(after(up->change), {"{One}", "{Three}", "{Two}"}) && up->select.frame == 2,
        "frame 3 up one, from its title");
  check(!deck::session::move_selected(source, frames, Selection{1, Level::frame, {}}, -1),
        "the first frame goes no higher");
  const auto to_end = deck::session::move_frame_to(source, 1, 4);
  check(to_end && order(after(to_end->change), {"{Two}", "{Three}", "{One}"}) && to_end->select.frame == 3,
        "frame 1 dragged to the end");

  // Items.
  const auto item_down = deck::session::move_selected(source, frames, Selection{1, Level::block, {0, 0}}, 1);
  check(item_down && order(after(item_down->change), {"\\item B", "\\item A", "\\item C"}) &&
          item_down->select.block == deck::beamer::BlockPath{0, 1},
        "an item down one, still selected");
  const auto dragged = deck::session::move_item_to(frames, 1, {0}, 2, 0);
  check(dragged && order(after(dragged->change), {"\\item C", "\\item A", "\\item B"}) &&
          dragged->select.block == deck::beamer::BlockPath{0, 0},
        "the last item dragged to the top");
  check(!deck::session::move_selected(source, frames, Selection{1, Level::block, {0}}, 1),
        "a list is not moved up and down");

  // Widths.
  using deck::session::scaled_width;
  check(scaled_width("0.5\\textwidth", 1.5, 0) == "0.75\\textwidth", "a fraction stays one");
  check(scaled_width("\\linewidth", 0.5, 0) == "0.5\\linewidth", "a bare \\linewidth too");
  check(scaled_width("3cm", 2, 0) == "6cm", "a length keeps its unit");
  check(scaled_width(std::nullopt, 2, 72) == "2.54cm", "no width: centimeters drawn");
  check(scaled_width("\\mywidth", 2, 36) == "1.27cm", "a macro: centimeters drawn");
  auto image_target = [&](std::size_t frame) {
    return deck::session::format_target(source, frames, Selection{frame, Level::block, {0}});
  };
  const auto wider = deck::session::resize_image(image_target(2), 1.5, 100);
  check(wider && after(*wider).contains("[width=0.75\\textwidth]{pic}"), "drawn wider: its width");
  const auto scaled = deck::session::resize_image(image_target(3), 2, 100);
  check(scaled && after(*scaled).contains("[scale=1]{pic}"), "an image with a scale: its scale");
  check(!deck::session::resize_image(image_target(1), 2, 100), "only an image is resized");
}

/// Moving blocks of every kind among their siblings: up and down past
/// what keeps its place, dragged, and not out of an item.
void test_move_blocks()
{
  using deck::session::Level;
  using deck::session::Selection;
  static const fs::path root = "/decks/blocks.tex";
  const std::string bytes = "\\documentclass{beamer}\n"
                            "\\begin{document}\n"
                            "\\begin{frame}{One}\n"
                            "  First.\n\n"
                            "  \\tableofcontents\n\n"
                            "  \\[ x \\]\n\n"
                            "  \\begin{block}{B}\n"
                            "    In one.\n\n"
                            "    In two.\n"
                            "  \\end{block}\n"
                            "  \\begin{itemize}\n"
                            "    \\item A\n"
                            "    \\begin{itemize}\n"
                            "      \\item deep\n"
                            "    \\end{itemize}\n"
                            "    \\item Z\n"
                            "  \\end{itemize}\n"
                            "\\end{frame}\n"
                            "\\end{document}\n";
  const deck::session::Source source{1, deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
                                       if (p == root)
                                         return bytes;
                                       return std::nullopt;
                                     })};
  const auto frames = deck::session::frame_items(source, {});
  auto after = [&](const deck::Change& c) {
    deck::Files files{{root, bytes}};
    return deck::apply(files, c) ? files.at(root) : std::string{"(refused)"};
  };
  auto in_order = [](const std::string& b, std::initializer_list<std::string_view> words) {
    std::size_t at = 0;
    for (const std::string_view w : words)
    {
      const std::size_t found = b.find(w, at);
      if (found == std::string::npos)
        return false;
      at = found + w.size();
    }
    return true;
  };
  using deck::session::movable;
  using deck::session::move_selected;
  const Selection first{1, Level::block, {0}};
  check(!movable(frames, first, -1) && movable(frames, first, 1), "the first paragraph moves down, not up");
  check(!movable(frames, Selection{1, Level::block, {1}}, 1), "the table of contents keeps its place");
  const auto down = move_selected(source, frames, first, 1);
  check(down && in_order(after(down->change), {"\\[ x \\]", "\\tableofcontents", "First."}) &&
          down->select.block == deck::beamer::BlockPath{2},
        "a paragraph down one, past the table of contents, still selected");
  const auto up = move_selected(source, frames, Selection{1, Level::block, {3}}, -1);
  check(up && in_order(after(up->change), {"First.", "\\begin{block}", "\\[ x \\]", "\\begin{itemize}"}) &&
          up->select.block == deck::beamer::BlockPath{2},
        "a block up one");
  const auto inside = move_selected(source, frames, Selection{1, Level::block, {3, 1}}, -1);
  check(inside && in_order(after(inside->change), {"In two.", "In one."}) &&
          inside->select.block == deck::beamer::BlockPath{3, 0},
        "a paragraph up inside its block");
  const auto dragged = deck::session::move_block_to(frames, 1, {}, 4, 0);
  check(dragged && in_order(after(dragged->change), {"\\begin{itemize}", "\\tableofcontents", "First."}) &&
          dragged->select.block == deck::beamer::BlockPath{0},
        "a list dragged to the top");
  const auto item = deck::session::move_block_to(frames, 1, {4}, 1, 0);
  check(item && in_order(after(item->change), {"\\item Z", "\\item A"}) &&
          item->select.block == deck::beamer::BlockPath{4, 0},
        "a list's items through move_block_to");
  const Selection in_item{1, Level::block, {4, 0, 0}};
  check(!movable(frames, in_item, -1) && !movable(frames, in_item, 1) && !move_selected(source, frames, in_item, 1),
        "a list inside an item belongs to the item's text: it does not move");
  check(!move_selected(source, frames, Selection{1, Level::block, {4}}, 1), "the last block goes no lower");
  check(!deck::session::move_block_to(frames, 1, {}, 1, 0), "the table of contents is not dragged");
}

/// Edits that can't be made are refused, such as moving an item past the
/// end of its list or deleting the last frame.
void test_refusals()
{
  using deck::session::Insert;
  using deck::session::Level;
  using deck::session::Selection;
  static const fs::path root = "/decks/refuse.tex";
  const std::string bytes = "\\documentclass{beamer}\n"
                            "\\begin{document}\n"
                            "\\begin{frame}{One}\n"
                            "  \\begin{itemize}\n"
                            "    \\item A\n"
                            "    \\item B\n"
                            "  \\end{itemize}\n"
                            "\\end{frame}\n"
                            "\n"
                            "\\begin{frame}{Two}\n"
                            "  \\includegraphics[scale=\\myscale]{pic}\n"
                            "\\end{frame}\n"
                            "\\end{document}\n";
  const deck::session::Source source{1, deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
                                       if (p == root)
                                         return bytes;
                                       return std::nullopt;
                                     })};
  const auto frames = deck::session::frame_items(source, {});
  check(frames.size() == 2, "two frames");
  auto refused = [](const auto& r, std::string_view label) {
    check(!r.has_value(), std::format("{} is refused", label));
  };

  refused(deck::session::move_frame_to(source, 0, 1), "a frame numbered 0");
  refused(deck::session::move_frame_to(source, 1, 0), "a place numbered 0");
  refused(deck::session::move_selected(source, frames, Selection{2, Level::frame, {}}, 1), "the last frame down");
  refused(deck::session::move_selected(source, frames, Selection{1, Level::block, {0, 0}}, -1), "the first item up");
  refused(deck::session::move_selected(source, frames, Selection{1, Level::block, {0, 1}}, 1), "the last item down");
  refused(deck::session::move_selected(source, frames, Selection{9, Level::block, {0, 0}}, 1),
          "an item in a frame not there");
  refused(deck::session::move_selected(source, frames, Selection{2, Level::block, {0, 0}}, 1),
          "a block inside an image");
  refused(deck::session::move_item_to(frames, 0, {0}, 0, 1), "an item in frame 0");
  refused(deck::session::move_item_to(frames, 2, {0}, 0, 1), "an item of an image");
  refused(deck::session::move_item_to(frames, 1, {0}, 0, 0), "an item to where it is");
  refused(deck::session::move_item_to(frames, 1, {0}, 0, 1), "an item to just after itself");

  refused(deck::session::duplicate_frame(frames, 0), "duplicating frame 0");
  refused(deck::session::duplicate_frame(frames, 3), "duplicating a frame past the last");
  refused(deck::session::delete_frame(source, 0, frames.size()), "deleting frame 0");
  refused(deck::session::delete_frame(source, 1, 1), "deleting the only frame");
  refused(deck::session::insert_frame_before(source, frames, 9), "a frame before one not there");

  refused(deck::session::edit_cell(frames, Selection{1, Level::block, {0}}, 0, 0, "x"),
          "a cell where no table is selected");
  check(deck::session::selected_table(frames, Selection{9, Level::block, {0}}) == nullptr &&
          deck::session::selected_table(frames, Selection{1, Level::frame, {}}) == nullptr,
        "no table in a frame not there, or on a frame");
  check(!deck::session::in_place(frames, Selection{0, Level::title, {}}) &&
          !deck::session::in_place(frames, Selection{9, Level::title, {}}) &&
          !deck::session::in_place(frames, Selection{1, Level::subtitle, {}}),
        "no text in place for frame 0, one not there, or a subtitle not written");

  const auto image = deck::session::format_target(source, frames, Selection{2, Level::block, {0}});
  refused(deck::session::resize_image(image, 0.01, 100), "an image drawn a hundredth as wide");
  refused(deck::session::resize_image(image, 50, 100), "an image drawn fifty times as wide");
  refused(deck::session::resize_image(image, 2, 100), "an image whose scale is a macro");

  const auto gone = deck::session::insert(source, frames, Selection{1, Level::block, {7}}, Insert::text);
  refused(gone, "inserting after a block that is gone");

  using deck::session::scaled_width;
  check(scaled_width("1.2.3cm", 2, 72) == "2.54cm", "a width with two points: centimeters drawn");
  check(scaled_width("2furlongs", 2, 72) == "2.54cm", "a unit not known: centimeters drawn");
  check(scaled_width("\\columnwidth", 0.5, 0) == "0.5\\columnwidth", "a bare \\columnwidth");
  using deck::session::detail::decimal;
  check(!decimal("") && !decimal(".") && !decimal("1.2.3") && !decimal("1e3"), "not plain decimals");
  check(decimal(".5") == 0.5 && decimal("3") == 3.0, "plain decimals");
}

/// Finding a title among a page's words.
void test_title_words()
{
  using deck::session::find_words;
  using deck::session::title_words;
  using deck::session::WordBox;
  using V = std::vector<std::string>;
  check(title_words("First\n  frame") == V{"first", "frame"}, "plain words, lowered");
  check(title_words("The \\emph{Big} Idea") == V{"the", "big", "idea"}, "commands dropped");
  check(title_words("Caf\\'e, $x^2$ \\& more") == V{"cafe", "x2", "more"}, "accents, math and punctuation");
  check(title_words("One\\\\Two % note\nThree") == V{"one", "two", "three"}, "\\\\ separates; comments dropped");
  check(title_words("{}").empty(), "nothing drawn");

  // Headline at the top, the frame's title below it, the same words; a
  // ligature in the PDF; a title broken over two lines.
  const std::vector<WordBox> page{
    {"First", 10, 2, 30, 8},    {"frame", 32, 2, 50, 8},  {"First", 10, 20, 40, 30},
    {"frame.", 42, 20, 70, 30}, {"Some", 10, 50, 30, 58}, {"\xEF\xAC\x81ne", 32, 50, 50, 58},
    {"words", 10, 60, 30, 68},
  };
  const auto both = find_words(page, title_words("First frame"));
  check(both.size() == 2, "the title found twice, headline and frame");
  if (both.size() == 2)
  {
    check(both[0].size() == 1 && both[0][0].left == 10 && both[0][0].right == 50 && both[0][0].top == 2 &&
            both[0][0].bottom == 8,
          "one line, the words' boxes joined");
    check(both[1][0].top == 20, "the second where it is drawn");
  }
  const auto wrapped = find_words(page, title_words("Some fine words"));
  check(wrapped.size() == 1 && wrapped[0].size() == 2, "a ligature matches; two lines, two boxes");
  check(find_words(page, title_words("Absent")).empty(), "a title not drawn is not found");
  // TeX's dashes and quotes, drawn as their own characters.
  const std::vector<WordBox> dashed{{"(Mass\xE2\x80\x93"
                                     "energy",
                                     10, 2, 60, 8},
                                    {"\xE2\x80\x9C"
                                     "equivalence\xE2\x80\x9D)",
                                     62, 2, 90, 8}};
  check(find_words(dashed, title_words("Mass--energy ``equivalence''")).size() == 1,
        "-- drawn as an en dash, `` '' as curly quotes, match");
  check(find_words(page, V{}).empty(), "an empty title is found nowhere");
  // pdfLaTeX's OT1 draws an accent apart from its letter, as U+02DC before
  // the n. T1 and the Unicode engines draw the letter itself, sometimes
  // with a combining accent.
  const std::vector<WordBox> accented{{"Hit", 10, 2, 20, 8},
                                      {"the", 22, 2, 30, 8},
                                      {"pi\xCB\x9Cnata", 32, 2, 60, 8},
                                      {"Caf\xC3\xA9", 10, 20, 30, 28},
                                      {"pin\xCC\x83"
                                       "ata",
                                       10, 40, 30, 48}};
  check(find_words(accented, title_words("Hit the pi\xC3\xB1"
                                         "ata"))
            .size() == 1,
        "ñ written, ˜ and n apart on the page: found");
  check(find_words(accented, title_words("Hit the pi\\~nata")).size() == 1, "\\~n written: found");
  check(find_words(accented, title_words("Caf\\'e")).size() == 1, "\\'e written, é drawn: found");
  check(find_words(accented, title_words("pi\xC3\xB1"
                                         "ata"))
            .size() == 2,
        "ñ written: both the apart accent and the combining one found");
  check(title_words("\xC3\x86sir \xC5\x81\xC3\xB3"
                    "d\xC5\xBA") == V{"asir", "lodz"},
        "Latin letters with accents compare as their letters");

  // xeCJK spaces Chinese from Latin letters where the source has no space:
  // the tsinghua deck's frame 5, its words as the PDF has them.
  const std::vector<WordBox> spaced{{"研究内容", 168, 4, 200, 10},
                                    {"这一份主题与原始的", 61, 24, 130, 32},
                                    {"THU", 131, 25, 160, 32},
                                    {"Beamer", 167, 25, 200, 32},
                                    {"Theme", 205, 25, 245, 32},
                                    {"区别在于", 250, 24, 290, 32},
                                    {"顶栏的小点变成一行而不是多行", 126, 84, 300, 92}};
  const auto cjk = find_words(spaced, title_words("这一份主题与原始的THU Beamer Theme区别在于"));
  check(cjk.size() == 1 && cjk[0].size() == 1 && cjk[0][0].left == 61 && cjk[0][0].right == 290,
        "Chinese and Latin run together in the source, spaced on the page: found, one line");
  check(find_words(spaced, title_words("这一份主题")).empty(), "only part of a drawn word: not found");
  // The logos and the marks: \LaTeX drawn LATEX, \textregistered ®.
  check(title_words("\\LaTeX{} 环境") == V{"latex", "环境"} && title_words("\\TeX") == V{"tex"},
        "\\LaTeX and \\TeX are the words they draw");
  const std::vector<WordBox> marked{{"Microsoft\xC2\xAE", 90, 88, 128, 96}, {"Word", 130, 89, 150, 96}};
  check(find_words(marked, title_words("Microsoft\\textsuperscript{\\textregistered} Word")).size() == 1,
        "® drawn by a command: found without it");
}

void test_cell_at()
{
  using deck::session::cell_at;
  using deck::session::WordBox;
  // Two columns: a repeated text, a \multicolumn, an empty cell, math the
  // page draws otherwise than it is written, and a short row.
  const std::string bytes =
    "Alpha & Beta \\\\ one & one \\\\ \\multicolumn{2}{c}{Gamma} \\\\ Zeta &  \\\\ $y^2$ & w \\\\ Short";
  std::size_t from = 0;
  auto span_of = [&](std::string_view s) {
    const std::size_t at = bytes.find(s, from);
    from = at + s.size();
    return deck::Span{at, at + s.size()};
  };
  deck::Block table;
  table.kind = deck::BlockKind::table;
  table.rows.push_back({{span_of("Alpha")}, {span_of("Beta")}});
  table.rows.push_back({{span_of("one")}, {span_of("one")}});
  table.rows.push_back({{span_of("Gamma"), 2}});
  const deck::Span zeta = span_of("Zeta");
  const std::size_t empty = bytes.find("&  ", from) + 2;
  table.rows.push_back({{zeta}, {deck::Span{empty, empty}}});
  table.rows.push_back({{span_of("$y^2$")}, {span_of("w")}});
  table.rows.push_back({{span_of("Short")}});
  const std::vector<WordBox> page{
    {"Alpha", 10, 10, 30, 18}, {"Beta", 50, 10, 70, 18},  {"one", 12, 25, 20, 33}, {"one", 52, 25, 60, 33},
    {"Gamma", 35, 40, 50, 48}, {"Zeta", 10, 55, 25, 63},  {"y", 10, 70, 14, 78},   {"2", 14, 70, 17, 74},
    {"w", 55, 70, 60, 78},     {"Short", 10, 85, 25, 93},
  };
  auto at = [&](double x, double y) { return cell_at(bytes, table, page, x, y); };
  auto is = [&](double x, double y, std::size_t row, std::size_t cell) {
    const auto c = at(x, y);
    return c && c->row == row && c->cell == cell;
  };
  check(is(60, 14, 0, 1), "a cell's own words: that cell");
  check(is(16, 29, 1, 0) && is(56, 29, 1, 1), "two cells of the same text told apart");
  check(is(42, 44, 2, 0), "a \\multicolumn, its text across both columns");
  check(is(44, 14, 0, 1), "between two cells' words: the nearer");
  const auto blank = at(60, 59);
  check(blank && blank->row == 3 && blank->cell == 1 && blank->left == 50 && blank->right == 70 && blank->top == 55 &&
          blank->bottom == 63,
        "an empty cell: placed by its row and column, and boxed by them");
  check(is(12, 74, 4, 0), "math drawn otherwise: placed by its row and column");
  check(!at(60, 89), "past a short row's end: no cell");
  check(!at(200, 14) && !at(20, 200), "far off the table: no cell");
  // The whole page's words: a title above the table with a cell's words in
  // it does not take that cell's place.
  std::vector<WordBox> whole{{"Alpha", 100, -40, 140, -30}, {"Beta", 150, -40, 180, -30}};
  whole.insert(whole.end(), page.begin(), page.end());
  const auto first = cell_at(bytes, table, whole, 20, 14);
  check(first && first->row == 0 && first->cell == 0 && first->top == 10 && first->left == 10,
        "a title of the same words before the table: the table's own taken");
  check(!cell_at(bytes, table, whole, 120, -35), "and a click on the title is in no cell");
  deck::Block none;
  none.kind = deck::BlockKind::table;
  check(!cell_at(bytes, none, page, 60, 14), "a table of no rows: nothing");

  // A heading row of a logo and a mark, above an \hline: the tsinghua
  // deck's "Why Beamer", its words as the PDF has them. A click on the
  // heading must not take the first row under it.
  const std::string head =
    "Microsoft\\textsuperscript{\\textregistered}  Word & \\LaTeX \\\\ \\hline 文字处理工具 & 专业排版软件";
  from = 0;
  auto head_span = [&](std::string_view s) {
    const std::size_t a = head.find(s, from);
    from = a + s.size();
    return deck::Span{a, a + s.size()};
  };
  deck::Block why;
  why.kind = deck::BlockKind::table;
  why.rows.push_back({{head_span("Microsoft\\textsuperscript{\\textregistered}  Word")}, {head_span("\\LaTeX")}});
  why.rows.push_back({{head_span("文字处理工具")}, {head_span("专业排版软件")}});
  const std::vector<WordBox> drawn{{"Microsoft\xC2\xAE", 90, 88, 128, 96},
                                   {"Word", 130, 89, 150, 96},
                                   {"LATEX", 247, 90, 270, 96},
                                   {"文字处理工具", 105, 104, 160, 111},
                                   {"专业排版软件", 247, 104, 300, 111}};
  const auto word = cell_at(head, why, drawn, 140, 92);
  const auto latex = cell_at(head, why, drawn, 255, 93);
  check(word && word->row == 0 && word->cell == 0, "Microsoft® Word: the heading's first cell");
  check(latex && latex->row == 0 && latex->cell == 1, "\\LaTeX, drawn LATEX: the heading's second cell");
}

void test_pieces_on_page()
{
  using deck::session::pieces_on_page;
  using deck::session::WordBox;
  // A titled block holding a paragraph, a list of two items of the same
  // word, and an equation; then a paragraph.
  const std::string bytes = "Help! | text here | one | one | x^2 | After";
  std::size_t from = 0;
  auto span_of = [&](std::string_view s) {
    const std::size_t at = bytes.find(s, from);
    from = at + s.size();
    return deck::Span{at, at + s.size()};
  };
  auto leaf = [](deck::BlockKind kind, deck::Span content) {
    deck::Block b;
    b.kind = kind;
    b.content = content;
    return b;
  };
  deck::Block block;
  block.kind = deck::BlockKind::block;
  block.label = span_of("Help!");
  block.children.push_back(leaf(deck::BlockKind::text, span_of("text here")));
  deck::Block list;
  list.kind = deck::BlockKind::list;
  list.children.push_back(leaf(deck::BlockKind::item, span_of("one")));
  list.children.push_back(leaf(deck::BlockKind::item, span_of("one")));
  block.children.push_back(list);
  block.children.push_back(leaf(deck::BlockKind::math, span_of("x^2")));
  const std::vector<deck::Block> blocks{block, leaf(deck::BlockKind::text, span_of("After"))};
  const std::vector<WordBox> page{
    {"Help!", 10, 10, 30, 18}, {"text", 10, 25, 25, 33},    {"here", 27, 25, 40, 33},
    {"one", 15, 40, 25, 48},   {"one", 15, 55, 25, 63},     {"x", 20, 70, 24, 78},
    {"2", 24, 70, 27, 74},     {"Example", 10, 90, 40, 98}, {"After", 10, 105, 30, 113},
  };
  const auto pieces = pieces_on_page(bytes, blocks, page);
  using P = std::vector<std::size_t>;
  auto has = [&](const P& path, bool label, const P& words) {
    return std::ranges::any_of(pieces,
                               [&](const auto& p) { return p.path == path && p.label == label && p.words == words; });
  };
  check(has({0}, true, {0}), "a block's title, as a label");
  check(has({0, 0}, false, {1, 2}), "a paragraph: its words");
  check(has({0, 1, 0}, false, {3}) && has({0, 1, 1}, false, {4}), "two items of the same word told apart");
  // Its letters drawn as two words, x and 2: by letters, found.
  check(has({0, 2}, false, {5, 6}), "the equation, its letters as drawn");
  check(has({1}, false, {8}), "after the equation, the search goes on");
  check(pieces.size() == 6, std::format("the theme's word is no piece: {}", pieces.size()));

  // An enumeration whose items are their numbers: "\item 1", "\item 2",
  // each drawn after its number, on its line.
  const std::string numbers = "1 | 2";
  from = 0;
  deck::Block enumeration;
  enumeration.kind = deck::BlockKind::list;
  auto at = [&](std::string_view s) {
    const std::size_t i = numbers.find(s, from);
    from = i + s.size();
    return deck::Span{i, i + s.size()};
  };
  enumeration.children.push_back(leaf(deck::BlockKind::item, at("1")));
  enumeration.children.push_back(leaf(deck::BlockKind::item, at("2")));
  const std::vector<WordBox> numbered{
    {"1", 10, 10, 14, 18}, {"1", 20, 10, 24, 18}, {"2", 10, 25, 14, 33}, {"2", 20, 25, 24, 33}};
  const auto items = pieces_on_page(numbers, std::vector<deck::Block>{enumeration}, numbered);
  check(items.size() == 2 && items[0].words == P{1} && items[1].words == P{3},
        "an item that is its number: the word after the number, not the number");

  // The tsinghua deck, its words as the PDF has them. An item
  // of Chinese, \LaTeX and Latin letters, spaced otherwise on the page.
  const std::string mixed = "大家都会\\LaTeX{}，好多学校都有自己的Beamer主题";
  deck::Block mixed_list;
  mixed_list.kind = deck::BlockKind::list;
  mixed_list.children.push_back(leaf(deck::BlockKind::item, deck::Span{0, mixed.size()}));
  const std::vector<WordBox> mixed_page{{"•", 42, 80, 46, 86},
                                        {"大家都会", 73, 80, 120, 87},
                                        {"LATEX，好多学校都有自己的", 121, 80, 250, 87},
                                        {"Beamer", 252, 80, 282, 87},
                                        {"主题", 284, 80, 300, 87}};
  const auto mixed_pieces = pieces_on_page(mixed, std::vector<deck::Block>{mixed_list}, mixed_page);
  check(mixed_pieces.size() == 1 && mixed_pieces[0].words == P{1, 2, 3, 4},
        "an item of Chinese and Latin run together, spaced on the page: found");

  // A block's title with a footnote: the title drawn with the mark run
  // into its last word, the footnote's text at the page's foot, its mark
  // run into its first word. Both are the title's.
  const std::string noted = "多行多列公式\\footnote{如果公式中有文字出现，请用 $\\backslash$mathrm\\{\\} 或者 "
                            "$\\backslash$text\\{\\} 包含，不然就会变成 $clip$，在公式里看起来比 $\\mathrm{clip}$ "
                            "丑非常多。}";
  deck::Block example;
  example.kind = deck::BlockKind::block;
  example.label = deck::Span{0, noted.size()};
  const std::vector<WordBox> noted_page{{"多行多列公式1", 67, 140, 120, 148},
                                        {"Qtarget", 122, 186, 140, 194},
                                        {"1如果公式中有文字出现，请用", 101, 228, 184, 236},
                                        {"\\mathrm{}", 186, 228, 218, 237},
                                        {"或者", 220, 228, 244, 236},
                                        {"\\text{}", 246, 228, 297, 237},
                                        {"包含，不然就会变", 299, 228, 350, 236},
                                        {"成", 33, 240, 40, 247},
                                        {"clip，在公式里看起来比", 88, 240, 143, 248},
                                        {"clip", 145, 240, 173, 248},
                                        {"丑非常多。", 175, 240, 210, 247}};
  const auto noted_pieces = pieces_on_page(noted, std::vector<deck::Block>{example}, noted_page);
  check(std::ranges::any_of(noted_pieces, [](const auto& p) { return p.label && p.words == P{0}; }),
        "a title with a footnote: found, its mark run into its last word");
  check(std::ranges::any_of(noted_pieces,
                            [](const auto& p) { return p.label && p.words == P{2, 3, 4, 5, 6, 7, 8, 9, 10}; }),
        "the footnote's text at the page's foot: the title's");
  // Inside a block Beamer marks a footnote a, b, …
  const std::string lettered = "Noted\\footnote{Footed words}";
  deck::Block lettered_block;
  lettered_block.kind = deck::BlockKind::block;
  lettered_block.label = deck::Span{0, lettered.size()};
  const std::vector<WordBox> lettered_page{
    {"Noteda", 28, 134, 60, 141}, {"aFooted", 39, 152, 66, 159}, {"words", 68, 152, 90, 159}};
  const auto lettered_pieces = pieces_on_page(lettered, std::vector<deck::Block>{lettered_block}, lettered_page);
  check(std::ranges::any_of(lettered_pieces, [](const auto& p) { return p.label && p.words == P{0}; }) &&
          std::ranges::any_of(lettered_pieces, [](const auto& p) { return p.label && p.words == P{1, 2}; }),
        "a footnote marked by a letter: the title and the footnote found");
  check(deck::session::find_words(lettered_page, deck::session::title_words("Noted")).empty(),
        "without a footnote, a word with more letters is not the title");
  check(deck::session::footnotes("A\\footnote<2>[3]{b {c}} d\\thanks{e}") ==
          std::vector<std::string_view>{"b {c}", "e"},
        "a footnote's text, past its overlay and number");
  check(deck::session::title_words("A\\footnote{b} c").size() == 3, "a footnote is its mark among the words");
}

void test_deck_to_open()
{
  using deck::session::deck_to_open;
  const Scratch s;
  // A deck in parts: the root reads a frame's file from a folder below.
  const fs::path talk = s.dir / "talk";
  fs::create_directories(talk / "frames");
  put(talk / "main.tex", "\\documentclass{beamer}\n\\title{Quarterly \\emph{Review}\\\\ 2026}\n\\begin{document}\n"
                         "\\input{frames/01-intro}\n\\end{document}\n");
  put(talk / "frames" / "01-intro.tex", "\\begin{frame}{Intro}\\end{frame}\n");
  put(talk / "frames" / "notes.tex", "Not read by the deck.\n");
  auto same = [](const fs::path& a, const fs::path& b) { return fs::weakly_canonical(a) == fs::weakly_canonical(b); };
  const auto root = deck_to_open(talk / "main.tex");
  check(same(root.root, talk / "main.tex") && !root.part && root.choices.empty(), "a root: itself");
  const auto part = deck_to_open(talk / "frames" / "01-intro.tex");
  check(same(part.root, talk / "main.tex") && part.part && same(*part.part, talk / "frames" / "01-intro.tex"),
        "a frame's file: the root that reads it, from the folder above, and the file");
  const auto stray = deck_to_open(talk / "frames" / "notes.tex");
  check(stray.root.empty() && stray.choices.empty(), "a file no deck reads: nothing");
  check(same(deck_to_open(talk).root, talk / "main.tex"), "a deck's folder: its root");
  check(same(deck_to_open(s.dir).root, talk / "main.tex"), "the folder holding a deck's folder: its root");
  // A `% !TEX root` line, followed though nothing reads the file.
  put(talk / "frames" / "spare.tex", "% !TEX root = ../main.tex\n\\begin{frame}\\end{frame}\n");
  const auto named = deck_to_open(talk / "frames" / "spare.tex");
  check(same(named.root, talk / "main.tex") && named.part, "a % !TEX root line names the root");
  // Two roots in one folder: both, to choose from.
  put(talk / "handout.tex", "\\documentclass{article}\n\\begin{document}\n\\input{frames/01-intro}\n\\end{document}\n");
  const auto two = deck_to_open(talk);
  check(two.root.empty() && two.choices.size() == 2,
        std::format("two roots in a folder: {} to choose from", two.choices.size()));
  const auto shared = deck_to_open(talk / "frames" / "01-intro.tex");
  check(shared.root.empty() && shared.choices.size() == 2 && shared.part, "a file two roots read: both");
  check(deck_to_open(s.dir / "nowhere.tex").root.empty(), "a file not there: nothing");

  check(
    deck::session::plain_title(deck::test::read_file(talk / "main.tex")) == "Quarterly Review 2026",
    std::format("the title as plain text: '{}'", deck::session::plain_title(deck::test::read_file(talk / "main.tex"))));
  check(deck::session::plain_title("\\documentclass{beamer}\\begin{document}\\end{document}").empty(),
        "no title: empty");
  check(deck::session::plain_title(
          "\\documentclass{beamer}\\title[Short]{R\\&D ~ plans}\\begin{document}\\end{document}") == "R&D plans",
        "a short title left out; \\& and ~");
}

/// The sample deck with real TeX: the PDF and a usable locator.
void test_other_preambles(const fs::path& corpus)
{
  // The sample deck: thirteen frame files that compile alone, each with
  // its own color lines (deepgold), the root's in ruby with Copenhagen.
  auto reader = [](const fs::path& p) -> std::optional<std::string> {
    auto bytes = deck::engine::read_file(p);
    if (!bytes)
      return std::nullopt;
    return std::move(*bytes);
  };
  const fs::path root = fs::absolute(corpus / "sample-deck" / "all" / "all.tex").lexically_normal();
  const deck::session::Source source{1, deck::beamer::load(root, reader)};
  const auto others = deck::session::other_preambles(source);
  check(others.size() == 13 && std::ranges::all_of(others, [](const auto& o) { return o.differs; }),
        std::format("thirteen other preambles, each with a look of its own: {}", others.size()));
  const auto change = deck::session::root_look_to_others(source);
  check(change && change->size() == 13, "one change for all of them");
  if (!change)
    return;
  deck::Files files;
  for (const auto& [path, f] : source.deck.files)
    files.emplace(path, f.bytes);
  check(deck::apply(files, *change).has_value(), "it applies");
  const std::string& frame1 = files.at(root.parent_path().parent_path() / "frame1" / "frame-1.tex");
  check(frame1.contains("\\setbeamercolor{palette primary}{bg=ruby,fg=white}") &&
          frame1.contains("\\definecolor{ruby}") && !frame1.contains("\\usetheme{Copenhagen}") &&
          frame1.contains("%\\usetheme{Madrid}") && frame1.contains("\\definecolor{deepgold}"),
        "a frame file gets the root's colors and what they name, no theme line, its own definitions kept");
  const deck::session::Source after{2, deck::beamer::load(root, [&](const fs::path& p) -> std::optional<std::string> {
                                      if (const auto it = files.find(p); it != files.end())
                                        return it->second;
                                      return reader(p);
                                    })};
  const auto now = deck::session::other_preambles(after);
  check(now.size() == 13 && std::ranges::none_of(now, [](const auto& o) { return o.differs; }),
        "after it, none differs");
}

void test_deck_from_preset()
{
  // A preset's look on a new deck: begun in the theme the look chooses
  // when it is a starter, the look's lines then in place of the starter's.
  const std::vector<std::string> look{"\\usetheme{Copenhagen}", "\\definecolor{ruby}{RGB}{125,25,34}",
                                      "\\setbeamercolor{structure}{fg=ruby}", "\\setbeamerfont{title}{size=\\Huge}"};
  check(deck::session::look_theme(look) == "Copenhagen", "the theme a look chooses");
  check(deck::session::starter_theme_for(look) == "Copenhagen", "a starter: the deck begins in it");
  check(deck::session::starter_theme_for(std::vector<std::string>{"\\usetheme{Mine}"}).empty(),
        "a theme of the user's own: the default to begin with");
  const fs::path folder = fs::temp_directory_path() / "deck-session-preset" / "talk";
  std::error_code ec;
  fs::remove_all(folder.parent_path(), ec);
  deck::beamer::Starter s;
  s.title = "From a preset";
  s.theme = deck::session::starter_theme_for(look);
  s.layout = deck::beamer::StarterLayout::sections;
  const auto root = deck::session::create_deck(folder, s, {}, look);
  check(root.has_value(), std::format("made: {}", root ? root->string() : root.error()));
  if (!root)
    return;
  const std::string bytes = deck::engine::read_file(*root).value_or("");
  check(bytes.contains("\\usetheme{Copenhagen}") && bytes.contains("\\definecolor{ruby}{RGB}{125,25,34}") &&
          bytes.contains("\\setbeamercolor{structure}{fg=ruby}") &&
          bytes.contains("\\setbeamerfont{title}{size=\\Huge}"),
        "the root file has the preset's look");
  check(std::ranges::count(bytes, '\n') > 5 && bytes.find("\\usetheme") == bytes.rfind("\\usetheme"),
        "one theme line: the starter's own replaced, not added to");
  check(bytes.contains("\\title{From a preset}") && fs::exists(folder / "sections"), "the rest as any new deck");
  fs::remove_all(folder.parent_path(), ec);
}

void test_picture_in_deck()
{
  // A picture in the deck's folder is used by its path. One outside it is
  // copied into images, reusing an identical copy and never overwriting a
  // different file of the same name.
  namespace fs = std::filesystem;
  const fs::path top = fs::temp_directory_path() / "deck-session-picture";
  std::error_code ec;
  fs::remove_all(top, ec);
  const fs::path deck = top / "deck";
  fs::create_directories(deck / "figures");
  fs::create_directories(top / "elsewhere");
  check(deck::engine::write_file(deck / "figures" / "in.png", "in").has_value() &&
          deck::engine::write_file(top / "elsewhere" / "logo.png", "logo").has_value(),
        "pictures written");
  const auto in = deck::session::picture_in_deck(deck, deck / "figures" / "in.png");
  check(in && in->generic_string() == "figures/in.png" && !fs::exists(deck / "images"),
        std::format("in the deck: its own path, nothing copied: {}", in ? in->generic_string() : in.error()));
  const auto out = deck::session::picture_in_deck(deck, top / "elsewhere" / "logo.png");
  check(out && out->generic_string() == "images/logo.png" &&
          deck::engine::read_file(deck / "images" / "logo.png").value_or("") == "logo",
        "outside: copied into images");
  const auto again = deck::session::picture_in_deck(deck, top / "elsewhere" / "logo.png");
  check(again && again->generic_string() == "images/logo.png" && !fs::exists(deck / "images" / "logo-2.png"),
        "the same again: the copy there used");
  check(deck::engine::write_file(top / "elsewhere" / "logo.png", "another").has_value(), "a different logo");
  const auto other = deck::session::picture_in_deck(deck, top / "elsewhere" / "logo.png");
  check(other && other->generic_string() == "images/logo-2.png" &&
          deck::engine::read_file(deck / "images" / "logo.png").value_or("") == "logo",
        "a different one of the same name: a new name, the first left alone");
  fs::remove_all(top, ec);
}

void test_sample(const fs::path& corpus)
{
  const Scratch s;
  fs::copy(corpus / "sample-deck", s.dir / "deck", fs::copy_options::recursive);
  Recorder rec;
  deck::session::Options opt;
  opt.compile.folder = s.dir / "builds";
  deck::session::Session session{opt, std::ref(rec)};
  session.open(s.dir / "deck" / "all" / "all.tex");
  auto a = rec.wait(
    0,
    [](const Snapshot& x) { return x.state == State::ready || x.state == State::failed || x.state == State::closed; },
    300s);
  check(a != nullptr && a->state == State::ready, "the sample deck builds");
  if (!a || a->state != State::ready)
    return;
  check(a->shown->truth->log.pages == 51, "51 pages");
  check(a->shown->pdf->starts_with("%PDF"), "a PDF is held");
  check(a->shown->locator && a->shown->locator->unusable.empty(), "the locator is usable");
  if (a->shown->locator)
  {
    const auto place = deck::compile::locate(*a->shown->locator, a->source->outline, 49, 74.8, 107.6);
    check(place && place->file.filename() == "frame-12.tex" && place->line == 47,
          "a point is located, as beambu_locate finds it");
  }
}

void test_difference()
{
  using deck::session::difference;
  auto round_trip = [](std::string_view a, std::string_view b) {
    const deck::Splice s = difference(a, b);
    std::string out{a};
    out.replace(s.range.begin, s.range.size(), s.text);
    return out == b;
  };
  const deck::Splice s = difference("abcXYdef", "abcZdef");
  check(s.range.begin == 3 && s.range.end == 5 && s.text == "Z", "the differing middle only");
  check(difference("same", "same").range.size() == 0 && difference("same", "same").text.empty(),
        "no difference, no splice");
  check(round_trip("aaa", "aaaa") && round_trip("aaaa", "aaa") && round_trip("", "x") && round_trip("x", "") &&
          round_trip("abab", "ab"),
        "repeated text round-trips");
}

/// Edits on the engine thread: unsaved, built,
/// undone, saved by hand and on their own, and kept over outside changes.
void test_edits()
{
  const Scratch s;
  const fs::path bin = deck::test::fake_tex(s.dir / "bin", fake_tex);
  const fs::path root = (s.dir / "deck" / "talk.tex").lexically_normal();
  fs::create_directories(root.parent_path());
  put(root, deck_with("REV1"));

  deck::session::Options opt;
  opt.compile.engine = "pdflatex";
  opt.compile.tools.chosen = {bin};
  opt.compile.tools.search_path = "";
  opt.compile.tools.install_folders = false;
  opt.compile.folder = s.dir / "builds";
  opt.compile.limit = 60s;
  opt.locate = false;
  opt.autosave = 0ms;

  // The change that turns REV<from> into REV<to> in the reading `x`.
  auto bump = [&](const Snapshot& x, std::string_view from, std::string_view to) {
    const std::string& bytes = x.source->deck.files.at(root).bytes;
    const std::size_t at = bytes.find(from);
    return deck::Change{{root, {deck::Splice{{at, at + from.size()}, std::string{to}}}}};
  };
  auto ready = [](std::string_view rev) {
    return [rev](const Snapshot& x) { return x.state == State::ready && shown_pdf(x).contains(rev); };
  };

  Recorder rec;
  {
    deck::session::Session session{opt, std::ref(rec)};
    session.open(root);
    auto a = rec.wait(0, ready("REV1"));
    check(a != nullptr && a->unsaved.empty() && !a->can_undo, "opened: nothing unsaved");
    if (!a)
      return;

    // An edit is built from the unsaved bytes and leaves the disk alone.
    std::size_t from = rec.count();
    session.edit(a->source->revision, bump(*a, "REV1", "REV2"));
    auto b = rec.wait(from, ready("REV2"));
    check(b != nullptr, "an edit is built");
    if (!b)
      return;
    check(b->unsaved.size() == 1 && b->unsaved[0] == root, "the edited file is unsaved");
    check(b->can_undo && !b->can_redo, "an edit can be undone");
    check(b->source->deck.files.at(root).bytes == deck_with("REV2"), "the reading holds the edit");
    check(deck::test::read_file(root) == deck_with("REV1"), "the disk is untouched");

    // An edit made to an older reading is refused.
    from = rec.count();
    session.edit(a->source->revision, bump(*a, "REV1", "REV9"));
    auto stale = rec.wait(from, [](const Snapshot& x) { return !x.edit_error.empty(); });
    check(stale != nullptr, "an edit to an old reading is refused");
    check(deck::test::read_file(root) == deck_with("REV1"), "and changes nothing");

    // Two edits made to one reading, sent together: the first changes the
    // bytes the second was made to, so the second is refused, whether or
    // not a new reading came between.
    from = rec.count();
    session.edit(b->source->revision, bump(*b, "REV2", "REV3"));
    session.edit(b->source->revision, bump(*b, "REV2", "REV5"));
    check(rec.wait(from, [](const Snapshot& x) { return !x.edit_error.empty(); }) != nullptr,
          "the second of two edits to one reading is refused");
    auto both = rec.wait(from, ready("REV3"));
    check(both != nullptr && both->source->deck.files.at(root).bytes == deck_with("REV3"), "only the first is applied");
    from = rec.count();
    session.undo();
    b = rec.wait(from, ready("REV2"));
    check(b != nullptr, "and undone");
    if (!b)
      return;

    // Undo returns to what the disk holds: nothing is unsaved any more.
    from = rec.count();
    session.undo();
    auto c = rec.wait(from, ready("REV1"));
    check(c != nullptr && c->unsaved.empty() && c->can_redo && !c->can_undo, "undone back to the disk's bytes");
    from = rec.count();
    session.redo();
    auto d = rec.wait(from, ready("REV2"));
    check(d != nullptr && d->unsaved.size() == 1, "redone");
    if (!d)
      return;

    // ⌘S writes it; undo still reaches back past the save.
    from = rec.count();
    session.save_all();
    auto e = rec.wait(from, [](const Snapshot& x) { return x.unsaved.empty(); });
    check(e != nullptr && e->can_undo, "saved, and the edit can still be undone");
    check(deck::test::read_file(root) == deck_with("REV2"), "the save is written");

    // The source pane's save joins the same history.
    from = rec.count();
    session.save(root, deck_with("REV2"), deck_with("REV3"));
    auto f = rec.wait(from, ready("REV3"));
    check(f != nullptr && f->unsaved.empty(), "the pane's save is written");
    check(deck::test::read_file(root) == deck_with("REV3"), "with its bytes");
    from = rec.count();
    session.undo();
    auto g = rec.wait(from, ready("REV2"));
    check(g != nullptr && g->unsaved.size() == 1, "the pane's save is undone, unsaved");
    if (!g)
      return;

    // An outside change to an unsaved file: the edits are kept, and not
    // written over it.
    put(root, deck_with("REV7"));
    from = rec.count();
    session.check_disk();
    auto h = rec.wait(from, [](const Snapshot& x) { return !x.conflicts.empty(); });
    check(h != nullptr && h->changed_outside.size() == 1, "the conflict is named");
    from = rec.count();
    session.save_all();
    rec.wait(from, [](const Snapshot&) { return true; }, 500ms);
    check(deck::test::read_file(root) == deck_with("REV7"), "a file in conflict is not saved");
    // The user takes the outside version.
    from = rec.count();
    session.discard(root);
    auto i = rec.wait(from, ready("REV7"));
    check(i != nullptr && i->unsaved.empty() && i->conflicts.empty() && !i->can_undo,
          "discarding takes the disk's version");
  }

  // Autosave: the edit is written once it has waited long enough.
  opt.autosave = 300ms;
  put(root, deck_with("REV1"));
  Recorder rec2;
  deck::session::Session session{opt, std::ref(rec2)};
  session.open(root);
  auto a = rec2.wait(0, ready("REV1"));
  check(a != nullptr, "opened again");
  if (!a)
    return;
  const std::size_t from = rec2.count();
  session.edit(a->source->revision, bump(*a, "REV1", "REV4"));
  check(rec2.wait(from, ready("REV4")) != nullptr, "the edit is built");
  auto saved = rec2.wait(from, [](const Snapshot& x) { return x.unsaved.empty() && x.can_undo; }, 10s);
  check(saved != nullptr, "and saved on its own");
  check(deck::test::read_file(root) == deck_with("REV4"), "autosave wrote it");
}

} // namespace

/// A talk: pages, steps and notes, frozen; and where a Refresh
/// lands after the deck changed.
void test_talk()
{
  using deck::beamer::FramePages;
  using deck::session::make_talk;
  using deck::session::refreshed;
  using deck::session::Talk;
  const fs::path root = "/decks/talk.tex";
  auto source_of = [&](std::string bytes) {
    return std::make_shared<const deck::session::Source>(
      1, deck::beamer::load(root, [bytes, root](const fs::path& p) -> std::optional<std::string> {
        if (p == root)
          return bytes;
        return std::nullopt;
      }));
  };
  const auto before =
    source_of("\\documentclass{beamer}\n"
              "\\AtBeginSection{\\begin{frame}{Outline}\\tableofcontents\\end{frame}}\n"
              "\\begin{document}\n"
              "\\section{Start}\n"
              "\\begin{frame}{One}\n  x\n  \\note{Say   this\n    slowly.\n\n  Then pause.}\n\\end{frame}\n"
              "\\begin{frame}{Steps}\n  \\only<1>{a}\\only<2>{b}\\only<3>{c}\n  \\note<2>{Second note.}\n"
              "  \\note{Third.}\n\\end{frame}\n"
              "\\begin{frame}{Quiet}\n  y\n\\end{frame}\n"
              "\\end{document}\n");
  const auto pdf = std::make_shared<const std::string>("%PDF");
  // Page 1 a title page no frame claims, 2 the section's outline, then
  // One (3), Steps (4-6), Quiet (7).
  const std::vector<FramePages> nav{{3, 3}, {4, 6}, {7, 7}};
  const std::vector<FramePages> generated{{2, 2}};
  const Talk t = make_talk(*before, nav, generated, pdf, 7);
  check(t.pages == 7 && t.frames.size() == 4 && t.pdf == pdf, "a talk: 7 pages, 4 frames with pages");
  check(t.frame_at(1) == nullptr && t.step_of(1) == std::pair{1, 1}, "the title page: no frame, 1 of 1");
  check(t.frame_at(2) != nullptr && t.frame_at(2)->number == 0 && t.frame_at(2)->title == "Outline",
        "page 2: the section hook's frame");
  check(t.frame_at(5) != nullptr && t.frame_at(5)->title == "Steps" && t.step_of(5) == std::pair{2, 3},
        "page 5: Steps, step 2 of 3");
  check(t.notes_of(3) == "Say this slowly.\n\nThen pause.", std::format("One's note tidied: {}", t.notes_of(3)));
  check(t.notes_of(4) == "Second note.\n\nThird.", "two notes, a blank line apart");
  check(t.notes_of(7).empty() && t.notes_of(1).empty(), "no notes: empty");
  check(t.next(7) == 7 && t.previous(1) == 1 && t.clamp(0) == 1 && t.clamp(99) == 7, "moves kept to the pages");

  // A frame added before Steps, and Steps loses a step: still on Steps,
  // its last step now.
  const auto after = source_of("\\documentclass{beamer}\n"
                               "\\AtBeginSection{\\begin{frame}{Outline}\\tableofcontents\\end{frame}}\n"
                               "\\begin{document}\n"
                               "\\section{Start}\n"
                               "\\begin{frame}{One}\n  x\n\\end{frame}\n"
                               "\\begin{frame}{New}\n  z\n\\end{frame}\n"
                               "\\begin{frame}{Steps}\n  \\only<1>{a}\\only<2>{b}\n\\end{frame}\n"
                               "\\begin{frame}{Quiet}\n  y\n\\end{frame}\n"
                               "\\end{document}\n");
  const Talk now = make_talk(*after, std::vector<FramePages>{{3, 3}, {4, 4}, {5, 6}, {7, 7}}, generated, pdf, 7);
  check(refreshed(t, 4, now) == 5, std::format("Steps 1 of 3 → Steps 1 of 2: {}", refreshed(t, 4, now)));
  check(refreshed(t, 6, now) == 6, "Steps 3 of 3 → its last step");
  check(refreshed(t, 7, now) == 7, "Quiet by its title, though its number moved");
  check(refreshed(t, 2, now) == 2, "the section's outline, by its title");
  check(refreshed(t, 1, now) == 1, "the title page: the same page");
  // Fewer pages, the frame gone: the same page, kept to the pages.
  const Talk shorter = make_talk(*after, std::vector<FramePages>{{1, 1}}, {}, pdf, 1);
  check(refreshed(t, 7, shorter) == 1, "a frame gone: kept to the pages");
  check(make_talk(deck::session::Result{}).pages == 0, "no build: an empty talk");
}

int main(int argc, char** argv)
{
  if (argc > 1)
  {
    test_other_preambles(argv[1]);
    test_sample(argv[1]);
  }
  else
  {
    test_view_logic();
    test_talk();
    test_selection_from_source("/decks/talk.tex");
    test_runs();
    test_difference();
    test_title_words();
    test_cell_at();
    test_pieces_on_page();
    test_deck_to_open();
    test_hooked_frames();
    test_insert();
    test_deck_words();
    test_sections_in_one_file();
    test_section_file();
    test_insert_code();
    test_insert_before();
    test_align();
    test_move();
    test_move_blocks();
    test_refusals();
    test_fake_tex();
    test_reopen();
    test_fonts_held();
    test_edits();
    test_deck_from_preset();
    test_picture_in_deck();
  }
  return deck::test::finish();
}
