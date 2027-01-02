/// @file
/// Reading the contracts a screen's connections name (ScreenContracts.hpp).

#include "ScreenContracts.hpp"

#include "ScreenFiles.hpp"

#include "affresco/format/App.hpp"
#include "affresco/notation/Notation.hpp"
#include "affresco/Screen.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <string>

namespace affresco::detail {

namespace {

/// The most bytes a contract may have.
constexpr std::uintmax_t maxContractBytes = std::uintmax_t{4} << 20U;

/// How far above a client's folder its app may be.
constexpr int maxLevels = 4;

/// Reports a problem with a contract. @param path The file. @param problem What. @throws ScreenError Always.
[[noreturn]] void fail(const std::filesystem::path& path, const std::string& problem) {
	throw ScreenError("AffrescoUI screen: contract: " + path.string() + ": " + problem);
}

/// Reads a plain file. @param path The file. @param most The most bytes it may have. @return Its text.
/// @throws ScreenError If it isn't one, or is larger.
std::string read(const std::filesystem::path& path, std::uintmax_t most) {
	std::error_code error;
	if(!std::filesystem::is_regular_file(path, error)) fail(path, "not a file");
	const std::ifstream file(path, std::ios::binary);
	std::string text = file ? readAll(*file.rdbuf(), most + 1) : std::string();
	if(!file) fail(path, "it could not be read");
	if(text.size() > most) fail(path, "larger than " + std::to_string(most) + " bytes");
	return text;
}

/// Whether a file is in a folder. @param folder The folder, canonical. @param file The file, canonical. @return Whether
/// it is.
bool within(const std::filesystem::path& folder, const std::filesystem::path& file) {
	return std::ranges::mismatch(folder, file).in1 == folder.end();
}

/// The app that has another as a client. @param client The client's folder, canonical.
/// @return Its folder; empty if there is none.
std::filesystem::path ownerOf(const std::filesystem::path& client) {
	std::filesystem::path folder = client;
	for(int level = 0; level < maxLevels && folder.has_relative_path(); ++level) {
		folder = folder.parent_path();
		const std::filesystem::path manifest = notation::namedDocument(folder, "app");
		std::error_code error;
		if(!std::filesystem::is_regular_file(manifest, error)) continue;
		try {
			const format::AppManifest app =
			    format::parseApp(notation::readDocument(read(manifest, format::maxAppManifestBytes), manifest));
			const bool owns = std::ranges::any_of(app.clients, [&](const format::AppClient& one) {
				const std::filesystem::path entry = std::filesystem::canonical(folder / one.entry, error);
				return !one.entry.empty() && !error && entry.parent_path() == client;
			});
			return owns ? folder : std::filesystem::path();
		} catch(const std::exception&) {
			return {}; // an app that can't be read has no clients
		}
	}
	return {};
}

/// Whether a file is one a client may read: in its own folders, or in the folder of the app that has it as a client.
/// @param file The file, canonical. @param roots The client's folders. @return Whether it is.
bool allowed(const std::filesystem::path& file, std::span<const std::filesystem::path> roots) {
	if(std::ranges::any_of(roots, [&](const auto& root) { return within(root, file); })) return true;
	const std::filesystem::path owner = ownerOf(roots.front());
	return !owner.empty() && within(owner, file);
}

/// Reads one contract. @param named Its path, as the connection writes it. @param base Where the path starts.
/// @param roots See readContracts(). @return It, as data.
json contractAt(const std::string& named, const std::filesystem::path& base,
                std::span<const std::filesystem::path> roots) {
	const std::filesystem::path path = base / named;
	if(!named.ends_with(".contract.lisp") && !named.ends_with(".contract.json"))
		fail(path, "expected a file called <role>.contract.lisp");
	std::error_code error;
	const std::filesystem::path file = std::filesystem::canonical(path, error);
	if(error) fail(path, "it isn't there (`affrescoui contract` writes it)");
	if(!roots.empty() && !allowed(file, roots)) fail(path, "it is outside the app's folder");
	try {
		return notation::readDocument(read(file, maxContractBytes), file);
	} catch(const json::exception& parse) {
		fail(path, parse.what());
	} catch(const DocumentError& wrong) {
		fail(path, wrong.what());
	}
}

} // namespace

void readContracts(json& document, const std::filesystem::path& baseDirectory,
                   std::span<const std::filesystem::path> roots) {
	if(!document.is_object() || !document.contains("connections") || !document["connections"].is_object()) return;
	for(json& connection : document["connections"]) {
		if(!connection.is_object() || !connection.contains("contract") || !connection["contract"].is_string()) continue;
		connection["contract"] = contractAt(connection["contract"].get<std::string>(), baseDirectory, roots);
	}
}

} // namespace affresco::detail
