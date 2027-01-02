/// @file
/// Fuzzes places (format/src/draw/Places.hpp): where a region drawn on the window lands in the built tree. The input
/// grows, inside the root, at most 24 nodes nested at most 4 deep: columns and rows (wrapping or not, either writing
/// direction), grids, free panels with anchors, labels, and a repeat over a state list. It is built in a headless
/// window, then up to 16 regions from the rest of the input are read. So:
/// - nothing crashes;
/// - every region has at least one place and at most maxPlacesPerMark, each naming a container that is a panel of the
///   built tree;
/// - an index stays within the container's shown children, and a cell's row and column aren't negative;
/// - at most maxPartsPerMark parts, each a panel of the built tree;
/// - an arrow's tail is a part or a place.

#include "Fuzz.hpp"

#include "Headless.hpp"
#include "draw/Places.hpp"
#include "pick/Picks.hpp"
#include "runtime/ViewEngine.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/vcs/Repository.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <vector>

/// Silences the log before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	return 0;
}

namespace {

/// The engine of a runtime, which its header keeps to the runtime's own files.
/// @param runtime The runtime.
/// @return Its engine.
affresco::format::ViewEngine& engineOf(const affresco::format::Runtime& runtime);

/// Reaches Runtime::engine(): an explicit instantiation may name a private member, and its friend calls it.
/// @tparam Member The member function.
template <affresco::format::ViewEngine& (affresco::format::Runtime::*Member)() const noexcept> struct EngineAccess {
	/// The engine of a runtime.
	/// @param runtime The runtime.
	/// @return Its engine.
	friend affresco::format::ViewEngine& engineOf(const affresco::format::Runtime& runtime) { return (runtime.*Member)(); }
};
template struct EngineAccess<&affresco::format::Runtime::engine>;

/// The input, read a byte at a time; 0 once it runs out.
struct Bytes {
	std::span<const std::uint8_t> data; ///< What is left.

	/// The next byte.
	/// @return It, or 0.
	std::uint8_t next() {
		if(data.empty()) return 0;
		const std::uint8_t byte = data.front();
		data = data.subspan(1);
		return byte;
	}
	/// The next byte below a bound.
	/// @param bound How many values, at least 1.
	/// @return 0 to bound - 1.
	int below(int bound) { return next() % bound; }
};

/// Grows a node and its children.
/// @param bytes The input.
/// @param depth How deep it is.
/// @param count How many nodes so far; grows.
/// @return The node.
affresco::json growNode(Bytes& bytes, int depth, int& count) {
	static constexpr std::array<const char*, 5> types{"column", "row", "grid", "panel", "label"};
	++count;
	const int kind = depth >= 4 || count >= 24 ? 4 : bytes.below(5);
	affresco::json node = {{"type", types.at(static_cast<std::size_t>(kind))}, {"id", "n" + std::to_string(count)}};
	node["width"] = 10 + bytes.below(200);
	node["height"] = 10 + bytes.below(150);
	if(kind == 4) {
		node["text"] = "x";
		if(bytes.below(4) == 0) node["repeat"] = {{"for", "item"}, {"in", "state.items"}, {"key", "id"}};
		return node;
	}
	if(kind <= 1) {
		node["gap"] = bytes.below(12);
		node["wrap"] = bytes.below(2) == 1;
	}
	if(kind == 2) {
		node["columns"] = 1 + bytes.below(4);
		node["gap"] = bytes.below(12);
	}
	if(bytes.below(4) == 0) node["dir"] = "rtl";
	affresco::json children = affresco::json::array();
	const int many = bytes.below(5);
	for(int i = 0; i < many && count < 24; ++i) {
		affresco::json child = growNode(bytes, depth + 1, count);
		if(kind == 3) child["anchors"] = {{"left", bytes.below(60)}, {"top", bytes.below(60)}};
		children.push_back(std::move(child));
	}
	node["children"] = std::move(children);
	return node;
}

/// The nodes of the built panels, as their pick records name them.
/// @param engine The engine.
/// @param panel Where to start.
/// @param nodes Grows.
void builtNodes(affresco::format::ViewEngine& engine, const affresco::Panel& panel, std::set<std::string>& nodes) {
	if(engine.reconciler.recordOf(&panel)) {
		const affresco::json pick = affresco::format::describePick(engine, panel);
		if(pick.contains("node") && pick["node"].is_string()) nodes.insert(pick["node"].get<std::string>());
	}
	for(const auto& child : panel.children()) builtNodes(engine, *child, nodes);
}

/// Checks that a place names a container of the built tree, without an id.
/// @param place It.
/// @param nodes The nodes built.
void checkContainer(const affresco::json& place, const std::set<std::string>& nodes) {
	if(!place.is_object() || !place.contains("container") || !place["container"].contains("node"))
		affresco::fuzz::broken("a place names its container");
	if(!nodes.contains(place["container"]["node"].get<std::string>()))
		affresco::fuzz::broken("a place's container is a panel of the built tree");
	if(place.contains("id") || place["container"].contains("id")) affresco::fuzz::broken("a place carries no id");
}

/// Checks that a place's index is within its container's children, and a cell's row and column aren't negative.
/// @param place It.
void checkRange(const affresco::json& place) {
	if(place.contains("index") && place.contains("of") &&
	   (place["index"].get<int>() < 0 || place["index"].get<int>() > place["of"].get<int>()))
		affresco::fuzz::broken("an index stays within the container's children");
	if(place.contains("row") && (place["row"].get<int>() < 0 || place["column"].get<int>() < 0))
		affresco::fuzz::broken("a cell is a track of the grid");
}

} // namespace

