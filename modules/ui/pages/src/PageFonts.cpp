/// @file
/// pages::PageFonts: which characters go in which file.

#include "affresco/pages/PageFonts.hpp"

#include <affresco/html/Assets.hpp>

#include "affresco/core/Utf8.hpp" // the render module's own

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <utility>

namespace affresco::pages {

namespace {

/// The most fonts files are made of: an app that names more shows the browser's own for the rest.
constexpr std::size_t mostFonts = 64;
/// The most characters of the app's own in a small file: past them, as with thousands of ideograms, it isn't small.
constexpr std::size_t mostOwn = 2000;

/// The first and last characters every small file has: Latin letters, punctuation, signs and arrows.
constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 9> everyFile{{{0x20, 0x7E},
                                                                            {0xA0, 0x17F},
                                                                            {0x2010, 0x2027},
                                                                            {0x202F, 0x203A},
                                                                            {0x20AC, 0x20AC},
                                                                            {0x2122, 0x2122},
                                                                            {0x2190, 0x2193},
                                                                            {0x2212, 0x2212},
                                                                            {0x2264, 0x2265}}};

/// Every character but some, as a CSS unicode-range.
/// @param characters The others, sorted.
/// @return The ranges.
std::string allBut(const std::vector<std::uint32_t>& characters) {
	std::string ranges;
	std::uint32_t next = 0;
	const auto add = [&ranges](std::uint32_t first, std::uint32_t last) {
		if(first > last) return;
		if(!ranges.empty()) ranges += ',';
		ranges += std::format("U+{:X}", first);
		if(last > first) ranges += std::format("-{:X}", last);
	};
	for(const std::uint32_t character : characters) {
		if(character > next) add(next, character - 1);
		next = character + 1;
	}
	add(next, 0x10FFFF);
	return ranges;
}

} // namespace

PageFonts::PageFonts(FileShelf& shelf, std::string_view text) : shelf_(shelf) {
	std::vector<std::uint32_t> own;
	for(const char32_t character : detail::fromUtf8(text))
		if(character > 0x17F) own.push_back(character);
	std::ranges::sort(own);
	own.erase(std::ranges::unique(own).begin(), own.end());
	if(own.size() > mostOwn) own.clear();
	for(const auto& [first, last] : everyFile)
		for(std::uint32_t character = first; character <= last; ++character) own.push_back(character);
	std::ranges::sort(own);
	own.erase(std::ranges::unique(own).begin(), own.end());
	unusual_ = allBut(own);
	usual_ = std::make_shared<const std::vector<std::uint32_t>>(std::move(own));
}

PageFont PageFonts::of(const html::FontFace& face) {
	auto found = files_.find(face.name);
	if(found == files_.end()) {
		if(files_.size() >= mostFonts) return {.name = face.name, .usual = {}, .whole = {}, .unusual = {}};
		// A copy: the font goes with the window it was loaded for
		const auto bytes =
		    std::make_shared<const std::string>(reinterpret_cast<const char*>(face.bytes.data()), face.bytes.size());
		Files files{.usual = shelf_.put("font/ttf",
		                                [bytes, usual = usual_] {
			                                return html::fontSubset(
			                                    {reinterpret_cast<const unsigned char*>(bytes->data()), bytes->size()},
			                                    *usual);
		                                }),
		            .whole = shelf_.put("font/ttf", [bytes] { return *bytes; })};
		found = files_.emplace(face.name, std::move(files)).first;
	}
	const auto address = [](const FileShelf::Held& file) { return std::string(filesPath) + file.name(); };
	return {.name = face.name,
	        .usual = address(*found->second.usual),
	        .whole = address(*found->second.whole),
	        .unusual = unusual_};
}

} // namespace affresco::pages
