/// @file
/// @brief Tests that need a window: detail::drawOffscreen gives the pixels Window::saveScreenshot(path, scale) writes,
/// at whole and fractional scales, and nothing for a bad scale.
///
/// Built into affrescoui_window_tests: it draws in a hidden window.

#include "Headless.hpp" // drawOffscreen

#include <affresco/render/Application.hpp>
#include <affresco/render/Font.hpp>
#include <affresco/render/Label.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace {

/// @brief The pixels of a binary PPM as Window::saveScreenshot writes it: what follows its three header lines.
/// @param path The file.
/// @return The pixels, or nothing if it can't be read.
std::vector<std::uint8_t> ppmPixels(const std::filesystem::path& path) {
	std::ifstream in(path, std::ios::binary);
	std::string line;
	for(int header = 0; header < 3; ++header)
		if(!std::getline(in, line)) return {};
	return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("window: drawing offscreen gives the pixels a picture at that scale writes") {
	affresco::Application app(affresco::ApplicationOptions{nullptr, true});
	affresco::Window& window = app.createWindow("offscreen", 320, 200);
	const auto font = affresco::Font::load(std::filesystem::path(AFFRESCOUI_FONTS_DIR) / "Roboto-Regular.ttf", 16.0f);
	affresco::Label& label = window.root().add<affresco::Label>("Offscreen");
	label.setFont(font);
	label.setPosition(affresco::px(20.0f), affresco::px(30.0f));
	label.setSize(affresco::px(200.0f), affresco::px(60.0f));
	label.setColor(affresco::Color::hex(0x1e293b));
	label.setTextColor(affresco::Color::hex(0xe2e8f0));

	const std::filesystem::path picture = std::filesystem::temp_directory_path() / "affrescoui-draw-offscreen.ppm";
	for(const float scale : {1.0f, 1.25f, 2.0f}) {
		CAPTURE(scale);
		REQUIRE(window.saveScreenshot(picture, scale));
		const std::vector<std::uint8_t> written = ppmPixels(picture);
		const std::vector<std::uint8_t> drawn = affresco::detail::drawOffscreen(window, scale);
		const affresco::platform::PixelSize size =
		    affresco::detail::scaledSize(320, 200, scale).value_or(affresco::platform::PixelSize{});
		CHECK(size.width > 0);
		CHECK(drawn.size() == static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height) * 3);
		CHECK(drawn == written);
	}
	std::filesystem::remove(picture);

	for(const float scale :
	    {0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
		CAPTURE(scale);
		CHECK(affresco::detail::drawOffscreen(window, scale).empty());
	}
}
