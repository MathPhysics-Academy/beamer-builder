// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:synctex
//
// SyncTeX data, as TeX writes it uncompressed with `-synctex=-1`. It maps
// each tag to an input file, and gives each page's boxes and points with the
// input line each came from. Bytes in, values out.
//
// Positions are converted to PDF points (1/72 inch) from the page's top-left
// corner, y growing downwards, as deck.pdf gives them.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.beamer:synctex;

import std;

export namespace deck::beamer
{

enum class SyncKind : std::uint8_t
{
  vbox,      // [ … ]
  hbox,      // ( … )
  void_vbox, // v
  void_hbox, // h
  rule,      // r
  kern,      // k
  glue,      // g
  math,      // $
  current,   // x
};

struct SyncRecord
{
  SyncKind kind{SyncKind::current};
  int tag{0};
  std::size_t line{0};
  /// The reference point: left end of the baseline.
  double x{0};
  double y{0};
  /// Boxes and rules; a kern's width; zero otherwise.
  double width{0};
  double height{0};
  double depth{0};
  /// The box holding this record, as an index into the page's records.
  std::optional<std::size_t> parent;

  [[nodiscard]] bool is_box() const
  {
    return kind == SyncKind::vbox || kind == SyncKind::hbox || kind == SyncKind::void_vbox ||
           kind == SyncKind::void_hbox || kind == SyncKind::rule;
  }
  /// The box's area: left, top, right, bottom.
  [[nodiscard]] std::array<double, 4> area() const
  {
    const double left = std::min(x, x + width);
    const double right = std::max(x, x + width);
    return {left, y - height, right, y + depth};
  }
};

struct SyncPage
{
  int number{0}; // 1-based, as TeX numbered it
  std::vector<SyncRecord> records;
};

struct SyncTex
{
  /// Tag to the file name as TeX opened it.
  std::map<int, std::string> inputs;
  std::vector<SyncPage> pages;
};

namespace detail
{

/// TeX's scaled points per PDF point: 65536 × 72.27 / 72.
inline constexpr double sp_per_bp = 65781.76;

/// Read an integer at `at`, moving past it.
[[nodiscard]] std::optional<long long> integer(std::string_view s, std::size_t& at)
{
  long long v = 0;
  const auto [end, ec] = std::from_chars(s.data() + at, s.data() + s.size(), v);
  if (ec != std::errc{})
    return std::nullopt;
  at = static_cast<std::size_t>(end - s.data());
  return v;
}

[[nodiscard]] bool expect(std::string_view s, std::size_t& at, char c)
{
  if (at >= s.size() || s[at] != c)
    return false;
  ++at;
  return true;
}

} // namespace detail

} // namespace deck::beamer

namespace deck::beamer
{

/// The kind of record a content line starting with `c` holds; nothing for
/// `!` byte counts and anything else.
std::optional<SyncKind> sync_kind(char c)
{
  switch (c)
  {
    case '[':
      return SyncKind::vbox;
    case '(':
      return SyncKind::hbox;
    case 'v':
      return SyncKind::void_vbox;
    case 'h':
      return SyncKind::void_hbox;
    case 'r':
      return SyncKind::rule;
    case 'k':
      return SyncKind::kern;
    case 'g':
      return SyncKind::glue;
    case '$':
      return SyncKind::math;
    case 'x':
      return SyncKind::current;
    default:
      return std::nullopt;
  }
}

/// The preamble's units, which turn TeX's numbers into PDF points.
struct SyncUnits
{
  double unit{1};
  double magnification{1000};
  double x_offset{0};
  double y_offset{0};

  [[nodiscard]] double scale(long long v, double offset) const
  { return (static_cast<double>(v) * unit * magnification / 1000.0 + offset) / detail::sp_per_bp; }

  /// Read one preamble line. True at `Content:`, where the preamble ends.
  bool read(std::string_view l)
  {
    auto value = [l](std::string_view key) -> std::optional<double> {
      if (!l.starts_with(key))
        return std::nullopt;
      std::size_t at = key.size();
      const auto v = detail::integer(l, at);
      if (!v)
        return std::nullopt;
      return static_cast<double>(*v);
    };
    if (auto v = value("Unit:"))
      unit = *v;
    if (auto v = value("Magnification:"))
      magnification = *v;
    if (auto v = value("X Offset:"))
      x_offset = *v;
    if (auto v = value("Y Offset:"))
      y_offset = *v;
    return l == "Content:";
  }
};

/// The number of the page a `{` line, line `number` of the file, begins.
std::expected<int, std::string> sync_page(std::string_view l, std::size_t number)
{
  std::size_t at = 1;
  const auto n = detail::integer(l, at);
  if (!n)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "line {}: bad page"), number));
  return static_cast<int>(*n);
}

