// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:tinytex
//
// "Download TeX for me". A TinyTeX release, pinned by name, size and
// SHA-256, is fetched into the user's data folder. Its hash and every entry
// of its listing are checked before it is unpacked into a new folder, which
// is then moved into place. Nothing else on the system is touched, and
// deleting one folder removes it.
//
// This is the `TinyTeX` bundle rather than the smaller `TinyTeX-1`, which
// lacks Beamer, so a deck builds at once.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.engine:tinytex;

import std;
import :files;
import :http;
import :fetch;
import :os;
import :process;
import :tools;

export namespace deck::engine
{

/// One release file of TinyTeX for one platform.
struct TexRelease
{
  std::string version;
  std::string url;
  std::uint64_t size{0};
  std::string sha256;
};

/// TinyTeX's download hosts: GitHub, which redirects once to its file host.
[[nodiscard]] std::vector<std::string> tinytex_hosts()
{ return {"github.com", "release-assets.githubusercontent.com"}; }

/// The release pinned for this platform, if one is offered. Sizes and
/// hashes are as GitHub publishes them for v2026.11.
[[nodiscard]] std::optional<TexRelease> pinned_tinytex()
{
  constexpr std::string_view base = "https://github.com/rstudio/tinytex-releases/releases/download/v2026.11/";
#if defined(__APPLE__)
  return TexRelease{"v2026.11", std::format("{}TinyTeX-darwin-v2026.11.tar.xz", base), 210514532,
                    "a54a3a16aca1717580b1cc0e4965791487c0650a450d1502dda457dd68e41962"};
#elif defined(__linux__) && defined(__x86_64__)
  return TexRelease{"v2026.11", std::format("{}TinyTeX-linux-x86_64-v2026.11.tar.xz", base), 151918900,
                    "50e68059058db770a28bcca44d5a323cb57fc10d470017c858404aafeaac9dd7"};
#elif defined(__linux__) && defined(__aarch64__)
  return TexRelease{"v2026.11", std::format("{}TinyTeX-linux-arm64-v2026.11.tar.xz", base), 158464028,
                    "a493b548ba82aafd715f297397de959bc8131c16a9be9e4b90fa6454e5d57fb1"};
#elif defined(_WIN32)
  // The .zip, because the .exe beside it is an installer.
  return TexRelease{"v2026.11", std::format("{}TinyTeX-v2026.11.zip", base), 247432160,
                    "a13d14ba987873d1bdf81773f5bdfcc34537882b825dd2134f61eb6ee21d5f69"};
#else
  (void)base;
  return std::nullopt;
#endif
}

/// The `TinyTeX/bin/<platform>` folder holding pdflatex, if there is one.
[[nodiscard]] std::optional<std::filesystem::path> tinytex_bin(const std::filesystem::path& top)
{
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(top / "TinyTeX" / "bin", ec))
    if (std::filesystem::exists(detail::program_file(e.path(), "pdflatex"), ec))
      return e.path();
  return std::nullopt;
}

/// The downloaded archive's extension, taken from `url` so tar can tell
/// what kind of archive it is.
[[nodiscard]] std::string archive_ending(std::string_view url)
{
  const std::string_view name = url.substr(url.rfind('/') + 1);
  for (const std::string_view ending : {std::string_view{".tar.xz"}, std::string_view{".zip"}})
    if (name.ends_with(ending))
      return std::string{ending};
  return ".tar.xz";
}

/// The tar that lists and unpacks the archive. On Windows it is the
/// system's bsdtar, which reads a .zip too, by full path, since a GNU tar on
/// the search path would read `C:\…` as a host name.
[[nodiscard]] std::filesystem::path archive_program()
{
#if defined(_WIN32)
  if (const auto root = os::env("SystemRoot"))
  {
    const std::filesystem::path own = std::filesystem::path{*root} / "System32" / "tar.exe";
    std::error_code ec;
    if (std::filesystem::exists(own, ec))
      return own;
  }
#endif
  if (const auto tar = find_program("tar"))
    return tar->program;
  return "tar";
}

