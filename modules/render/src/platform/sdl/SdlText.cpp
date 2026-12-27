/// @file
/// platform::sdl::TextComposer: a composition as what types it.

#include "platform/sdl/SdlText.hpp"

#include "affresco/render/RichText.hpp"

#include <algorithm>

namespace affresco::platform::sdl {

TextEdit TextComposer::compose(std::string_view utf8) {
	const std::u32string text = typedCharacters(utf8);
	TextEdit edit = to(text);
	shown_ = text;
	return edit;
}

TextEdit TextComposer::commit(std::string_view utf8) {
	TextEdit edit = to(typedCharacters(utf8));
	shown_.clear();
	return edit;
}

TextEdit TextComposer::to(const std::u32string& text) const {
	const auto [shown, wanted] = std::ranges::mismatch(shown_, text);
	return {static_cast<std::size_t>(shown_.end() - shown), std::u32string(wanted, text.end())};
}

std::u32string typedCharacters(std::string_view utf8) {
	std::u32string text = codepointsOf(utf8);
	std::erase_if(text, [](char32_t c) { return c < U' ' || (c >= 0x7F && c < 0xA0); });
	return text;
}

} // namespace affresco::platform::sdl
