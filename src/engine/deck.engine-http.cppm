// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:http
//
// The parsing and rules behind the app's one download: URLs, response
// heads, chunked bodies, redirects, proxies, and the archive listing checked
// before unpacking. There is no I/O or third-party code here, so every rule
// can be tested alone; :fetch does the networking.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.engine:http;

import std;

export namespace deck::engine
{

/// An `https://host[:port]/path` URL, the only kind fetched.
struct Url
{
  std::string host;
  std::uint16_t port{443};
  /// Everything from the first `/`, query included.
  std::string target{"/"};
};

namespace detail
{

[[nodiscard]] char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

[[nodiscard]] bool same_text(std::string_view a, std::string_view b)
{
  return a.size() == b.size() && std::ranges::equal(a, b, [](char x, char y) { return lower(x) == lower(y); });
}

[[nodiscard]] std::string_view trimmed(std::string_view s)
{
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t'))
    s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
    s.remove_suffix(1);
  return s;
}

} // namespace detail

/// Parse `text` as an HTTPS URL we are willing to fetch.
[[nodiscard]] std::expected<Url, std::string> parse_url(std::string_view text)
{
  constexpr std::string_view scheme = "https://";
  if (text.size() < scheme.size() || !detail::same_text(text.substr(0, scheme.size()), scheme))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "not an https URL: {}"), text));
  std::string_view rest = text.substr(scheme.size());
  const std::size_t slash = rest.find_first_of("/?#");
  std::string_view authority = rest.substr(0, slash);
  Url u;
  if (slash != std::string_view::npos)
  {
    std::string_view target = rest.substr(slash);
    target = target.substr(0, target.find('#')); // a fragment is not sent
    u.target = target.starts_with('/') ? std::string{target} : "/" + std::string{target};
  }
  // The target goes into the request line, where a space, control character
  // or DEL from a redirect's Location could end it early or inject a header.
  // A valid URL percent-encodes them.
  for (const char c : u.target)
    if (static_cast<unsigned char>(c) <= 0x20 || c == 0x7f)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a URL with a space or a control character in it"));
  if (authority.contains('@'))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a URL with a user name is not fetched"));
  if (const std::size_t colon = authority.rfind(':'); colon != std::string_view::npos)
  {
    const std::string_view digits = authority.substr(colon + 1);
    int port = 0;
    const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), port);
    if (ec != std::errc{} || end != digits.data() + digits.size() || port < 1 || port > 65535)
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "a bad port in {}"), text));
    u.port = static_cast<std::uint16_t>(port);
    authority = authority.substr(0, colon);
  }
  if (authority.empty())
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "no host in {}"), text));
  for (const char c : authority)
    if (!(std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '.'))
      return std::unexpected(
        std::format(QT_TRANSLATE_NOOP("Messages", "a host name we do not fetch from: {}"), authority));
  u.host.reserve(authority.size());
  for (const char c : authority)
    u.host.push_back(detail::lower(c));
  return u;
}

/// A response's status line and headers.
struct Head
{
  int status{0};
  std::vector<std::pair<std::string, std::string>> fields;

  /// The first header named `name`, ignoring case.
  [[nodiscard]] std::optional<std::string_view> field(std::string_view name) const
  {
    for (const auto& [n, v] : fields)
      if (detail::same_text(n, name))
        return std::string_view{v};
    return std::nullopt;
  }
};

/// The offset just past the head's blank line, once `bytes` holds it.
[[nodiscard]] std::optional<std::size_t> head_end(std::string_view bytes)
{
  const std::size_t at = bytes.find("\r\n\r\n");
  if (at == std::string_view::npos)
    return std::nullopt;
  return at + 4;
}

