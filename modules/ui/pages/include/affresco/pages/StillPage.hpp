#pragma once

/// @file
/// A page that stays as it is: an app's first view for wide displays and for phones, in one document without a script.
/// What a server keeps for a `static` app, and what `affrescoui site` writes as files.

#include "affresco/pages/AppSession.hpp"
#include "affresco/pages/FirstPage.hpp"
#include "affresco/pages/LivePage.hpp"
#include "affresco/pages/WebFiles.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::pages {

/// The display a page is laid out for, until its browser says what it has.
/// @param phone Whether it is a phone.
/// @return It.
[[nodiscard]] Display likelyDisplay(bool phone) noexcept;

/// Opens a session of an app for a display.
using PageOpener = std::function<std::unique_ptr<LivePage>(const Display& display)>;

/// The two layouts of an app, read, and what a document of them holds.
struct StillPage {
	ShownPage wide;                                               ///< For wide displays.
	ShownPage narrow;                                             ///< For phones.
	FirstPage about;                                              ///< Title, fonts and pictures of both.
	std::vector<std::shared_ptr<const FileShelf::Held>> pictures; ///< Keeps the pictures on their shelf.

	/// Opens a session for each layout, one after the other, and reads them.
	/// @param open Opens one.
	/// @return They.
	[[nodiscard]] static StillPage read(const PageOpener& open);
	/// Writes the document.
	/// @return It.
	[[nodiscard]] WrittenPage write() const;
};

/// The languages a document has texts in.
/// @param document The document, as JSON.
/// @return Their tags, its default first; none if it has no texts of its own.
[[nodiscard]] std::vector<std::string> languagesOf(std::string_view document);

/// What `affrescoui site` wrote.
struct WrittenSite {
	std::vector<std::string> pages; ///< The pages' files, relative to the folder.
	std::size_t bytes = 0;          ///< The bytes of everything.
};

/// Writes an app's first view as files for any web server: a page in its default language (index.html), one for each of
/// its other languages (es/index.html), and the fonts and pictures they show (files/), called by their contents.
/// @param application Where the sessions' windows are.
/// @param loop Runs what their threads hand back.
/// @param app The app.
/// @param folder Where; created, and files of those names replaced.
/// @return What was written.
/// @throws std::exception If the app can't be loaded or a file written.
WrittenSite writeSite(Application& application, Executor& loop, const ServedApp& app,
                      const std::filesystem::path& folder);

} // namespace affresco::pages
