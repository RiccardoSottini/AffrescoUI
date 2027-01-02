/// @file
/// format::checkWindowsSection().

#include "WindowsSection.hpp"

#include "Expression.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace affresco::format {

namespace {

/// The keys of a window's entry.
constexpr std::array<std::string_view, 9> entryKeys{"title",      "width", "height",  "image",  "background",
                                                    "fullscreen", "keys",  "onClick", "onClose"};

constexpr int smallestSide = 100;        ///< The smallest width or height, in window units.
constexpr int largestSide = 8192;        ///< The largest.
constexpr std::size_t longestText = 200; ///< The longest title or image name, in bytes.

/// Whether a window's name is one: a letter, then letters, digits, "-" or "_", 64 at most, never "main".
/// @param name The name.
/// @return Whether it is.
[[nodiscard]] bool validName(std::string_view name) noexcept {
	const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
	if(name.empty() || name.size() > 64 || !letter(name.front()) || name == "main") return false;
	return std::ranges::all_of(name,
	                           [&](char c) { return letter(c) || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
}

/// Checks one property of a window's entry.
/// @param key Its key.
/// @param value Its value.
/// @param place Its place.
/// @throws DocumentError If it is wrong.
void checkEntryProperty(const std::string& key, const json& value, const std::string& place) {
	if(!std::ranges::contains(entryKeys, std::string_view(key))) expect::fail(place, "unknown property");
	if(key == "width" || key == "height") {
		const int side = expect::integer(value, place);
		if(side < smallestSide || side > largestSide) expect::fail(place, "expected 100 to 8192");
	} else if(key == "title" || key == "image" || key == "background") {
		if(expect::string(value, place).size() > longestText) expect::fail(place, "is longer than 200 bytes");
	} else if(key == "fullscreen" || key == "keys") {
		static_cast<void>(expect::boolean(value, place));
	} else if(!value.is_string() && !value.is_array() && !value.is_object()) {
		expect::fail(place, "expected an action's name or steps");
	}
}

/// Checks one window's entry.
/// @param entry The entry.
/// @param at Its place.
/// @throws DocumentError If it is wrong.
void checkEntry(const json& entry, const std::string& at) {
	for(const auto& [key, value] : expect::object(entry, at).items())
		checkEntryProperty(key, value, std::string(at).append(".").append(key));
	if(!entry.contains("image")) expect::fail(at + ".image", "required: the named image the window shows");
}

} // namespace

void checkWindowsSection(const json& section, const std::string& at) {
	if(expect::object(section, at).size() > maxSecondWindows) expect::fail(at, "declares more than 4 windows");
	for(const auto& [name, entry] : section.items()) {
		const std::string place = std::string(at).append(".").append(name);
		if(!validName(name))
			expect::fail(place, "a name is a letter, then letters, digits, - or _ (64 at most), not main");
		checkEntry(entry, place);
	}
}

} // namespace affresco::format
