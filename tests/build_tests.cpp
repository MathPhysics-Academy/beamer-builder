// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Builds decks with the TeX installed on this machine. Errors must be
// reported on the lines that hold them, and the sources must be left
// untouched.
//
// Usage: deck_build_tests <tests/corpus> <part>
//   sample   the sample deck and an unsaved edit of it
//   planted  planted errors, under every engine found
//   bib      bibliographies through biber and bibtex
//   variants handouts and notes pages, under every engine found
//   scripts  non-Latin writing systems, each word read back from the PDF
//   tsinghua the tsinghua template, read back from the PDF
//   sysu     the sysu template, as it is and with TeX Live's Chinese fonts

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.test;

namespace fs = std::filesystem;
using namespace deck::beamer;
using deck::test::check;

namespace
{

/// A fresh folder for builds, removed at the end.
struct Scratch
{
  fs::path dir;
  Scratch()
  {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    dir = fs::temp_directory_path() / std::format("deck-build-tests-{}", stamp);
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

/// Every entry below `dir`, with the bytes of each file.
std::map<fs::path, std::string> snapshot(const fs::path& dir)
{
  std::map<fs::path, std::string> out;
  for (const auto& e : fs::recursive_directory_iterator(dir))
  {
    std::string bytes;
    if (e.is_regular_file())
      bytes = deck::test::read_file(e.path());
    out.emplace(e.path(), std::move(bytes));
  }
  return out;
}

Deck load_deck(const fs::path& root, const deck::Files& edited = {})
{
  return load(root, [&](const fs::path& p) -> std::optional<std::string> {
    if (const auto it = edited.find(p); it != edited.end())
      return it->second;
    if (!fs::is_regular_file(p))
      return std::nullopt;
    return deck::test::read_file(p);
  });
}

struct Built
{
  deck::engine::BuildRun run;
  Log log;
  std::vector<FramePages> nav;
  std::vector<Report> reports;
};

/// What `beambu build` does: mirror the deck's folder with `edited` in
/// place, run TeX there, and read the results back onto the source.
Built build_deck(const Deck& d, const Outline& o, const deck::Files& edited, const fs::path& program,
                 const fs::path& folder, bool bibliography = true,
                 std::function<void(const deck::engine::BuildProgress&)> progress = {})
{
  std::vector<fs::path> sources;
  for (const auto& [path, file] : d.files)
    sources.push_back(path);
  const deck::engine::Shadow shadow{deck::engine::common_folder(sources), folder / "copy"};
  const auto synced = deck::engine::sync_shadow(shadow, edited);
  check(synced.has_value(), synced ? "copy made" : synced.error());

  deck::engine::BuildJob job;
  job.program = program;
  job.root = deck::engine::in_shadow(shadow, d.root);
  job.out = folder / "out";
  job.limit = std::chrono::minutes{2};
  job.progress = std::move(progress);
  if (bibliography)
  {
    if (const auto biber = deck::engine::find_program("biber"))
      job.biber = biber->program;
    if (const auto bibtex = deck::engine::find_program("bibtex"))
      job.bibtex = bibtex->program;
  }
  Built b;
  b.run = deck::engine::build(job);
  b.log = read_log(b.run.log);
  b.nav = read_nav(b.run.nav);
  const fs::path cwd = job.root.parent_path();
  b.reports = report(b.log, b.nav, o, [&](std::string_view name) {
    return deck::engine::to_source(shadow, (cwd / name).lexically_normal());
  });
  return b;
}

/// Which programs a deck's TeX may run at each level. `mkdir` stands for a
/// program off the safe list because Windows has it too. Each level builds
/// in its own folder so it can't see files the previous one made.
void test_programs(const fs::path& program, const fs::path& scratch)
{
  using deck::engine::Programs;
  const std::string engine = program.stem().string();
  check(deck::engine::programs_option(Programs::none) == "-no-shell-escape" &&
          deck::engine::programs_option(Programs::safe_list) == "-shell-restricted" &&
          deck::engine::programs_option(Programs::any) == "-shell-escape",
        "programs: TeX's options");
  for (const auto& [level, name] :
       {std::pair{Programs::none, "none"}, std::pair{Programs::safe_list, "safe"}, std::pair{Programs::any, "any"}})
  {
    const fs::path folder = scratch / std::format("programs-{}-{}", engine, name);
    const fs::path root = folder / "deck" / "talk.tex";
    fs::create_directories(root.parent_path());
    check(deck::engine::write_file(root, "\\documentclass{article}\n\\usepackage{shellesc}\n\\begin{document}\n"
                                         "\\ShellEscape{kpsewhich article.cls}\n\\ShellEscape{mkdir made-it}\nx\n"
                                         "\\end{document}\n")
            .has_value(),
          "programs: the deck written");
    const deck::engine::Shadow shadow{root.parent_path(), folder / "copy"};
    check(deck::engine::sync_shadow(shadow, {}).has_value(), "programs: copy made");
    deck::engine::BuildJob job;
    job.program = program;
    job.root = deck::engine::in_shadow(shadow, root);
    job.out = folder / "out";
    job.limit = std::chrono::minutes{2};
    job.max_runs = 1;
    job.programs = level;
    const auto run = deck::engine::build(job);
    const Log log = read_log(run.log);
    const bool made = fs::exists(job.root.parent_path() / "made-it") || fs::exists(root.parent_path() / "made-it");
    const std::string label = std::format("programs, {} {}", engine, name);
    check(run.succeeded(), std::format("{}: built", label));
    if (level == Programs::none)
      check(log.refused == std::vector<std::string>{"kpsewhich article.cls", "mkdir made-it"} && !made,
            std::format("{}: both refused", label));
    else if (level == Programs::safe_list)
      check(log.refused == std::vector<std::string>{"mkdir made-it"} && log.refused_off_list && !made,
            std::format("{}: kpsewhich ran, mkdir refused", label));
    else
      check(log.refused.empty() && made, std::format("{}: both ran", label));
  }
}

std::size_t errors(const Built& b)
{
  return static_cast<std::size_t>(
    std::ranges::count_if(b.reports, [](const Report& r) { return r.message.severity == Severity::error; }));
}

/// TeX's slides per frame against the reader's.
void check_counts(const Built& b, const Outline& o, std::string_view label)
{
  std::vector<int> tex;
  for (const FramePages& f : b.nav)
    tex.push_back(f.last - f.first + 1);
  std::vector<int> reader;
  for (const OutlineEntry& e : o.entries)
    if (e.kind == OutlineKind::frame)
      reader.push_back(e.view.slides.value_or(-1));
  check(tex == reader, std::format("{}: TeX's slide counts are the reader's", label));
}

void test_sample(const fs::path& corpus, const fs::path& pdflatex, const fs::path& scratch)
{
  const fs::path root = (corpus / "sample-deck" / "all" / "all.tex").lexically_normal();
  const auto before = snapshot(corpus / "sample-deck");
  const Deck d = load_deck(root);
  const Outline o = outline(d);

  std::vector<deck::engine::BuildProgress> said;
  const Built first = build_deck(d, o, {}, pdflatex, scratch / "sample", true,
                                 [&](const deck::engine::BuildProgress& p) { said.push_back(p); });
  check(first.run.succeeded(), "sample deck builds");
  check(first.run.runs.size() == 2, std::format("a fresh build runs twice, ran {}", first.run.runs.size()));
  // Progress reports every page of each run, in order.
  bool in_order = !said.empty();
  for (std::size_t i = 1; i < said.size(); ++i)
    in_order = in_order && (said[i].run == said[i - 1].run ? said[i].pages == said[i - 1].pages + 1
                                                           : said[i].run == said[i - 1].run + 1 && said[i].pages == 0);
  check(in_order && said.front().run == 1 && said.front().pages == 0 && said.back().run == 2 &&
          said.back().pages == 51 && said.size() == 2 * 52,
        std::format("progress: each page of both runs, in order ({} said, last {}:{})", said.size(),
                    said.empty() ? 0 : said.back().run, said.empty() ? 0 : said.back().pages));
  check(first.run.pdf && fs::file_size(*first.run.pdf) > 0, "a PDF");
  check(first.log.pages == 51 && first.nav.size() == 13,
        std::format("51 pages, 13 frames; got {}, {}", first.log.pages, first.nav.size()));
  check(errors(first) == 0, "no errors");
  check_counts(first, o, "sample deck");

  const Built again = build_deck(d, o, {}, pdflatex, scratch / "sample");
  check(again.run.succeeded() && again.run.runs.size() == 1, "a rebuild with settled auxiliary files runs once");

  // An unsaved edit: the last item of frame 10 appears on slide 7.
  std::size_t n = 0;
  const OutlineEntry* frame10 = nullptr;
  for (const OutlineEntry& e : o.entries)
    if (e.kind == OutlineKind::frame && ++n == 10)
      frame10 = &e;
  check(frame10 != nullptr, "frame 10");
  if (frame10 == nullptr)
    return;
  const auto path = parse_path("1.3");
  const auto list_path = parse_path("1");
  const deck::Block* item = path ? find_block(frame10->view, *path) : nullptr;
  const deck::Block* list = list_path ? find_block(frame10->view, *list_path) : nullptr;
  check(item != nullptr && list != nullptr, "frame 10, block 1.3");
  if (item == nullptr || list == nullptr)
    return;
  const auto splices =
    set_overlay(frame10->bytes, frame10->view, *item, "7", sibling_style(frame10->bytes, list->children));
  check(splices.has_value(), "the overlay edit");
  if (!splices)
    return;
  deck::Files edited{{*frame10->file, std::string{frame10->bytes}}};
  check(deck::apply(edited, {{*frame10->file, *splices}}).has_value(), "edit applies");

  const Deck d2 = load_deck(root, edited);
  const Outline o2 = outline(d2);
  const Built changed = build_deck(d2, o2, edited, pdflatex, scratch / "sample");
  check(changed.run.succeeded() && changed.log.pages == 53 && changed.nav.size() == 13 &&
          changed.nav[9].last - changed.nav[9].first == 6,
        std::format("the unsaved edit is built: 53 pages, frame 10 has 7; got {}", changed.log.pages));
  check_counts(changed, o2, "edited sample deck");

  const Built restored = build_deck(d, o, {}, pdflatex, scratch / "sample");
  check(restored.run.succeeded() && restored.log.pages == 51, "without the edit, 51 pages again");

  check(snapshot(corpus / "sample-deck") == before, "the sample deck's folder is byte for byte as it was");
}

void test_planted(const fs::path& corpus, const fs::path& program, const fs::path& scratch)
{
  const std::string engine = program.stem().string();
  const fs::path root = (corpus / "planted-errors" / "planted-errors.tex").lexically_normal();
  const auto before = snapshot(corpus / "planted-errors");
  const Deck d = load_deck(root);
  const Outline o = outline(d);
  const Built b = build_deck(d, o, {}, program, scratch / engine);
  check(!b.run.succeeded() && b.run.pdf.has_value(), std::format("{}: errors, and a PDF all the same", engine));
  check(b.nav.size() == 8 && !fs::exists(scratch / engine / "out" / "planted-errors.aux") &&
          !fs::exists(scratch / engine / "out" / "planted-errors.nav"),
        std::format("{}: the .nav was read, then the auxiliary files of the "
                    "failed run were removed",
                    engine));

  // Each \undefined… outside a comment gets exactly one error report. In a
  // normal frame TeX can only name the \end{frame} line, so that line counts.
  auto where_reported = [&](const fs::path& path, std::size_t line) {
    for (const OutlineEntry& e : o.entries)
    {
      if (e.kind != OutlineKind::frame || *e.file != path)
        continue;
      const std::size_t last = e.line + static_cast<std::size_t>(std::ranges::count(deck::text(e.span, e.bytes), '\n'));
      if (line < e.line || line > last)
        continue;
      const bool fragile =
        e.view.options_span && deck::text(*e.view.options_span, e.bytes).find("fragile") != std::string_view::npos;
      return fragile ? line : last;
    }
    return line;
  };
  std::set<std::pair<fs::path, std::size_t>> planted;
  for (const auto& [path, file] : d.files)
  {
    std::size_t line = 0;
    for (const auto part : std::views::split(std::string_view{file.bytes}, '\n'))
    {
      ++line;
      const std::string_view l{part.begin(), part.end()};
      const std::size_t at = l.find("\\undefined");
      if (at != std::string_view::npos && l.find('%') > at)
        planted.insert({path, where_reported(path, line)});
    }
  }
  std::set<std::pair<fs::path, std::size_t>> reported;
  for (const Report& r : b.reports)
  {
    if (r.message.severity != Severity::error)
      continue;
    check(r.message.text == "Undefined control sequence.",
          std::format("{}: only the planted errors: {}", engine, r.message.text));
    check(reported.insert({r.at.file, r.at.line}).second,
          std::format("{}: one report per line ({}:{})", engine, r.at.file.filename().string(), r.at.line));
  }
  check(reported == planted,
        std::format("{}: {} errors placed on the {} planted lines", engine, reported.size(), planted.size()));
  for (const auto& [file, line] : planted)
    if (!reported.contains({file, line}))
      std::println(std::cerr, "  {}: not reported: {}:{}", engine, file.filename().string(), line);
  for (const auto& [file, line] : reported)
    if (!planted.contains({file, line}))
      std::println(std::cerr, "  {}: reported elsewhere: {}:{}", engine, file.filename().string(), line);

  for (const Report& r : b.reports)
  {
    if (r.message.severity != Severity::error)
      continue;
    if (r.at.line == 4 && r.at.file == root)
      check(!r.at.frame, std::format("{}: the preamble error is in no frame", engine));
    if (r.at.file.filename() == "normal.tex")
      check(r.count == 2 && r.at.frame == 1, std::format("{}: the normal frame's error, once per slide", engine));
  }
  check(snapshot(corpus / "planted-errors") == before, std::format("{}: the deck's folder is as it was", engine));
}

} // namespace

/// Section hooks make frames of their own. TeX's pages must be split so
/// that every written frame keeps its own pages.
void test_hooks(const fs::path& corpus, const fs::path& pdflatex, const fs::path& scratch)
{
  using deck::beamer::FramePages;
  const fs::path root = (corpus / "section-hooks" / "section-hooks.tex").lexically_normal();
  const Deck d = load_deck(root);
  const Outline o = outline(d);
  const Built b = build_deck(d, o, {}, pdflatex, scratch / "hooks");
  check(b.run.succeeded() && b.log.pages == 12,
        std::format("section hooks deck builds, 12 pages; got {}", b.log.pages));
  const std::vector<FramePages> written{{1, 1}, {4, 4}, {5, 5}, {6, 6}, {11, 12}};
  const std::vector<FramePages> made{{2, 2}, {3, 3}, {7, 7}, {8, 9}, {10, 10}};
  const deck::beamer::SplitNav split = deck::beamer::split_nav(b.nav, o);
  check(b.nav.size() == 10, "TeX typeset ten frames");
  check(split.written == written, "each written frame has its own pages");
  check(split.generated == made, "and the frames hooks made have theirs");
  check(errors(b) == 0, "no errors");
}

/// Bibliographies: biber for biblatex and bibtex for `\bibliography`. Each
/// runs between TeX's runs only when its input changed, its problems are
/// read from its log, and a missing program is reported.
void test_bibliography(const fs::path& pdflatex, const fs::path& dir)
{
  using deck::engine::detail::aux_bib;
  using deck::engine::detail::bcf_sources;
  // What the programs read, and what they say.
  check(bcf_sources("<bcf:datasource type=\"file\" datatype=\"bibtex\" glob=\"false\">refs.bib</bcf:datasource>"
                    "<bcf:datasource type=\"url\">http://x</bcf:datasource>") == std::vector<std::string>{"refs.bib"},
        "biblatex's files named");
  const auto aux = aux_bib("\\relax\n\\citation{a}\n\\bibdata{refs,more.bib}\n\\bibstyle{plain}\n\\@writefile{x}\n");
  check(aux.sources == std::vector<std::string>{"refs.bib", "more.bib"} &&
          aux.lines == "\\citation{a}\n\\bibdata{refs,more.bib}\n\\bibstyle{plain}\n",
        "bibtex's input and files named");
  const auto biber_says = bibliography_messages(
    "biber", "[10] Biber.pm:1> INFO - fine\n[12] Utils.pm:1> ERROR - BibTeX subsystem: refs.bib, line 3, syntax error\n"
             "[13] Biber.pm:2> WARN - Duplicate entry key 'a'\n");
  check(biber_says.size() == 2 && biber_says[0].severity == Severity::error &&
          biber_says[0].text == "biber: BibTeX subsystem: refs.bib, line 3, syntax error" &&
          biber_says[1].severity == Severity::warning,
        "biber's errors and warnings read");
  const auto bibtex_says =
    bibliography_messages("bibtex", "Warning--I didn't find a database entry for \"zz\"\n"
                                    "I was expecting a `,' or a `}'---line 5 of file refs.bib\n : title = x\n"
                                    "I couldn't open database file nothere.bib\n");
  check(bibtex_says.size() == 3 && bibtex_says[0].severity == Severity::warning &&
          bibtex_says[1].text.ends_with("---line 5 of file refs.bib") && bibtex_says[2].severity == Severity::error,
        "bibtex's warning, error and missing file read");

  const auto biber = deck::engine::find_program("biber");
  const auto bibtex = deck::engine::find_program("bibtex");
  if (!biber || !bibtex)
  {
    std::println(std::cerr, "biber or bibtex not found: the bibliography builds are skipped");
    return;
  }
  const fs::path refs_text = dir / "bib-decks";
  auto write = [&](const fs::path& p, std::string_view bytes) {
    fs::create_directories(p.parent_path());
    check(deck::engine::write_file(p, bytes).has_value(), std::format("{} written", p.filename().string()));
  };
  const std::string refs =
    "@book{knuth, author = {Donald Knuth}, title = {The TeXbook}, year = {1984}, publisher = {Addison-Wesley}}\n";
  auto bbl = [](const fs::path& out, std::string_view name) {
    return deck::test::read_file(out / std::format("{}.bbl", name));
  };
  auto undefined = [](const Built& b) {
    return std::ranges::any_of(b.reports,
                               [](const Report& r) { return r.message.text.find("undefined") != std::string::npos; });
  };

  // biblatex: biber.
  {
    const fs::path root = refs_text / "biber" / "talk.tex";
    write(root, "\\documentclass{beamer}\n\\usepackage[backend=biber]{biblatex}\n\\addbibresource{refs.bib}\n"
                "\\begin{document}\n\\begin{frame}{A}\nCited \\cite{knuth}.\n\\end{frame}\n"
                "\\begin{frame}{R}\n\\printbibliography\n\\end{frame}\n\\end{document}\n");
    write(root.parent_path() / "refs.bib", refs);
    const Deck d = load_deck(root);
    const Outline o = outline(d);
    const fs::path folder = dir / "biber-build";
    const Built first = build_deck(d, o, {}, pdflatex, folder);
    check(first.run.succeeded() && first.run.bib_program == "biber" && first.run.bib_run &&
            first.run.bib_run->succeeded(),
          std::format("biber run: {}", first.run.bib_log));
    check(bbl(folder / "out", "talk").find("TeXbook") != std::string::npos && !undefined(first),
          "the bibliography made, the citation resolved");
    const Built second = build_deck(d, o, {}, pdflatex, folder);
    check(second.run.succeeded() && !second.run.bib_run && !undefined(second),
          "built again unchanged: biber not run, the citation still resolved");
    write(root.parent_path() / "refs.bib",
          "@book{knuth, author = {Donald Knuth}, title = {The TeXbook, Again}, year = {1984}, publisher = {AW}}\n");
    const Built third = build_deck(d, o, {}, pdflatex, folder);
    check(third.run.bib_run.has_value() && bbl(folder / "out", "talk").find("Again") != std::string::npos,
          "the .bib changed: biber run again");
    write(root.parent_path() / "refs.bib", "@book{knuth, title = {Broken\n");
    const Built broken = build_deck(d, o, {}, pdflatex, folder);
    const auto said = bibliography_messages("biber", broken.run.bib_log);
    check(broken.run.bib_run && !broken.run.bib_run->succeeded() &&
            std::ranges::any_of(said, [](const Message& m) { return m.severity == Severity::error; }),
          std::format("a broken .bib: biber's error read: {}", broken.run.bib_log));
    const Built without = build_deck(d, o, {}, pdflatex, dir / "biber-none", false);
    check(without.run.bib_missing && without.run.bib_program == "biber" && !without.run.bib_run,
          "biber not found: said, not run");
  }

  // \bibliography: bibtex, the .bib and .bst found in the deck's folder.
  {
    const fs::path root = refs_text / "bibtex" / "talk.tex";
    write(root, "\\documentclass{beamer}\n\\begin{document}\n\\begin{frame}{A}\nCited \\cite{knuth}.\n\\end{frame}\n"
                "\\begin{frame}{R}\n\\bibliographystyle{plain}\n\\bibliography{refs}\n\\end{frame}\n\\end{document}\n");
    write(root.parent_path() / "refs.bib", refs);
    const Deck d = load_deck(root);
    const Outline o = outline(d);
    const fs::path folder = dir / "bibtex-build";
    const Built first = build_deck(d, o, {}, pdflatex, folder);
    check(first.run.succeeded() && first.run.bib_program == "bibtex" && first.run.bib_run &&
            first.run.bib_run->succeeded(),
          std::format("bibtex run: {}", first.run.bib_log));
    check(bbl(folder / "out", "talk").find("TeXbook") != std::string::npos && !undefined(first),
          "the bibliography made, the citation resolved");
    const Built second = build_deck(d, o, {}, pdflatex, folder);
    check(!second.run.bib_run, "built again unchanged: bibtex not run");
  }
}

/// Handouts, notes beside slides, and notes pages, each with the expected
/// page count and size. The deck's own file is never changed.
void test_variants(const fs::path& program, const fs::path& scratch)
{
  using deck::compile::Variant;
  using deck::compile::VariantOptions;
  const std::string engine = program.stem().string();
  const fs::path folder = scratch / std::format("variants-{}", engine);
  const fs::path root = folder / "deck" / "talk.tex";
  fs::create_directories(root.parent_path());
  const std::string source =
    "\\documentclass{beamer}\n"
    "\\begin{document}\n"
    "\\begin{frame}{One}\n  Plain.\n  \\note{Note for one.}\n\\end{frame}\n"
    "\\begin{frame}{Steps}\n  \\begin{itemize}\n    \\item<1-> First\n    \\item<2-> Second\n"
    "    \\only<3-| handout:0>{\\item Third}\n  \\end{itemize}\n  \\note{Note for steps.}\n\\end{frame}\n"
    "\\begin{frame}{Quiet}\n  Nothing to say.\n\\end{frame}\n"
    "\\begin{frame}{Last}\n  \\only<1>{A}\\only<2>{B}\n\\end{frame}\n"
    "\\end{document}\n";
  check(deck::engine::write_file(root, source).has_value(), "variants: the deck written");
  const Deck d = load_deck(root);
  const Outline o = outline(d);
  deck::compile::Options opt;
  opt.engine = engine;
  opt.tools.chosen = {program.parent_path()};
  opt.folder = folder / "build";
  opt.limit = std::chrono::minutes{2};

  const auto truth = deck::compile::build(d, o, {}, opt);
  check(truth && truth->log.pages == 7, std::format("variants, {}: the slides, 7 pages", engine));
  struct Case
  {
    VariantOptions v;
    int pages;
    double width;
    double height;
    std::string label;
  };
  auto variant = [](Variant kind, int per_sheet, std::string paper) {
    VariantOptions v;
    v.variant = kind;
    v.per_sheet = per_sheet;
    v.paper = std::move(paper);
    v.truth_pages = 7;
    return v;
  };
  const std::vector<Case> cases{
    {variant(Variant::handout, 1, "a4paper"), 4, 362.8, 272.1, "a handout, a page a frame"},
    {variant(Variant::handout, 2, "a4paper"), 2, 595.3, 841.9, "2 a sheet of A4"},
    {variant(Variant::handout, 4, "letterpaper"), 1, 612.0, 792.0, "4 a sheet of letter"},
    {variant(Variant::notes_beside, 1, "a4paper"), 7, 725.7, 272.1, "notes beside, twice as wide"},
    {variant(Variant::notes_pages, 1, "a4paper"), 11, 362.8, 272.1, "notes pages after 4 slides"},
  };
  for (const Case& c : cases)
  {
    const std::string label = std::format("variants, {}: {}", engine, c.label);
    const auto built = deck::compile::build_variant(d, o, {}, opt, c.v);
    check(built.has_value(), built ? label : std::format("{}: {}", label, built.error()));
    if (!built)
      continue;
    const auto doc = deck::pdf::Document::open(built->pdf);
    check(doc.has_value(), label + ": the PDF opens");
    if (!doc)
      continue;
    const deck::pdf::Size size = doc->size(0);
    check(built->built.log.pages == c.pages && doc->pages() == c.pages && std::abs(size.width - c.width) < 1 &&
            std::abs(size.height - c.height) < 1,
          std::format("{}: {} pages ({} read), {:.1f} by {:.1f}", label, built->built.log.pages, doc->pages(),
                      size.width, size.height));
  }
  // The handout leaves out what `\only<…| handout:0>` hides. A covered
  // `\item` can't be tested this way: it is drawn invisibly, and PDFium
  // still reads its text.
  if (const auto handout = deck::compile::build_variant(d, o, {}, opt, cases[0].v))
  {
    const auto doc = deck::pdf::Document::open(handout->pdf);
    std::string text;
    if (doc)
      for (int p = 0; p < doc->pages(); ++p)
        for (const deck::pdf::Char& c : doc->chars(p))
          if (c.code < 128)
            text += static_cast<char>(c.code);
    check(text.contains("Second") && !text.contains("Third"),
          std::format("variants, {}: the handout without Third: {}", engine, text));
  }
  VariantOptions wrong = variant(Variant::notes_beside, 1, "a4paper");
  wrong.truth_pages = 8;
  check(!deck::compile::build_variant(d, o, {}, opt, wrong),
        std::format("variants, {}: notes beside other pages than the slides' refused", engine));
  check(deck::test::read_file(root) == source, std::format("variants, {}: the deck untouched", engine));
}

/// `c` as UTF-8.
void append_utf8(std::string& out, char32_t c)
{
  if (c < 0x80)
  {
    out += static_cast<char>(c);
  }
  else if (c < 0x800)
  {
    out += static_cast<char>(0xC0 | (c >> 6));
    out += static_cast<char>(0x80 | (c & 0x3F));
  }
  else if (c < 0x10000)
  {
    out += static_cast<char>(0xE0 | (c >> 12));
    out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (c & 0x3F));
  }
  else
  {
    out += static_cast<char>(0xF0 | (c >> 18));
    out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (c & 0x3F));
  }
}

