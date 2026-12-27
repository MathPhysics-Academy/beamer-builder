// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The one download (deck.engine:http and :fetch).
//
// With no arguments, the rules alone: URLs, response heads, chunked bodies,
// redirects, archive listings and PEM. With `local <openssl>`, certificates
// checked against a server and an authority of the test's own. With
// `network`, a real file fetched through GitHub's redirect; it is skipped
// with exit 77 unless DECK_NETWORK_TESTS=1.

// The test's own proxy (`TestProxy`), on POSIX sockets.
#if !defined(_WIN32)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

import std;
import deck.core;
import deck.engine;
import deck.test;

namespace fs = std::filesystem;
using deck::test::check;

namespace
{

void test_rules()
{
  using deck::engine::parse_url;
  const auto u = parse_url("https://GitHub.com/rstudio/x?a=1#frag");
  check(u && u->host == "github.com" && u->port == 443 && u->target == "/rstudio/x?a=1",
        "a URL: host in lower case, the fragment left off");
  check(parse_url("https://h.example:8443") && parse_url("https://h.example:8443")->port == 8443 &&
          parse_url("https://h.example:8443")->target == "/",
        "a port, and no path");
  check(!parse_url("http://github.com/"), "plain HTTP is refused");
  check(!parse_url("ftp://x/") && !parse_url("github.com/x"), "other schemes, and none");
  check(!parse_url("https://user@github.com/"), "a user name is refused");
  check(!parse_url("https://gith ub.com/") && !parse_url("https://a:99999x/b"), "a bad host refused");
  check(!parse_url("https://h:0/") && !parse_url("https://h:70000/"), "a bad port refused");
  // From a redirect's Location, a target that would break our request line.
  check(!parse_url("https://github.com/a\r\nX-Injected: 1") && !parse_url("https://github.com/a b") &&
          !parse_url(std::string_view{"https://github.com/a\0b", 21}) && !parse_url("https://github.com/a\x7f"),
        "a target with a space or a control character refused");
  check(parse_url("https://github.com/a%20b%0D%0A") &&
          parse_url("https://github.com/a%20b%0D%0A")->target == "/a%20b%0D%0A",
        "percent-encoded, they pass as written");

  const std::string head_bytes = "HTTP/1.1 302 Found\r\nLocation: https://release-assets.githubusercontent.com/x\r\n"
                                 "content-length:  0 \r\n\r\nbody";
  const auto end = deck::engine::head_end(head_bytes);
  check(end && head_bytes.substr(*end) == "body", "where the head ends");
  const auto h = deck::engine::parse_head(head_bytes.substr(0, *end));
  check(h && h->status == 302 && h->field("location") && deck::engine::content_length(*h) == 0,
        "a head: status, fields by any case, a length with spaces");
  check(!deck::engine::parse_head("SSH-2.0\r\n\r\n"), "not HTTP");

  const std::vector<std::string> allowed{"github.com", "release-assets.githubusercontent.com"};
  const auto from = *parse_url("https://github.com/a");
  const auto r = deck::engine::redirect(*h, from, allowed);
  check(r && *r && (*r)->host == "release-assets.githubusercontent.com", "a redirect to an allowed host");
  auto other = *h;
  other.fields[0].second = "https://evil.example/x";
  check(!deck::engine::redirect(other, from, allowed), "a redirect to another host is refused");
  other.fields[0].second = "http://github.com/x";
  check(!deck::engine::redirect(other, from, allowed), "a redirect to plain HTTP is refused");
  other.fields[0].second = "/relative";
  const auto rel = deck::engine::redirect(other, from, allowed);
  check(rel && *rel && (*rel)->host == "github.com" && (*rel)->target == "/relative",
        "a relative redirect stays on the host");
  other.status = 200;
  check(deck::engine::redirect(other, from, allowed) && !*deck::engine::redirect(other, from, allowed),
        "200 is no redirect");

  // A chunked body, fed in awkward pieces.
  const std::string chunked = "4\r\nWiki\r\n5;ext=1\r\npedia\r\nE\r\n in\r\n\r\nchunks.\r\n0\r\n\r\n";
  for (const std::size_t step : {std::size_t{1}, std::size_t{3}, std::size_t{7}, chunked.size()})
  {
    deck::engine::Unchunk u2;
    std::string body;
    bool ok = true;
    for (std::size_t at = 0; at < chunked.size(); at += step)
    {
      auto got = u2.feed(std::string_view{chunked}.substr(at, step));
      if (!got)
        ok = false;
      else
        body += *got;
    }
    check(ok && u2.done() && body == "Wikipedia in\r\n\r\nchunks.",
          std::format("a chunked body in pieces of {}: '{}'", step, body));
  }
  deck::engine::Unchunk bad;
  check(!bad.feed("zz\r\n"), "a bad chunk size");

  // An archive's listing: bsdtar's and GNU tar's lines.
  const std::string bsd =
    "drwxr-xr-x  0 runner staff       0 Oct 20 20:24 TinyTeX/\n"
    "-rw-r--r--  0 runner staff     637 Oct 20 20:24 TinyTeX/texmf.cnf\n"
    "-rw-r--r--  0 runner staff     637 Oct 20  2024 TinyTeX/a file with spaces\n"
    "lrwxr-xr-x  0 runner staff       0 Feb 12  2025 TinyTeX/bin/universal-darwin/ebb -> extractbb\n"
    "lrwxr-xr-x  0 runner staff       0 Feb 29  2024 TinyTeX/bin/universal-darwin/mktexlsr -> "
    "../../texmf-dist/scripts/texlive/mktexlsr\n";
  const auto entries = deck::engine::listed_entries(bsd);
  check(entries.size() == 5 && entries[0].path == "TinyTeX/" && entries[2].path == "TinyTeX/a file with spaces" &&
          entries[3].symlink && entries[3].path == "TinyTeX/bin/universal-darwin/ebb" && entries[3].link == "extractbb",
        "bsdtar's listing read");
  check(!deck::engine::unsafe_entry(entries, "TinyTeX"), "TinyTeX's entries are safe");
  const auto gnu = deck::engine::listed_entries("-rw-r--r-- runner/staff 637 2026-10-20 20:24 TinyTeX/texmf.cnf\n"
                                                "lrwxrwxrwx runner/staff 0 2026-10-20 20:24 TinyTeX/bin/x -> y\n");
  check(gnu.size() == 2 && gnu[0].path == "TinyTeX/texmf.cnf" && gnu[1].link == "y", "GNU tar's listing read");
  auto unsafe = [](std::string path, std::string link = {}, bool sym = false) {
    return deck::engine::unsafe_entry(std::vector{deck::engine::Entry{std::move(path), std::move(link), sym}},
                                      "TinyTeX")
      .has_value();
  };
  check(unsafe("/etc/passwd") && unsafe("TinyTeX/../../x") && unsafe("../x") && unsafe("Other/x") && unsafe("C:/x") &&
          unsafe("TinyTeX\\..\\x"),
        "absolute, upward, elsewhere, drive and backslash paths refused");
  check(unsafe("TinyTeX/bin/l", "/usr/bin/x", true) && unsafe("TinyTeX/l", "../../x", true) &&
          !unsafe("TinyTeX/bin/a/l", "../../b", true),
        "links pointing out refused, in kept");
  // Through a link, a path read as inside lands outside: refused, as are . and .. in a path.
  using deck::engine::Entry;
  auto unsafe_all = [](const std::vector<Entry>& e) { return deck::engine::unsafe_entry(e, "TinyTeX").has_value(); };
  const std::vector<std::vector<Entry>> refused{
    {{"TinyTeX/l", ".", true}, {"TinyTeX/l/../../evil", "", false}},
    {{"TinyTeX/a", "..", true}, {"TinyTeX/a/x", "", false}},
    {{"TinyTeX/x", ".", true}, {"TinyTeX/y", "x/../..", true}},
    {{"TinyTeX/bin/../x", "", false}},
    {{"TinyTeX/./x", "", false}},
  };
  check(std::ranges::all_of(refused, unsafe_all), "paths and targets through a link, and . and .. in paths, refused");
  // All 14 links in TinyTeX-0 for macOS are kept. A link to another link,
  // such as texhash to mktexlsr, passes; a path through one would not.
  std::vector<Entry> tinytex;
  for (const auto& [name, target] : std::initializer_list<std::pair<const char*, const char*>>{
         {"mktexlsr", "../../texmf-dist/scripts/texlive/mktexlsr"},
         {"fmtutil-user", "../../texmf-dist/scripts/texlive/fmtutil-user.sh"},
         {"fmtutil-sys", "../../texmf-dist/scripts/texlive/fmtutil-sys.sh"},
         {"texhash", "mktexlsr"},
         {"fmtutil", "../../texmf-dist/scripts/texlive/fmtutil.pl"},
         {"mktexpk", "../../texmf-dist/scripts/texlive/mktexpk"},
         {"tlmgr", "../../texmf-dist/scripts/texlive/tlmgr.pl"},
         {"mktexmf", "../../texmf-dist/scripts/texlive/mktexmf"},
         {"mktexfmt", "fmtutil"},
         {"rungs", "../../texmf-dist/scripts/texlive/rungs.lua"},
         {"updmap-user", "../../texmf-dist/scripts/texlive/updmap-user.sh"},
         {"updmap", "../../texmf-dist/scripts/texlive/updmap.pl"},
         {"updmap-sys", "../../texmf-dist/scripts/texlive/updmap-sys.sh"},
         {"mktextfm", "../../texmf-dist/scripts/texlive/mktextfm"}})
    tinytex.push_back({std::format("TinyTeX/bin/universal-darwin/{}", name), target, true});
  tinytex.push_back({"TinyTeX/texmf-dist/scripts/texlive/tlmgr.pl", "", false});
  check(!unsafe_all(tinytex), "TinyTeX-0's links are kept");

  // Missing packages: the file from LaTeX's message, the package from
  // tlmgr's search, and which TeX is ours to change.
  check(deck::engine::missing_file("LaTeX Error: File `dsfont.sty' not found.") == "dsfont.sty",
        "the missing file from its message");
  check(!deck::engine::missing_file("File `a b;rm -rf.sty' not found") &&
          !deck::engine::missing_file("Undefined control sequence"),
        "anything else is not a missing file");
  // Cyrillic metrics, which no package holds by name.
  check(deck::engine::lacks_cyrillic_font(
          "Font T2A/cmss/m/n/10.95=lass1095 at 10.95pt not loadable: Metric (TFM) file not found."),
        "a Cyrillic font without metrics");
  check(!deck::engine::lacks_cyrillic_font("Font T1/calligra/m/n/24.88=callig15 at 35.82726pt not loadable: Metric "
                                           "(TFM) file or installed font not found.") &&
          !deck::engine::lacks_cyrillic_font("LaTeX Error: File `t2aenc.def' not found."),
        "another font's metrics, or a missing file, is not that");
  {
    const std::filesystem::path tex =
      std::filesystem::temp_directory_path() /
      std::format("deck-records-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    std::filesystem::create_directories(tex / "bin" / "x");
    std::filesystem::create_directories(tex / "tlpkg" / "tlpobj");
    check(!deck::engine::has_packages(tex / "bin" / "x", {"lh"}), "a package with no record is not there");
    check(deck::engine::write_file(tex / "tlpkg" / "tlpobj" / "lh.tlpobj", "name lh\n").has_value(), "a record");
    check(deck::engine::has_packages(tex / "bin" / "x", {"lh"}) &&
            !deck::engine::has_packages(tex / "bin" / "x", {"lh", "metafont"}),
          "each package asked about has to be recorded");
    std::error_code ec;
    std::filesystem::remove_all(tex, ec);
  }
  check(deck::engine::package_from_search(
          "tlmgr: package repository https://tlnet.yihui.org (not verified: gpg unavailable)\n"
          "doublestroke:\n\ttexmf-dist/tex/latex/doublestroke/dsfont.sty\n") == "doublestroke",
        "the package from tlmgr's search");
  check(!deck::engine::package_from_search("tlmgr: package repository x\n"), "none found");
  // A folder that is no TeX Live with its package manager: never offered
  // a package.
  check(!deck::engine::takes_packages(std::filesystem::temp_directory_path()) &&
          !deck::engine::takes_packages("/no/such/tex/bin/x"),
        "a folder without TeX's package manager takes no packages");
  check(deck::engine::installed_by_us("/d/tex/TinyTeX-v1/TinyTeX/bin/x", "/d/tex") &&
          !deck::engine::installed_by_us("/Library/TeX/texbin", "/d/tex") &&
          !deck::engine::installed_by_us("/d/texmore/bin", "/d/tex") &&
          !deck::engine::installed_by_us("/d/tex", "/d/tex"),
        "only a TeX under our folder is ours");

  // DER to PEM: lines of 64, padding.
  const std::string pem = deck::engine::pem_certificate(std::vector<unsigned char>(100, 'A'));
  check(pem.starts_with("-----BEGIN CERTIFICATE-----\nQUFB") && pem.ends_with("QQ==\n-----END CERTIFICATE-----\n"),
        std::format("PEM: {}", pem));
  check(deck::engine::sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "SHA-256 of abc");

  // Proxy settings and replies. The environment's proxy wins over the
  // system's.
  using deck::engine::parse_proxy;
  check(parse_proxy("http://Proxy.Example:3128/") &&
          parse_proxy("http://Proxy.Example:3128/")->host == "proxy.example" &&
          parse_proxy("http://Proxy.Example:3128/")->port == 3128,
        "a proxy URL: its host in lower case, its port");
  check(parse_proxy("proxy.example") && parse_proxy("proxy.example")->port == 1080 && parse_proxy(" 10.0.0.1:8080 ") &&
          parse_proxy(" 10.0.0.1:8080 ")->port == 8080,
        "a bare host takes curl's port, 1080; host:port and an address");
  check(!parse_proxy("https://proxy.example:443") && !parse_proxy("socks5://proxy.example:1080"),
        "a proxy reached over TLS or SOCKS: not supported");
  check(!parse_proxy("http://user:secret@proxy.example:3128") &&
          parse_proxy("http://user:secret@proxy.example:3128").error().contains("password"),
        "a proxy with a password: not supported, and said so");
  check(!parse_proxy("http://:3128") && !parse_proxy("proxy.example:0") && !parse_proxy("proxy.example:99999") &&
          !parse_proxy("pro xy:80"),
        "no host, a bad port or a bad name refused");
  using deck::engine::bypassed;
  check(bypassed("github.com", "localhost, github.com") &&
          bypassed("release-assets.githubusercontent.com", ".githubusercontent.com") &&
          bypassed("objects.githubusercontent.com", "*.githubusercontent.com") && bypassed("anything", "*"),
        "an exception: a name, a domain with or without its dot or star, and *");
  check(!bypassed("github.com", "hub.com") && !bypassed("notgithub.com", "github.com") && !bypassed("github.com", ""),
        "a name is matched whole, not as the end of another");
  check(bypassed("github.com", "*.local;169.254/16;github.com") && bypassed("GitHub.com", "x.org github.com"),
        "semicolons and spaces between names, as the systems write them; any case");
  const auto github = *deck::engine::parse_url("https://github.com/x");
  auto env_of = [](std::map<std::string, std::string> vars) {
    return [vars = std::move(vars)](std::string_view name) -> std::optional<std::string> {
      if (const auto it = vars.find(std::string{name}); it != vars.end())
        return it->second;
      return std::nullopt;
    };
  };
  using deck::engine::choose_proxy;
  using deck::engine::SystemProxy;
  const SystemProxy system{"sys.example:8080", "*.local"};
  check(choose_proxy(github, env_of({}), std::nullopt) && !*choose_proxy(github, env_of({}), std::nullopt),
        "none named: no proxy");
  check(choose_proxy(github, env_of({{"HTTPS_PROXY", "http://env.example:3128"}}), system).value()->host ==
          "env.example",
        "the environment's before the system's");
  check(choose_proxy(github, env_of({{"https_proxy", "a.example:1"}, {"HTTPS_PROXY", "b.example:2"}}), std::nullopt)
              .value()
              ->host == "a.example" &&
          choose_proxy(github, env_of({{"ALL_PROXY", "c.example:3"}}), std::nullopt).value()->host == "c.example",
        "https_proxy first, then HTTPS_PROXY, then ALL_PROXY");
  check(!*choose_proxy(github, env_of({{"HTTPS_PROXY", "env.example:3128"}, {"NO_PROXY", "github.com"}}), system) &&
          !*choose_proxy(github, env_of({{"HTTPS_PROXY", ""}}), system),
        "NO_PROXY passes a host by; a variable set empty names none, the system's not asked");
  check(choose_proxy(github, env_of({}), system).value()->host == "sys.example" &&
          !*choose_proxy(github, env_of({}), SystemProxy{"sys.example:8080", "github.com"}) &&
          !*choose_proxy(*deck::engine::parse_url("https://intranet/x"), env_of({}), SystemProxy{"sys:1", "<local>"}),
        "the system's, its exceptions, and Windows' <local>");
  check(!choose_proxy(github, env_of({{"HTTPS_PROXY", "https://env.example"}}), system),
        "a variable naming a proxy we cannot use: said, not passed by");
  check(deck::engine::connect_request(github) ==
          "CONNECT github.com:443 HTTP/1.1\r\nHost: github.com:443\r\nUser-Agent: beamer-builder\r\n\r\n",
        "the tunnel asked for");
  auto answered = [](std::string_view head) { return deck::engine::tunnel_opened(*deck::engine::parse_head(head)); };
  check(answered("HTTP/1.1 200 Connection established\r\n\r\n").has_value() &&
          answered("HTTP/1.0 200 OK\r\n\r\n").has_value(),
        "200: the tunnel is open");
  check(!answered("HTTP/1.1 407 Proxy Authentication Required\r\n\r\n") &&
          answered("HTTP/1.1 407 Proxy Authentication Required\r\n\r\n").error().contains("password") &&
          !answered("HTTP/1.1 403 Forbidden\r\n\r\n"),
        "407 says a password is asked for; another refusal is said");
}

int test_network()
{
  if (!deck::environment("DECK_NETWORK_TESTS"))
  {
    std::println("network tests skipped: set DECK_NETWORK_TESTS=1");
    return 77;
  }
  const fs::path dir = fs::temp_directory_path() /
                       std::format("deck-fetch-{}", std::chrono::steady_clock::now().time_since_epoch().count());
  fs::create_directories(dir);
  deck::engine::FetchRules rules;
  rules.hosts = {"github.com", "release-assets.githubusercontent.com"};
  rules.max_bytes = 8u << 20;
  rules.limit = std::chrono::seconds{120};
  // The smallest TinyTeX file, through GitHub's redirect, against the
  // SHA-256 GitHub publishes for it.
  std::uint64_t seen = 0;
  const auto got = deck::engine::fetch(
    "https://github.com/rstudio/tinytex-releases/releases/download/v2026.11/TinyTeX-0-darwin-v2026.11.tar.xz",
    dir / "t0.tar.xz", rules, [&](std::uint64_t n, std::optional<std::uint64_t>) { seen = n; });
  check(got.has_value(), std::format("fetched through the redirect: {}", got ? "" : got.error()));
  if (got)
  {
    check(got->size == 1632112 && seen == got->size && fs::file_size(dir / "t0.tar.xz") == got->size,
          std::format("all of it: {} bytes", got->size));
    check(got->sha256 == "5405651b1399cc827ba51de9e930a0498aa92f42e72e0ca694cf15eb00acd421",
          std::format("its SHA-256 is the one GitHub publishes: {}", got->sha256));
    check(got->url.starts_with("https://release-assets.githubusercontent.com/"),
          std::format("from where it was redirected: {}", got->url));
  }
  // Too small a limit: stopped, and nothing left.
  rules.max_bytes = 1000;
  const auto big = deck::engine::fetch(
    "https://github.com/rstudio/tinytex-releases/releases/download/v2026.11/TinyTeX-0-darwin-v2026.11.tar.xz",
    dir / "big", rules);
  check(!big && big.error().contains("bytes") && !fs::exists(dir / "big"),
        std::format("larger than allowed: refused, nothing left: {}", big ? "" : big.error()));
  // A redirect to a host not allowed.
  rules.max_bytes = 8u << 20;
  rules.hosts = {"github.com"};
  const auto away = deck::engine::fetch(
    "https://github.com/rstudio/tinytex-releases/releases/download/v2026.11/TinyTeX-0-darwin-v2026.11.tar.xz",
    dir / "away", rules);
  check(!away && away.error().contains("not a host we download from"),
        std::format("a redirect elsewhere refused: {}", away ? "" : away.error()));
  // Bad certificates are tested by `local`, since badssl.com's hosts don't
  // speak TLS 1.3 and would be refused for that alone.
  std::error_code ec;
  fs::remove_all(dir, ec);
  return deck::test::finish();
}

/// `openssl s_server` with `args`, run in `in`; the function returned stops
/// it. On Windows it is a child of a thread of the test's, ended through
/// the stop token; elsewhere the shell starts it and `kill` ends it.
std::function<void()> serve(const std::string& openssl, const fs::path& in, std::vector<std::string> args,
                            const fs::path& pid)
{
#if defined(_WIN32)
  (void)pid;
  deck::engine::Command c;
  c.program = openssl;
  c.args = {"s_server"};
  c.args.insert(c.args.end(), args.begin(), args.end());
  c.cwd = in;
  c.limit = std::chrono::minutes{2};
  auto server = std::make_shared<std::jthread>([c](std::stop_token stop) { (void)deck::engine::run(c, stop); });
  return [server] {
    server->request_stop();
    server->join();
  };
#else
  std::string line;
  for (const std::string& a : args)
    line += std::format(" '{}'", a);
  const std::string cmd = std::format("cd '{}' && exec '{}' s_server{} >/dev/null 2>&1 & echo $! > '{}'", in.string(),
                                      openssl, line, pid.string());
  check(std::system(cmd.c_str()) == 0, "a server started");
  return [pid] {
    const std::string stop = std::format("kill $(cat '{}') 2>/dev/null", pid.string());
    [[maybe_unused]] const int stopped = std::system(stop.c_str());
  };
#endif
}

#if defined(_WIN32)
/// A .zip of `files` (name, bytes), each stored as it is.
///
/// Written here, not by tar, so that every byte is known: `openssl
/// s_server -WWW` on Windows reads the file it serves as text, which
/// ends at a byte 26 and makes one of a CR LF pair. `served_whole`
/// says whether the bytes pass through that unchanged.
[[nodiscard]] std::string zip_of(std::span<const std::pair<std::string, std::string>> files)
{
  auto crc_of = [](std::string_view bytes) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const char c : bytes)
    {
      crc ^= static_cast<unsigned char>(c);
      for (int k = 0; k < 8; ++k)
        crc = (crc >> 1) ^ ((crc & 1u) != 0 ? 0xEDB88320u : 0u);
    }
    return ~crc;
  };
  auto put = [](std::string& to, std::uint32_t value, int count) {
    for (int k = 0; k < count; ++k)
      to += static_cast<char>((value >> (8 * k)) & 0xFFu);
  };
  constexpr std::uint32_t day = 0x21; // 1 January 1980
  std::string out;
  std::string index;
  for (const auto& [name, bytes] : files)
  {
    const std::uint32_t at = static_cast<std::uint32_t>(out.size());
    const std::uint32_t crc = crc_of(bytes);
    const std::uint32_t size = static_cast<std::uint32_t>(bytes.size());
    const std::uint32_t name_size = static_cast<std::uint32_t>(name.size());
    std::string same; // the fields both headers hold
    put(same, 20, 2); // the version needed
    put(same, 0, 2);  // no flags
    put(same, 0, 2);  // stored
    put(same, 0, 2);  // midnight
    put(same, day, 2);
    put(same, crc, 4);
    put(same, size, 4);
    put(same, size, 4);
    put(same, name_size, 2);
    put(same, 0, 2); // no extra field
    put(out, 0x04034B50u, 4);
    out += same + name + bytes;
    put(index, 0x02014B50u, 4);
    put(index, 20, 2); // the version that made it
    index += same;
    put(index, 0, 2); // no comment
    put(index, 0, 2); // disk
    put(index, 0, 2); // attributes
    put(index, 0, 4);
    put(index, at, 4);
    index += name;
  }
  const std::uint32_t index_at = static_cast<std::uint32_t>(out.size());
  const std::uint32_t count = static_cast<std::uint32_t>(files.size());
  out += index;
  put(out, 0x06054B50u, 4);
  put(out, 0, 2);
  put(out, 0, 2);
  put(out, count, 2);
  put(out, count, 2);
  put(out, static_cast<std::uint32_t>(index.size()), 4);
  put(out, index_at, 4);
  put(out, 0, 2);
  return out;
}

