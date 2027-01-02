#pragma once

/// @file
/// Telemetry kept in tables of its own in a SQLite file, which may be the one the records are in: the laptop's
/// `telemetry` resource, `(table :in main)`.

#include <affresco/telemetry/TableSink.hpp>

#include <filesystem>
#include <memory>

namespace affresco::serving {

/// Opens it. Safe to use from any thread. @param file The file; empty for one in memory. @return It.
/// @throws std::runtime_error If it can't be opened.
[[nodiscard]] std::shared_ptr<telemetry::Table> openTelemetry(const std::filesystem::path& file);

} // namespace affresco::serving
