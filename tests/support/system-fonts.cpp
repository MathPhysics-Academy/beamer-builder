// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// Whether a font is installed, for tests that build decks with the system's
// fonts. On macOS, TeX asking for a font that is downloadable but not
// installed brings up the system's offer, and the build waits for an answer,
// so the tests ask here first and skip. The system's font list answers without
// offering anything. Elsewhere every font counts as installed, since a missing
// one stops TeX at once.

#if defined(__APPLE__)

#include <CoreText/CoreText.h>

#include <set>
#include <string>

namespace
{

std::string text_of(CFTypeRef value)
{
  if (value == nullptr || CFGetTypeID(value) != CFStringGetTypeID())
    return {};
  const auto s = static_cast<CFStringRef>(value);
  const CFIndex length = CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8) + 1;
  std::string out(static_cast<std::size_t>(length), '\0');
  if (!CFStringGetCString(s, out.data(), length, kCFStringEncodingUTF8))
    return {};
  out.resize(std::char_traits<char>::length(out.c_str()));
  return out;
}

/// Each installed face's own (PostScript) name, its family's and its full
/// name: a deck names a font by any of them.
std::set<std::string> read_names()
{
  std::set<std::string> names;
  CTFontCollectionRef all = CTFontCollectionCreateFromAvailableFonts(nullptr);
  if (all == nullptr)
    return names;
  CFArrayRef fonts = CTFontCollectionCreateMatchingFontDescriptors(all);
  if (fonts != nullptr)
  {
    for (CFIndex i = 0; i < CFArrayGetCount(fonts); ++i)
    {
      const auto f = static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(fonts, i));
      for (const CFStringRef key : {kCTFontNameAttribute, kCTFontFamilyNameAttribute, kCTFontDisplayNameAttribute})
      {
        CFTypeRef value = CTFontDescriptorCopyAttribute(f, key);
        if (value == nullptr)
          continue;
        names.insert(text_of(value));
        CFRelease(value);
      }
    }
    CFRelease(fonts);
  }
  CFRelease(all);
  return names;
}

} // namespace

extern "C" int deck_test_font_installed(const char* name)
{
  static const std::set<std::string> names = read_names();
  return names.contains(name) ? 1 : 0;
}

#else

extern "C" int deck_test_font_installed(const char*) { return 1; }

#endif
