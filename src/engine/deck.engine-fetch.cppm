// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.engine:fetch
//
// The one download: a file over HTTPS, through Corosio's TLS stream on
// OpenSSL. These rules are fixed in code, not settings:
//
// 1. HTTPS only, and redirects only to HTTPS on a host the caller allows.
// 2. TLS 1.3 at least.
// 3. The certificate is checked against the system's trusted roots. On
//    macOS they come from the keychain, since OpenSSL would look where it
//    was built, not where the system keeps them.
// 4. The file's SHA-256 is worked out as it arrives, for the caller to
//    compare with the one it pins.
//
// The work is in deck.engine-io.cpp, so that importers see none of
// Corosio's, OpenSSL's or Apple's headers.

export module deck.engine:fetch;

import std;
import :http;
import :loop;

export namespace deck::engine
{

/// What a download may do.
struct FetchRules
{
  /// The hosts it may go to, for the first URL and every redirect.
  std::vector<std::string> hosts;
  std::uint64_t max_bytes{std::uint64_t{1} << 30u};
  /// For the whole download, redirects included.
  std::chrono::seconds limit{std::chrono::minutes{30}};
  /// It stops after this long without a byte.
  std::chrono::seconds idle{std::chrono::seconds{60}};
  int max_redirects{4};
  /// PEM roots trusted besides the system's, for tests.
  std::string extra_roots;
  /// Unset, `proxy_for` picks one for each host; empty means no proxy.
  std::optional<std::string> proxy;
};

/// The proxy for a download to `to`, from the environment or else the
/// system's settings. A proxy configuration script is not read, and Linux
/// has only the environment.
[[nodiscard]] std::expected<std::optional<Proxy>, std::string> proxy_for(const Url& to);

/// A file fetched. `sha256` is lower-case hex; `url` is where it finally
/// came from.
struct Fetched
{
  std::uint64_t size{0};
  std::string sha256;
  std::string url;
};

/// Called as the file arrives: bytes so far, and of how many if told.
using FetchProgress = std::function<void(std::uint64_t, std::optional<std::uint64_t>)>;

/// The SHA-256 of `bytes`, as lower-case hex.
[[nodiscard]] std::string sha256_hex(std::string_view bytes);

/// `der` (one certificate) as PEM.
[[nodiscard]] std::string pem_certificate(std::span<const unsigned char> der);

/// Fetch `url` into the file `to` under `rules`, on the loop that awaits
/// this, or say why not. A failure removes what it wrote, and a stop
/// request ends it. `progress` is called on the loop's thread.
[[nodiscard]] Task<std::expected<Fetched, std::string>> fetch_task(std::string url, std::filesystem::path to,
                                                                   FetchRules rules, FetchProgress progress = {});

/// `fetch_task` on a loop of its own; a stop request on `stop` ends it.
[[nodiscard]] std::expected<Fetched, std::string> fetch(std::string_view url, const std::filesystem::path& to,
                                                        const FetchRules& rules, const FetchProgress& progress = {},
                                                        std::stop_token stop = {});

} // namespace deck::engine
