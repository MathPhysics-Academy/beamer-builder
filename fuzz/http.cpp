// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Fuzzing what the download reads from the network and from tar, including
// the check that decides an archive is safe to unpack. The first byte picks
// the reader; the rest is its input.

import std;
import deck.engine;
import deck.test;

namespace
{

void require(bool ok, std::string_view what, std::string_view input)
{
  if (ok)
    return;
  std::println(std::cerr, "fuzz http: {}\n  input: {}", what, deck::test::printable(input));
  std::abort();
}

std::vector<std::string> parts_of(std::string_view p)
{
  std::vector<std::string> out;
  for (const auto part : std::views::split(p, '/'))
  {
    const std::string_view s{part.begin(), part.end()};
    if (!s.empty() && s != ".")
      out.emplace_back(s);
  }
  return out;
}

std::string joined(std::span<const std::string> parts)
{
  std::string out;
  for (const std::string& s : parts)
    out += (out.empty() ? "" : "/") + s;
  return out;
}

/// Where `path` lands when unpacked from `base`, following the links
/// already unpacked. Nothing when it lands outside the folder.
std::optional<std::vector<std::string>> land(std::vector<std::string> base, std::string_view path,
                                             const std::map<std::string, std::string>& links, bool follow_last,
                                             int depth = 0)
{
  if (path.starts_with('/'))
    return std::nullopt;
  const std::vector<std::string> parts = parts_of(path);
  for (std::size_t i = 0; i < parts.size(); ++i)
  {
    if (parts[i] == "..")
    {
      if (base.empty())
        return std::nullopt;
      base.pop_back();
      continue;
    }
    base.push_back(parts[i]);
    if (i + 1 == parts.size() && !follow_last)
      break;
    const auto link = links.find(joined(base));
    if (link == links.end() || depth > 16)
      continue;
    base.pop_back();
    auto through = land(base, link->second, links, true, depth + 1);
    if (!through)
      return std::nullopt;
    base = std::move(*through);
  }
  return base;
}

/// An archive the check passes must, in this model of unpacking, write
/// nothing outside the folder.
void check_archive(std::span<const deck::engine::Entry> entries, std::string_view input)
{
  if (deck::engine::unsafe_entry(entries, "TinyTeX"))
    return;
  std::map<std::string, std::string> links;
  for (const deck::engine::Entry& e : entries)
  {
    const auto at = land({}, e.path, links, false);
    require(at.has_value(), std::format("passed, but {} is unpacked outside the folder", e.path), input);
    if (e.link.empty())
      continue;
    if (e.symlink)
    {
      std::vector<std::string> folder = *at;
      if (!folder.empty())
        folder.pop_back();
      require(land(folder, e.link, links, true).has_value(),
              std::format("passed, but the link {} -> {} points outside the folder", e.path, e.link), input);
      links[joined(*at)] = e.link;
    }
    else
    {
      require(land({}, e.link, links, true).has_value(),
              std::format("passed, but the hard link {} -> {} reaches outside the folder", e.path, e.link), input);
    }
  }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
  if (size == 0)
    return 0;
  const std::string_view s{reinterpret_cast<const char*>(data) + 1, size - 1};
  switch (data[0] % 5)
  {
    case 0:
      // A URL we accept must not be able to break the request line.
      if (const auto u = deck::engine::parse_url(s))
      {
        require(!u->host.empty() && u->port != 0 && u->target.starts_with('/'), "a URL without its parts", s);
        require(std::ranges::none_of(u->target, [](char c) { return c == ' ' || c == '\r' || c == '\n' || c == '\0'; }),
                "a target that would break the request line", s);
      }
      break;
    case 1:
      if (const auto h = deck::engine::parse_head(s))
      {
        (void)deck::engine::chunked(*h);
        const deck::engine::Url from{"github.com", 443, "/"};
        const std::array<std::string, 1> allowed{"github.com"};
        if (const auto to = deck::engine::redirect(*h, from, allowed); to && *to)
          require((*to)->host == "github.com", "a redirect to a host not allowed", s);
      }
      break;
    case 2:
    {
      // A chunked body read whole or in two pieces is the same body.
      if (s.empty())
        break;
      const std::size_t cut = static_cast<unsigned char>(s[0]) % s.size();
      const std::string_view body = s.substr(1);
      deck::engine::Unchunk whole;
      const auto all = whole.feed(body);
      deck::engine::Unchunk split;
      const std::size_t at = std::min(cut, body.size());
      const auto first = split.feed(body.substr(0, at));
      const auto second = first ? split.feed(body.substr(at)) : first;
      if (all)
        require(all->size() <= body.size(), "more body than bytes", s);
      if (all && first && second)
        require(*all == *first + *second && whole.done() == split.done(), "read in pieces, a different body", s);
      break;
    }
    case 3:
    {
      const auto entries = deck::engine::listed_entries(s);
      check_archive(entries, s);
      break;
    }
    case 4:
    {
      // One entry a line: `path`, `path -> symlink target` or
      // `path => hard link target`.
      std::vector<deck::engine::Entry> entries;
      for (const auto part : std::views::split(s, '\n'))
      {
        const std::string_view line{part.begin(), part.end()};
        deck::engine::Entry e;
        if (const std::size_t a = line.find(" -> "); a != std::string_view::npos)
        {
          e = {std::string{line.substr(0, a)}, std::string{line.substr(a + 4)}, true};
        }
        else if (const std::size_t b = line.find(" => "); b != std::string_view::npos)
        {
          e = {std::string{line.substr(0, b)}, std::string{line.substr(b + 4)}, false};
        }
        else
        {
          e.path = std::string{line};
        }
        entries.push_back(std::move(e));
      }
      check_archive(entries, s);
      break;
    }
  }
  return 0;
}
