#pragma once

/// @file
/// Telemetry sent to an OpenTelemetry collector, over HTTP (RFC 0009 section 14.6).

#include <affresco/telemetry/OtlpSink.hpp>

#include <memory>
#include <string>
#include <string_view>

namespace affresco::serving {

/// Whether a collector may be sent what a server says of itself: over TLS, or on this machine, as a program beside it.
/// @param address Its address: `https://collector.example.com`, `http://127.0.0.1:4318`. @return true if so.
[[nodiscard]] bool mayCollect(std::string_view address);

/// Opens what sends to one. It waits for the network only in flush(), at most a few seconds for each request.
/// @param address Its address, which mayCollect(). @param server The server's name. @return It.
[[nodiscard]] std::shared_ptr<telemetry::OtlpSink> openCollector(const std::string& address, const std::string& server);

} // namespace affresco::serving
