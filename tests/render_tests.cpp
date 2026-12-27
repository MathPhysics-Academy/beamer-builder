// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Drawing pages on the renderer's thread (deck.pdf): where pixels land, the
// order jobs run in, canceling, and pages that do not exist.

import std;
import deck.pdf;
import deck.test;

using namespace std::chrono_literals;
using deck::pdf::Image;
using deck::pdf::RenderJob;
using deck::test::check;

namespace
{

/// A PDF of one page, 100 × 50 points, whose left half is blue, with a
/// correct cross-reference table.
std::string half_blue_pdf()
{
  const std::string content = "0 0 1 rg 0 0 50 50 re f\n";
  const std::vector<std::string> objects{
    "<< /Type /Catalog /Pages 2 0 R >>",
    "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
    "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 50] /Contents 4 0 R >>",
    std::format("<< /Length {} >>\nstream\n{}endstream", content.size(), content),
  };
  std::string out = "%PDF-1.4\n";
  std::vector<std::size_t> offsets;
  for (std::size_t i = 0; i < objects.size(); ++i)
  {
    offsets.push_back(out.size());
    out += std::format("{} 0 obj\n{}\nendobj\n", i + 1, objects[i]);
  }
  const std::size_t xref = out.size();
  out += std::format("xref\n0 {}\n0000000000 65535 f \n", objects.size() + 1);
  for (const std::size_t o : offsets)
    out += std::format("{:010} 00000 n \n", o);
  out += std::format("trailer\n<< /Size {} /Root 1 0 R >>\nstartxref\n{}\n%%EOF\n", objects.size() + 1, xref);
  return out;
}

/// The pixel at (x, y), BGRA in memory, as 0xAARRGGBB.
std::uint32_t at(const Image& im, int x, int y)
{ return im.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(im.width) + static_cast<std::size_t>(x)]; }

struct Drawn
{
  std::uint64_t slot{0};
  int page{0};
  Image image;
};

/// What a renderer drew, in order. The first job can be held until
/// released, so later ones queue up behind it.
class Recorder
{
public:
  void operator()(const RenderJob& job, Image image)
  {
    std::unique_lock lock{mutex_};
    drawn_.push_back({job.slot, job.page, std::move(image)});
    changed_.notify_all();
    changed_.wait(lock, [&] { return released_; });
  }
  void release()
  {
    {
      const std::scoped_lock lock{mutex_};
      released_ = true;
    }
    changed_.notify_all();
  }
  /// Wait until `n` jobs are drawn.
  std::vector<Drawn> wait(std::size_t n, std::chrono::milliseconds limit = 30s)
  {
    std::unique_lock lock{mutex_};
    changed_.wait_for(lock, limit, [&] { return drawn_.size() >= n; });
    return drawn_;
  }

private:
  std::mutex mutex_;
  std::condition_variable changed_;
  std::vector<Drawn> drawn_;
  bool released_{false};
};

} // namespace

int main()
{
  const auto pdf = std::make_shared<const std::string>(half_blue_pdf());

  // Opened from memory, drawn directly.
  {
    // Its only owner is the document.
    auto doc = deck::pdf::Document::open(std::make_shared<const std::string>(half_blue_pdf()));
    check(doc.has_value(), doc ? "opened" : doc.error());
    if (doc)
    {
      check(doc->pages() == 1, "one page");
      const Image im = doc->render(0, 200);
      check(im.width == 200 && im.height == 100, "drawn at the width asked, to scale");
      check(im.page.width == 100 && im.page.height == 50, "the page size in points");
      if (!im.pixels.empty())
      {
        check(at(im, 10, 50) == 0xFF0000FFu, "the left half is blue");
        check(at(im, 190, 50) == 0xFFFFFFFFu, "the right half is white");
      }
    }
    check(!deck::pdf::Document::open(std::make_shared<const std::string>("not a pdf")),
          "bytes that are no PDF are refused");
  }

  // On the renderer's thread: hold the first job, queue the rest.
  Recorder rec;
  {
    deck::pdf::Renderer renderer{std::ref(rec)};
    renderer.request({5, pdf, 0, 40});
    check(rec.wait(1).size() == 1, "the first job is drawn");
    renderer.request({9, pdf, 0, 30}); // a thumbnail
    renderer.request({3, pdf, 0, 10}); // replaced before it starts
    renderer.request({3, pdf, 0, 20});
    renderer.request({7, pdf, 4, 20}); // no such page
    renderer.request({8, pdf, 0, 20});
    renderer.cancel(8);
    rec.release();
    const auto drawn = rec.wait(4);
    check(drawn.size() == 4, "every job left is drawn");
    if (drawn.size() == 4)
    {
      check(drawn[1].slot == 3 && drawn[2].slot == 7 && drawn[3].slot == 9, "lower slots first");
      check(drawn[1].image.width == 20, "the newer job for a slot replaces the older");
      check(drawn[2].image.pixels.empty(), "a page that does not exist draws nothing");
      check(drawn[3].image.width == 30 && at(drawn[3].image, 2, 7) == 0xFF0000FFu, "a thumbnail is drawn");
    }
    check(rec.wait(5, 300ms).size() == 4, "a canceled job is not drawn");
  }
  return deck::test::finish();
}