/// The head of an HTTP/1.x response (`bytes` up to `head_end`).
[[nodiscard]] std::expected<Head, std::string> parse_head(std::string_view bytes)
{
  Head h;
  std::size_t eol = bytes.find("\r\n");
  const std::string_view line = bytes.substr(0, eol);
  if (!line.starts_with("HTTP/1."))
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "not an HTTP/1 response"));
  const std::size_t sp = line.find(' ');
  if (sp == std::string_view::npos || line.size() < sp + 4)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a bad status line"));
  const std::string_view code = line.substr(sp + 1, 3);
  const auto [end, ec] = std::from_chars(code.data(), code.data() + 3, h.status);
  if (ec != std::errc{} || end != code.data() + 3)
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a bad status code"));
  while (eol != std::string_view::npos)
  {
    const std::size_t from = eol + 2;
    eol = bytes.find("\r\n", from);
    const std::string_view f = bytes.substr(from, eol == std::string_view::npos ? std::string_view::npos : eol - from);
    if (f.empty())
      break;
    const std::size_t colon = f.find(':');
    if (colon == std::string_view::npos || colon == 0)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a bad header line"));
    h.fields.emplace_back(std::string{f.substr(0, colon)}, std::string{detail::trimmed(f.substr(colon + 1))});
  }
  return h;
}

/// A body's length from its `Content-Length`, if it has a valid one.
[[nodiscard]] std::optional<std::uint64_t> content_length(const Head& h)
{
  const auto v = h.field("Content-Length");
  if (!v)
    return std::nullopt;
  std::uint64_t n = 0;
  const auto [end, ec] = std::from_chars(v->data(), v->data() + v->size(), n);
  if (ec != std::errc{} || end != v->data() + v->size())
    return std::nullopt;
  return n;
}

/// Whether the body comes in chunks.
[[nodiscard]] bool chunked(const Head& h)
{
  const auto v = h.field("Transfer-Encoding");
  return v && detail::same_text(detail::trimmed(*v), "chunked");
}

/// Decodes a chunked body as it arrives. `feed` returns the body bytes found
/// so far, and `done` turns true after the last chunk.
class Unchunk
{
public:
  [[nodiscard]] std::expected<std::string, std::string> feed(std::string_view in)
  {
    std::string out;
    pending_.append(in);
    std::size_t at = 0;
    while (!done_)
    {
      if (left_ > 0)
      {
        const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(left_, pending_.size() - at));
        out.append(pending_, at, n);
        at += n;
        left_ -= n;
        if (left_ > 0)
          break;
        after_data_ = true;
      }
      if (after_data_)
      { // the CRLF after a chunk's data
        if (pending_.size() - at < 2)
          break;
        if (pending_.compare(at, 2, "\r\n") != 0)
          return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a bad chunk end"));
        at += 2;
        after_data_ = false;
      }
      const std::size_t eol = pending_.find("\r\n", at);
      if (eol == std::string::npos)
      {
        if (pending_.size() - at > 1024)
          return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a chunk size line too long"));
        break;
      }
      std::string_view size_line{pending_.data() + at, eol - at};
      size_line = size_line.substr(0, size_line.find(';')); // extensions
      size_line = detail::trimmed(size_line);
      std::uint64_t size = 0;
      const auto [end, ec] = std::from_chars(size_line.data(), size_line.data() + size_line.size(), size, 16);
      if (size_line.empty() || ec != std::errc{} || end != size_line.data() + size_line.size())
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a bad chunk size"));
      at = eol + 2;
      if (size == 0)
      {
        done_ = true; // trailers, if any, are not read
        break;
      }
      left_ = size;
    }
    pending_.erase(0, at);
    return out;
  }
  [[nodiscard]] bool done() const { return done_; }

private:
  std::string pending_;
  std::uint64_t left_{0};
  bool after_data_{false};
  bool done_{false};
};

/// Where a redirect leads, if the response is one. Only HTTPS URLs on hosts
/// in `allowed` are followed; a relative `Location` stays on `from`'s host.
[[nodiscard]] std::expected<std::optional<Url>, std::string> redirect(const Head& h, const Url& from,
                                                                      std::span<const std::string> allowed)
{
  if (h.status != 301 && h.status != 302 && h.status != 303 && h.status != 307 && h.status != 308)
    return std::optional<Url>{};
  const auto where = h.field("Location");
  if (!where || where->empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a redirect with nowhere to go"));
  std::expected<Url, std::string> to;
  if (where->starts_with('/') && !where->starts_with("//"))
  {
    Url same = from;
    same.target = std::string{*where};
    to = std::move(same);
  }
  else
  {
    to = parse_url(*where);
  }
  if (!to)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "redirected to {}: {}"), *where, to.error()));
  if (!std::ranges::contains(allowed, to->host))
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "redirected to {}, which is not a host we download from"), to->host));
  return std::optional<Url>{std::move(*to)};
}

