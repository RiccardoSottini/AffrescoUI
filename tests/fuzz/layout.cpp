/// @file
/// @brief Fuzzes layout and retained geometry: a revision can give any node any layout keys (justify, alignItems,
/// shrink, basis, maxWidth, aspectRatio, cell, a grid's columns and rows as tracks, ...), and the screen lays the tree
/// out, then records what each panel draws.
///
/// The input is a JSON node, put in a screen as the root's only child. A screen that loads is built into a headless
/// window, laid out at two sizes, and its geometry refreshed each time (detail::GeometryCache, no OpenGL).
///
/// Then incremental layout is held to a full pass: edits drawn from the input (children added in their tens, taken,
/// moved and removed, sizes, visibility, growth, the window's size) are each laid out, recorded, laid out again from
/// scratch (Window::invalidate()) and compared, bit for bit.

#include "Fuzz.hpp"

#include "paint/GeometryCache.hpp"
#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {

/// @brief Whether every edge of a rectangle is a finite number (sizes near the float's limit may add up to infinity).
/// @param rect The rectangle.
/// @return true if so.
bool isFinite(const affresco::Rect& rect) {
	return std::isfinite(rect.left) && std::isfinite(rect.top) && std::isfinite(rect.right) &&
	       std::isfinite(rect.bottom);
}

/// @brief Checks what layout promises about a panel and its subtree: a shown panel lies within what clips it. A
/// transformed panel's bounds are in its own space, clipped to its parent's brought into it (Panel::localTransform()),
/// so they are compared with its children's, not its parent's: a panel scaled down may reach past its parent in its
/// own space and still be drawn inside it.
/// @param panel The subtree's root.
void checkTree(const affresco::Panel& panel) {
	if(panel.isShown() && isFinite(panel.bounds())) {
		const affresco::Rect& bounds = panel.bounds();
		if(!(bounds.right >= bounds.left) || !(bounds.bottom >= bounds.top))
			affresco::fuzz::broken("a shown panel's bounds aren't inverted");
		if(const affresco::Panel* parent = panel.parent();
		   parent && !panel.isOverlay() && !panel.isTransformed() && isFinite(parent->bounds())) {
			const affresco::Rect& clip = parent->bounds();
			if(bounds.left < clip.left || bounds.right > clip.right || bounds.top < clip.top ||
			   bounds.bottom > clip.bottom)
				affresco::fuzz::broken("a shown panel lies within its parent's bounds");
		}
	}
	for(const auto& child : panel.children()) checkTree(*child);
}

/// @brief Every panel of a tree, depth first.
/// @param panel The tree.
/// @param out Receives the panels.
void collect(affresco::Panel& panel, std::vector<affresco::Panel*>& out) {
	out.push_back(&panel);
	for(const auto& child : panel.children()) collect(*child, out);
}

/// @brief A rectangle's bits, so that a NaN compares equal to itself.
/// @param rect The rectangle.
/// @param out Receives its four edges' bits.
void addBits(const affresco::Rect& rect, std::vector<std::uint32_t>& out) {
	for(const float edge : {rect.left, rect.top, rect.right, rect.bottom})
		out.push_back(std::bit_cast<std::uint32_t>(edge));
}

/// @brief What layout gave every panel of a window: frames, bounds, clips, scroll offsets, whether shown.
/// @param window The window.
/// @return Their bits, depth first.
std::vector<std::uint32_t> placed(affresco::Window& window) {
	std::vector<affresco::Panel*> panels;
	collect(window.root(), panels);
	std::vector<std::uint32_t> bits;
	for(const affresco::Panel* panel : panels) {
		addBits(panel->frame(), bits);
		addBits(panel->bounds(), bits);
		addBits(panel->childClip(), bits);
		bits.push_back(std::bit_cast<std::uint32_t>(panel->scrollOffset().x));
		bits.push_back(std::bit_cast<std::uint32_t>(panel->scrollOffset().y));
		bits.push_back(panel->isShown() ? 1U : 0U);
	}
	return bits;
}