/// What the install is doing, for the window.
enum class InstallStep : std::uint8_t
{
  downloading,
  checking,
  unpacking
};
using InstallProgress = std::function<void(InstallStep, std::uint64_t, std::optional<std::uint64_t>)>;

} // namespace deck::engine

namespace deck::engine::detail
{

/// Download `release` to `archive` and check its pinned size and hash
/// before anything else. Returns the error, if any.
[[nodiscard]] std::optional<std::string> download_release(const TexRelease& release,
                                                          const std::filesystem::path& archive,
                                                          const std::optional<FetchRules>& fetch_rules,
                                                          const InstallProgress& progress, const std::stop_token& stop)
{
  FetchRules rules = fetch_rules.value_or(FetchRules{});
  if (!fetch_rules)
  {
    rules.hosts = tinytex_hosts();
    rules.limit = std::chrono::hours{2};
  }
  rules.max_bytes = release.size + 1;
  const auto got = fetch(
    release.url, archive, rules,
    [&](std::uint64_t n, std::optional<std::uint64_t> total) {
      if (progress)
        progress(InstallStep::downloading, n, total);
    },
    stop);
  if (!got)
    return got.error();
  if (progress)
    progress(InstallStep::checking, got->size, release.size);
  if (got->size != release.size || got->sha256 != release.sha256)
    return std::format(QT_TRANSLATE_NOOP("Messages",
                                         "the file downloaded is not the one expected (SHA-256 {}, {} bytes); "
                                         "it was deleted"),
                       got->sha256, got->size);
  return std::nullopt;
}

/// Unpack `archive` into `partial` after checking every entry. Returns the
/// error, if any.
[[nodiscard]] std::optional<std::string> unpack_checked(const std::filesystem::path& archive,
                                                        const std::filesystem::path& partial,
                                                        const InstallProgress& progress, const std::stop_token& stop)
{
  Command list;
  list.program = archive_program();
  list.args = {"-tvf", archive.string()};
  list.limit = std::chrono::minutes{5};
  const Outcome listed = run(list, stop);
  if (!listed.succeeded())
    return std::format(QT_TRANSLATE_NOOP("Messages", "the archive could not be read: {}"),
                       listed.error.empty() ? listed.output.substr(0, 300) : listed.error);
  const std::vector<Entry> entries = listed_entries(listed.output);
  if (entries.empty())
    return QT_TRANSLATE_NOOP("Messages", "the archive is empty");
  if (const auto bad = unsafe_entry(entries, "TinyTeX"))
    return std::format(QT_TRANSLATE_NOOP("Messages", "the archive was not unpacked: {}"), *bad);
  if (progress)
    progress(InstallStep::unpacking, 0, std::nullopt);
  std::error_code ec;
  std::filesystem::create_directories(partial, ec);
  if (ec)
    return std::format("{}: {}", partial.string(), ec.message());
  Command unpack = list;
  unpack.args = {"-xf", archive.string(), "-C", partial.string()};
  unpack.limit = std::chrono::minutes{20};
  const Outcome unpacked = run(unpack, stop);
  if (stop.stop_requested())
    return QT_TRANSLATE_NOOP("Messages", "stopped");
  if (!unpacked.succeeded())
    return std::format(QT_TRANSLATE_NOOP("Messages", "unpacking failed: {}"),
                       unpacked.error.empty() ? unpacked.output.substr(0, 300) : unpacked.error);
  if (!tinytex_bin(partial))
    return QT_TRANSLATE_NOOP("Messages", "the archive holds no TeX programs");
  return std::nullopt;
}

/// `bin` without a trailing separator.
[[nodiscard]] std::filesystem::path programs_folder(const std::filesystem::path& bin)
{ return bin.has_filename() ? bin : bin.parent_path(); }

} // namespace deck::engine::detail