/// An HTTP proxy asked to open a `CONNECT` tunnel. TLS runs through the
/// tunnel as it would without one, so the rules above hold whatever the
/// proxy is. Proxies that need a password or are reached over TLS are not
/// supported.
struct Proxy
{
  std::string host;
  std::uint16_t port{1080};
};

/// Parse a proxy as HTTPS_PROXY, ALL_PROXY or the system gives it: `host`,
/// `host:port` or `http://host:port`. The default port is curl's, 1080.
[[nodiscard]] std::expected<Proxy, std::string> parse_proxy(std::string_view text)
{
  text = detail::trimmed(text);
  if (const std::size_t scheme = text.find("://"); scheme != std::string_view::npos)
  {
    if (!detail::same_text(text.substr(0, scheme), "http"))
      return std::unexpected(std::format(
        QT_TRANSLATE_NOOP("Messages", "a proxy reached over {}, which is not supported"), text.substr(0, scheme)));
    text = text.substr(scheme + 3);
  }
  text = text.substr(0, text.find('/'));
  if (text.contains('@'))
    return std::unexpected(
      QT_TRANSLATE_NOOP("Messages", "a proxy with a user name and password, which is not supported"));
  Proxy p;
  if (const std::size_t colon = text.rfind(':'); colon != std::string_view::npos)
  {
    const std::string_view digits = text.substr(colon + 1);
    int port = 0;
    const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), port);
    if (ec != std::errc{} || end != digits.data() + digits.size() || port < 1 || port > 65535)
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "a bad port in the proxy {}"), text));
    p.port = static_cast<std::uint16_t>(port);
    text = text.substr(0, colon);
  }
  if (text.empty())
    return std::unexpected(QT_TRANSLATE_NOOP("Messages", "a proxy with no host"));
  for (const char c : text)
    if (!(std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '.'))
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "a proxy host name we do not use: {}"), text));
  for (const char c : text)
    p.host.push_back(detail::lower(c));
  return p;
}

/// Whether `exceptions`, a NO_PROXY or system list separated by commas,
/// semicolons or spaces, sends `host` around the proxy. `*` matches every
/// host, and `example.com`, `.example.com` and `*.example.com` each match
/// the domain and its hosts.
[[nodiscard]] bool bypassed(std::string_view host, std::string_view exceptions)
{
  for (const auto part : std::views::split(exceptions, ','))
  {
    std::string_view list{part.begin(), part.end()};
    for (const auto word : std::views::split(list, ';'))
    {
      std::string_view rest{word.begin(), word.end()};
      while (!rest.empty())
      {
        rest = detail::trimmed(rest);
        const std::size_t space = rest.find(' ');
        std::string_view name = rest.substr(0, space);
        rest = space == std::string_view::npos ? std::string_view{} : rest.substr(space + 1);
        if (name.empty())
          continue;
        if (name == "*")
          return true;
        if (name.starts_with("*."))
          name.remove_prefix(1);
        if (name.starts_with('.'))
          name.remove_prefix(1);
        if (detail::same_text(host, name))
          return true;
        if (host.size() > name.size() && host[host.size() - name.size() - 1] == '.' &&
            detail::same_text(host.substr(host.size() - name.size()), name))
          return true;
      }
    }
  }
  return false;
}

/// The HTTPS proxy and exceptions from macOS's network settings or
/// Windows' Internet Options.
struct SystemProxy
{
  std::string proxy;
  std::string exceptions;
};

