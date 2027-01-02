#pragma once

/// @file
/// html::document(): a page as one HTML file that needs nothing else: no script, no address it loads.

#include "affresco/html/Page.hpp"

#include <string>
#include <string_view>

namespace affresco::html {

/// What a file holds beside the page.
struct DocumentOptions {
	std::string title{};    ///< The document's title.
	std::string language{}; ///< The language of its text ("en"), letters, digits and hyphens only; else left out.
	bool fonts = true;      ///< Whether it holds its fonts, each with only the characters it writes.
};

/// Writes a page as an HTML document: a picture of the app that can be read, searched and printed. Every text and
/// attribute is escaped, and it has no script. Its fonts and pictures are inside it, as data, and its style sheet is
/// web/view.css.
/// @param page The page, read with its characters (PageReader::read()).
/// @param options What else it holds.
/// @return The file, UTF-8.
[[nodiscard]] std::string document(const Page& page, const DocumentOptions& options = {});

/// Writes a page's elements as HTML: the body of a document, or of a server's first answer. Every text and attribute is
/// escaped; each element has its id as `data-id`, for the applier to take them over (web/view.js).
/// The applier's own names are in it too (`data-image`, `data-scroll-top`): pictures are empty canvases.
/// @param page The page.
/// @param sheet If given, gets the elements' styles, as classes, for a `style` element after web/view.css: a page
/// whose security policy allows no style attributes needs it.
/// @return The HTML, UTF-8.
[[nodiscard]] std::string markup(const Page& page, std::string* sheet = nullptr);

/// Escapes a text for HTML, inside an element or a quoted attribute: & < > " ' and the control characters HTML has no
/// place for, which become U+FFFD.
/// @param out Where it goes.
/// @param text The text.
void escape(std::string& out, std::string_view text);

} // namespace affresco::html