/// Grows a screen from the input, builds it and reads places for regions from the rest.
/// @param data The bytes.
/// @param size How many.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	Bytes bytes{{data, size}};
	int count = 0;
	// The root fills the window and takes no size or gap of its own: what grows goes inside it
	const affresco::json root = {{"type", "column"}, {"id", "root"}, {"children", {growNode(bytes, 1, count)}}};
	const affresco::json document = {{"format", "affrescoui-screen"},
	                                 {"version", 2},
	                                 {"window", {{"width", 320}, {"height", 240}}},
	                                 {"state", {{"items", {{{"id", "a"}}, {{"id", "b"}}, {{"id", "c"}}}}}},
	                                 {"root", root}};

	const affresco::detail::ManualClock clock;
	const std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(320, 240, clock);
	const affresco::format::Rules rules;
	affresco::vcs::Repository repository(rules, document);
	affresco::format::Runtime runtime(repository, ".");
	runtime.build(*window);
	window->render();
	affresco::format::ViewEngine& engine = engineOf(runtime);
	std::set<std::string> nodes;
	builtNodes(engine, window->root(), nodes);

	for(int i = 0; i < 16 && !bytes.data.empty(); ++i) {
		const float x = static_cast<float>(bytes.below(256)) * 1.4f - 20.0f;
		const float y = static_cast<float>(bytes.below(256)) * 1.1f - 20.0f;
		const affresco::Rect region{x, y, x + static_cast<float>(bytes.below(160)),
		                            y + static_cast<float>(bytes.below(120))};
		const affresco::json places = affresco::format::placesFor(engine, region);
		if(places.empty() || places.size() > affresco::format::maxPlacesPerMark)
			affresco::fuzz::broken("a region has one to three places");
		for(const affresco::json& place : places) {
			checkContainer(place, nodes);
			checkRange(place);
		}
		const affresco::json parts = affresco::format::partsUnder(engine, region);
		if(parts.size() > affresco::format::maxPartsPerMark) affresco::fuzz::broken("at most four parts");
		for(const affresco::json& part : parts)
			if(!nodes.contains(part.value("node", std::string())))
				affresco::fuzz::broken("a part is a panel of the built tree");
		const affresco::json tail = affresco::format::arrowTail(engine, {x, y});
		if(!tail.is_object()) affresco::fuzz::broken("an arrow's tail is a part or a place");
	}
	return 0;
}