[[nodiscard]] bool served_whole(std::string_view bytes) { return !bytes.contains('\x1A') && !bytes.contains("\r\n"); }
#endif

#if !defined(_WIN32)
/// An HTTP proxy of the test's own on 127.0.0.1, for one connection: it
/// answers the CONNECT it is sent with `status`, and on 200 joins the
/// connection to the asked-for port of 127.0.0.1 until either side
/// closes. It keeps the request line it was sent.
class TestProxy
{
public:
  explicit TestProxy(int status) : status_{status}
  {
    listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;
    ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    at.sin_port = 0;
    socklen_t size = sizeof at;
    if (::bind(listener_, reinterpret_cast<sockaddr*>(&at), sizeof at) == 0 && ::listen(listener_, 1) == 0 &&
        ::getsockname(listener_, reinterpret_cast<sockaddr*>(&at), &size) == 0)
      port_ = ntohs(at.sin_port);
    thread_ = std::jthread{[this] { serve(); }};
  }
  TestProxy(const TestProxy&) = delete;
  TestProxy& operator=(const TestProxy&) = delete;
  ~TestProxy()
  {
    // A connection of its own ends a wait for one that never came (closing
    // the listener does not wake accept on macOS); the thread then ends.
    const int wake = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    at.sin_port = htons(static_cast<std::uint16_t>(port_));
    (void)::connect(wake, reinterpret_cast<sockaddr*>(&at), sizeof at);
    ::close(wake);
    if (thread_.joinable())
      thread_.join();
    ::close(listener_);
  }
  [[nodiscard]] int port() const { return port_; }
  [[nodiscard]] std::string request()
  {
    const std::scoped_lock lock{mutex_};
    return request_;
  }

private:
  void serve()
  {
    const int client = ::accept(listener_, nullptr, nullptr);
    if (client < 0)
      return;
    std::string head;
    char c = 0;
    while (!head.contains("\r\n\r\n") && head.size() < 4096 && ::read(client, &c, 1) == 1)
      head.push_back(c);
    const std::string line = head.substr(0, head.find("\r\n"));
    {
      const std::scoped_lock lock{mutex_};
      request_ = line;
    }
    auto say = [](int fd, std::string_view s) {
      [[maybe_unused]] const auto written = ::write(fd, s.data(), s.size());
    };
    // "CONNECT localhost:<port> HTTP/1.1": the server's port.
    int to = 0;
    if (const std::size_t colon = line.rfind(':'); colon != std::string::npos)
      std::from_chars(line.data() + colon + 1, line.data() + line.size(), to);
    if (status_ != 200 || to <= 0)
    {
      say(client, std::format("HTTP/1.1 {} Refused\r\nContent-Length: 0\r\n\r\n", status_));
      ::close(client);
      return;
    }
    const int server = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    at.sin_port = htons(static_cast<std::uint16_t>(to));
    if (::connect(server, reinterpret_cast<sockaddr*>(&at), sizeof at) != 0)
    {
      say(client, "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\n\r\n");
      ::close(server);
      ::close(client);
      return;
    }
    say(client, "HTTP/1.1 200 Connection established\r\n\r\n");
    std::array<pollfd, 2> fds{pollfd{client, POLLIN, 0}, pollfd{server, POLLIN, 0}};
    std::array<char, 1 << 14> buf{};
    for (bool open = true; open;)
    {
      if (::poll(fds.data(), fds.size(), 30000) <= 0)
        break;
      for (std::size_t k = 0; k < 2 && open; ++k)
      {
        if ((fds[k].revents & (POLLIN | POLLHUP | POLLERR)) == 0)
          continue;
        const ssize_t n = ::read(fds[k].fd, buf.data(), buf.size());
        if (n <= 0)
          open = false;
        else
          say(fds[1 - k].fd, std::string_view{buf.data(), static_cast<std::size_t>(n)});
      }
    }
    ::close(server);
    ::close(client);
  }

