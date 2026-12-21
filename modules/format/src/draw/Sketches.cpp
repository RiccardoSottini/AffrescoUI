/// @file
/// describeSketch() and withoutInk(), the engine's record of a drawing; and Runtime::keepPick() and
/// Runtime::sketchFor(), what a host asks of the engine's records. The seams only, for now: no record.

#include "Sketches.hpp"

#include "affresco/format/Runtime.hpp"

#include <optional>
#include <string>
#include <utility>

namespace affresco::format {

json describeSketch(Engine& /*engine*/, const Sketch& /*drawn*/) {
	return nullptr; // not built yet
}

json withoutInk(json record) {
	if(record.is_object()) record.erase("ink");
	return record;
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): declared in the public header
std::optional<std::string> Runtime::keepPick(const Panel& /*panel*/) {
	return std::nullopt; // not built yet
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): declared in the public header
std::optional<json> Runtime::sketchFor(int /*proposal*/) const {
	return std::nullopt; // not built yet
}

} // namespace affresco::format
