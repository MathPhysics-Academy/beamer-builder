// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.pdf: PDFs read through PDFium. It gives page sizes, the text with each
// character's position, and pages drawn as pixels on a thread of their own.
//
// PDFium's C headers stay in the global module fragment; importers see only
// standard types. Coordinates are in PDF points (1/72 inch) from the page's
// top-left corner, y growing downwards, as SyncTeX measures and a window
// draws.
//
// PDFium is not thread-safe: use it from one thread at a time. In the
// window, that thread is the `Renderer`'s.
module;
// Marks messages for lupdate; the window translates them when it shows them.
#define QT_TRANSLATE_NOOP(context, text) text

// fpdfview.h includes <windows.h> on Windows, whose min and max macros
// would break std::min and std::max in the rest of this unit.
#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#endif
#include <fpdf_doc.h>
#include <fpdf_text.h>
#include <fpdfview.h>

export module deck.pdf;

import std;
import deck.core;

export namespace deck::pdf
{

struct Rect
{
  double left{0};
  double top{0};
  double right{0};
  double bottom{0};

  [[nodiscard]] bool contains(double x, double y) const { return left <= x && x <= right && top <= y && y <= bottom; }
  /// The smallest rectangle holding both.
  [[nodiscard]] Rect united(const Rect& o) const
  { return {std::min(left, o.left), std::min(top, o.top), std::max(right, o.right), std::max(bottom, o.bottom)}; }
};

struct Size
{
  double width{0};
  double height{0};
};

/// One character of a page's text.
struct Char
{
  char32_t code{0};
  Rect box;
  /// Added by PDFium between words or lines, not drawn.
  bool generated{false};
  /// The font's size in points, and its name without a subset's ABCDEF+ tag.
  double size{0};
  std::string font;
};

/// A run of characters between spaces or line ends.
struct Word
{
  std::string text; // UTF-8
  Rect box;
  /// Of its first character.
  double size{0};
  std::string font;
};

/// A named destination on a page: where a link can go to, such as each
/// bibliography entry's `cite.0@key` (biblatex with hyperref).
struct Anchor
{
  std::string name;
  /// In points from the page's top left; the top of the view it names.
  double x{0};
  double y{0};
};

/// Pixels, row by row.
struct Image
{
  int width{0};
  int height{0};
  std::vector<std::uint32_t> pixels;
  /// The page drawn, in points.
  Size page;
  /// The page's words, when the job asked for them.
  std::vector<Word> words;
  /// The named destinations on the page whose names begin `cite.`, with
  /// the words.
  std::vector<Anchor> anchors;
};

class Document
{
public:
  [[nodiscard]] static std::expected<Document, std::string> open(const std::filesystem::path& path);
  /// A PDF held in memory; the document keeps `bytes` alive.
  [[nodiscard]] static std::expected<Document, std::string> open(std::shared_ptr<const std::string> bytes);

  Document(Document&& other) noexcept
    : doc_{std::exchange(other.doc_, nullptr)}, bytes_{std::move(other.bytes_)}, opened_on_{other.opened_on_}
  {}
  Document& operator=(Document&& other) noexcept
  {
    if (this != &other)
    {
      close();
      doc_ = std::exchange(other.doc_, nullptr);
      bytes_ = std::move(other.bytes_);
      opened_on_ = other.opened_on_;
    }
    return *this;
  }
  Document(const Document&) = delete;
  Document& operator=(const Document&) = delete;
  ~Document() { close(); }

