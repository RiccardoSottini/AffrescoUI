#pragma once

/// @file
/// The few words the host draws over an app itself (its marks, its choices, its menu), in the person's language. What a
/// window of the host's says is in that window's own locales (examples/shared/host).

#include <cstddef>
#include <string>
#include <string_view>

namespace host {

/// A text someone else wrote (a device's name, say) as the host shows it: without control characters, cut to a length
/// at a character's start.
/// @param said What they wrote, as UTF-8.
/// @param most The most bytes.
/// @return It.
[[nodiscard]] inline std::string plainText(std::string_view said, std::size_t most) {
	std::string text;
	for(const char character : said) {
		const auto byte = static_cast<unsigned char>(character);
		if(byte >= 0x20U && byte != 0x7FU) text += character;
	}
	if(text.size() <= most) return text;
	while(most > 0 && (static_cast<unsigned char>(text[most]) & 0xC0U) == 0x80U) --most;
	text.resize(most);
	return text;
}

/// A text of the host's in its languages, the ones its windows have.
struct Words {
	std::string_view en; ///< English, and any language not here.
	std::string_view es; ///< Spanish.
	std::string_view fr; ///< French.

	/// The text in a language.
	/// @param locale The person's (affresco::format::systemLocale()): "es", "fr-CA".
	/// @return It.
	[[nodiscard]] constexpr std::string_view in(std::string_view locale) const noexcept {
		const std::string_view language = locale.substr(0, locale.find_first_of("-_"));
		if(language == "es") return es;
		return language == "fr" ? fr : en;
	}
};

} // namespace host
