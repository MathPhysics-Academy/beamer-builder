// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:furniture
//
// A theme recognized from pictures of a compiled PDF's pages. Its furniture
// is the flat-filled bands a theme draws on every frame, such as head and foot
// bars, found as grid cells that one color fills on most pages. Furniture is
// compared with known themes' by position, not color, and the colors that
// differ are paired up.
//
// Plain image arithmetic on pixels PDFium or Qt drew: 32-bit 0xAARRGGBB
// values, row by row.
export module deck.beamer:furniture;

import std;
import :theme;

export namespace deck::beamer
{

/// Pixels to read, row by row, each 0xAARRGGBB (alpha ignored).
struct Pixels
{
  int width{0};
  int height{0};
  std::span<const std::uint32_t> data;
};

/// Red, green and blue of a pixel value.
[[nodiscard]] constexpr std::array<int, 3> rgb_of_pixel(std::uint32_t p)
{ return {static_cast<int>((p >> 16u) & 0xFFu), static_cast<int>((p >> 8u) & 0xFFu), static_cast<int>(p & 0xFFu)}; }

/// The furniture of a set of pages: for each cell of a grid, the color
/// that fills it on most pages, or none.
struct Furniture
{
  int columns{0};
  int rows{0};
  /// Row by row; 0xRRGGBB with the top byte 0xFF, or 0 for no fill.
  std::vector<std::uint32_t> cells;
  /// The page's own color (the most common), 0xFFRRGGBB.
  std::uint32_t background{0xFFFFFFFF};
  [[nodiscard]] std::size_t filled() const
  {
    return static_cast<std::size_t>(std::ranges::count_if(cells, [](std::uint32_t c) { return c != 0; }));
  }
};

} // namespace deck::beamer

namespace deck::beamer::furniture_detail
{

/// Colors this close are one, since PDFium and TeX's color arithmetic may
/// differ by a step.
constexpr int near = 6;

/// Where column `x` of row `y` is in a grid `width` wide, held row by row
/// (none of the three negative).
[[nodiscard]] constexpr std::size_t index_of(int x, int y, int width)
{ return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x); }

[[nodiscard]] bool close(const std::array<int, 3>& x, const std::array<int, 3>& y)
{
  for (std::size_t k = 0; k < 3; ++k)
    if (std::abs(x[k] - y[k]) > near)
      return false;
  return true;
}

[[nodiscard]] bool close(std::uint32_t a, std::uint32_t b) { return close(rgb_of_pixel(a), rgb_of_pixel(b)); }

/// The most common value of `values`, and how many times it occurs.
[[nodiscard]] std::pair<std::uint32_t, std::size_t> most_common(std::vector<std::uint32_t>& values)
{
  if (values.empty())
    return {0, 0};
  std::ranges::sort(values);
  std::uint32_t best = values.front();
  std::size_t best_count = 0;
  std::size_t run = 0;
  for (std::size_t i = 0; i < values.size(); ++i)
  {
    run = i > 0 && values[i] == values[i - 1] ? run + 1 : 1;
    if (run > best_count)
    {
      best_count = run;
      best = values[i];
    }
  }
  return {best, best_count};
}

/// One page's cells: the color filling at least `share` of each, other
/// than the page's own, or 0.
[[nodiscard]] std::pair<std::vector<std::uint32_t>, std::uint32_t> page_cells(const Pixels& page, int columns, int rows)
{
  std::vector<std::uint32_t> all;
  all.reserve(page.data.size() / 16 + 1);
  for (std::size_t i = 0; i < page.data.size(); i += 16)
    all.push_back(page.data[i] | 0xFF000000u);
  const std::uint32_t background = most_common(all).first;
  std::vector<std::uint32_t> out(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows), 0);
  std::vector<std::uint32_t> cell;
  for (int r = 0; r < rows; ++r)
    for (int c = 0; c < columns; ++c)
    {
      const int x0 = c * page.width / columns;
      const int x1 = (c + 1) * page.width / columns;
      const int y0 = r * page.height / rows;
      const int y1 = (r + 1) * page.height / rows;
      cell.clear();
      for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
          cell.push_back(page.data[index_of(x, y, page.width)] | 0xFF000000u);
      const std::size_t total = cell.size();
      const auto [colour, count] = most_common(cell);
      if (count * 100 >= total * 80 && !close(colour, background))
        out[index_of(c, r, columns)] = colour;
    }
  return {std::move(out), background};
}

} // namespace deck::beamer::furniture_detail

export namespace deck::beamer
{

/// The furniture of `pages` on a `columns` by `rows` grid. A cell is
/// furniture when one color other than the page's fills most of it on at
/// least a third of the pages, since section pages and plain frames have
/// none; Focus's frame title bar shows on 3 pages of 7. The caller should
/// leave out the title page.
[[nodiscard]] Furniture furniture_of(std::span<const Pixels> pages, int columns, int rows)
{
  using namespace furniture_detail;
  Furniture out;
  out.columns = columns;
  out.rows = rows;
  out.cells.assign(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows), 0);
  std::vector<std::vector<std::uint32_t>> each;
  std::vector<std::uint32_t> backgrounds;
  for (const Pixels& p : pages)
  {
    if (p.width < columns || p.height < rows ||
        p.data.size() < static_cast<std::size_t>(p.width) * static_cast<std::size_t>(p.height))
      continue;
    auto [cells, background] = page_cells(p, columns, rows);
    each.push_back(std::move(cells));
    backgrounds.push_back(background);
  }
  if (each.empty())
    return out;
  out.background = most_common(backgrounds).first;
  std::vector<std::uint32_t> votes;
  for (std::size_t k = 0; k < out.cells.size(); ++k)
  {
    votes.clear();
    for (const auto& cells : each)
      if (cells[k] != 0)
        votes.push_back(cells[k]);
    const auto [colour, count] = most_common(votes);
    if ((count >= 2 && count * 3 >= each.size()) || (each.size() == 1 && count == 1))
      out.cells[k] = colour;
  }
  return out;
}

