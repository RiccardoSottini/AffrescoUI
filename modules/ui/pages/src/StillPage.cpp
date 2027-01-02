/// @file
/// pages::StillPage and writeSite(): pages that need no server of ours.

#include "affresco/pages/StillPage.hpp"

#include "affresco/pages/PageFonts.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/core/Sha256.hpp>
#include <affresco/html/Document.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <ranges>
#include <stdexcept>
#include <utility>

namespace affresco::pages {

namespace {

/// Writes a site's files.
class SiteFiles {
public:
	/// Into a folder.
	/// @param folder The folder.
	/// @param shelf Where the pages' files are.
	SiteFiles(std::filesystem::path folder, const FileShelf& shelf) : folder_(std::move(folder)), shelf_(shelf) {}

	/// Writes a file.
	/// @param name Its name in the folder.
	/// @param bytes What it holds.
	void write(const std::string& name, std::string_view bytes) {
		const std::filesystem::path path = folder_ / std::filesystem::path(name);
		std::filesystem::create_directories(path.parent_path());
		std::ofstream file(path, std::ios::binary);
		file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		file.close();
		if(!file) throw std::runtime_error("can't write " + path.string());
		written += bytes.size();
	}

	/// Writes a file of the shelf, once, called by its contents.
	/// @param address Its address on a server ("/f/<name>"); empty for none.
	/// @param up What leads from the page to the folder: "" or "../".
	/// @return Its address from the page; empty for none.
	std::string keep(const std::string& address, const std::string& up) {
		if(address.empty()) return {};
		const auto known = names_.find(address);
		if(known != names_.end()) return up + known->second;
		const auto held = shelf_.find(std::string_view(address).substr(filesPath.size()));
		if(!held) throw std::runtime_error("a file of the page is gone");
		const WebFile& file = held->file();
		const std::string name =
		    "files/" + sha256::hex(*file.bytes).substr(0, 16) + (file.type == "image/png" ? ".png" : ".ttf");
		write(name, *file.bytes);
		names_.emplace(address, name);
		return up + name;
	}

	std::size_t written = 0; ///< Bytes written.

private:
	std::filesystem::path folder_;             ///< Where.
	const FileShelf& shelf_;                   ///< The pages' files.
	std::map<std::string, std::string> names_; ///< The files written, by their addresses.
};

/// Whether a text is a language's tag, which a page's folder can be called by.
/// @param text The text.
/// @return true if it holds only ASCII letters, digits and dashes, at most 35.
bool isTag(std::string_view text) {
	constexpr std::string_view allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";
	return !text.empty() && text.size() <= 35 && text.find_first_not_of(allowed) == std::string_view::npos;
}

} // namespace

Display likelyDisplay(bool phone) noexcept {
	return phone ? Display{.width = 390, .height = 844, .scale = 3.0f, .touch = true} : Display{};
}

StillPage StillPage::read(const PageOpener& open) {
	StillPage page;
	for(const bool phone : {false, true}) {
		const std::unique_ptr<LivePage> session = open(likelyDisplay(phone));
		(phone ? page.narrow : page.wide) = session->show();
		FirstPage about = session->about();
		std::ranges::copy(session->pictures(), std::back_inserter(page.pictures));
		page.about.title = about.title;
		page.about.pictures.merge(about.pictures);
		for(PageFont& font : about.fonts)
			if(std::ranges::find(page.about.fonts, font.name, &PageFont::name) == page.about.fonts.end())
				page.about.fonts.push_back(std::move(font));
	}
	return page;
}

WrittenPage StillPage::write() const {
	return writeFirstPage({{.page = &wide.light, .dark = wide.dark, .width = likelyDisplay(false).width},
	                       {.page = &narrow.light, .dark = narrow.dark, .width = likelyDisplay(true).width}},
	                      about);
}

std::vector<std::string> languagesOf(std::string_view document) {
	std::vector<std::string> languages;
	const json parsed = json::parse(document, nullptr, false);
	const json strings = parsed.is_object() ? parsed.value("strings", json::object()) : json::object();
	if(!strings.is_object()) return languages;
	for(const auto& [key, value] : strings.items())
		if(value.is_object() && key != "locale" && isTag(key)) languages.push_back(key);
	const json usual = strings.value("default", json("en"));
	const auto first = std::ranges::find_if(languages, [&usual](const std::string& tag) { return usual == tag; });
	if(first != languages.end()) std::rotate(languages.begin(), first, std::next(first));
	return languages;
}

WrittenSite writeSite(Application& application, Executor& loop, const ServedApp& app,
                      const std::filesystem::path& folder) {
	std::string document;
	{
		AppSession first(application, loop, app, {}, {}, {});
		document = first.screen().documentJson();
	}
	FileShelf shelf;
	PageFonts fonts(shelf, document);
	Farewells farewells;
	SiteFiles files(folder, shelf);
	std::vector<std::string> languages = languagesOf(document);
	if(languages.empty()) languages.emplace_back("en");
	WrittenSite site;
	for(const std::string& language : languages) {
		StillPage page = StillPage::read([&](const Display& display) {
			return std::make_unique<LivePage>(
			    std::make_unique<AppSession>(application, loop, app, std::filesystem::path(), display, language), fonts,
			    shelf, farewells);
		});
		const std::string up = language == languages.front() ? "" : "../";
		page.about.language = language;
		page.about.carriesPolicy = true;
		for(const std::string& other : languages) {
			if(languages.size() < 2) break;
			std::string address = up;
			if(other != languages.front()) address.append(other).append("/");
			page.about.others.emplace(other, address.append("index.html"));
		}
		for(PageFont& font : page.about.fonts) {
			font.usual = files.keep(font.usual, up);
			font.whole = files.keep(font.whole, up);
		}
		for(auto& [id, address] : page.about.pictures) address = files.keep(address, up);
		const std::string name = up.empty() ? "index.html" : language + "/index.html";
		files.write(name, page.write().html);
		site.pages.push_back(name);
	}
	site.bytes = files.written;
	return site;
}

} // namespace affresco::pages
