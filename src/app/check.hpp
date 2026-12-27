// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// `beamer-builder --check`: whether an installed copy carries what it
// needs.
#pragma once

namespace deck::app
{

/// Checks the running copy of the app, writing one line a check to
/// standard output; 0 when every check passed, 1 when one failed. Run
/// once the application object exists, before any window.
int check_installed();

} // namespace deck::app