  int status_;
  int listener_{-1};
  int port_{0};
  std::mutex mutex_;
  std::string request_;
  std::jthread thread_;
};
#endif

/// Certificates, on this machine: a certificate authority of the test's
/// own (trusted through `extra_roots`), and `openssl s_server` serving
/// each case on 127.0.0.1. Only the good certificate, for the right
/// host, over TLS 1.3, is fetched.
int test_local(const std::string& openssl)
{
  const fs::path dir =
    fs::temp_directory_path() / std::format("deck-tls-{}", std::chrono::steady_clock::now().time_since_epoch().count());
  fs::create_directories(dir);
  auto ossl = [&](std::vector<std::string> args) {
    deck::engine::Command c;
    c.program = openssl;
    c.args = std::move(args);
    c.cwd = dir;
    c.limit = std::chrono::seconds{30};
    const auto out = deck::engine::run(c);
    return out.succeeded() ? std::string{} : (out.output.empty() ? std::string{"failed"} : out.output);
  };
  auto key = [&](const std::string& name) {
    return ossl({"genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-out", name + ".key"});
  };
  // The authority and the certificates it signs. Each command is its own
  // statement because the operands of `+` may run in either order.
  std::string problem = key("ca");
  problem += ossl({"req", "-x509", "-key", "ca.key", "-out", "ca.pem", "-days", "2", "-subj", "/CN=deck test CA",
                   "-addext", "basicConstraints=critical,CA:true", "-addext", "keyUsage=critical,keyCertSign"});
  check(deck::engine::write_file(dir / "localhost.ext", "subjectAltName=DNS:localhost\n").has_value() &&
          deck::engine::write_file(dir / "other.ext", "subjectAltName=DNS:other.example\n").has_value(),
        "extension files");
  auto signed_by_ca = [&](const std::string& name, const std::string& ext, std::vector<std::string> dates) {
    std::string p = key(name);
    p += ossl({"req", "-new", "-key", name + ".key", "-out", name + ".csr", "-subj", "/CN=" + name});
    std::vector<std::string> args{"x509",        "-req",     "-in",    name + ".csr",     "-CA",
                                  "ca.pem",      "-CAkey",   "ca.key", "-CAcreateserial", "-out",
                                  name + ".pem", "-extfile", ext};
    args.insert(args.end(), dates.begin(), dates.end());
    return p + ossl(args);
  };
  problem += signed_by_ca("good", "localhost.ext", {"-days", "2"});
  problem += signed_by_ca("other", "other.ext", {"-days", "2"});
  // An expired one (`-not_before`/`-not_after`: OpenSSL 3.4 and later).
  const std::string expired =
    signed_by_ca("expired", "localhost.ext", {"-not_before", "20200101000000Z", "-not_after", "20210101000000Z"});
  problem += key("self");
  problem += ossl({"req", "-x509", "-key", "self.key", "-out", "self.pem", "-days", "2", "-subj", "/CN=localhost",
                   "-addext", "subjectAltName=DNS:localhost"});
  check(problem.empty(), std::format("the test certificates are made: {}", problem));
  if (!problem.empty())
    return deck::test::finish();

  deck::engine::FetchRules rules;
  rules.hosts = {"localhost"};
  rules.limit = std::chrono::seconds{20};
  rules.idle = std::chrono::seconds{10};
  rules.extra_roots = deck::test::read_file(dir / "ca.pem");
  // Straight to the server, whatever proxy this computer has.
  rules.proxy = "";
  int port = 20000 + static_cast<int>(std::chrono::steady_clock::now().time_since_epoch().count() % 20000);
  // One server per case: started, asked once, stopped.
  auto served = [&](const std::string& cert, const std::string& version) {
    ++port;
    const auto stop = serve(openssl, dir,
                            {"-accept", std::format("127.0.0.1:{}", port), "-cert", cert + ".pem", "-key",
                             cert + ".key", version, "-www", "-quiet"},
                            dir / "server.pid");
    std::this_thread::sleep_for(std::chrono::milliseconds{700});
    const auto got = deck::engine::fetch(std::format("https://localhost:{}/", port), dir / "got", rules);
    stop();
    return got;
  };
  const auto good = served("good", "-tls1_3");
  check(good.has_value() && good->size > 0,
        std::format("the authority's certificate for localhost, TLS 1.3: fetched: {}", good ? "" : good.error()));
  const auto other = served("other", "-tls1_3");
  check(!other, std::format("a certificate for another host refused: {}", other ? "it was not" : other.error()));
  if (expired.empty())
  {
    const auto old = served("expired", "-tls1_3");
    check(!old, std::format("an expired certificate refused: {}", old ? "it was not" : old.error()));
  }
  else
  {
    std::println("expired certificate not made (OpenSSL before 3.4?): {}", expired);
  }
  const auto self = served("self", "-tls1_3");
  check(!self, std::format("a self-signed certificate refused: {}", self ? "it was not" : self.error()));
  const auto twelve = served("good", "-tls1_2");
  check(!twelve, std::format("TLS 1.2 refused: {}", twelve ? "it was not" : twelve.error()));
  // Without the authority: the good certificate is untrusted too.
  rules.extra_roots.clear();
  const auto unknown = served("good", "-tls1_3");
  check(!unknown, std::format("an authority not trusted: refused: {}", unknown ? "it was not" : unknown.error()));
  rules.extra_roots = deck::test::read_file(dir / "ca.pem");

#if !defined(_WIN32)
  // Through a proxy, the tunnel asks for the server's host and port, and TLS
  // through it keeps its rules. A proxy that wants a password is reported.
  {
    TestProxy proxy{200};
    rules.proxy = std::format("http://127.0.0.1:{}", proxy.port());
    const auto through = served("good", "-tls1_3");
    check(through.has_value() && through->size > 0,
          std::format("fetched through a proxy: {}", through ? "" : through.error()));
    check(proxy.request() == std::format("CONNECT localhost:{} HTTP/1.1", port),
          std::format("the proxy was asked for a tunnel to the server: {}", proxy.request()));
  }
  {
    TestProxy proxy{200};
    rules.proxy = std::format("127.0.0.1:{}", proxy.port());
    const auto wrong = served("other", "-tls1_3");
    check(!wrong, std::format("through a proxy, another host's certificate still refused: {}",
                              wrong ? "it was not" : wrong.error()));
  }
  {
    TestProxy proxy{407};
    rules.proxy = std::format("127.0.0.1:{}", proxy.port());
    const auto asked = served("good", "-tls1_3");
    check(!asked && asked.error().contains("password"),
          std::format("a proxy asking for a password: said so: {}", asked ? "it was fetched" : asked.error()));
  }
  {
    // A proxy that is not there: said, as connecting to the proxy.
    int closed = 0;
    {
      TestProxy gone{200};
      closed = gone.port();
    }
    rules.proxy = std::format("127.0.0.1:{}", closed);
    const auto none = served("good", "-tls1_3");
    check(!none && none.error().contains("proxy"),
          std::format("a proxy not there: said: {}", none ? "it was fetched" : none.error()));
  }
  rules.proxy = "";
#endif

  // Installing: a TeX of the test's own, packed as TinyTeX is, served
  // over TLS 1.3 (`-WWW` serves the files of its folder).
  rules.extra_roots = deck::test::read_file(dir / "ca.pem");
  const fs::path fake = dir / "fake";
  const fs::path www = dir / "www";
  // The folder of its programs. Not "x" on Windows: with pdflatex.exe
  // the entry's name would be 26 long (see `zip_of`).
#if defined(_WIN32)
  const std::string arch = "win";
#else
  const std::string arch = "x";
#endif
  fs::create_directories(fake / "TinyTeX" / "bin" / arch);
  fs::create_directories(www);
  // Never run: on Windows its name is all that makes it a program.
#if defined(_WIN32)
  const std::string pdflatex = "pdflatex.exe";
#else
  const std::string pdflatex = "pdflatex";
#endif
  check(deck::engine::write_file(fake / "TinyTeX" / "bin" / arch / pdflatex, "#!/bin/sh\necho fake\n").has_value() &&
          deck::engine::write_file(fake / "TinyTeX" / "texmf.cnf", "% fake\n").has_value() &&
          deck::engine::write_file(fake / "evil", "outside\n").has_value(),
        "a fake TeX");
  fs::permissions(fake / "TinyTeX" / "bin" / arch / pdflatex, fs::perms::owner_all);
  auto tar = [&](std::vector<std::string> args) {
    deck::engine::Command c;
    c.program = deck::engine::archive_program();
    c.args = std::move(args);
    c.cwd = fake;
    const auto out = deck::engine::run(c);
    return out.succeeded();
  };
#if defined(_WIN32)
  // A .zip, as TinyTeX's for Windows is, and one whose entry climbs out.
  const std::string packed = "tt.zip";
  const std::string evil = "evil.zip";
  const std::string program = std::format("TinyTeX/bin/{}/{}", arch, pdflatex);
  const std::array<std::pair<std::string, std::string>, 2> good_files{
    {{program, "fake\n"}, {"TinyTeX/texmf.cnf", "% fake\n"}}};
  const std::array<std::pair<std::string, std::string>, 3> evil_files{
    {{program, "fake\n"}, {"TinyTeX/texmf.cnf", "% fake\n"}, {"TinyTeX/../../evil", "outside\n"}}};
  const std::string good_zip = zip_of(good_files);
  const std::string evil_zip = zip_of(evil_files);
  check(served_whole(good_zip) && served_whole(evil_zip), "the archives hold nothing the server would change");
  check(deck::engine::write_file(www / packed, good_zip).has_value(), "packed");
  const bool evil_made = deck::engine::write_file(www / evil, evil_zip).has_value();
  (void)tar;
#else
  const std::string packed = "tt.tar.xz";
  const std::string evil = "evil.tar.xz";
  check(tar({"-cJf", (www / packed).string(), "TinyTeX"}), "packed");
  // One whose entry climbs out (bsdtar's -s renames it as it is packed).
  const bool evil_made = tar({"-cJf", (www / evil).string(), "-s", ",^evil$,TinyTeX/../../evil,", "TinyTeX", "evil"});
#endif
  auto start = [&](const fs::path& in) {
    ++port;
    auto stop = serve(openssl, in,
                      {"-accept", std::format("127.0.0.1:{}", port), "-cert", (dir / "good.pem").string(), "-key",
                       (dir / "good.key").string(), "-tls1_3", "-WWW", "-quiet"},
                      dir / "server.pid");
    std::this_thread::sleep_for(std::chrono::milliseconds{700});
    return stop;
  };
  auto release_of = [&](const std::string& file, const std::string& version) {
    const std::string bytes = deck::test::read_file(www / file);
    return deck::engine::TexRelease{version, std::format("https://localhost:{}/{}", port, file), bytes.size(),
                                    deck::engine::sha256_hex(bytes)};
  };
  const fs::path tex = dir / "tex";
  auto leftovers = [&] {
    std::error_code e;
    for (const auto& x : fs::directory_iterator(tex, e))
      if (x.path().filename().string().starts_with("."))
        return true;
    return false;
  };
  {
    auto stop = start(www);
    std::vector<deck::engine::InstallStep> steps;
    const auto bin = deck::engine::install_tinytex(
      tex,
      [&](deck::engine::InstallStep s, std::uint64_t, std::optional<std::uint64_t>) {
        if (steps.empty() || steps.back() != s)
          steps.push_back(s);
      },
      {}, release_of(packed, "vtest"), rules);
    check(bin && *bin == tex / "TinyTeX-vtest" / "TinyTeX" / "bin" / arch,
          std::format("installed, its programs found: {}", bin ? bin->string() : bin.error()));
    check(steps.size() == 3, "downloaded, checked, unpacked");
    check(!leftovers(), "nothing left beside it");
    // A file that is not the one pinned: refused before unpacking.
    auto wrong = release_of(packed, "vbad");
    wrong.sha256 = std::string(64, '0');
    const auto bad = deck::engine::install_tinytex(tex, {}, {}, wrong, rules);
    check(!bad && bad.error().contains("not the one expected") && !fs::exists(tex / "TinyTeX-vbad") && !leftovers(),
          std::format("a wrong hash: refused, nothing kept: {}", bad ? "it was not" : bad.error()));
    if (evil_made)
    {
      const auto climbs = deck::engine::install_tinytex(tex, {}, {}, release_of(evil, "vevil"), rules);
      check(
        !climbs && climbs.error().contains("was not unpacked") && !fs::exists(tex / "TinyTeX-vevil") &&
          !fs::exists(dir / "evil") && !leftovers(),
        std::format("an entry climbing out: refused, nothing unpacked: {}", climbs ? "it was not" : climbs.error()));
    }
    else
    {
      std::println("the climbing archive was not made (tar without -s?)");
    }
    stop();
  }
  // Already there: used as it is, with nothing fetched (no server now).
  const auto again = deck::engine::install_tinytex(tex, {}, {}, release_of(packed, "vtest"), rules);
  check(again && *again == tex / "TinyTeX-vtest" / "TinyTeX" / "bin" / arch, "an install already there is used");

  std::error_code ec;
  fs::remove_all(dir, ec);
  return deck::test::finish();
}

} // namespace