export namespace deck::engine
{

/// Install `release`, by default the pinned one, as `into/TinyTeX-<version>`
/// and return its programs folder. An existing install is reused, and a
/// failure or stop leaves nothing behind but `into`. Tests pass their own
/// `fetch_rules` to serve the file themselves.
[[nodiscard]] std::expected<std::filesystem::path, std::string>
install_tinytex(const std::filesystem::path& into, const InstallProgress& progress = {}, std::stop_token stop = {},
                std::optional<TexRelease> release = std::nullopt, std::optional<FetchRules> fetch_rules = std::nullopt)
{
  namespace fs = std::filesystem;
  if (!release)
    release = pinned_tinytex();
  if (!release)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "there is no TinyTeX for this platform to download"));
  const fs::path done = into / std::format("TinyTeX-{}", release->version);
  if (const auto bin = tinytex_bin(done))
    return *bin;

  std::error_code ec;
  fs::create_directories(into, ec);
  if (ec)
    return std::unexpected(std::format("{}: {}", into.string(), ec.message()));
  const fs::path archive = into / std::format(".download-{}{}", release->version, archive_ending(release->url));
  const fs::path partial = into / std::format(".unpacking-{}", release->version);
  auto clean = [&] {
    std::error_code ignored;
    fs::remove(archive, ignored);
    fs::remove_all(partial, ignored);
  };
  auto fail = [&](std::string why) -> std::expected<fs::path, std::string> {
    clean();
    return std::unexpected(std::move(why));
  };
  clean();

  if (auto bad = detail::download_release(*release, archive, fetch_rules, progress, stop))
    return fail(std::move(*bad));
  if (auto bad = detail::unpack_checked(archive, partial, progress, stop))
    return fail(std::move(*bad));

  // Into place in one step.
  fs::remove_all(done, ec);
  fs::rename(partial, done, ec);
  if (ec)
    return fail(std::format("{}: {}", done.string(), ec.message()));
  fs::remove(archive, ec);
  const auto bin = tinytex_bin(done);
  if (!bin)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "the installed TeX has no programs"));
  return *bin;
}

/// The file named in LaTeX's "File `x.sty' not found" message, if
/// `message` is one.
[[nodiscard]] std::optional<std::string> missing_file(std::string_view message)
{
  constexpr std::string_view open = "File `";
  const std::size_t at = message.find(open);
  if (at == std::string_view::npos)
    return std::nullopt;
  const std::size_t from = at + open.size();
  const std::size_t to = message.find("' not found", from);
  if (to == std::string_view::npos || to == from)
    return std::nullopt;
  const std::string_view name = message.substr(from, to - from);
  // A file name, not a path or anything a shell would read.
  for (const char c : name)
    if (!(std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '-' || c == '_' || c == '+'))
      return std::nullopt;
  return std::string{name};
}

/// Whether `message` says a Cyrillic font has no metrics, as in "Font
/// T2A/cmss/m/n/10.95=lass1095 at 10.95pt not loadable: Metric (TFM) file
/// not found". No package holds such a file; Metafont makes it from `lh`.
[[nodiscard]] bool lacks_cyrillic_font(std::string_view message)
{
  if (!message.contains("not loadable: Metric (TFM) file"))
    return false;
  for (const std::string_view encoding : {"Font T2A/", "Font T2B/", "Font T2C/", "Font X2/"})
    if (message.contains(encoding))
      return true;
  return false;
}

/// The first package, such as "doublestroke:", named in the output of
/// `tlmgr search --global --file /<file>`.
[[nodiscard]] std::optional<std::string> package_from_search(std::string_view output)
{
  for (const auto part : std::views::split(output, '\n'))
  {
    std::string_view line{part.begin(), part.end()};
    if (!line.empty() && line.back() == '\r')
      line.remove_suffix(1);
    if (line.empty() || line.starts_with(' ') || line.starts_with('\t') || line.starts_with("tlmgr"))
      continue;
    if (!line.ends_with(':'))
      continue;
    line.remove_suffix(1);
    if (line.empty() || line.contains(' '))
      continue;
    return std::string{line};
  }
  return std::nullopt;
}

