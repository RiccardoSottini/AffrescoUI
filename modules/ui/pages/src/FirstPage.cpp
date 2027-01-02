/// @file
/// server: the first page as an HTML document.

#include "affresco/pages/FirstPage.hpp"

#include "WebAssets.hpp"

#include <affresco/core/Assets.hpp>
#include <affresco/core/Json.hpp>
#include <affresco/core/Sha256.hpp>
#include <affresco/html/Document.hpp>

#include <algorithm>
#include <cstdint>
#include <set>
#include <span>
#include <utility>

namespace affresco::pages {

namespace {

/// Writes an attribute, its value escaped.
/// @param out Where it goes.
/// @param name Its name.
/// @param value Its value.
void writeAttribute(std::string& out, std::string_view name, std::string_view value) {
	out += ' ';
	out += name;
	out += "=\"";
	html::escape(out, value);
	out += '"';
}

/// What a page with scripts may do beside showing itself.
/// @param about The page.
/// @return Directives of its policy.
std::string scriptRules(const FirstPage& about) {
	if(about.scripts.empty()) return "form-action 'none'";
	// The engine is WebAssembly, and its pictures and sounds are made in the page
	if(!about.engine.empty())
		return "script-src 'self' 'wasm-unsafe-eval'; connect-src 'self'; media-src data: blob:; form-action 'none'";
	return "script-src 'self'; connect-src 'self'; form-action 'none'";
}

/// The rules that load the page's fonts.
/// @param fonts The fonts.
/// @return They.
std::string fontRules(const std::vector<PageFont>& fonts) {
	std::string rules;
	// The browser shows its own font until one has come, and looks for a character in the last rule that has it
	const auto add = [&rules](const std::string& name, const std::string& address, const std::string& range) {
		if(address.empty()) return;
		rules += "@font-face{font-family:" + name + ";font-display:swap;src:url(" + address + ")";
		if(!range.empty()) rules += ";unicode-range:" + range;
		rules += "}\n";
	};
	for(const PageFont& font : fonts) {
		add(font.name, font.usual, {});
		add(font.name, font.whole, font.unusual);
	}
	return rules;
}

/// The rules for dark colours: each set of styles once, for all the elements that get it.
/// @param patches The styles (darkStyles()).
/// @return They, without the condition they are for.
std::string darkRules(const std::vector<html::Patch>& patches) {
	std::map<std::uint64_t, std::string> styles; // by element
	for(const html::Patch& patch : patches)
		styles[patch.id] += std::string(html::name(patch.style)) + ":" + (patch.gone ? "unset" : patch.value) + ";";
	std::map<std::string, std::string> elements; // by styles
	for(const auto& [id, written] : styles) elements[written] += ",[data-id=\"" + std::to_string(id) + "\"]";
	std::string rules;
	// ":is" weighs as much as the heaviest it names, an id nothing has: more than the class of the light colours
	for(const auto& [written, names] : elements)
		rules.append(":is(#dark").append(names).append("){").append(written).append("}\n");
	return rules;
}

/// Puts rules under a condition.
/// @param condition The condition of an "@media"; empty for none.
/// @param rules The rules.
/// @return They; empty when there are none.
std::string under(const std::string& condition, std::string rules) {
	if(condition.empty() || rules.empty()) return rules;
	return "@media " + condition + "{\n" + rules + "}\n";
}

/// The rules that show the pictures without a script: a canvas draws nothing by itself.
/// @param pictures The addresses, by id.
/// @return They.
std::string pictureRules(const std::map<std::string, std::string>& pictures) {
	std::string rules;
	for(const auto& [id, address] : pictures)
		rules.append("[data-image=\"")
		    .append(id)
		    .append("\"]{background:url(")
		    .append(address)
		    .append(") 0 0/100% 100% no-repeat}\n");
	return rules;
}

/// What the page's script reads: the session, and where the pictures are.
/// @param about The page.
/// @return It, as JSON.
std::string told(const FirstPage& about) {
	json said = {{"session", about.session}, {"pictures", json::object()}};
	for(const auto& [id, address] : about.pictures) said["pictures"][id] = address;
	if(!about.engine.empty()) said["engine"] = about.engine;
	if(!about.engine.empty() && about.eager) said["eager"] = true;
	return said.dump();
}

} // namespace

std::string policyFor(std::string_view sheet, std::string_view more) {
	const auto hash = sha256::digest(sheet);
	std::string policy = "default-src 'none'; style-src 'sha256-";
	policy += encodeBase64(std::string_view(reinterpret_cast<const char*>(hash.data()), hash.size()));
	policy += "'; img-src 'self'; font-src 'self'; base-uri 'none'; frame-ancestors 'none'";
	if(!more.empty()) {
		policy += "; ";
		policy += more;
	}
	return policy;
}

std::vector<html::Patch> darkStyles(const html::Page& light, const html::Page& dark) {
	std::vector<html::Patch> patches = html::difference(light, dark);
	// Neither an element only the dark one has: a sheet adds none
	std::set<std::uint64_t> added;
	for(const html::Patch& patch : patches)
		if(patch.kind == html::Patch::Kind::Add) added.insert(patch.element.id);
	std::erase_if(patches, [&added](const html::Patch& patch) {
		return patch.kind != html::Patch::Kind::Style || added.contains(patch.id);
	});
	return patches;
}

WrittenPage writeFirstPage(const std::vector<PageLayout>& layouts, const FirstPage& about) {
	std::string sheet(assets::viewSheet());
	sheet += assets::liveSheet();
	sheet += fontRules(about.fonts);
	sheet += pictureRules(about.pictures);
	std::string body;
	for(std::size_t i = 0; i < layouts.size(); ++i) {
		const std::string width = (i == 0 ? std::to_string(narrowPage) : std::to_string(narrowPage - 1) + ".98");
		const std::string shown = layouts.size() < 2 ? "" : (i == 0 ? "(min-width:" : "(max-width:") + width + "px)";
		std::string styles;
		body += "<div class=\"affresco-view\"" + std::string(i == 0 ? "" : " data-narrow") + ">" +
		        html::markup(*layouts[i].page, &styles) + "</div>\n";
		sheet += under(shown, std::move(styles));
		sheet +=
		    under("(prefers-color-scheme:dark)" + (shown.empty() ? "" : " and " + shown), darkRules(layouts[i].dark));
	}
	if(layouts.size() > 1)
		sheet += "@media (min-width:" + std::to_string(narrowPage) +
		         "px){.affresco-view[data-narrow]{display:none}}\n" +
		         "@media (max-width:" + std::to_string(narrowPage - 1) + ".98" +
		         "px){.affresco-view:not([data-narrow]){display:none}}\n";
	std::erase(sheet,
	           '<'); // nothing written above has one: whatever a font or a style is called, the element ends once

	std::string out = "<!doctype html>\n<html";
	if(!about.language.empty()) writeAttribute(out, "lang", about.language);
	out += ">\n<head>\n<meta charset=\"utf-8\">\n";
	std::string policy = policyFor(sheet, scriptRules(about));
	if(about.carriesPolicy) {
		std::string carried = policy;
		constexpr std::string_view framing = "; frame-ancestors 'none'"; // only a header can say it
		if(const std::size_t at = carried.find(framing); at != std::string::npos) carried.erase(at, framing.size());
		out += "<meta http-equiv=\"Content-Security-Policy\"";
		writeAttribute(out, "content", carried);
		out += ">\n";
	}
	out += R"(<meta name="viewport" content=")";
	// With a script the page is laid out again for the real width; without one, the browser fits the one it has
	const bool fits = !about.scripts.empty() || layouts.size() > 1;
	out += fits ? "width=device-width, initial-scale=1" : "width=" + std::to_string(layouts.front().width);
	out += "\">\n<meta name=\"color-scheme\" content=\"light dark\">\n<title>";
	html::escape(out, about.title);
	out += "</title>\n";
	for(const auto& [language, address] : about.others) {
		out += "<link rel=\"alternate\"";
		writeAttribute(out, "hreflang", language);
		writeAttribute(out, "href", address);
		out += ">\n";
	}
	if(!about.scripts.empty()) {
		out += "<meta name=\"affresco\"";
		writeAttribute(out, "content", told(about));
		out += ">\n<link rel=\"modulepreload\"";
		writeAttribute(out, "href", about.scripts + "view.js");
		out += ">\n<script type=\"module\" async";
		writeAttribute(out, "src", about.scripts + "live.js");
		out += "></script>\n";
	}
	out += "<style>" + sheet + "</style>\n</head>\n<body>\n" + body + "</body>\n</html>\n";
	return {.html = std::move(out), .policy = std::move(policy)};
}

} // namespace affresco::pages
