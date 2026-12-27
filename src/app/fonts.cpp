// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

#include "fonts.hpp"

#if defined(__APPLE__)
#include <ApplicationServices/ApplicationServices.h>
#include <CoreText/CoreText.h>
#endif

#include <chrono>
#include <memory>
#include <mutex>
#include <set>
#include <utility>

namespace deck::app::fonts
{

#if defined(__APPLE__)

namespace
{

/// A CoreFoundation object released when it goes.
template<class T>
  requires std::is_pointer_v<T>
struct Owned
{
  T ref{nullptr};
  explicit Owned(T r) : ref{r} {}
  Owned(const Owned&) = delete;
  Owned& operator=(const Owned&) = delete;
  ~Owned()
  {
    if (ref != nullptr)
      CFRelease(ref);
  }
};

Owned<CFStringRef> cf(const std::string& s)
{ return Owned<CFStringRef>{CFStringCreateWithCString(nullptr, s.c_str(), kCFStringEncodingUTF8)}; }

/// A descriptor for `name` by family or full name, and the descriptors that
/// match it, downloadable ones included when `download` is set.
Owned<CTFontDescriptorRef> descriptor(const std::string& name, CFStringRef key, bool download)
{
  const Owned<CFStringRef> value = cf(name);
  const Owned<CFMutableDictionaryRef> attributes{
    CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks)};
  CFDictionarySetValue(attributes.ref, key, value.ref);
  if (download)
    CFDictionarySetValue(attributes.ref, kCTFontDownloadableAttribute, kCFBooleanTrue);
  return Owned<CTFontDescriptorRef>{CTFontDescriptorCreateWithAttributes(attributes.ref)};
}

/// Whether the system knows `name` by `key` among the fonts it can download.
bool offered_as(const std::string& name, CFStringRef key)
{
  const Owned<CTFontDescriptorRef> d = descriptor(name, key, true);
  const void* keys[] = {key};
  const Owned<CFSetRef> mandatory{CFSetCreate(nullptr, keys, 1, &kCFTypeSetCallBacks)};
  const Owned<CFArrayRef> found{CTFontDescriptorCreateMatchingFontDescriptors(d.ref, mandatory.ref)};
  return found.ref != nullptr && CFArrayGetCount(found.ref) > 0;
}

std::string text_of(CFStringRef s)
{
  const CFIndex length = CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8) + 1;
  std::string out(static_cast<std::size_t>(length), '\0');
  if (!CFStringGetCString(s, out.data(), length, kCFStringEncodingUTF8))
    return {};
  out.resize(std::char_traits<char>::length(out.c_str()));
  return out;
}

/// Installed faces by PostScript name in `faces`, and by family and full
/// name in `others`. Read from the system's list, because looking up a
/// downloadable font starts its download and shows macOS's offer.
struct Installed
{
  std::set<std::string> faces;
  std::set<std::string> others;
};

Installed read_installed()
{
  Installed out;
  const Owned<CTFontCollectionRef> all{CTFontCollectionCreateFromAvailableFonts(nullptr)};
  if (all.ref == nullptr)
    return out;
  const Owned<CFArrayRef> fonts{CTFontCollectionCreateMatchingFontDescriptors(all.ref)};
  if (fonts.ref == nullptr)
    return out;
  for (CFIndex i = 0; i < CFArrayGetCount(fonts.ref); ++i)
  {
    const auto f = static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(fonts.ref, i));
    const Owned<CFTypeRef> face{CTFontDescriptorCopyAttribute(f, kCTFontNameAttribute)};
    const Owned<CFTypeRef> family{CTFontDescriptorCopyAttribute(f, kCTFontFamilyNameAttribute)};
    const Owned<CFTypeRef> full{CTFontDescriptorCopyAttribute(f, kCTFontDisplayNameAttribute)};
    if (face.ref != nullptr)
      out.faces.insert(text_of(static_cast<CFStringRef>(face.ref)));
    if (family.ref != nullptr)
      out.others.insert(text_of(static_cast<CFStringRef>(family.ref)));
    if (full.ref != nullptr)
      out.others.insert(text_of(static_cast<CFStringRef>(full.ref)));
  }
  return out;
}

/// The list, cached for a few seconds or until a download ends. Reading it
/// takes a fifth of a second and a deck asks about several names at once.
struct Kept
{
  std::mutex lock;
  Installed fonts;
  std::chrono::steady_clock::time_point read_at;
  bool stale{true};
};

Kept& kept()
{
  static Kept k;
  return k;
}

Installed installed()
{
  Kept& k = kept();
  const std::scoped_lock held{k.lock};
  const auto now = std::chrono::steady_clock::now();
  if (k.stale || now - k.read_at > std::chrono::seconds{3})
  {
    k.fonts = read_installed();
    k.read_at = now;
    k.stale = false;
  }
  return k.fonts;
}

void forget_installed()
{
  Kept& k = kept();
  const std::scoped_lock held{k.lock};
  k.stale = true;
}

} // namespace