  [[nodiscard]] int pages() const
  {
    in_use();
    return FPDF_GetPageCount(doc_);
  }
  /// Page `index` counts from 0.
  [[nodiscard]] Size size(int index) const;
  [[nodiscard]] std::vector<Char> chars(int index) const;
  /// The named destinations on page `index` whose names begin with
  /// `prefix`, in the document's order.
  [[nodiscard]] std::vector<Anchor> anchors(int index, std::string_view prefix) const;
  /// The page drawn `width` pixels wide (height to scale), on white, as
  /// 32-bit pixels, row by row, BGRA in memory.
  [[nodiscard]] Image render(int index, int width) const;

private:
  Document(FPDF_DOCUMENT doc, std::shared_ptr<const std::string> bytes) : doc_{doc}, bytes_{std::move(bytes)} {}
  void close()
  {
    if (doc_ != nullptr)
      FPDF_CloseDocument(doc_);
    doc_ = nullptr;
    bytes_.reset();
  }
  /// PDFium is not safe across threads, so a document is used only on the
  /// thread that opened it, and only while it is open.
  void in_use() const
  {
    require(doc_ != nullptr && std::this_thread::get_id() == opened_on_,
            "a PDF document is used open, on the thread that opened it");
  }
  FPDF_DOCUMENT doc_{nullptr};
  /// What a document opened from memory reads from.
  std::shared_ptr<const std::string> bytes_;
  std::thread::id opened_on_{std::this_thread::get_id()};
};

/// Split characters into words at spaces and line ends.
[[nodiscard]] std::vector<Word> words(std::span<const Char> chars);

/// One page to draw.
struct RenderJob
{
  /// Which view asked. A newer job for the same slot replaces one not yet
  /// started; lower slots are drawn first (the slide before thumbnails).
  std::uint64_t slot{0};
  std::shared_ptr<const std::string> pdf;
  /// From 0.
  int page{0};
  /// In pixels; the height follows the page.
  int width{0};
  /// Read the page's words too (`Image::words`).
  bool words{false};
};

/// A thread that draws pages. While it runs, it is the only user of PDFium
/// that the window has. The last PDF it opened stays open for the next job.
class Renderer
{
public:
  /// Called on the renderer's thread with each job and its image, empty
  /// when the page could not be drawn.
  using Done = std::function<void(const RenderJob&, Image)>;

  explicit Renderer(Done done);
  Renderer(const Renderer&) = delete;
  Renderer& operator=(const Renderer&) = delete;
  /// Finishes the job in progress; drops the rest.
  ~Renderer() = default;

  void request(RenderJob job);
  /// Drop a slot's job if it has not started.
  void cancel(std::uint64_t slot);
  /// Finishes the job in progress and drops the rest. Jobs requested after
  /// this are never drawn.
  void stop();

private:
  void loop(const std::stop_token& stop);

  Done done_;
  std::mutex mutex_;
  std::condition_variable_any wake_;
  std::map<std::uint64_t, RenderJob> pending_;
  // Last, so it starts after the rest exists and stops before it goes.
  std::jthread thread_;
};

} // namespace deck::pdf

namespace deck::pdf
{

namespace
{

void init_once()
{
  static std::once_flag once;
  std::call_once(once, [] {
    FPDF_LIBRARY_CONFIG config{};
    config.version = 2;
    FPDF_InitLibraryWithConfig(&config);
  });
}

void append_utf8(std::string& out, char32_t c)
{
  const auto u = static_cast<std::uint32_t>(c);
  auto byte = [&](std::uint32_t b) { out.push_back(static_cast<char>(b)); };
  if (u < 0x80)
  {
    byte(u);
  }
  else if (u < 0x800)
  {
    byte(0xC0u | (u >> 6u));
    byte(0x80u | (u & 0x3Fu));
  }
  else if (u < 0x10000)
  {
    byte(0xE0u | (u >> 12u));
    byte(0x80u | ((u >> 6u) & 0x3Fu));
    byte(0x80u | (u & 0x3Fu));
  }
  else
  {
    byte(0xF0u | (u >> 18u));
    byte(0x80u | ((u >> 12u) & 0x3Fu));
    byte(0x80u | ((u >> 6u) & 0x3Fu));
    byte(0x80u | (u & 0x3Fu));
  }
}

/// A page, closed when it goes.
struct Page
{
  FPDF_PAGE page{nullptr};
  FPDF_TEXTPAGE text{nullptr};
  Page(FPDF_DOCUMENT doc, int index) : page{FPDF_LoadPage(doc, index)} {}
  ~Page()
  {
    if (text != nullptr)
      FPDFText_ClosePage(text);
    if (page != nullptr)
      FPDF_ClosePage(page);
  }
  Page(const Page&) = delete;
  Page& operator=(const Page&) = delete;
};

} // namespace

std::expected<Document, std::string> Document::open(const std::filesystem::path& path)
{
  init_once();
  const std::string name = path.string();
  FPDF_DOCUMENT doc = FPDF_LoadDocument(name.c_str(), nullptr);
  if (doc == nullptr)
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "{}: cannot open (PDFium error {})"), name, FPDF_GetLastError()));
  return Document{doc, nullptr};
}

