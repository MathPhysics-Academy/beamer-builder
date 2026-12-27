// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

#pragma once
// Fonts macOS downloads on demand. When TeX asks for one, macOS offers to
// download it, one font at a time, and the build waits; the app asks first.
// On other systems there is nothing to download.

#include <functional>
#include <string>
#include <vector>

namespace deck::app::fonts
{

/// Whether a font, by family or full name, is not installed but the
/// system can download it.
[[nodiscard]] bool downloadable(const std::string& name);

/// Download `names` together. `progress` (0 to 1) and then `done` (empty,
/// or why it failed) are called on another thread.
void download(const std::vector<std::string>& names, std::function<void(double)> progress,
              std::function<void(std::string)> done);

/// Whether macOS's font download offer or its progress is on screen, which
/// means TeX is waiting on the person, not stuck.
[[nodiscard]] bool offer_showing();

} // namespace deck::app::fonts
