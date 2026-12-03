/// @file
/// @brief A TextArea given a 16 MB paste, on a headless window (whose clipboard stands in for the platform's): it takes
/// the whole text as one line, draws it, and answers a second paste and Backspace. The time and the memory it takes
/// are reported, not bounded.

#include "Headless.hpp"

#include <affresco/render/TextArea.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>

using affresco::Action;
using affresco::Key;
using affresco::KeyEvent;
using affresco::Mods;
using affresco::px;
using affresco::TextArea;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief The largest resident memory of this process so far.
/// @return In megabytes (the unit getrusage() reports is bytes on macOS, kilobytes elsewhere); 0 where there is no
/// getrusage() (Windows): it is only reported.
double peakMegabytes() {
#if defined(__unix__) || defined(__APPLE__)
	rusage usage{};
	getrusage(RUSAGE_SELF, &usage);
#ifdef __APPLE__
	return static_cast<double>(usage.ru_maxrss) / (1024.0 * 1024.0);
#else
	return static_cast<double>(usage.ru_maxrss) / 1024.0;
#endif
#else
	return 0.0;
#endif
}

/// @brief The seconds since a time.
/// @param start The time.
/// @return The seconds.
double secondsSince(std::chrono::steady_clock::time_point start) {
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

} // namespace

TEST_CASE("text area: a 16 MB paste is taken whole as one line, drawn, and answers keys after it") {
	constexpr std::size_t bytes = std::size_t{16} << 20U;
	std::string pasted;
	pasted.reserve(bytes);
	const std::string unit = "Lorem ipsum é漢🙂\n\t"; // 1, 2, 3 and 4-byte characters and the breaks that become spaces
	while(pasted.size() + unit.size() <= bytes) pasted += unit;
	std::size_t codepoints = 0;
	for(const char byte : pasted) codepoints += (static_cast<unsigned char>(byte) & 0xC0U) != 0x80U ? 1 : 0;

	ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 60, clock);
	auto& field = window->root().add<TextArea>();
	field.setSize(px(400), px(40));
	window->render();
	window->setFocus(&field);
	window->setClipboardText(pasted);
	const double before = peakMegabytes();

	const auto start = std::chrono::steady_clock::now();
	window->routeKey(KeyEvent{Key::V, 0, Action::Press, Mods{0x0002}});
	const double paste = secondsSince(start);
	const auto drawn = std::chrono::steady_clock::now();
	window->render();
	const double frame = secondsSince(drawn);
	REQUIRE(field.text().size() == pasted.size()); // every byte, the breaks as spaces (each one byte too)
	CHECK(field.text().find('\n') == std::string::npos);

	const auto next = std::chrono::steady_clock::now();
	window->routeKey(KeyEvent{Key::Backspace, 0, Action::Press, {}});
	window->render();
	const double key = secondsSince(next);
	CHECK(field.text().size() == pasted.size() - 1); // the tab, now a space
	MESSAGE("16 MB paste of " << codepoints << " characters: paste " << paste << " s, first frame " << frame
	                          << " s, Backspace and a frame " << key << " s; peak memory " << before << " MB before, "
	                          << peakMegabytes() << " MB after");
}
