/// @file
/// devices: finding the files an app names, and a device's copies of them (AppFiles.hpp).

#include "AppFiles.hpp"
#include "Messages.hpp"

#include "Mirror.hpp"
#include "Sha256.hpp"

#include "affresco/core/Assets.hpp"
#include "affresco/core/Log.hpp"
#include "affresco/format/Runtime.hpp"
#include "affresco/vcs/Repository.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>

namespace affresco::devices {

namespace {

constexpr std::size_t maxName = 512;         ///< The longest file name looked up.
constexpr std::size_t filesKept = 4;         ///< Files kept in memory while devices fetch them.
constexpr std::string_view upFolder = "../"; ///< Out of a folder.

/// The type of a picture or a sound, by its name.
/// @param name The name.
/// @return The type; empty for anything else.
std::string_view mediaType(std::string_view name) {
	const std::string_view type = assetTypeOf(name);
	return type.starts_with("image/") || type.starts_with("audio/") || type == soundType ? type : std::string_view();
}

/// Whether a text can be a file's name relative to the app's folder: not an address, not a place of the machine.
/// @param name The text.
/// @return Whether it can.
bool isRelative(std::string_view name) {
	if(name.empty() || name.size() > maxName || name.front() == '/' || name.front() == '~') return false;
	return std::ranges::none_of(
	    name, [](char c) { return static_cast<unsigned char>(c) < 0x20U || c == ':' || c == '\\' || c == '"'; });
}

/// Whether a text names a folder of its own below or beside the app's: "../assets/art/", never "../" alone.
/// @param name The text.
/// @return Whether it does.
bool namesFolder(std::string_view name) {
	if(!isRelative(name) || !name.ends_with('/')) return false;
	const std::string_view inside = name.substr(0, name.size() - 1);
	const std::size_t slash = inside.rfind('/');
	const std::string_view last = slash == std::string_view::npos ? inside : inside.substr(slash + 1);
	return !last.empty() && last != "." && last != "..";
}

/// Whether bytes begin as a font's do.
/// @param bytes The bytes.
/// @return Whether they do.
bool isFont(std::string_view bytes) {
	using namespace std::string_view_literals;
	static constexpr std::array beginnings = {"\0\1\0\0"sv, "OTTO"sv, "true"sv, "ttcf"sv};
	return std::ranges::any_of(beginnings, [&](std::string_view start) { return bytes.starts_with(start); });
}

/// Reads a file, if it is no longer than one offered may be.
/// @param file The file.
/// @return Its bytes; std::nullopt if it can't be read, or is longer.
std::optional<std::string> readFile(const std::filesystem::path& file) {
	std::error_code error;
	if(!std::filesystem::is_regular_file(file, error) || std::filesystem::file_size(file, error) > FileLimits::bytes ||
	   error)
		return std::nullopt;
	std::ifstream in(file, std::ios::binary);
	std::string bytes((std::istreambuf_iterator<char>(in)), {});
	if(bytes.empty() || bytes.size() > FileLimits::bytes) return std::nullopt;
	return bytes;
}

/// A text with each `{{...}}` in it as '*'.
/// @param text The text.
/// @return It.
std::string patternOf(const std::string& text) {
	std::string pattern;
	for(std::size_t at = 0; at < text.size();) {
		const std::size_t open = text.find("{{", at);
		const std::size_t close = open == std::string::npos ? open : text.find("}}", open);
		if(close == std::string::npos) return pattern + text.substr(at);
		pattern += text.substr(at, open - at) + "*";
		at = close + 2;
	}
	return pattern;
}

/// Whether a name fits a pattern.
/// @param name The name.
/// @param pattern The pattern: '*' is any characters but '/'.
/// @return Whether it does.
bool fits(std::string_view name, std::string_view pattern) {
	std::size_t star = std::string_view::npos; // the last '*' met, and how much of the name it stands for so far
	std::size_t from = 0;
	std::size_t n = 0;
	std::size_t p = 0;
	while(n < name.size()) {
		if(p < pattern.size() && pattern[p] == '*') {
			star = p++;
			from = n;
		} else if(p < pattern.size() && pattern[p] == name[n]) {
			++p;
			++n;
		} else if(star != std::string_view::npos && name[from] != '/') {
			p = star + 1;
			n = ++from;
		} else {
			return false;
		}
	}
	return pattern.find_first_not_of('*', p) == std::string_view::npos;
}

/// Runs a function for every text in a value.
/// @param value The value.
/// @param run Takes the text.
void eachText(const json& value, const std::function<void(const std::string&)>& run) {
	if(value.is_string()) run(value.get_ref<const std::string&>());
	else if(value.is_structured())
		for(const json& inside : value) eachText(inside, run);
}

} // namespace

/* The home's */

void OfferedFiles::offerDocument(const json& document, const json& program) {
	const json& fonts = member(document, "fonts");
	if(fonts.is_object())
		for(const json& font : fonts) offerFont(textOf(font, "file"));
	for(const AssetInfo& asset : repository_.assets()) {
		if(!looked_.insert(asset.sha256).second) continue;
		assets_.emplace(asset.sha256, asset.name);
		add({{}, asset.sha256, asset.size}, {});
	}
	eachText(document, [this](const std::string& text) { offerText(text); });
	eachText(program, [this](const std::string& source) { offerSource(source); });
}

void OfferedFiles::offer(const json& value) {
	eachText(value, [this](const std::string& text) {
		if(!closed_ && text.size() <= maxName && !text.contains("{{") && !mediaType(text).empty() &&
		   !excluded_.contains(text))
			offerFile(text);
	});
}

void OfferedFiles::exclude(const json& value) {
	eachText(value, [this](const std::string& text) {
		if(closed_ || text.size() > maxName || mediaType(text).empty()) return;
		if(excluded_.size() >= FileLimits::looked) closed_ = true;
		else excluded_.insert(text);
	});
}

void OfferedFiles::offerText(const std::string& text) {
	if(text.size() > maxName || mediaType(text).empty()) return;
	if(!text.contains("{{")) {
		offerFile(text);
		return;
	}
	const std::string pattern = patternOf(text);
	const std::size_t slash = pattern.rfind('/', pattern.find('*'));
	offerFolder(slash == std::string::npos ? "./" : pattern.substr(0, slash + 1),
	            slash == std::string::npos ? "./" + pattern : pattern);
}

void OfferedFiles::offerSource(const std::string& source) {
	for(std::size_t at = source.find('"'); at != std::string::npos;) { // what is between any two quotes is looked at
		const std::size_t end = source.find('"', at + 1);
		if(end == std::string::npos) return;
		if(end - at - 1 <= maxName) {
			const std::string text = source.substr(at + 1, end - at - 1);
			if(namesFolder(text)) offerFolder(text, {});
			else offerText(text);
		}
		at = end;
	}
}

void OfferedFiles::offerFolder(const std::string& folder, const std::string& pattern) {
	if(!isRelative(folder) || looked_.size() >= FileLimits::looked) return;
	if(!looked_.insert(folder + "\n" + pattern).second) return;
	const std::optional<std::filesystem::path> place = runtime_.mirror().file(folder);
	if(!place) return;
	std::error_code error;
	std::vector<std::string> names; // in one order on every machine
	std::size_t seen = 0;
	for(std::filesystem::recursive_directory_iterator file(*place, error), end;
	    !error && file != end && seen < FileLimits::looked; file.increment(error), ++seen) {
		std::string name = folder + file->path().lexically_relative(*place).generic_string();
		if(!mediaType(name).empty() && (pattern.empty() || fits(name, pattern))) names.push_back(std::move(name));
	}
	std::ranges::sort(names);
	for(const std::string& name : names) offerFile(name.starts_with("./") && folder == "./" ? name.substr(2) : name);
}

void OfferedFiles::offerFile(const std::string& name) {
	if(!isRelative(name) || looked_.size() >= FileLimits::looked || !looked_.insert(name).second) return;
	const std::optional<std::filesystem::path> file = runtime_.mirror().file(name);
	if(!file) return;
	const std::optional<std::string> bytes = readFile(*file);
	if(bytes && !assetBytesProblem(mediaType(name), *bytes))
		add({name, vcs::detail::sha256(*bytes), bytes->size()}, *file);
}

// A document reads its fonts from anywhere, unlike its pictures: what is offered is only ever a font
void OfferedFiles::offerFont(const std::string& name) {
	if(!isRelative(name) || runtime_.mirror().folder().empty() || !looked_.insert(name).second) return;
	const std::filesystem::path file = runtime_.mirror().folder() / name;
	const std::optional<std::string> bytes = readFile(file);
	if(bytes && isFont(*bytes)) add({name, vcs::detail::sha256(*bytes), bytes->size()}, file);
}

void OfferedFiles::add(FileEntry entry, std::filesystem::path file) {
	if(entry.size > FileLimits::bytes || entries_.size() >= FileLimits::files ||
	   total_ + entry.size > FileLimits::allBytes) {
		affresco::log(LogLevel::Warning, "AffrescoUI devices: a file is left out, too large or one too many: " +
		                                     (entry.name.empty() ? "an asset" : entry.name));
		return;
	}
	total_ += entry.size;
	if(!file.empty()) files_.emplace(entry.sha256, std::move(file));
	entries_.push_back(std::move(entry));
}

json OfferedFiles::listed(std::size_t from) const {
	json list = json::array();
	for(std::size_t i = from; i < entries_.size(); ++i)
		list.push_back({{"name", entries_[i].name}, {"sha256", entries_[i].sha256}, {"size", entries_[i].size}});
	return list;
}

std::optional<std::string> OfferedFiles::piece(const std::string& sha256, std::uint64_t offset) {
	auto kept = std::ranges::find(read_, sha256, [](const auto& file) { return file.first; });
	if(kept == read_.end()) {
		std::shared_ptr<const std::string> bytes;
		if(const auto file = files_.find(sha256); file != files_.end()) {
			if(std::optional<std::string> now = readFile(file->second))
				bytes = std::make_shared<const std::string>(std::move(*now));
		} else if(const auto asset = assets_.find(sha256); asset != assets_.end()) {
			bytes = repository_.assetBytes(asset->second);
		}
		if(!bytes || vcs::detail::sha256(*bytes) != sha256) return std::nullopt; // gone, or another now
		if(read_.size() >= filesKept) read_.pop_front();
		read_.emplace_back(sha256, std::move(bytes));
		kept = std::prev(read_.end());
	}
	const std::string& bytes = *kept->second;
	if(offset >= bytes.size()) return std::nullopt;
	return bytes.substr(static_cast<std::size_t>(offset), FileLimits::chunkBytes);
}

/* A device's */

FetchedFiles::FetchedFiles(std::filesystem::path shared) : shared_(std::move(shared)) {
	// Deep enough that a name going up a few folders, to fonts apps share, stays inside
	appFolder_ = folder_.path() / "a" / "b" / "c" / "d" / "e" / "f" / "g" / "app";
	std::error_code error;
	std::filesystem::create_directories(appFolder_, error);
}

std::filesystem::path FetchedFiles::placeOf(const FileEntry& entry) const {
	if(entry.name.empty()) return folder_.path() / "assets" / entry.sha256;
	if(!isRelative(entry.name)) return {};
	const std::filesystem::path place = (appFolder_ / entry.name).lexically_normal();
	const std::string inside = place.lexically_relative(folder_.path().lexically_normal()).generic_string();
	return inside.empty() || inside == "." || inside == ".." || inside.starts_with(upFolder) ? std::filesystem::path()
	                                                                                         : place;
}

std::vector<std::string> FetchedFiles::expect(const json& list) {
	std::vector<std::string> assets;
	if(!list.is_array() || list.size() > FileLimits::files) return assets;
	for(const json& item : list) {
		FileEntry entry{textOf(item, "name"), textOf(item, "sha256"), numberOf(item, "size")};
		const bool named =
		    entry.sha256.size() == 64 && entry.sha256.find_first_not_of("0123456789abcdef") == std::string::npos;
		if(!named || entry.size == 0 || entry.size > FileLimits::bytes) continue;
		if(entry.name.empty()) assets.push_back(entry.sha256);
		if(!reuse(entry)) waiting_.push_back(std::move(entry));
	}
	return assets;
}

bool FetchedFiles::reuse(const FileEntry& entry) {
	const std::string& name = entry.name.empty() ? entry.sha256 : entry.name;
	if(const auto here = here_.find(name); here != here_.end() && here->second == entry.sha256) return true;
	if(placeOf(entry).empty()) return true; // nowhere to put it
	std::vector<std::filesystem::path> same;
	for(const auto& [other, sha256] : here_)
		if(sha256 == entry.sha256) same.push_back(placeOf({other == sha256 ? std::string() : other, sha256, 0}));
	if(!shared_.empty() && !entry.name.empty()) same.push_back(shared_ / std::filesystem::path(entry.name).filename());
	for(const std::filesystem::path& file : same) {
		std::error_code error;
		if(std::filesystem::file_size(file, error) != entry.size || error) continue;
		const std::optional<std::string> bytes = readFile(file);
		if(!bytes || vcs::detail::sha256(*bytes) != entry.sha256) continue;
		keep({entry}, *bytes);
		return true;
	}
	return false;
}

std::optional<std::pair<std::string, std::uint64_t>> FetchedFiles::next() const {
	if(waiting_.empty()) return std::nullopt;
	return std::pair(waiting_.front().sha256, static_cast<std::uint64_t>(partial_.size()));
}

void FetchedFiles::take(const std::string& sha256, std::uint64_t offset, const std::optional<std::string>& bytes) {
	if(waiting_.empty() || waiting_.front().sha256 != sha256 || offset != partial_.size()) return; // not what was asked
	const std::uint64_t size = waiting_.front().size;
	if(bytes && !bytes->empty() && partial_.size() + bytes->size() <= size) {
		partial_ += *bytes;
		if(partial_.size() < size) return;
	} else {
		partial_.clear(); // the home hasn't it any more: the app shows without it
	}
	const std::string whole = std::exchange(partial_, {});
	std::vector<FileEntry> come;
	std::erase_if(waiting_, [&](const FileEntry& entry) {
		if(entry.sha256 != sha256) return false;
		come.push_back(entry);
		return true;
	});
	if(!whole.empty() && vcs::detail::sha256(whole) == sha256) keep(come, whole);
	else affresco::log(LogLevel::Warning, "AffrescoUI devices: a file didn't arrive: " + come.front().name);
}

void FetchedFiles::keep(const std::vector<FileEntry>& entries, const std::string& bytes) {
	for(const FileEntry& entry : entries) {
		const std::filesystem::path place = placeOf(entry);
		if(place.empty()) continue;
		std::error_code error;
		std::filesystem::create_directories(place.parent_path(), error);
		std::ofstream out(place, std::ios::binary | std::ios::trunc);
		out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		if(out) here_.insert_or_assign(entry.name.empty() ? entry.sha256 : entry.name, entry.sha256);
	}
}

std::optional<std::string> FetchedFiles::asset(const std::string& sha256) const {
	return here_.contains(sha256) ? readFile(placeOf({{}, sha256, 0})) : std::nullopt;
}

} // namespace affresco::devices
