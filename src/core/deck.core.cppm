// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.core: what every backend shares. No third-party code, and no I/O
// except :diagnose's lines on stderr.
export module deck.core;

export import :config;
export import :source;
export import :view;
export import :history;
export import :diagnose;
