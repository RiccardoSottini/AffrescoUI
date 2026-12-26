/// @file
/// Tests that need a window: a split's sashes in pixels. When a pane appears, the sash before it is drawn in the
/// frame drawn only where it changed, as in a frame drawn from scratch.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Split.hpp>

#include <GLFW/glfw3.h>
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

/// How many bytes differ between the frame drawn where it changed and the one drawn from scratch.
/// @param window The window.
/// @return The count: 0 when the two are the same pixels.
std::size_t staleBytes(affresco::Window& window) {
	const std::vector<std::uint8_t> drawn = affresco::detail::drawOffscreen(window, 1.0f);
	const std::vector<std::uint8_t> fresh = affresco::detail::drawFromScratch(window, 1.0f);
	REQUIRE_FALSE(drawn.empty());
	REQUIRE(drawn.size() == fresh.size());
	std::size_t different = 0;
	for(std::size_t i = 0; i < drawn.size(); ++i)
		if(drawn[i] != fresh[i]) ++different;
	return different;
}

} // namespace

TEST_CASE("split: a pane that appears brings its sash into the frame drawn where it changed") {
	affresco::Application app;
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Window& window = app.createWindow("split sash", 240, 160);
	window.root().setColor(affresco::Color::hex(0xffffff));
	auto& split = window.root().add<affresco::Split>(affresco::Split::Direction::Column);
	split.setSize(affresco::pct(100.0f), affresco::pct(100.0f));
	split.setSash(2.0f, affresco::Color::hex(0x111827), affresco::Color::hex(0x2563eb));
	split.setSizes({100.0f});
	split.add<affresco::Panel>().setColor(affresco::Color::hex(0xf1f5f9));
	affresco::Panel& panel = split.add<affresco::Panel>();
	panel.setColor(affresco::Color::hex(0xf1f5f9));
	panel.setVisible(false);
	CHECK(staleBytes(window) == 0u);

	panel.setVisible(true); // as a panel toggled open: the sash between the two shows
	CHECK(staleBytes(window) == 0u);
	panel.setVisible(false);
	CHECK(staleBytes(window) == 0u);
}