int main(int argc, char** argv)
{
  if (argc > 1 && std::string_view{argv[1]} == "network")
    return test_network();
  // By hand: `package <bin> <file>` installs the package holding <file>.
  if (argc > 3 && std::string_view{argv[1]} == "package")
  {
    const auto p = deck::engine::install_package_for(argv[2], argv[3]);
    std::println("{}", p ? *p : "failed: " + p.error());
    return p ? 0 : 1;
  }
  // By hand: `takes <bin>` says whether that TeX can be given a package.
  if (argc > 2 && std::string_view{argv[1]} == "takes")
  {
    std::println("{}", deck::engine::takes_packages(argv[2]) ? "takes packages" : "does not take packages");
    return 0;
  }
  // By hand: `uplatex <bin>` installs upLaTeX and its Japanese fonts, as
  // the app would when a deck needs them.
  if (argc > 2 && std::string_view{argv[1]} == "uplatex")
  {
    const auto done = deck::engine::install_packages(argv[2], deck::engine::uplatex_packages());
    std::println("{}", done ? "installed" : "failed: " + done.error());
    return done ? 0 : 1;
  }
  // By hand: `install <folder>` installs the pinned TinyTeX there, as the
  // app would, and prints the folder of its programs.
  if (argc > 2 && std::string_view{argv[1]} == "install")
  {
    const auto bin = deck::engine::install_tinytex(
      argv[2], [](deck::engine::InstallStep s, std::uint64_t n, std::optional<std::uint64_t> t) {
        static int last = -1;
        const int pct = t && *t > 0 ? static_cast<int>(n * 100 / *t) : 0;
        if (s != deck::engine::InstallStep::downloading || pct / 10 != last)
        {
          last = pct / 10;
          std::println("{} {}%", static_cast<int>(s), pct);
        }
      });
    std::println("{}", bin ? bin->string() : "failed: " + bin.error());
    return bin ? 0 : 1;
  }
  if (argc > 2 && std::string_view{argv[1]} == "local")
    return test_local(argv[2]);
  test_rules();
  return deck::test::finish();
}