/// A record's fields after its kind byte, line `number` of the file:
/// <tag>,<line>[,<column>]:<h>,<v>[:<W>[,<H>,<D>]]
std::expected<SyncRecord, std::string> sync_record(std::string_view l, SyncKind kind, const SyncUnits& units,
                                                   std::size_t number)
{
  std::size_t at = 1;
  const auto tag = detail::integer(l, at);
  if (!tag || !detail::expect(l, at, ','))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "line {}: bad record"), number));
  const auto line = detail::integer(l, at);
  if (!line)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "line {}: bad record"), number));
  if (at < l.size() && l[at] == ',')
  {
    ++at;
    if (!detail::integer(l, at))
      return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "line {}: bad column"), number));
  }
  if (!detail::expect(l, at, ':'))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "line {}: bad record"), number));
  const auto h = detail::integer(l, at);
  if (!h || !detail::expect(l, at, ','))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "line {}: bad position"), number));
  const auto v = detail::integer(l, at);
  if (!v)
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "line {}: bad position"), number));

  SyncRecord r;
  r.kind = kind;
  r.tag = static_cast<int>(*tag);
  r.line = static_cast<std::size_t>(std::max(*line, 0LL));
  r.x = units.scale(*h, units.x_offset);
  r.y = units.scale(*v, units.y_offset);
  if (detail::expect(l, at, ':'))
  {
    if (const auto w = detail::integer(l, at))
      r.width = units.scale(*w, 0);
    if (detail::expect(l, at, ','))
    {
      if (const auto ht = detail::integer(l, at))
        r.height = units.scale(*ht, 0);
      if (detail::expect(l, at, ','))
        if (const auto d = detail::integer(l, at))
          r.depth = units.scale(*d, 0);
    }
  }
  return r;
}

/// SyncTeX data being read line by line.
struct SyncReader
{
  SyncTex out{};
  SyncUnits units{};
  bool content{false};
  SyncPage* page{nullptr};
  std::vector<std::size_t> open{}; // boxes not yet closed on this page

  void input(std::string_view l)
  {
    std::size_t at = 6;
    const auto tag = detail::integer(l, at);
    if (!tag || !detail::expect(l, at, ':'))
      return;
    out.inputs[static_cast<int>(*tag)] = std::string{l.substr(at)};
  }

  /// One line of the content, line `number` of the file: a page's start or
  /// end, a box's end, or a record. Gives the error, if any.
  std::optional<std::string> content_line(std::string_view l, std::size_t number)
  {
    const char c = l.front();
    if (c == '{')
    {
      std::expected<int, std::string> n = sync_page(l, number);
      if (!n)
        return std::move(n.error());
      out.pages.push_back({*n, {}});
      page = &out.pages.back();
      open.clear();
      return std::nullopt;
    }
    if (c == '}')
      page = nullptr;
    if (page == nullptr)
      return std::nullopt;
    if (c == ']' || c == ')')
    {
      if (!open.empty())
        open.pop_back();
      return std::nullopt;
    }
    const std::optional<SyncKind> kind = sync_kind(c);
    if (!kind)
      return std::nullopt;
    std::expected<SyncRecord, std::string> r = sync_record(l, *kind, units, number);
    if (!r)
      return std::move(r.error());
    if (!open.empty())
      r->parent = open.back();
    page->records.push_back(*r);
    if (*kind == SyncKind::vbox || *kind == SyncKind::hbox)
      open.push_back(page->records.size() - 1);
    return std::nullopt;
  }
};

} // namespace deck::beamer

export namespace deck::beamer
{

/// Read SyncTeX data. Lines it does not know are skipped.
[[nodiscard]] std::expected<SyncTex, std::string> read_synctex(std::string_view bytes)
{
  SyncReader reader;
  std::size_t number = 0;
  for (const auto part : std::views::split(bytes, '\n'))
  {
    ++number;
    std::string_view l{part.begin(), part.end()};
    if (l.ends_with('\r'))
      l.remove_suffix(1);
    if (l.empty())
      continue;

    if (l.starts_with("Input:"))
    {
      reader.input(l);
      continue;
    }
    if (!reader.content)
    {
      reader.content = reader.units.read(l);
      continue;
    }
    if (l.starts_with("Postamble:"))
      break;
    if (std::optional<std::string> error = reader.content_line(l, number))
      return std::unexpected(std::move(*error));
  }
  return std::move(reader.out);
}

} // namespace deck::beamer