std::expected<Document, std::string> Document::open(std::shared_ptr<const std::string> bytes)
{
  init_once();
  if (!bytes)
    return std::unexpected(std::string{"no PDF"});
  FPDF_DOCUMENT doc = FPDF_LoadMemDocument64(bytes->data(), bytes->size(), nullptr);
  if (doc == nullptr)
    return std::unexpected(
      std::format(QT_TRANSLATE_NOOP("Messages", "cannot open the PDF (PDFium error {})"), FPDF_GetLastError()));
  return Document{doc, std::move(bytes)};
}

Size Document::size(int index) const
{
  in_use();
  FS_SIZEF s{};
  if (FPDF_GetPageSizeByIndexF(doc_, index, &s) == 0)
    return {};
  return {s.width, s.height};
}

std::vector<Char> Document::chars(int index) const
{
  in_use();
  std::vector<Char> out;
  Page p{doc_, index};
  if (p.page == nullptr)
    return out;
  p.text = FPDFText_LoadPage(p.page);
  if (p.text == nullptr)
    return out;
  const double height = FPDF_GetPageHeightF(p.page);
  const int n = FPDFText_CountChars(p.text);
  out.reserve(static_cast<std::size_t>(std::max(n, 0)));
  for (int i = 0; i < n; ++i)
  {
    Char c;
    c.code = static_cast<char32_t>(FPDFText_GetUnicode(p.text, i));
    c.generated = FPDFText_IsGenerated(p.text, i) == 1;
    double left = 0;
    double right = 0;
    double bottom = 0;
    double top = 0;
    if (FPDFText_GetCharBox(p.text, i, &left, &right, &bottom, &top) != 0)
      c.box = {left, height - top, right, height - bottom};
    if (!c.generated)
    {
      c.size = FPDFText_GetFontSize(p.text, i);
      std::array<char, 128> name{};
      int flags = 0;
      const unsigned long got =
        FPDFText_GetFontInfo(p.text, i, name.data(), static_cast<unsigned long>(name.size()), &flags);
      if (got > 1 && got <= name.size())
      {
        std::string_view font{name.data(), got - 1}; // less its NUL
        // A subset's tag: six capitals and a plus.
        if (font.size() > 7 && font[6] == '+')
          font.remove_prefix(7);
        c.font = font;
      }
    }
    out.push_back(std::move(c));
  }
  return out;
}

Image Document::render(int index, int width) const
{
  in_use();
  Image out;
  Page p{doc_, index};
  if (p.page == nullptr || width <= 0)
    return out;
  const double w = FPDF_GetPageWidthF(p.page);
  const double h = FPDF_GetPageHeightF(p.page);
  if (w <= 0 || h <= 0)
    return out;
  out.page = {w, h};
  out.width = width;
  out.height = std::max(1, static_cast<int>(std::lround(h * width / w)));
  out.pixels.assign(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height), 0xFFFFFFFFu);
  FPDF_BITMAP bitmap = FPDFBitmap_CreateEx(out.width, out.height, FPDFBitmap_BGRA, out.pixels.data(), out.width * 4);
  if (bitmap == nullptr)
    return {};
  FPDF_RenderPageBitmap(bitmap, p.page, 0, 0, out.width, out.height, 0, FPDF_ANNOT);
  FPDFBitmap_Destroy(bitmap);
  return out;
}