bool downloadable(const std::string& name)
{
  const Installed here = installed();
  // The face of that exact name first. STHeiti's Light and Regular faces
  // download separately, so the family can be present while the Regular
  // face XeLaTeX wants is missing.
  if (here.faces.contains(name))
    return false;
  if (offered_as(name, kCTFontNameAttribute))
    return true;
  if (here.others.contains(name))
    return false;
  for (const CFStringRef key : {kCTFontFamilyNameAttribute, kCTFontNameAttribute, kCTFontDisplayNameAttribute})
    if (offered_as(name, key))
      return true;
  return false;
}

namespace
{

/// Callbacks for a request: progress, then `done` with an error, or empty
/// on success.
struct DownloadCalls
{
  std::function<void(double)> progress;
  std::function<void(std::string)> done;
  std::string failed;
};

/// Handles one report from the system about a request. At the end,
/// `calls` is told and deleted.
void matching_said(DownloadCalls* calls, CTFontDescriptorMatchingState state, CFDictionaryRef said)
{
  switch (state)
  {
    case kCTFontDescriptorMatchingDownloading:
    {
      double percent = 0;
      if (const auto n = static_cast<CFNumberRef>(CFDictionaryGetValue(said, kCTFontDescriptorMatchingPercentage));
          n != nullptr)
        CFNumberGetValue(n, kCFNumberDoubleType, &percent);
      if (calls->progress)
        calls->progress(percent / 100);
      break;
    }
    case kCTFontDescriptorMatchingDidFailWithError:
    {
      const auto error =
        static_cast<CFErrorRef>(const_cast<void*>(CFDictionaryGetValue(said, kCTFontDescriptorMatchingError)));
      const Owned<CFStringRef> why{error != nullptr ? CFErrorCopyDescription(error) : nullptr};
      calls->failed = why.ref != nullptr ? text_of(why.ref) : std::string{"the download failed"};
      break;
    }
    case kCTFontDescriptorMatchingDidFinish:
    {
      forget_installed();
      const std::unique_ptr<DownloadCalls> owned{calls};
      if (owned->done)
        owned->done(owned->failed);
      break;
    }
    default:
      break;
  }
}

/// Asks the system to download `names`, each by face name where one is
/// offered, otherwise or with `by_family` by its family.
void request(const std::vector<std::string>& names, bool by_family, std::function<void(double)> progress,
             std::function<void(std::string)> done)
{
  const Owned<CFMutableArrayRef> wanted{CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks)};
  for (const std::string& n : names)
  {
    const CFStringRef key =
      !by_family && offered_as(n, kCTFontNameAttribute) ? kCTFontNameAttribute : kCTFontFamilyNameAttribute;
    const Owned<CTFontDescriptorRef> d = descriptor(n, key, true);
    CFArrayAppendValue(wanted.ref, d.ref);
  }
  // Held by the handler, which the system calls on a queue of its own
  // until it says the matching is over.
  auto* calls = new DownloadCalls{std::move(progress), std::move(done), {}};
  const bool started = CTFontDescriptorMatchFontDescriptorsWithProgressHandler(
    wanted.ref, nullptr, ^bool(CTFontDescriptorMatchingState state, CFDictionaryRef said) {
      matching_said(calls, state, said);
      return true;
    });
  if (!started)
  {
    const std::unique_ptr<DownloadCalls> owned{calls};
    if (owned->done)
      owned->done("the system would not download them");
  }
}

} // namespace

void download(const std::vector<std::string>& names, std::function<void(double)> progress,
              std::function<void(std::string)> done)
{
  request(names, false, progress, [names, progress, done = std::move(done)](std::string failed) {
    // A face asked for by name can come back missing with no error. It is
    // asked for again by family, as Font Book does.
    std::vector<std::string> missing;
    if (failed.empty())
    {
      const Installed here = installed();
      for (const std::string& n : names)
        if (!here.faces.contains(n) && offered_as(n, kCTFontNameAttribute))
          missing.push_back(n);
    }
    if (missing.empty())
    {
      if (done)
        done(std::move(failed));
      return;
    }
    request(missing, true, progress, done);
  });
}

bool offer_showing()
{
  const Owned<CFArrayRef> windows{
    CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID)};
  if (windows.ref == nullptr)
    return false;
  for (CFIndex i = 0; i < CFArrayGetCount(windows.ref); ++i)
  {
    const auto w = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(windows.ref, i));
    const auto owner = static_cast<CFStringRef>(CFDictionaryGetValue(w, kCGWindowOwnerName));
    // The agent that shows the download offer and its progress.
    if (owner != nullptr && text_of(owner) == "FontRegistryUIAgent")
      return true;
  }
  return false;
}

#else

bool downloadable(const std::string&) { return false; }

void download(const std::vector<std::string>&, std::function<void(double)>, std::function<void(std::string)> done)
{
  if (done)
    done("there is nothing to download fonts with here");
}

bool offer_showing() { return false; }

#endif

} // namespace deck::app::fonts
