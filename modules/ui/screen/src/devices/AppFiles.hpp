#pragma once

/// @file
/// devices: the files an app shows, on its home (OfferedFiles) and on a device (FetchedFiles): its fonts, pictures and
/// sounds, named by their SHA-256 so a device never fetches the same one twice.

#include "ScratchFolder.hpp"

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace affresco {
namespace format {
class Runtime;
} // namespace format
namespace vcs {
class Repository;
} // namespace vcs

namespace devices {

/// A file offered: how the app names it, never where it is.
struct FileEntry {
	std::string name;       ///< As the app writes it: relative to its folder. Empty for an asset of the document.
	std::string sha256;     ///< Its content.
	std::uint64_t size = 0; ///< Its size, in bytes.
};

/// The files a home offers its devices, of a type an app shows, that the app itself may read: those its document names,
/// also by a pattern (`{{...}}` in a name), and those the state and the records name plainly, written here since the
/// home began. A text a device wrote is never looked up, wherever it is found later, nor is one whose writer isn't
/// known, which was there when the home began: a device can't make the home open a file.
class OfferedFiles {
public:
	/// The files of a screen.
	/// @param runtime Its runtime; outlives this.
	/// @param repository Its document's assets; outlives this.
	OfferedFiles(format::Runtime& runtime, const vcs::Repository& repository)
	    : runtime_(runtime), repository_(repository) {}
	/// Offers the files a document names: its fonts, the assets it has, and every picture and sound in it.
	/// @param document The document as built.
	/// @param program Its program's source; null without one. A folder a text of it names ("../assets/art/") is offered
	/// with every picture and sound in it, as a name worked out from it can be any of them.
	void offerDocument(const json& document, const json& program);
	/// Offers the pictures and sounds a value names in full: a pattern in it is text.
	/// @param value A part of the state, or a record's fields, that the home itself wrote.
	void offer(const json& value);
	/// Offers none of the names in a value from now on, unless the document has it.
	/// @param value What a device wrote.
	void exclude(const json& value);
	/// The files offered since the last time, for a device to fetch.
	/// @param from How many of them the device knows.
	/// @return `[{"name", "sha256", "size"}]`.
	[[nodiscard]] json listed(std::size_t from) const;
	/// How many are offered.
	/// @return The count.
	[[nodiscard]] std::size_t count() const noexcept { return entries_.size(); }
	/// A piece of a file offered.
	/// @param sha256 The file.
	/// @param offset Where the piece starts.
	/// @return Its bytes, at most FileLimits::chunkBytes; std::nullopt if no such file is offered, or it changed.
	[[nodiscard]] std::optional<std::string> piece(const std::string& sha256, std::uint64_t offset);

private:
	/// Offers what a text names, if it is the name of a picture or a sound: one file, or, with `{{...}}` in it, each
	/// that fits.
	/// @param text The text.
	void offerText(const std::string& text);
	/// Offers what the texts between quotes in a program's source name, folders too.
	/// @param source The source of a definition.
	void offerSource(const std::string& source);
	/// Offers a picture or a sound the app may read.
	/// @param name The name the app gives it.
	void offerFile(const std::string& name);
	/// Offers one of the document's fonts.
	/// @param name The file's name in the "fonts" section.
	void offerFont(const std::string& name);
	/// Offers the pictures and sounds inside a folder the app may read.
	/// @param folder The folder's name, as the app writes it, ending with '/'.
	/// @param pattern What their names must be, '*' standing for anything but '/'; empty for any.
	void offerFolder(const std::string& folder, const std::string& pattern);
	/// Adds an entry, within the limits.
	/// @param entry The entry.
	/// @param file Where it is; empty for an asset.
	void add(FileEntry entry, std::filesystem::path file);

	format::Runtime& runtime_;                           ///< See the constructor.
	const vcs::Repository& repository_;                  ///< See the constructor.
	std::vector<FileEntry> entries_;                     ///< The files, in the order they were offered.
	std::set<std::string, std::less<>> looked_;          ///< The names looked up already.
	std::set<std::string, std::less<>> excluded_;        ///< The names devices wrote.
	bool closed_ = false;                                ///< They wrote too many to tell: offer() offers none.
	std::map<std::string, std::filesystem::path> files_; ///< Where each is, by its SHA-256.
	std::map<std::string, std::string> assets_;          ///< The assets' names, by their SHA-256.
	std::uint64_t total_ = 0;                            ///< Their size in all.
	/// The files read last, by SHA-256, while devices fetch them: one for each of a few devices.
	std::deque<std::pair<std::string, std::shared_ptr<const std::string>>> read_;
};

/// The files a device has of an app: fetched from the home, kept in a folder of its own that has the app's shape, so
/// each is where the document says.
class FetchedFiles {
public:
	/// None yet.
	/// @param shared A folder with files this device came with (the engine's fonts), used in place of the home's when
	/// they are the same; empty for none.
	explicit FetchedFiles(std::filesystem::path shared);
	/// Takes the home's list.
	/// @param list `[{"name", "sha256", "size"}]`.
	/// @return The assets among them, by SHA-256: their bytes go to the document's repository.
	std::vector<std::string> expect(const json& list);
	/// The next piece to ask the home for.
	/// @return Its file and where it starts, or std::nullopt when every file is here.
	[[nodiscard]] std::optional<std::pair<std::string, std::uint64_t>> next() const;
	/// Takes a piece.
	/// @param sha256 The file.
	/// @param offset Where it starts.
	/// @param bytes Its bytes; std::nullopt if the home doesn't have it any more, which leaves the file out.
	void take(const std::string& sha256, std::uint64_t offset, const std::optional<std::string>& bytes);
	/// The bytes of an asset fetched.
	/// @param sha256 The asset.
	/// @return Its bytes; std::nullopt if it isn't here.
	[[nodiscard]] std::optional<std::string> asset(const std::string& sha256) const;
	/// Where the app's own folder is on this device.
	/// @return The folder.
	[[nodiscard]] const std::filesystem::path& appFolder() const noexcept { return appFolder_; }
	/// The folder that holds everything fetched.
	/// @return The folder.
	[[nodiscard]] const std::filesystem::path& root() const noexcept { return folder_.path(); }

private:
	/// Puts a file wherever the app names it.
	/// @param entries The names of one content.
	/// @param bytes Its bytes.
	void keep(const std::vector<FileEntry>& entries, const std::string& bytes);
	/// Where a file goes.
	/// @param entry The file.
	/// @return Its place; empty for one outside this device's folder, which no home offers.
	[[nodiscard]] std::filesystem::path placeOf(const FileEntry& entry) const;
	/// Uses a file this device came with, or one fetched under another name.
	/// @param entry The file.
	/// @return Whether there is one with the same content.
	bool reuse(const FileEntry& entry);

	detail::ScratchFolder folder_;            ///< Everything fetched; removed with this.
	std::filesystem::path appFolder_;         ///< See appFolder().
	std::filesystem::path shared_;            ///< See the constructor.
	std::vector<FileEntry> waiting_;          ///< Not here yet, in order.
	std::string partial_;                     ///< The first one's bytes so far.
	std::map<std::string, std::string> here_; ///< The SHA-256 of what each name here holds; an asset's name is its own.
};

} // namespace devices
} // namespace affresco
