#pragma once

/// @file
/// The fonts of served pages as files: a small one with the characters the app writes, which the first page asks for,
/// and the whole one for any other character. Main thread only; the files are made on the threads that send them.

#include "affresco/pages/FirstPage.hpp"
#include "affresco/pages/WebFiles.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::pages {

/// Where a page's files are asked for: "/f/" and the file's name.
inline constexpr std::string_view filesPath = "/f/";

/// The font files of one app.
class PageFonts {
public:
	/// For an app.
	/// @param shelf Where the files go; outlives this.
	/// @param text What the app may write, as UTF-8: its document. The characters in it are in the small files, with
	/// those of the languages of Europe written in Latin letters. Never what a person wrote: the files are everybody's.
	PageFonts(FileShelf& shelf, std::string_view text);

	/// The files of a font.
	/// @param face The font.
	/// @return Their addresses; empty ones past 64 fonts.
	[[nodiscard]] PageFont of(const html::FontFace& face);

private:
	/// A font's files on the shelf.
	struct Files {
		std::shared_ptr<const FileShelf::Held> usual; ///< The small one.
		std::shared_ptr<const FileShelf::Held> whole; ///< The whole one.
	};

	FileShelf& shelf_;                                        ///< See the constructor.
	std::shared_ptr<const std::vector<std::uint32_t>> usual_; ///< The small files' characters, sorted.
	std::string unusual_;                                     ///< Every other one, as a CSS unicode-range.
	std::map<std::string, Files, std::less<>> files_;         ///< By the font's name.
};

} // namespace affresco::pages