/// Whether the TeX whose programs are in `bin` is one this app installed
/// under `tex_root`, rather than the user's own.
[[nodiscard]] bool installed_by_us(const std::filesystem::path& bin, const std::filesystem::path& tex_root)
{
  std::error_code ec;
  const auto b = std::filesystem::weakly_canonical(bin, ec);
  const auto r = std::filesystem::weakly_canonical(tex_root, ec);
  if (ec || r.empty())
    return false;
  const auto [rest, at] = std::ranges::mismatch(r, b);
  return rest == r.end() && at != b.end();
}

/// Whose TeX a package goes into. The app's own TeX is kept as its package
/// manager needs; the user's gets only the packages asked for.
enum class TexOwner
{
  app,
  user
};

/// Whether the TeX in `bin` can take packages: a TeX Live with its package
/// manager, unlike a Linux distribution's TeX or MiKTeX, in folders this
/// user can write to. The user is always asked first.
[[nodiscard]] bool takes_packages(const std::filesystem::path& bin)
{
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::path programs = detail::programs_folder(bin);
  // Follows links such as macOS's /Library/TeX/texbin.
  programs = fs::weakly_canonical(programs, ec);
  if (ec)
    return false;
  const fs::path root = programs.parent_path().parent_path();
#if defined(_WIN32)
  if (!fs::is_regular_file(root / "tlpkg" / "tlperl" / "bin" / "perl.exe", ec) ||
      !fs::is_regular_file(root / "texmf-dist" / "scripts" / "texlive" / "tlmgr.pl", ec))
    return false;
#else
  if (!fs::is_regular_file(programs / "tlmgr", ec))
    return false;
#endif
  // The package database, which every install rewrites.
  const fs::path database = root / "tlpkg" / "texlive.tlpdb";
  if (!fs::is_regular_file(database, ec))
    return false;
  const fs::path probe = root / "tlpkg" / ".beamer-builder-can-write";
  {
    std::ofstream made{probe};
    if (!made)
      return false;
  }
  fs::remove(probe, ec);
  return true;
}

/// Run the tlmgr of the TeX in `bin` with `args`.
[[nodiscard]] Outcome run_tlmgr(const std::filesystem::path& bin, std::vector<std::string> args,
                                std::stop_token stop = {})
{
  Command c;
#if defined(_WIN32)
  // tlmgr is a batch file here, which :process will not run, so do what
  // TinyTeX's tlmgr.bat does: run tlmgr.pl with TeX Live's own Perl, its
  // library set and Perl's and TeX's folders first on the PATH.
  std::filesystem::path programs = detail::programs_folder(bin);
  const std::filesystem::path root = programs.parent_path().parent_path();
  const std::filesystem::path perl = root / "tlpkg" / "tlperl";
  const std::filesystem::path windows = os::env("SystemRoot").value_or("C:\\Windows");
  c.program = perl / "bin" / "perl.exe";
  c.args = {(root / "texmf-dist" / "scripts" / "texlive" / "tlmgr.pl").string()};
  c.args.insert(c.args.end(), args.begin(), args.end());
  c.env = {{"PERL5LIB", (perl / "lib").string()},
           {"PATH", std::format("{};{};{};{}", (perl / "bin").string(), programs.string(),
                                (windows / "System32").string(), windows.string())}};
#else
  c.program = bin / "tlmgr";
  c.args = std::move(args);
  c.env = {{"PATH", std::format("{}:/usr/bin:/bin", bin.string())}};
#endif
  c.limit = std::chrono::minutes{10};
  return run(c, stop);
}

/// Let the app's TinyTeX update its package manager before installing, as
/// it needs to, except on Windows. Returns the error, if any.
[[nodiscard]] std::optional<std::string> ready_tlmgr(const std::filesystem::path& bin, TexOwner owner,
                                                     std::stop_token stop = {})
{
  // The user's own is left alone. If its tlmgr is too old for the
  // repository, the install says so.
  if (owner == TexOwner::user)
    return std::nullopt;
#if defined(_WIN32)
  (void)bin;
  (void)stop;
#else
  const Outcome self = run_tlmgr(bin, {"update", "--self"}, stop);
  if (!self.succeeded())
    return std::format(QT_TRANSLATE_NOOP("Messages", "TeX's package manager could not update itself: {}"),
                       self.error.empty() ? self.output.substr(0, 400) : self.error);
#endif
  return std::nullopt;
}

