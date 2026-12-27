#pragma once

/// @file
/// The first answer of a served app: its page as an HTML document that reads without a script, whatever the colours
/// the person prefers, and what the page's script needs to go on from it.

#include <affresco/html/Page.hpp>

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::server {

/// A font of the page, as files to load.
struct PageFont {
	std::string name;    ///< What the page's styles call it (html::FontFace::name).
	std::string usual;   ///< The address of the file with the characters most texts use.
	std::string whole;   ///< The address of the whole font, for the others; empty for none.
	std::string unusual; ///< The characters only the whole one has, as a CSS unicode-range; empty for none.
};

/// The app's elements laid out for one kind of display.
struct PageLayout {
	const html::Page* page = nullptr; ///< They; never null.
	std::vector<html::Patch> dark{};  ///< The styles they have in dark colours (darkStyles()).
	int width = 0;                    ///< The width they are laid out for.
};

/// What a first page holds beside the app's elements.
struct FirstPage {
	std::string title;                           ///< The document's title.
	std::string language;                        ///< The language of its text.
	std::map<std::string, std::string> others;   ///< The addresses of the page in other languages, by their tags.
	std::vector<PageFont> fonts;                 ///< Its fonts.
	std::map<std::string, std::string> pictures; ///< The addresses of its pictures, by Bitmap::id() in digits.
	std::string scripts;                         ///< The address its scripts are in, ending with "/"; empty: no script.
	std::string session;                         ///< The session it was made for; empty for one page for everybody.
	/// The addresses of the engine's files, by the names its program asks for them, for the engine to take the page
	/// over; empty: it never does.
	std::map<std::string, std::string> engine;
	bool eager = false;         ///< The engine loads at once, not when the page has nothing else to do.
	bool carriesPolicy = false; ///< Its Content-Security-Policy is in it too: for a web server that sends none.
};

/// Under this width, in CSS pixels, a page with two layouts shows the narrow one.
inline constexpr int narrowPage = 600;

/// A document as it is sent.
struct WrittenPage {
	std::string html;   ///< The document, UTF-8.
	std::string policy; ///< Its Content-Security-Policy.
};

/// Writes the document. Everything of the app's in it is escaped text, or a style or an address made here; its one
/// style element is allowed by its hash, and nothing else that is written in it runs or styles anything.
/// @param layouts The app's elements, at least once; with two, the first is shown on a wide display and the second
/// under narrowPage.
/// @param about What else it holds.
/// @return It.
[[nodiscard]] WrittenPage writeFirstPage(const std::vector<PageLayout>& layouts, const FirstPage& about);

/// The changes between a page in light colours and the same in dark ones that a style sheet can make: those of styles.
/// @param light The page in light colours.
/// @param dark The same in dark colours.
/// @return They.
[[nodiscard]] std::vector<html::Patch> darkStyles(const html::Page& light, const html::Page& dark);

/// The Content-Security-Policy that allows one style element, and what else a page needs.
/// @param sheet What the style element holds.
/// @param more Other directives ("form-action 'self'"); empty for none.
/// @return It.
[[nodiscard]] std::string policyFor(std::string_view sheet, std::string_view more);

} // namespace affresco::server