/// @brief A plain panel of a size, as an edit adds.
/// @param random The edits' generator.
/// @return The panel.
std::unique_ptr<affresco::Panel> newPanel(std::mt19937& random) {
	auto panel = std::make_unique<affresco::Panel>();
	panel->setSize(affresco::px(static_cast<float>(random() % 200U)), affresco::px(static_cast<float>(random() % 60U)));
	return panel;
}

/// @brief Edits a panel of the window, or the window.
/// @param window The window.
/// @param random The edits' generator.
void edit(affresco::Window& window, std::mt19937& random) {
	std::vector<affresco::Panel*> panels;
	collect(window.root(), panels);
	affresco::Panel& panel = *panels[random() % panels.size()];
	const std::size_t count = panel.children().size();
	const std::size_t at = count == 0 ? 0 : random() % count;
	const float length = static_cast<float>(random() % 300U);
	switch(count == 0 ? random() % 2U * 6U : random() % 10U) {
	case 0:
		for(unsigned i = 1U + random() % 24U; i > 0; --i) panel.addChild(newPanel(random));
		break;
	case 1:
		static_cast<void>(panel.takeChild(at));
		break;
	case 2:
		panel.removeChildren(at);
		break;
	case 3:
		panel.moveChild(at, random() % count);
		break;
	case 4:
		panel.insertChild(at, newPanel(random));
		break;
	case 5:
		panel.children()[at]->setVisible(!panel.children()[at]->isVisible());
		break;
	case 6:
		if(random() % 2U == 0) panel.setHeight(affresco::px(length));
		else panel.setWidth(affresco::px(length));
		break;
	case 7:
		panel.children()[at]->setGrow(static_cast<float>(random() % 3U));
		break;
	case 8:
		window.setSize(100 + static_cast<int>(random() % 800U), 100 + static_cast<int>(random() % 800U));
		break;
	default:
		panel.replaceChild(at, newPanel(random));
	}
}

/// @brief Edits the window's tree again and again, and checks each incremental layout against a full one.
/// @param window The window, laid out.
/// @param seed Draws the edits.
void checkIncremental(affresco::Window& window, std::uint32_t seed) {
	std::mt19937 random(seed);
	for(int round = 0; round < 12; ++round) {
		edit(window, random);
		window.render();
		const std::vector<std::uint32_t> incremental = placed(window);
		window.invalidate();
		window.render();
		if(placed(window) != incremental) affresco::fuzz::broken("an incremental layout gives a full one's frames");
	}
}

} // namespace

/// @brief Silences the log before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	return 0;
}

/// @brief libFuzzer's entry point: lays out a screen of the input's node, then holds incremental layout to a full pass.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	affresco::json node;
	try {
		node = affresco::parseUntrusted(affresco::fuzz::text(data, size));
	} catch(const std::exception&) {
		return 0; // not JSON: the json target covers that
	}
	if(!node.is_object()) return 0;
	const affresco::json document = {
	    {"format", "affrescoui-screen"}, {"version", 2}, {"root", {{"children", affresco::json::array({node})}}}};

	const affresco::detail::ManualClock clock;
	const auto window = affresco::detail::createHeadlessWindow(640, 480, clock);
	std::optional<affresco::Screen> screen;
	try {
		screen.emplace(affresco::Screen::fromString(document.dump()));
		screen->build(*window);
	} catch(const affresco::DocumentError&) {
		return 0; // refused, with a message that names the place
	}

	affresco::detail::GeometryCache cache;
	for(const auto& [width, height] : {std::pair{640, 480}, std::pair{317, 1000}}) {
		window->setSize(width, height);
		static_cast<void>(cache.refresh(affresco::detail::takeFrame(*window)));
		checkTree(window->root());
	}

	std::uint32_t seed = 2166136261U; // FNV-1a of the input: the same input, the same edits
	for(std::size_t i = 0; i < size; ++i) seed = (seed ^ data[i]) * 16777619U;
	checkIncremental(*window, seed);
	return 0;
}
