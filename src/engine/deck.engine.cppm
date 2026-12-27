// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine: everything that touches the outside world. The reading and
// editing modules do no I/O of their own; they are handed bytes.
//
// Third-party code stays in a few partitions: Capy, Corosio and OpenSSL in
// `:loop`, `:process` and `:fetch`, Glaze in `:settings` and `:presets`.
// `:loop` exports Capy's task type as `Task`, so other modules can await
// work without including Capy.
export module deck.engine;

// :os exports no names; it is listed because every interface partition
// must be exported from here.
export import :os;
export import :faults;
export import :files;
export import :loop;
export import :process;
export import :tools;
export import :shadow;
export import :build;
export import :folders;
export import :settings;
export import :http;
export import :fetch;
export import :tinytex;
export import :moving;
export import :presets;