/// The proxy for `to`, from the first proxy variable `env` finds set, else
/// from the system, unless `to`'s host is an exception. As with curl, a
/// variable set but empty means no proxy.
[[nodiscard]] std::expected<std::optional<Proxy>, std::string>
choose_proxy(const Url& to, const std::function<std::optional<std::string>(std::string_view)>& env,
             const std::optional<SystemProxy>& system)
{
  for (const std::string_view name : {"https_proxy", "HTTPS_PROXY", "all_proxy", "ALL_PROXY"})
  {
    const std::optional<std::string> value = env(name);
    if (!value)
      continue;
    if (detail::trimmed(*value).empty())
      return std::optional<Proxy>{};
    std::optional<std::string> exceptions = env("no_proxy");
    if (!exceptions)
      exceptions = env("NO_PROXY");
    if (exceptions && bypassed(to.host, *exceptions))
      return std::optional<Proxy>{};
    auto p = parse_proxy(*value);
    if (!p)
      return std::unexpected(
        std::format(QT_TRANSLATE_NOOP("Messages", "{} names a proxy we cannot use: {}"), name, p.error()));
    return std::optional<Proxy>{std::move(*p)};
  }
  if (!system || detail::trimmed(system->proxy).empty())
    return std::optional<Proxy>{};
  // Windows' "<local>" means every host whose name has no dot.
  if (system->exceptions.contains("<local>") && !to.host.contains('.'))
    return std::optional<Proxy>{};
  if (bypassed(to.host, system->exceptions))
    return std::optional<Proxy>{};
  auto p = parse_proxy(system->proxy);
  if (!p)
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "the system's proxy is one we cannot use: {}"), p.error()));
  return std::optional<Proxy>{std::move(*p)};
}

/// The request that asks a proxy for a tunnel to `to`'s host and port.
[[nodiscard]] std::string connect_request(const Url& to)
{
  return std::format("CONNECT {0}:{1} HTTP/1.1\r\nHost: {0}:{1}\r\nUser-Agent: beamer-builder\r\n\r\n", to.host,
                     to.port);
}

/// Whether the proxy's answer to `connect_request` opened the tunnel.
[[nodiscard]] std::expected<void, std::string> tunnel_opened(const Head& h)
{
  if (h.status / 100 == 2)
    return {};
  if (h.status == 407)
    return std::unexpected(
      QT_TRANSLATE_NOOP("Messages", "the proxy asks for a user name and password, which is not supported"));
  return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "the proxy answered {}"), h.status));
}

/// An archive entry as `tar -tv` lists it. `link` is empty unless it is a
/// link.
struct Entry
{
  std::string path;
  std::string link;
  bool symlink{false};
};

/// The entries of a bsdtar or GNU tar `tar -tvf` listing. The path is the
/// rest of the line after the time, and a link's target follows ` -> ` or
/// ` link to `, so paths with spaces stay whole.
[[nodiscard]] std::vector<Entry> listed_entries(std::string_view listing)
{
  std::vector<Entry> out;
  for (const auto part : std::views::split(listing, '\n'))
  {
    std::string_view line{part.begin(), part.end()};
    if (!line.empty() && line.back() == '\r')
      line.remove_suffix(1);
    if (line.size() < 10)
      continue;
    Entry e;
    e.symlink = line.front() == 'l';
    const bool hard = line.front() == 'h';
    // The path follows eight fields in bsdtar's listing and five in GNU
    // tar's, which joins owner and group and has a single date field.
    auto field_end = [&](std::size_t count) {
      std::size_t at = 0;
      for (std::size_t k = 0; k < count; ++k)
      {
        while (at < line.size() && line[at] != ' ')
          ++at;
        while (at < line.size() && line[at] == ' ')
          ++at;
      }
      return at;
    };
    // GNU's second field is owner/group with a slash; bsdtar's is a count.
    const std::size_t second = field_end(1);
    const std::string_view second_field = line.substr(second, line.find(' ', second) - second);
    const std::size_t start = field_end(second_field.contains('/') ? 5 : 8);
    std::string_view rest = line.substr(std::min(start, line.size()));
    for (const std::string_view arrow : {std::string_view{" -> "}, std::string_view{" link to "}})
    {
      if (const std::size_t a = rest.find(arrow); a != std::string_view::npos && (e.symlink || hard))
      {
        e.link = std::string{rest.substr(a + arrow.size())};
        rest = rest.substr(0, a);
        break;
      }
    }
    e.path = std::string{rest};
    out.push_back(std::move(e));
  }
  return out;
}

} // namespace deck::engine