/// The `tlmgr install` arguments that precede the package names.
[[nodiscard]] std::vector<std::string> install_words()
{
#if defined(_WIN32)
  // On Windows, `update --self` leaves a batch file for tlmgr.bat to run
  // afterwards, which we never run. So tlmgr stays as installed and needs
  // --force once the repository has a newer one.
  return {"install", "--force"};
#else
  return {"install"};
#endif
}

/// Install the package that holds `file` into the TeX in `bin`, and return
/// the package's name.
[[nodiscard]] std::expected<std::string, std::string> install_package_for(const std::filesystem::path& bin,
                                                                          std::string_view file,
                                                                          std::stop_token stop = {},
                                                                          TexOwner owner = TexOwner::app)
{
  if (auto why = ready_tlmgr(bin, owner, stop))
    return std::unexpected(std::move(*why));
  const Outcome found = run_tlmgr(bin, {"search", "--global", "--file", std::format("/{}", file)}, stop);
  const auto package = package_from_search(found.output);
  if (!found.succeeded() || !package)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "no TeX package holds {}"), file));
  std::vector<std::string> args = install_words();
  args.push_back(*package);
  const Outcome installed = run_tlmgr(bin, std::move(args), stop);
  if (!installed.succeeded())
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "{} could not be installed: {}"), *package,
                                       installed.error.empty() ? installed.output.substr(0, 400) : installed.error));
  return *package;
}

/// What TinyTeX lacks of upLaTeX, the Japanese engine, and the fonts
/// dvipdfmx embeds. With these a Japanese Beamer deck builds; without
/// adobemapping, dvipdfmx lacks the UniJIS2004-UTF16-H character map.
[[nodiscard]] std::vector<std::string> uplatex_packages()
{ return {"uplatex", "uptex", "uptex-fonts", "ptex-fontmaps", "haranoaji", "adobemapping"}; }

/// What TinyTeX lacks for Cyrillic in pdfLaTeX. `lh` has the fonts'
/// Metafont sources, `metafont` builds their metrics on first use, and
/// `cm-super` has outlines, without which the PDF's text is bitmaps.
[[nodiscard]] std::vector<std::string> cyrillic_packages() { return {"lh", "metafont", "cm-super"}; }

/// Whether the TeX in `bin` records each of `packages` as installed. A TeX
/// that keeps no such records has none of them.
[[nodiscard]] bool has_packages(const std::filesystem::path& bin, const std::vector<std::string>& packages)
{
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::path programs = detail::programs_folder(bin);
  programs = fs::weakly_canonical(programs, ec);
  if (ec)
    return false;
  const fs::path records = programs.parent_path().parent_path() / "tlpkg" / "tlpobj";
  return std::ranges::all_of(packages, [&](const std::string& name) {
    std::error_code missing;
    return fs::is_regular_file(records / std::format("{}.tlpobj", name), missing);
  });
}

/// Install `packages` into the TeX in `bin` with one tlmgr call.
[[nodiscard]] std::expected<void, std::string> install_packages(const std::filesystem::path& bin,
                                                                const std::vector<std::string>& packages,
                                                                std::stop_token stop = {},
                                                                TexOwner owner = TexOwner::app)
{
  if (auto why = ready_tlmgr(bin, owner, stop))
    return std::unexpected(std::move(*why));
  std::vector<std::string> args = install_words();
  args.insert(args.end(), packages.begin(), packages.end());
  Outcome installed = run_tlmgr(bin, std::move(args), stop);
  if (!installed.succeeded())
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "the packages could not be installed: {}"),
                                       installed.error.empty() ? installed.output.substr(0, 400) : installed.error));
  return {};
}

} // namespace deck::engine