/// How alike two furnitures' positions are, from 0 to 1: cells that are
/// furniture in both over those in either, less a fifth when one page is
/// dark and the other light. Grids must match.
[[nodiscard]] double layout_alike(const Furniture& a, const Furniture& b)
{
  if (a.columns != b.columns || a.rows != b.rows || a.cells.size() != b.cells.size())
    return 0;
  std::size_t both = 0;
  std::size_t either = 0;
  for (std::size_t k = 0; k < a.cells.size(); ++k)
  {
    const bool x = a.cells[k] != 0;
    const bool y = b.cells[k] != 0;
    if (x && y)
      ++both;
    if (x || y)
      ++either;
  }
  double score = either == 0 ? 1.0 : static_cast<double>(both) / static_cast<double>(either);
  auto dark = [](std::uint32_t c) {
    const auto v = rgb_of_pixel(c);
    return 0.299 * v[0] + 0.587 * v[1] + 0.114 * v[2] < 128;
  };
  if (dark(a.background) != dark(b.background))
    score -= 0.2;
  return std::max(score, 0.0);
}

/// How alike two furnitures' colors are where both have furniture, from 0
/// to 1, with the backgrounds as one more cell. It tells apart themes that
/// share a layout.
[[nodiscard]] double colours_alike(const Furniture& a, const Furniture& b)
{
  if (a.cells.size() != b.cells.size())
    return 0;
  auto alike = [](std::uint32_t p, std::uint32_t q) {
    const auto x = rgb_of_pixel(p);
    const auto y = rgb_of_pixel(q);
    double distance = 0;
    for (std::size_t c = 0; c < 3; ++c)
      distance += std::abs(x[c] - y[c]);
    return 1.0 - distance / (3 * 255.0);
  };
  double sum = 0;
  std::size_t n = 0;
  for (std::size_t k = 0; k < a.cells.size(); ++k)
  {
    if (a.cells[k] == 0 || b.cells[k] == 0)
      continue;
    sum += alike(a.cells[k], b.cells[k]);
    ++n;
  }
  sum += alike(a.background, b.background);
  ++n;
  return sum / static_cast<double>(n);
}

/// A color of a reference's furniture, the color most often filling the
/// same cells in the PDF, and in how many `cells`.
struct ColourPair
{
  std::array<int, 3> reference;
  std::array<int, 3> found;
  std::size_t cells{0};
};

/// For each color of `reference`'s furniture, what most often fills the
/// same cells in `found`'s, most cells first; and the backgrounds as the
/// last pair, when they differ.
[[nodiscard]] std::vector<ColourPair> colour_pairs(const Furniture& found, const Furniture& reference)
{
  using namespace furniture_detail;
  std::vector<ColourPair> out;
  if (found.cells.size() != reference.cells.size())
    return out;
  std::map<std::uint32_t, std::map<std::uint32_t, std::size_t>> tally;
  for (std::size_t k = 0; k < found.cells.size(); ++k)
    if (found.cells[k] != 0 && reference.cells[k] != 0)
      ++tally[reference.cells[k]][found.cells[k]];
  for (const auto& [ref, counts] : tally)
  {
    const auto best = std::ranges::max_element(counts, {}, [](const auto& e) { return e.second; });
    std::size_t total = 0;
    for (const auto& [c, n] : counts)
      total += n;
    out.push_back({rgb_of_pixel(ref), rgb_of_pixel(best->first), total});
  }
  std::ranges::sort(out, std::greater{}, &ColourPair::cells);
  if (!close(found.background, reference.background))
    out.push_back({rgb_of_pixel(reference.background), rgb_of_pixel(found.background), 0});
  return out;
}

} // namespace deck::beamer

export namespace deck::beamer
{

/// The `\setbeamercolor` lines that turn a theme's colors into those a PDF
/// shows. Each theme color whose background is a pair's reference color
/// gets the found color, as does `structure` when its foreground is; the
/// backgrounds' pair sets `background canvas`.
[[nodiscard]] std::vector<std::string> recolour_lines(std::span<const ColourPair> pairs, const ResolvedColours& colours)
{
  std::vector<std::string> out;
  std::set<std::string> done;
  for (const ColourPair& p : pairs)
  {
    if (furniture_detail::close(p.reference, p.found))
      continue;
    const std::string value = rgb_colour(p.found[0], p.found[1], p.found[2]);
    if (p.cells == 0)
    { // the page itself
      if (done.insert("background canvas").second)
        out.push_back(std::format("\\setbeamercolor{{background canvas}}{{bg={}}}", value));
      continue;
    }
    for (const auto& [name, c] : colours)
      if (c.bg && furniture_detail::close(*c.bg, p.reference) && done.insert(name).second)
        out.push_back(std::format("\\setbeamercolor{{{}}}{{bg={}}}", name, value));
    // The accent, when the bars are painted in it (Madrid's are): its
    // bullets and headings follow. Other foregrounds are text on the bars.
    if (const auto it = colours.find("structure"); it != colours.end() && it->second.fg &&
                                                   furniture_detail::close(*it->second.fg, p.reference) &&
                                                   done.insert("structure fg").second)
      out.push_back(std::format("\\setbeamercolor{{structure}}{{fg={}}}", value));
  }
  return out;
}

} // namespace deck::beamer