namespace deck::engine::detail
{

/// Whether the path `p`, read as text, goes above where it starts.
[[nodiscard]] bool escapes(std::string_view p)
{
  int depth = 0;
  for (const auto part : std::views::split(p, '/'))
  {
    const std::string_view s{part.begin(), part.end()};
    if (s.empty() || s == ".")
      continue;
    if (s == "..")
    {
      if (--depth < 0)
        return true;
    }
    else
    {
      ++depth;
    }
  }
  return false;
}

/// The symbolic links `entries` make, by path.
[[nodiscard]] std::set<std::string, std::less<>> archive_links(std::span<const Entry> entries)
{
  std::set<std::string, std::less<>> links;
  for (const Entry& e : entries)
    if (e.symlink)
    {
      std::string_view p = e.path;
      while (p.ends_with('/'))
        p.remove_suffix(1);
      links.emplace(p);
    }
  return links;
}

/// Whether a part of `p` before its last is one of `links`.
[[nodiscard]] bool through_link(std::string_view p, const std::set<std::string, std::less<>>& links)
{
  std::string so_far;
  std::vector<std::string_view> parts;
  for (const auto part : std::views::split(p, '/'))
    if (const std::string_view s{part.begin(), part.end()}; !s.empty() && s != ".")
      parts.push_back(s);
  for (std::size_t k = 0; k + 1 < parts.size(); ++k)
  {
    if (parts[k] == "..")
    {
      if (const std::size_t slash = so_far.rfind('/'); slash != std::string::npos)
        so_far.resize(slash);
      else
        so_far.clear();
      continue;
    }
    so_far += (so_far.empty() ? "" : "/") + std::string{parts[k]};
    if (links.contains(so_far))
      return true;
  }
  return false;
}

} // namespace deck::engine::detail

export namespace deck::engine
{

/// Why `entries` may not be unpacked, if so. Every path must be relative,
/// free of `.` and `..`, and under `top/`, and links must stay inside it.
[[nodiscard]] std::optional<std::string> unsafe_entry(std::span<const Entry> entries, std::string_view top)
{
  // Checking paths as text only works if no part is a link: `l -> .` then
  // `l/../../x` reads as inside but lands outside. So no path may pass
  // through a link the archive makes, nor may a link's target, though its
  // last part may be a link, as in TinyTeX's `texhash -> mktexlsr`.
  const std::set<std::string, std::less<>> links = detail::archive_links(entries);
  for (const Entry& e : entries)
  {
    const std::string_view p = e.path;
    if (p.empty() || p.starts_with('/') || p.contains('\\') || p.contains(':') || detail::escapes(p))
      return std::format(QT_TRANSLATE_NOOP("Messages", "{}: outside the folder it is unpacked into"), p);
    for (const auto part : std::views::split(p, '/'))
      if (const std::string_view s{part.begin(), part.end()}; s == "." || s == "..")
        return std::format(QT_TRANSLATE_NOOP("Messages", "{}: a path with . or .. in it"), p);
    if (!(p == top || p.starts_with(std::string{top} + "/")))
      return std::format(QT_TRANSLATE_NOOP("Messages", "{}: not under {}/"), p, top);
    if (detail::through_link(p, links))
      return std::format(QT_TRANSLATE_NOOP("Messages", "{}: a path through a link"), p);
    if (!e.link.empty())
    {
      if (e.link.starts_with('/') || e.link.contains('\\') || e.link.contains(':'))
        return std::format(QT_TRANSLATE_NOOP("Messages", "{} -> {}: a link out of the folder"), p, e.link);
      // A symbolic link's target is relative to its folder, a hard link's to
      // the archive's top.
      std::string from = e.symlink ? std::string{p.substr(0, p.rfind('/') + 1)} : std::string{};
      if (detail::escapes(from + e.link))
        return std::format(QT_TRANSLATE_NOOP("Messages", "{} -> {}: a link out of the folder"), p, e.link);
      if (detail::through_link(from + e.link, links))
        return std::format(QT_TRANSLATE_NOOP("Messages", "{} -> {}: a link through another link"), p, e.link);
    }
  }
  return std::nullopt;
}

} // namespace deck::engine
