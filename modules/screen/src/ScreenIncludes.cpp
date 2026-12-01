/// @file
/// @brief A screen's includes (ScreenIncludes.hpp, resolveIncludes()): each included file read as a plain file of at
/// most 16 MiB, inside the app's folders, and merged into the screen, the including file's entries winning.

#include "ScreenFiles.hpp"
#include "ScreenIncludes.hpp"

#include "affresco/Screen.hpp"
#include "affresco/core/Log.hpp"
#include "affresco/format/Migrate.hpp"
#include "affresco/lisp/Document.hpp"
#include "affresco/notation/Notation.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {

namespace {

constexpr std::uintmax_t maxIncludeBytes = 16U << 20; ///< An included file, at most 16 MiB.
/// Files read for one screen's includes, at most: a file two files include is read for each, so files that include
/// many files including many more would read without end within the depth.
constexpr std::size_t maxIncludeReads = 1024;

/// @brief Reads an included file.
/// @param path The file.
/// @param name What a program calls it, as the include names it.
/// @return Its JSON object.
/// @throws ScreenError If it can't be read, isn't a plain file of at most 16 MiB, isn't a JSON object, or nests too
/// deeply.
json readInclude(const std::filesystem::path& path, const std::string& name) {
	std::error_code error;
	if(!std::filesystem::is_regular_file(path, error)) // a device or a pipe would read without end
		throw ScreenError("AffrescoUI screen: include: " + path.string() + " is not a file");
	if(std::filesystem::file_size(path, error) > maxIncludeBytes || error)
		throw ScreenError("AffrescoUI screen: include: " + path.string() + " is over 16 MiB");
	const std::ifstream file(path, std::ios::binary);
	if(!file) throw ScreenError("AffrescoUI screen: include: could not open " + path.string());
	// One more than the most, so that a file that grew since its size was checked is refused too
	const std::string text = detail::readAll(*file.rdbuf(), maxIncludeBytes + 1);
	if(text.size() > maxIncludeBytes)
		throw ScreenError("AffrescoUI screen: include: " + path.string() + " is over 16 MiB");
	json part;
	try {
		part = lisp::readDocument(text, path, name);
	} catch(const json::parse_error&) { // NOLINT(bugprone-empty-catch): reported below, as not a JSON object
	} catch(const notation::NotationError&) {
		throw; // names the file, the line and the column already
	} catch(const lisp::LispError&) {
		throw; // the same
	} catch(const DocumentError& deep) {
		throw ScreenError("AffrescoUI screen: include: " + path.string() + ": " + deep.what());
	}
	if(!part.is_object()) throw ScreenError("AffrescoUI screen: include: " + path.string() + " is not a JSON object");
	return part;
}

/// @brief Merges two objects key by key: `part`'s entries come first and `document`'s win.
/// @param document The including file's object, which receives the merge.
/// @param part The included file's, moved into it.
void mergeObject(json& document, json&& part) {
	for(auto entry = document.begin(); entry != document.end(); ++entry) part[entry.key()] = std::move(entry.value());
	document = std::move(part);
}

/// @brief Merges an included file's section into the screen's own section of the same name.
/// @param section The screen's section, which receives the merge.
/// @param key Its name: "menus" and "strings" merge one level deeper, menu by menu and locale by locale.
/// @param part The included file's section, moved into it.
void mergeSection(json& section, std::string_view key, json&& part) {
	if(key == "menus" || key == "strings") // a locale's keys merge, like a menu's items
		for(auto menu = part.begin(); menu != part.end(); ++menu) {
			if(!menu->is_object()) continue;
			const auto own = section.find(menu.key());
			if(own != section.end() && own->is_object()) mergeObject(*own, std::move(menu.value()));
		}
	mergeObject(section, std::move(part));
}

/// @brief Adds an included file's list to the screen's: its entries first, then the screen's it doesn't have.
/// @param list The screen's list, which receives the merge.
/// @param part The included file's, moved into it.
void mergeList(json& list, json&& part) {
	for(json& entry : list)
		if(std::ranges::find(part, entry) == part.end()) part.push_back(std::move(entry));
	list = std::move(part);
}

/// @brief Warns of each entry of one section of an included file that an earlier included file already gave
/// differently (warnOfTwiceDefined()).
/// @param section The screen's section, with the earlier includes merged.
/// @param own The screen's own entries of that section before any include, or nullptr if it had none.
/// @param key The section's name.
/// @param part The included file's section.
/// @param name What the include names the file.
void warnOfTwiceDefinedIn(const json& section, const json* own, const std::string& key, const json& part,
                          const std::string& name) {
	for(const auto& [entry, given] : part.items()) {
		const auto earlier = section.find(entry);
		if(earlier == section.end() || *earlier == given) continue;
		if(own != nullptr && own->contains(entry)) continue;
		std::string message = "AffrescoUI screen: include: ";
		message.append(name).append(" defines ").append(key).append(".").append(entry);
		message += ", which an earlier include already defines: the earlier one is kept";
		affresco::log(LogLevel::Warning, message);
	}
}

/// @brief Warns of each entry an included file gives that an earlier included file already gave differently: two
/// parts defining the same name, where the earlier one silently wins. The including file's own entries are meant to
/// win, and aren't warned of; nor are "strings" and "menus", which merge deeper.
/// @param document The screen, with the earlier includes merged.
/// @param own The sections the screen had before any include.
/// @param part The included file.
/// @param name What the include names it.
void warnOfTwiceDefined(const json& document, const json& own, const json& part, const std::string& name) {
	for(const auto& [key, value] : part.items()) {
		if(!value.is_object() || key == "strings" || key == "menus") continue;
		const auto section = document.find(key);
		if(section == document.end() || !section->is_object()) continue;
		const auto ownSection = own.find(key);
		const bool hasOwn = ownSection != own.end() && ownSection->is_object();
		warnOfTwiceDefinedIn(*section, hasOwn ? &*ownSection : nullptr, key, value, name);
	}
}

/// @brief Merges one included file into a screen: each of its sections comes first and the screen's entries win;
/// the screen's own root and window (and format and version) are kept, and an include's "$schema" is dropped. Menus
/// merge one level deeper, menu by menu, so several files can add items to the same menu; "persist" lists join.
/// @param document The screen.
/// @param part The included file, its own includes already merged; its sections are moved into the screen.
void mergeInclude(json& document, json part) {
	static constexpr std::array<std::string_view, 5> screensOwn = {"$schema", "format", "version", "root", "window"};
	for(auto entry = part.begin(); entry != part.end(); ++entry) {
		const std::string& key = entry.key();
		json& value = entry.value();
		const auto found = document.find(key);
		if(std::ranges::find(screensOwn, key) != screensOwn.end()) {
			if(found == document.end() && key != "$schema") document[key] = std::move(value);
		} else if(found == document.end()) {
			document[key] = std::move(value);
		} else if(value.is_object() && found->is_object()) {
			mergeSection(*found, key, std::move(value));
		} else if(key == "persist" && value.is_array() && found->is_array()) {
			mergeList(*found, std::move(value));
		}
	}
}

/// @brief Checks that an include is inside one of the folders allowed, once links are resolved.
/// @param path The include.
/// @param roots The folders, canonical; none for anywhere.
/// @throws ScreenError If it is outside them.
void checkInside(const std::filesystem::path& path, std::span<const std::filesystem::path> roots) {
	if(roots.empty()) return;
	std::error_code error;
	const std::filesystem::path file = std::filesystem::canonical(path, error);
	const auto within = [&](const std::filesystem::path& root) {
		return !error && std::ranges::mismatch(root, file).in1 == root.end();
	};
	if(std::ranges::none_of(roots, within))
		throw ScreenError("AffrescoUI screen: include: " + path.string() +
		                  " is outside the app's folder and the shared folder beside it");
}

/// @brief Where an include is, and what a program calls the file: its path from the entry's folder, so that two files
/// of one name in two folders are two files of the program, and a required file (reference/namespaces.md) has one name
/// whichever file requires it.
struct IncludeChain {
	std::filesystem::path folder;                  ///< The including file's folder, from the entry's.
	std::vector<std::filesystem::path> containing; ///< The files that include it, to the entry: each read once.
	std::size_t* reads = nullptr; ///< The files read for the screen so far; owned by resolveIncludes(), for the call.
};

/// @brief The entries a file gives itself in its sections, which are meant to win over its includes'.
/// @param document The file.
/// @return Each object section's name, holding each of its entry names (as null).
[[nodiscard]] json ownEntries(const json& document) {
	json own;
	for(const auto& [key, value] : document.items())
		if(value.is_object()) {
			own[key] = json::object();
			for(const auto& [entry, given] : value.items()) own[key][entry] = nullptr;
		}
	return own;
}

void resolveIncludesIn(json& document, const std::filesystem::path& baseDirectory, bool& migrated,
                       std::span<const std::filesystem::path> roots, int depth, detail::SourceMap* sources,
                       const std::string& file, const IncludeChain& chain);

/// @brief Takes a document's "include" out of it.
/// @param document The document, which has one.
/// @return Its files: a list, a single file made one.
/// @throws ScreenError If it is neither a list nor a file.
json takeIncludes(json& document) {
	json includes = std::move(document["include"]);
	document.erase("include");
	if(includes.is_string()) {
		json list = json::array();
		list.push_back(std::move(includes));
		includes = std::move(list);
	}
	if(!includes.is_array()) throw ScreenError("AffrescoUI screen: include: expected a list of files");
	return includes;
}

/// @brief Reads one included file, its own includes merged into it.
/// @param name The file, as the including document names it.
/// @param baseDirectory Where the including document's include paths are resolved from.
/// @param migrated Set if it, or one it includes, was written for version 1.
/// @param roots The folders every include must be in, or none for anywhere.
/// @param depth Includes inside includes so far, the including document's.
/// @param sources Receives which file each of its entries came from (may be nullptr).
/// @param chain Where the including document is.
/// @return The file, or nothing if a file that includes it is that file (two files that require each other): its
/// entries are there already.
/// @throws ScreenError If it, or one it includes, can't be read.
std::optional<json> readPart(const std::string& name, const std::filesystem::path& baseDirectory, bool& migrated,
                             std::span<const std::filesystem::path> roots, int depth, detail::SourceMap* sources,
                             const IncludeChain& chain) {
	const std::filesystem::path path = baseDirectory / name;
	checkInside(path, roots);
	const std::filesystem::path normal = path.lexically_normal();
	if(std::ranges::find(chain.containing, normal) != chain.containing.end()) return std::nullopt; // read already
	const std::filesystem::path named = (chain.folder / name).lexically_normal();
	if(++*chain.reads > maxIncludeReads)
		throw ScreenError("AffrescoUI screen: include: over " + std::to_string(maxIncludeReads) +
		                  " files read (files that include each other many times?)");
	json part = readInclude(path, named.generic_string());
	if(!format::migrate(part).empty()) migrated = true;
	IncludeChain inner{named.parent_path(), chain.containing, chain.reads};
	inner.containing.push_back(normal);
	resolveIncludesIn(part, path.parent_path(), migrated, roots, depth + 1, sources, normal.generic_string(), inner);
	return part;
}

/// @brief resolveIncludes(), with where the document is in the chain of includes.
/// @param document The screen, or an included file.
/// @param baseDirectory Where its include paths are resolved from.
/// @param migrated Set if one of them was written for version 1.
/// @param roots The folders every include must be in, or none for anywhere.
/// @param depth Includes inside includes so far.
/// @param sources Receives which file each entry came from (may be nullptr).
/// @param file The file this document is, for @p sources.
/// @param chain Where it is: an include of a file that includes it (two files that require each other) is skipped, as
/// its entries are there already.
/// @throws ScreenError If an include can't be read.
void resolveIncludesIn(json& document, const std::filesystem::path& baseDirectory, bool& migrated,
                       std::span<const std::filesystem::path> roots, int depth, detail::SourceMap* sources,
                       const std::string& file, const IncludeChain& chain) {
	if(sources != nullptr) sources->claimDocument(document, file);
	if(!document.is_object() || !document.contains("include")) return;
	if(depth > 8) throw ScreenError("AffrescoUI screen: include: nested too deeply (a file includes itself?)");
	const json includes = takeIncludes(document);
	const json own = ownEntries(document);
	for(const json& name : includes) {
		if(!name.is_string()) throw ScreenError("AffrescoUI screen: include: expected file names");
		const std::string& named = name.get_ref<const std::string&>();
		detail::SourceMap partSources;
		std::optional<json> part =
		    readPart(named, baseDirectory, migrated, roots, depth, sources != nullptr ? &partSources : nullptr, chain);
		if(!part) continue;
		warnOfTwiceDefined(document, own, *part, named);
		mergeInclude(document, std::move(*part));
		if(sources != nullptr) sources->absorb(std::move(partSources));
	}
}

} // namespace

namespace detail {

/// @brief Merges a screen's "include" files into it (recursively, at most 8 deep): each section of an included file
/// comes first and the including file's entries win; root and window come from the including file. A file that
/// includes a file including it back gets that file's entries once. At most 1,024 files are read in all.
/// @param document The screen.
/// @param baseDirectory Where its include paths are resolved from.
/// @param migrated Set if one of them was written for version 1, and migrated (Migrate.hpp).
/// @param depth Includes inside includes so far.
/// @throws ScreenError If an include can't be read.
void resolveIncludes(json& document, const std::filesystem::path& baseDirectory, bool& migrated,
                     std::span<const std::filesystem::path> roots, int depth, SourceMap* sources,
                     const std::string& file) {
	std::size_t reads = 0;
	IncludeChain chain{{}, {}, &reads};
	if(!file.empty()) chain.containing.push_back(std::filesystem::path(file).lexically_normal());
	resolveIncludesIn(document, baseDirectory, migrated, roots, depth, sources, file, chain);
}

} // namespace detail

} // namespace affresco
