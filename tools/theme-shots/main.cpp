// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// theme-shots makes the preview pictures of each starter theme that the app
// carries in resources/theme-previews. A developer runs it once with TeX, so
// the theme grid shows at once instead of waiting on the user's TeX.
//
//   theme-shots <out folder> [--tex-dir <folder>]
//
// For each theme in `beamer::starter_themes`, wide and standard, it builds
// the small deck `session::theme_preview` makes. The title page and a list
// frame become <theme>-<169|43>-<1|2>.png at `width` pixels, the default
// theme named "default". The last page is a plain frame in every theme, where
// metropolis's second page is a section page, so it becomes the small
// <theme>-<169|43>-frame.png that a PDF's furniture is compared against.
#include <QGuiApplication>
#include <QImage>

#include <cstring>

import std;
import deck.beamer;
import deck.compile;
import deck.engine;
import deck.pdf;
import deck.session;

namespace fs = std::filesystem;

namespace
{

/// Wide enough to stay sharp as a large preview on a high-density
/// screen (280 points at 2x is 560 pixels) and as a tile.
constexpr int width = 960;

/// Write `im` as the PNG `file`; whether it was written.
bool write_png(const deck::pdf::Image& im, const fs::path& file)
{
  QImage image(im.width, im.height, QImage::Format_ARGB32);
  const auto row = static_cast<std::size_t>(im.width);
  for (int y = 0; y < im.height; ++y)
    std::memcpy(image.scanLine(y), im.pixels.data() + static_cast<std::size_t>(y) * row, row * sizeof(std::uint32_t));
  return image.convertToFormat(QImage::Format_RGB32).save(QString::fromStdString(file.string()), "PNG", 9);
}

/// The path <out>/<name>-<169|43>-<which>.png, where `which` is a page
/// number or "frame".
fs::path picture(const fs::path& out, const std::string& name, bool wide, std::string_view which)
{ return out / std::format("{}-{}-{}.png", name, wide ? "169" : "43", which); }

/// Write the PDF's first two pages if `pages` is set, and its last page as
/// the frame picture if `frame` is set. Returns how many failed.
int write_pages(const fs::path& out, const fs::path& pdf, const std::string& name, bool wide, bool pages, bool frame)
{
  auto doc = deck::pdf::Document::open(pdf);
  if (!doc)
  {
    std::println(std::cerr, "{}: {}", name, doc.error());
    return 1;
  }
  int failed = 0;
  std::vector<std::pair<int, std::string>> wanted;
  if (pages)
    for (int page = 0; page < 2 && page < doc->pages(); ++page)
      wanted.emplace_back(page, std::to_string(page + 1));
  if (frame && doc->pages() > 1)
    wanted.emplace_back(doc->pages() - 1, "frame");
  for (const auto& [page, suffix] : wanted)
  {
    // The frame picture is only measured, never shown, so it can be small.
    const deck::pdf::Image im = doc->render(page, suffix == "frame" ? 320 : width);
    const fs::path file = picture(out, name, wide, suffix);
    if (!write_png(im, file))
    {
      std::println(std::cerr, "{}: not written", file.string());
      ++failed;
      continue;
    }
    std::println("{}", file.filename().string());
  }
  return failed;
}

/// Whether the picture exists. Existing pictures are kept because remaking
/// one changes it, if only through the title page's date.
bool made_already(const fs::path& out, const std::string& name, bool wide, std::string_view which = "2")
{
  std::error_code ec;
  return fs::exists(picture(out, name, wide, which), ec);
}

/// Make the missing pictures of each starter theme; returns how many failed.
int shoot_themes(const fs::path& out, const fs::path& cache, const deck::compile::Options& opt, bool wide)
{
  int failed = 0;
  for (const std::string_view theme : deck::beamer::starter_themes)
  {
    const std::string name = theme.empty() ? "default" : std::string{theme};
    const bool pages = !made_already(out, name, wide);
    const bool frame = !made_already(out, name, wide, "frame");
    if (!pages && !frame)
      continue;
    // Full runs, so a footer's "1 / 3" is right.
    auto made = deck::session::theme_preview(cache, opt, std::string{theme}, wide, {}, 3, DECK_SOURCE_TEMPLATES);
    if (!made)
    {
      std::println(std::cerr, "{} ({}): {}", name, wide ? "16:9" : "4:3", made.error());
      ++failed;
      continue;
    }
    failed += write_pages(out, *made, name, wide, pages, frame);
  }
  return failed;
}

/// Make the missing first-page pictures of the deck templates, each built as
/// New Deck makes it; returns how many failed.
int shoot_templates(const fs::path& out, const fs::path& cache, const deck::compile::Options& opt, bool wide)
{
  int failed = 0;
  for (const deck::session::DeckTemplate& t : deck::session::deck_templates)
  {
    const std::string name = std::format("template-{}", t.id);
    if (made_already(out, name, wide))
      continue;
    const fs::path folder = cache / std::format("{}-{}", name, wide ? "169" : "43");
    auto root =
      deck::session::create_deck_from_template(folder, DECK_SOURCE_TEMPLATES, t.id, "Your talk", "Your name", wide);
    if (!root)
    {
      std::println(std::cerr, "{}: {}", name, root.error());
      ++failed;
      continue;
    }
    const deck::beamer::Deck d = deck::beamer::load(*root, deck::engine::read_or_none);
    deck::compile::Options o = opt;
    o.folder = folder / "build";
    auto built = deck::compile::build(d, deck::beamer::outline(d), {}, o);
    if (!built || !built->run.pdf)
    {
      std::println(std::cerr, "{}: not built", name);
      ++failed;
      continue;
    }
    failed += write_pages(out, *built->run.pdf, name, wide, true, false);
  }
  return failed;
}

/// Run the tool and return its exit status.
int run_tool(int argc, char** argv)
{
  QGuiApplication app{argc, argv};
  if (argc < 2)
  {
    std::println(std::cerr, "usage: theme-shots <out folder> [--tex-dir <folder>]");
    return 2;
  }
  const fs::path out{argv[1]};
  deck::compile::Options opt;
  for (int i = 2; i + 1 < argc; i += 2)
    if (std::string_view{argv[i]} == "--tex-dir")
      opt.tools.chosen.emplace_back(argv[i + 1]);
  std::error_code ec;
  fs::create_directories(out, ec);
  const fs::path cache = fs::temp_directory_path() / "beamer-builder-theme-shots";
  fs::remove_all(cache, ec);
  int failed = 0;
  for (const bool wide : {true, false})
  {
    failed += shoot_themes(out, cache, opt, wide);
    failed += shoot_templates(out, cache, opt, wide);
  }
  return failed == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
  try
  {
    return run_tool(argc, argv);
  }
  catch (const std::exception& e)
  {
    std::println(std::cerr, "theme-shots: {}", e.what());
    return 1;
  }
}