std::vector<Anchor> Document::anchors(int index, std::string_view prefix) const
{
  in_use();
  std::vector<Anchor> out;
  const double height = size(index).height;
  const FPDF_DWORD count = FPDF_CountNamedDests(doc_);
  for (FPDF_DWORD i = 0; i < count; ++i)
  {
    long length = 0;
    // The first call says how long the name is, in bytes of UTF-16LE.
    if (FPDF_GetNamedDest(doc_, static_cast<int>(i), nullptr, &length) == nullptr || length <= 2)
      continue;
    std::vector<unsigned short> name(static_cast<std::size_t>(length) / 2 + 1, 0);
    FPDF_DEST dest = FPDF_GetNamedDest(doc_, static_cast<int>(i), name.data(), &length);
    if (dest == nullptr || FPDFDest_GetDestPageIndex(doc_, dest) != index)
      continue;
    std::string utf8;
    for (const unsigned short c : name)
    {
      if (c == 0)
        break;
      if (c > 0x7f)
      { // names of anchors are ASCII; others are not ours
        utf8.clear();
        break;
      }
      utf8 += static_cast<char>(c);
    }
    if (!utf8.starts_with(prefix))
      continue;
    FPDF_BOOL has_x = 0;
    FPDF_BOOL has_y = 0;
    FPDF_BOOL has_zoom = 0;
    FS_FLOAT x = 0;
    FS_FLOAT y = 0;
    FS_FLOAT zoom = 0;
    if (FPDFDest_GetLocationInPage(dest, &has_x, &has_y, &has_zoom, &x, &y, &zoom) == 0 || has_y == 0)
      continue;
    out.push_back({std::move(utf8), has_x != 0 ? static_cast<double>(x) : 0.0, height - static_cast<double>(y)});
  }
  return out;
}

std::vector<Word> words(std::span<const Char> chars)
{
  std::vector<Word> out;
  std::optional<Word> current;
  auto flush = [&] {
    if (current && !current->text.empty())
      out.push_back(std::move(*current));
    current.reset();
  };
  for (const Char& c : chars)
  {
    const bool gap = c.generated || c.code == U' ' || c.code == U'\r' || c.code == U'\n' || c.code == U'\t' ||
                     c.code == 0xA0 || c.code == 0xFFFE || c.code == 0;
    if (gap)
    {
      flush();
      continue;
    }
    if (!current)
      current = Word{{}, c.box, c.size, c.font};
    append_utf8(current->text, c.code);
    current->box = current->box.united(c.box);
  }
  flush();
  return out;
}

Renderer::Renderer(Done done) : done_{std::move(done)}, thread_{[this](const std::stop_token& stop) { loop(stop); }} {}

void Renderer::request(RenderJob job)
{
  {
    const std::scoped_lock lock{mutex_};
    pending_.insert_or_assign(job.slot, std::move(job));
  }
  wake_.notify_one();
}

void Renderer::cancel(std::uint64_t slot)
{
  const std::scoped_lock lock{mutex_};
  pending_.erase(slot);
}

void Renderer::stop()
{
  thread_.request_stop();
  if (thread_.joinable())
    thread_.join();
}

void Renderer::loop(const std::stop_token& stop)
{
  // Every PDFium call of the renderer happens on this thread, the closing
  // of the last document included.
  std::shared_ptr<const std::string> open_bytes;
  std::optional<Document> doc;
  while (true)
  {
    RenderJob job;
    {
      std::unique_lock lock{mutex_};
      if (!wake_.wait(lock, stop, [&] { return !pending_.empty(); }))
        return;
      auto first = pending_.begin();
      job = std::move(first->second);
      pending_.erase(first);
    }
    if (job.pdf != open_bytes)
    {
      doc.reset();
      open_bytes = job.pdf;
      if (auto opened = Document::open(job.pdf))
        doc = std::move(*opened);
    }
    Image image;
    if (doc && job.page >= 0 && job.page < doc->pages())
    {
      image = doc->render(job.page, job.width);
      if (job.words && !image.pixels.empty())
      {
        image.words = words(doc->chars(job.page));
        image.anchors = doc->anchors(job.page, "cite.");
      }
    }
    done_(job, std::move(image));
  }
}

} // namespace deck::pdf
