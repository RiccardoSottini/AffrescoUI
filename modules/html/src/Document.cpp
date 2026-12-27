/// @file
/// html::document(): a page written as a file.

#include "affresco/html/Document.hpp"

#include "affresco/render/Bitmap.hpp"

#include "Assets.hpp"
#include "ViewSheet.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <unordered_map>

namespace affresco::html {

namespace {

/// The pictures of a page as addresses of their own data, by Bitmap::id() written in digits.
using Pictures = std::unordered_map<std::string, std::string>;

/// Writes an attribute.
/// @param out Where it goes.
/// @param name Its name.
/// @param value Its value.
void writeAttribute(std::string& out, std::string_view name, std::string_view value) {
	out += ' ';
	out += name;
	out += "=\"";
	escape(out, value);
	out += '"';
}

/// Writes one of an element's attributes, but those the element is written with otherwise (writeElement()).
/// @param out Where it goes.
/// @param element The element.
/// @param key Which.
/// @param value Its value.
void writeAttribute(std::string& out, const Element& element, Attribute key, std::string_view value) {
	const bool apart = key == Attribute::Address || (key == Attribute::Value && element.tag == Tag::TextArea);
	if(apart) return;
	if(key != Attribute::Checked) return writeAttribute(out, name(key), value);
	if(value == "true") out += " checked";
}

/// Writes a page's elements.
struct Writer {
	const Pictures& pictures; ///< The page's pictures.
	std::string* sheet;       ///< Where the styles go, as classes; nullptr: in the elements.
	std::unordered_map<std::string, std::string> classes{}; ///< The class each set of styles got in it.

	/// Writes an element's styles: as an attribute, or as a class.
	/// @param out Where the element goes.
	/// @param styles The styles.
	void writeStyles(std::string& out, const Values<Style>& styles);
	/// Writes an element's attributes and styles.
	/// @param out Where they go.
	/// @param element The element.
	void writeAttributes(std::string& out, const Element& element);
	/// Writes an element with what is inside it.
	/// @param out Where it goes.
	/// @param element The element.
	void write(std::string& out, const Element& element);
};

void Writer::writeStyles(std::string& out, const Values<Style>& styles) {
	if(styles.entries().empty()) return;
	std::string written;
	for(const auto& [key, value] : styles.entries()) {
		written += name(key);
		written += ':';
		written += value;
		written += ';';
	}
	if(!sheet) return writeAttribute(out, "style", written);
	const auto [known, isNew] = classes.try_emplace(written, "s" + std::to_string(classes.size()));
	writeAttribute(out, "class", known->second);
	// Named three times to win over web/view.css, as an element's own styles do
	const std::string selector = "." + known->second;
	if(isNew) *sheet += selector + selector + selector + "{" + written + "}\n";
}

void Writer::writeAttributes(std::string& out, const Element& element) {
	writeAttribute(out, "data-id", std::to_string(element.id));
	for(const auto& [key, value] : element.attributes.entries()) writeAttribute(out, element, key, value);
	writeStyles(out, element.styles);
}

void Writer::write(std::string& out, const Element& element) { // NOLINT(misc-no-recursion): the page's tree
	const std::string* image = element.tag == Tag::Canvas ? element.attributes.find(Attribute::Image) : nullptr;
	const auto picture = image ? pictures.find(*image) : pictures.end();
	const std::string* address = element.attributes.find(Attribute::Address);
	const std::string_view tag = picture != pictures.end() ? "img" : address ? "a" : name(element.tag);
	out += '<';
	out += tag;
	writeAttributes(out, element);
	if(picture != pictures.end()) {
		writeAttribute(out, "src", picture->second);
		out += " alt=\"\">";
		return;
	}
	if(address) {
		writeAttribute(out, "href", *address);
		out += " rel=\"noopener noreferrer\"";
	}
	out += '>';
	if(element.tag == Tag::Input) return; // never closed
	const std::string* value = element.tag == Tag::TextArea ? element.attributes.find(Attribute::Value) : nullptr;
	if(value) out += '\n'; // the first line break in a textarea is dropped
	escape(out, value ? *value : element.text);
	for(const Element& child : element.children) write(out, child);
	out += "</";
	out += tag;
	out += '>';
}

/// How many pixels a picture is shown in.
struct Size {
	int width = 0;  ///< Across.
	int height = 0; ///< Down.
};

/// Finds the largest each picture is shown, in the pixels of a display of twice the density.
/// @param element Where to look.
/// @param sizes Gets the size of each picture, by its id.
void measure(const Element& element, std::unordered_map<std::string, Size>& sizes) { // NOLINT(misc-no-recursion)
	if(const std::string* image = element.attributes.find(Attribute::Image)) {
		const auto pixels = [&element](Style style) { // "120.5px", as this module writes it
			const std::string* length = element.styles.find(style);
			const float value = length ? std::strtof(length->c_str(), nullptr) : 0.0f; // the "C" locale: a dot
			return static_cast<int>(std::ceil(value * 2.0f));
		};
		Size& size = sizes[*image];
		size = {std::max(size.width, pixels(Style::Width)), std::max(size.height, pixels(Style::Height))};
	}
	for(const Element& child : element.children) measure(child, sizes);
}

/// Whether a text is a language's name as HTML writes it.
/// @param text The text.
/// @return true if so.
bool isLanguage(std::string_view text) {
	return !text.empty() && text.size() <= 35 && std::ranges::all_of(text, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
	});
}

} // namespace

void escape(std::string& out, std::string_view text) {
	for(const char c : text) {
		const auto byte = static_cast<unsigned char>(c);
		if(c == '&') out += "&amp;";
		else if(c == '<') out += "&lt;";
		else if(c == '>') out += "&gt;";
		else if(c == '"') out += "&quot;";
		else if(c == '\'') out += "&#39;";
		else if((byte < 0x20 && c != '\n' && c != '\t') || byte == 0x7F) out += "\xEF\xBF\xBD";
		else out += c;
	}
}

std::string markup(const Page& page, std::string* sheet) {
	const Pictures none;
	std::string out;
	Writer{.pictures = none, .sheet = sheet}.write(out, page.root);
	return out;
}

std::string document(const Page& page, const DocumentOptions& options) {
	std::string out = "<!doctype html>\n<html";
	if(isLanguage(options.language)) writeAttribute(out, "lang", options.language);
	out += ">\n<head>\n<meta charset=\"utf-8\">\n"
	       "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; img-src data:; font-src data:; "
	       "style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'\">\n"
	       "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>";
	escape(out, options.title);
	out += "</title>\n<style>\n";
	if(options.fonts)
		for(const FontFace& face : page.fonts)
			out +=
			    "@font-face{font-family:" + face.name + ";src:url(" + fontAddress(face.bytes, face.characters) + ")}\n";
	out += viewSheet;
	out += "\nbody{margin:0}\n</style>\n</head>\n<body>\n<div class=\"affresco-view\">";
	std::unordered_map<std::string, Size> sizes;
	measure(page.root, sizes);
	Pictures pictures;
	for(const std::shared_ptr<const Bitmap>& image : page.images) {
		const std::string id = std::to_string(image->id());
		const Size shown = sizes[id];
		pictures.emplace(id, pictureAddress(*image, shown.width, shown.height));
	}
	Writer{.pictures = pictures, .sheet = nullptr}.write(out, page.root);
	return out + "</div>\n</body>\n</html>\n";
}

} // namespace affresco::html