/// The text of a PDF's page `page` as PDFium reads it, in UTF-8, without
/// spaces or line ends (PDFium adds its own between words); empty when the
/// PDF cannot be read.
std::string page_text(const fs::path& pdf, int page)
{
  const auto doc = deck::pdf::Document::open(pdf);
  if (!doc || page >= doc->pages())
    return {};
  std::string out;
  for (const deck::pdf::Char& c : doc->chars(page))
    if (c.code > U' ')
      append_utf8(out, c.code);
  return out;
}

/// Why a build failed, for its check's message: the error it returned, or
/// the first of TeX's "! " lines with the two lines after it.
template<class B>
std::string why_failed(const B& built)
{
  if (!built)
    return built.error();
  const std::string& log = built->run.log;
  const std::size_t at = log.starts_with("! ") ? 0 : log.find("\n! ");
  if (at == std::string::npos)
    return "no error in the log";
  std::size_t end = at + 1;
  for (int lines = 0; lines < 3 && end != std::string::npos; ++lines)
    end = log.find('\n', end + 1);
  return log.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

/// `text` without spaces, as page_text gives a page's.
std::string without_spaces(std::string_view text)
{
  std::string out;
  for (const char c : text)
    if (c != ' ' && c != '\n')
      out += c;
  return out;
}

/// Writing systems under the engines meant for them: each deck's words must
/// come out in the PDF as written. XeLaTeX and LuaLaTeX drop a character
/// their font lacks and only log it, so a successful build proves nothing
/// alone. A case this machine can't build is skipped and says so.
void test_scripts(const fs::path& scratch)
{
  struct Case
  {
    std::string label;
    std::vector<std::string_view> engines;
    /// `{font}` is each of `fonts` in turn, until one is installed.
    std::string preamble;
    std::vector<std::string> fonts;
    /// TeX files the case needs (`kpsewhich`).
    std::vector<std::string_view> needs;
    std::string words;
    /// Whether the PDF's text is read back.
    bool read_back{true};
    /// The class's options, `[…]` included; empty for none.
    std::string options{};
  };
  const std::vector<Case> cases{
    // OT1, Beamer's default, builds an accented letter from two glyphs. It
    // is drawn right but reads back as "Caf´e", so it isn't read back.
    {"accented Latin, OT1", {"pdflatex"}, "", {}, {}, "Café naïve łódź ığş", false},
    // Latin Modern, because with T1 alone a TeX without cm-super draws
    // bitmaps whose text reads back wrong.
    {"accented Latin, T1",
     {"pdflatex"},
     "\\usepackage[T1]{fontenc}\n\\usepackage{lmodern}\n",
     {},
     {"lmodern.sty"},
     "Café naïve łódź ığş"},
    {"accented Latin", {"xelatex", "lualatex"}, "", {}, {}, "Café naïve łódź ığş"},
    {"Cyrillic, T2A",
     {"pdflatex"},
     "\\usepackage[T2A]{fontenc}\n\\usepackage[russian]{babel}\n",
     {},
     // cm-super's Type 1 fonts for T2A: without them, bitmaps.
     {"t2aenc.def", "russianb.ldf", "cm-super-t2a.map"},
     "Новый слайд"},
    {"Cyrillic, a system font",
     {"xelatex", "lualatex"},
     "\\usepackage{fontspec}\n\\setmainfont{{font}}\n\\setsansfont{{font}}\n",
     {"DejaVu Sans", "Helvetica", "Arial"},
     {"fontspec.sty"},
     "Новый слайд"},
    {"Vietnamese, T5", {"pdflatex"}, "\\usepackage[T5]{fontenc}\n", {}, {"t5enc.def"}, "Trang chiếu mới"},
    // Fandol comes with TeX Live. The system-font case is XeLaTeX only
    // because LuaLaTeX doesn't find STHeiti by name on macOS 15.
    {"Chinese, ctex, Fandol",
     {"xelatex"},
     "\\usepackage[fontset=fandol]{ctex}\n",
     {},
     {"ctex.sty", "FandolSong-Regular.otf"},
     "新的幻灯片"},
    // Under LuaLaTeX, ctex loads LuaTeX-ja (Ubuntu has it in
    // texlive-lang-japanese).
    {"Chinese, ctex, Fandol",
     {"lualatex"},
     "\\usepackage[fontset=fandol]{ctex}\n",
     {},
     {"ctex.sty", "FandolSong-Regular.otf", "luatexja.sty"},
     "新的幻灯片"},
    {"Chinese, ctex, the system's fonts", {"xelatex"}, "\\usepackage{ctex}\n", {}, {"ctex.sty"}, "新的幻灯片"},
    // upLaTeX writes DVI, and dvipdfmx embeds TeX Live's Harano Aji font.
    // TeX Live's small scheme lacks the font and dvipdfmx stops, so the
    // case needs it.
    {"Japanese, upLaTeX",
     {"uplatex"},
     "",
     {},
     {"upjisr-h.tfm", "HaranoAjiMincho-Regular.otf"},
     "新しいスライド",
     true,
     "[uplatex,dvipdfmx]"},
    {"Japanese, LuaTeX-ja", {"lualatex"}, "\\usepackage{luatexja}\n", {}, {"luatexja.sty"}, "新しいスライド"},
    // ko.TeX under each engine, with the fonts that come with TeX Live:
    // Nanum's Type 1 fonts under pdfLaTeX, Un Dotum under the others.
    {"Korean, ko.TeX", {"pdflatex"}, "\\usepackage{kotex}\n", {}, {"kotex.sty", "nanumfonts.map"}, "새 슬라이드"},
    {"Korean, ko.TeX",
     {"xelatex"},
     "\\usepackage{kotex}\n",
     {},
     {"kotex.sty", "xetexko.sty", "UnDotum.ttf"},
     "새 슬라이드"},
    {"Korean, ko.TeX",
     {"lualatex"},
     "\\usepackage{kotex}\n",
     {},
     {"kotex.sty", "luatexko.sty", "UnDotum.ttf"},
     "새 슬라이드"},
  };
  int n = 0;
  for (const Case& c : cases)
    for (const std::string_view engine : c.engines)
    {
      const std::string label = std::format("scripts, {}, {}", c.label, engine);
      const auto program = deck::engine::find_program(engine);
      if (!program)
      {
        std::println("{}: {} not found, skipped", label, engine);
        continue;
      }
      deck::compile::Options opt;
      opt.engine = std::string{engine};
      opt.tools.chosen = {program->program.parent_path()};
      opt.limit = std::chrono::minutes{3};
      const auto missing =
        std::ranges::find_if(c.needs, [&](std::string_view f) { return !deck::engine::find_tex_file(opt.tools, f); });
      if (missing != c.needs.end())
      {
        std::println("{}: {} not installed, skipped", label, *missing);
        continue;
      }
      std::vector<std::string> fonts = c.fonts;
      if (fonts.empty())
        fonts.emplace_back();
      bool built_one = false;
      for (const std::string& font : fonts)
      {
        std::string preamble = c.preamble;
        if (const auto at = preamble.find("{font}"); at != std::string::npos)
        {
          preamble.replace(at, 6, font);
          if (const auto again = preamble.find("{font}"); again != std::string::npos)
            preamble.replace(again, 6, font);
        }
        const fs::path root = scratch / "scripts" / std::format("case-{}", ++n) / "talk.tex";
        fs::create_directories(root.parent_path());
        const std::string source = "\\documentclass" + c.options + "{beamer}\n" + preamble +
                                   "\\begin{document}\n\\begin{frame}{" + c.words + "}\n  " + c.words +
                                   "\n\\end{frame}\n\\end{document}\n";
        check(deck::engine::write_file(root, source).has_value(), label + ": the deck written");
        // A font macOS would offer to download makes TeX wait for a person,
        // so try the next font or skip the case.
        if (const auto absent = deck::test::fonts_not_installed(source, root.parent_path()); !absent.empty())
        {
          if (!font.empty())
            continue;
          std::println("{}: {} not installed on this Mac, skipped", label, deck::test::font_names(absent));
          built_one = true;
          break;
        }
        const Deck d = load_deck(root);
        const Outline o = outline(d);
        opt.folder = root.parent_path() / "build";
        const auto built = deck::compile::build(d, o, {}, opt);
        // fontspec stops on a font that isn't installed; try the next.
        if (!font.empty() && built && built->run.log.contains("cannot be found"))
          continue;
        built_one = true;
        // SimHei and other ctex fonts come only with an optional Windows
        // feature.
        if (built && !built->run.succeeded())
          if (const auto lacking = font_not_found(built->run.log); lacking && ctex_windows_font(*lacking))
          {
            std::println("{}: Windows lacks {}, skipped", label, *lacking);
            break;
          }
        const std::string with = font.empty() ? label : std::format("{} ({})", label, font);
        check(built && built->run.succeeded(),
              std::format("{}: builds{}", with,
                          built && built->run.succeeded() ? "" : std::format(" ({})", why_failed(built))));
        if (!built || !built->run.succeeded())
          break;
        check(!built->run.log.contains("Missing character"),
              std::format("{}: no character missing from the font", with));
        if (!c.read_back)
          break;
        const std::string text = page_text(*built->run.pdf, 0);
        check(text.contains(without_spaces(c.words)),
              std::format("{}: the PDF has the words as written ({})", with, text));
        break;
      }
      if (!built_one)
        std::println("{}: none of its fonts is installed, skipped", label);
    }
}

/// The tsinghua template: Chinese through ctex, a bibliography, an EPS logo
/// and contents slides at each section. It names no engine, so XeLaTeX must
/// be guessed from ctex, and its logo needs Ghostscript.
void test_tsinghua(const fs::path& decks, const fs::path& scratch)
{
  const fs::path folder = decks / "tsinghua";
  const fs::path root = folder / "slide.tex";
  const auto before = snapshot(folder);
  // Skipped when macOS would offer to download one of ctex's fonts, since
  // TeX would wait for a person.
  if (const auto absent = deck::test::fonts_not_installed(deck::test::read_file(root), folder); !absent.empty())
  {
    std::println("tsinghua: {} not installed on this Mac, skipped", deck::test::font_names(absent));
    return;
  }
  const Deck d = load_deck(root);
  const Outline o = outline(d);
  deck::compile::Options opt;
  opt.folder = scratch / "tsinghua";
  opt.limit = std::chrono::minutes{5};
  const deck::compile::Engine engine = deck::compile::choose_engine(d, opt);
  check(engine.name == "xelatex" && engine.from == deck::compile::EngineFrom::packages &&
          engine.because.contains("ctex"),
        std::format("tsinghua: XeLaTeX, guessed: {} ({})", engine.name, engine.because));
  const auto built = deck::compile::build(d, o, {}, opt);
  check(
    built && built->run.succeeded(),
    std::format("tsinghua: builds{}", built && built->run.succeeded() ? "" : std::format(" ({})", why_failed(built))));
  if (!built || !built->run.succeeded())
    return;
  check(built->run.bib_program == "bibtex" && built->run.bib_run && built->run.bib_run->succeeded(),
        std::format("tsinghua: its bibliography through bibtex ({})", built->run.bib_program));
  const auto failed =
    std::ranges::count_if(built->reports, [](const Report& r) { return r.message.severity == Severity::error; });
  check(failed == 0, std::format("tsinghua: no errors ({})", failed));
  check(!built->run.log.contains("Missing character"), "tsinghua: no character missing from its fonts");
  const std::string title = page_text(*built->run.pdf, 0);
  check(title.contains("毕业设计开题报告") && title.contains("清华大学"),
        std::format("tsinghua: the title page in Chinese ({})", title));
  const auto pdf = deck::pdf::Document::open(*built->run.pdf);
  check(pdf && pdf->pages() == built->log.pages && built->log.pages >= 25,
        std::format("tsinghua: every page in the PDF ({})", built->log.pages));
  const bool sections = std::ranges::any_of(
    built->sections, [](const NavSection& s) { return s.depth == 1 && s.title == "研究现状" && s.page > 1; });
  check(sections, std::format("tsinghua: its sections read ({})", built->sections.size()));
  check(snapshot(folder) == before, "tsinghua: the template's folder is as it was");
}

/// Whether an error comes from a font the deck names but this computer
/// lacks, including the math errors that follow from it.
bool from_missing_font(const Report& r)
{
  const std::string& t = r.message.text;
  return t.contains("cannot be found") || t.contains("not loadable") || t.contains("is undefined (character");
}

/// The sysu template, which names Windows fonts through ctex and fontspec.
/// As it is, it must build quickly, with no errors but those from fonts this
/// machine lacks; the time check catches kpathsea trying Metafont for each
/// missing font. A copy using TeX Live's Chinese fonts must build cleanly.
void test_sysu(const fs::path& decks, const fs::path& scratch)
{
  const fs::path folder = decks / "sysu";
  const auto before = snapshot(folder);
  {
    const Deck d = load_deck(folder / "main.tex");
    const Outline o = outline(d);
    deck::compile::Options opt;
    opt.folder = scratch / "sysu";
    opt.limit = std::chrono::minutes{5};
    const deck::compile::Engine engine = deck::compile::choose_engine(d, opt);
    check(engine.name == "xelatex" && engine.from == deck::compile::EngineFrom::packages &&
            engine.because.contains("ctex"),
          std::format("sysu: XeLaTeX, guessed: {} ({})", engine.name, engine.because));
    const auto started = std::chrono::steady_clock::now();
    const auto built = deck::compile::build(d, o, {}, opt);
    const auto took = std::chrono::steady_clock::now() - started;
    // On macOS TeX may wait on the offer to download a font the deck names.
    // That needs a person and says nothing about the code, so skip.
    if (built && !built->run.pdf && !built->run.runs.empty() && built->run.runs.back().idle)
    {
      std::println("sysu: skipped: TeX waited on something (on macOS, a font to download)");
      return;
    }
    check(took < std::chrono::seconds{120},
          std::format("sysu: built inside two minutes ({})", std::chrono::duration_cast<std::chrono::seconds>(took)));
    check(built && built->run.pdf.has_value(), std::format("sysu: a PDF made{}", built ? "" : " (no build)"));
    if (!built || !built->run.pdf)
      return;
    const auto pdf = deck::pdf::Document::open(*built->run.pdf);
    check(pdf && pdf->pages() == built->log.pages && built->log.pages == 17,
          std::format("sysu: every page in the PDF ({})", built->log.pages));
    std::vector<std::string> missing;
    for (const Report& r : built->reports)
    {
      const std::string& t = r.message.text;
      const std::size_t at = t.find("The font \"");
      if (at == std::string::npos || !t.contains("cannot be found"))
        continue;
      const std::size_t from = at + 10;
      missing.push_back(t.substr(from, t.find('"', from) - from));
    }
    if (missing.empty())
    {
      const auto failed =
        std::ranges::count_if(built->reports, [](const Report& r) { return r.message.severity == Severity::error; });
      check(failed == 0, std::format("sysu: its fonts installed, no errors ({})", failed));
    }
    else
    {
      // SimSun is named at line 32; reported there, by name.
      const bool simsun_placed = std::ranges::any_of(built->reports, [](const Report& r) {
        return r.message.text.contains("\"SimSun\" cannot be found") && r.at.line == 32 &&
               r.at.file.filename() == "main.tex";
      });
      const bool simsun_missing = std::ranges::contains(missing, std::string{"SimSun"});
      check(!simsun_missing || simsun_placed, "sysu: SimSun said missing at main.tex:32");
      std::string others;
      for (const Report& r : built->reports)
        if (r.message.severity == Severity::error && !from_missing_font(r))
          others += " | " + r.message.text;
      check(others.empty(), std::format("sysu: fonts missing ({}), no other error{}", missing.size(), others));
      std::println("sysu: fonts not installed here: {}", missing);
    }
  }
  {
    // A copy with TeX Live's Chinese fonts and Latin Modern for the rest.
    const fs::path copy = scratch / "sysu-fandol";
    fs::copy(folder, copy, fs::copy_options::recursive);
    std::string tex = deck::test::read_file(copy / "main.tex");
    std::string kept;
    for (const auto line : std::views::split(tex, '\n'))
    {
      std::string_view l{line.begin(), line.end()};
      if (l.starts_with("\\setCJK") || l.starts_with("\\setmainfont") || l.starts_with("\\setsansfont") ||
          l.starts_with("\\setmonofont"))
        continue;
      kept += l;
      kept += '\n';
    }
    const std::size_t ctex = kept.find("\\usepackage{ctex}");
    check(ctex != std::string::npos, "sysu: loads ctex");
    if (ctex == std::string::npos)
      return;
    kept.replace(ctex, 18, "\\usepackage[fontset=fandol]{ctex}");
    check(deck::engine::write_file(copy / "main.tex", kept).has_value(), "sysu: the copy written");
    const Deck d = load_deck(copy / "main.tex");
    const Outline o = outline(d);
    deck::compile::Options opt;
    opt.folder = scratch / "sysu-fandol-build";
    opt.limit = std::chrono::minutes{5};
    const auto built = deck::compile::build(d, o, {}, opt);
    check(built && built->run.succeeded(),
          std::format("sysu, TeX Live's fonts: builds{}",
                      built && built->run.succeeded() ? "" : std::format(" ({})", why_failed(built))));
    if (!built || !built->run.succeeded())
      return;
    std::string errs;
    for (const Report& r : built->reports)
      if (r.message.severity == Severity::error)
        errs += " | " + r.message.text;
    check(errs.empty(), std::format("sysu, TeX Live's fonts: no errors{}", errs));
    check(!built->run.log.contains("Missing character"), "sysu, TeX Live's fonts: no character missing");
    const std::string title = without_spaces(page_text(*built->run.pdf, 0));
    check(title.contains("大标题") && title.contains("中山大学"),
          std::format("sysu, TeX Live's fonts: the title page in Chinese ({})", title));
    const bool sections = std::ranges::any_of(
      built->sections, [](const NavSection& s) { return s.depth == 1 && s.title == "研究现状" && s.page > 1; });
    check(sections, std::format("sysu, TeX Live's fonts: its sections read ({})", built->sections.size()));
  }
  check(snapshot(folder) == before, "sysu: the template's folder is as it was");
}

int main(int argc, char** argv)
{
  const std::string_view part = argc == 3 ? argv[2] : "";
  if (part != "sample" && part != "planted" && part != "bib" && part != "variants" && part != "scripts" &&
      part != "tsinghua" && part != "sysu")
  {
    std::println(std::cerr, "usage: {} <tests/corpus> sample|planted|bib|variants|scripts|tsinghua|sysu", argv[0]);
    return 2;
  }
  const fs::path corpus = fs::absolute(argv[1]).lexically_normal();
  const Scratch scratch;
  const auto pdflatex = deck::engine::find_program("pdflatex");
  check(pdflatex.has_value(), "pdflatex is installed");
  if (!pdflatex)
    return deck::test::finish();

  if (part == "bib")
  {
    test_bibliography(pdflatex->program, scratch.dir);
    return deck::test::finish();
  }
  if (part == "scripts")
  {
    test_scripts(scratch.dir);
    return deck::test::finish();
  }
  if (part == "tsinghua")
  {
    test_tsinghua(corpus.parent_path() / "decks", scratch.dir);
    return deck::test::finish();
  }
  if (part == "sysu")
  {
    test_sysu(corpus.parent_path() / "decks", scratch.dir);
    return deck::test::finish();
  }
  if (part == "sample")
  {
    test_sample(corpus, pdflatex->program, scratch.dir);
    test_hooks(corpus, pdflatex->program, scratch.dir);
    return deck::test::finish();
  }
  if (part == "variants")
  {
    for (const std::string_view engine : {"pdflatex", "xelatex", "lualatex"})
    {
      const auto found = deck::engine::find_program(engine);
      if (!found)
      {
        std::println(std::cerr, "{} not found: skipped", engine);
        continue;
      }
      test_variants(found->program, scratch.dir);
    }
    return deck::test::finish();
  }
  for (const std::string_view engine : {"pdflatex", "xelatex", "lualatex"})
  {
    const auto found = deck::engine::find_program(engine);
    if (!found)
    {
      std::println(std::cerr, "{} not found: skipped", engine);
      continue;
    }
    test_planted(corpus, found->program, scratch.dir);
    test_programs(found->program, scratch.dir);
  }
  return deck::test::finish();
}
