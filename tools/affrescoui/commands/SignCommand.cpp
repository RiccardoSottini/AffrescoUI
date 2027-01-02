/// @file
/// `affrescoui sign`: signs a feature's manifest, a catalogue's index (RFC 0004) or a package, and makes signing
/// keys.

#include "Cli.hpp"

#include "FeatureSignatures.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Package.hpp>
#include <affresco/notation/Notation.hpp>

#include <array>
#include <cstdio>
#include <iostream>

namespace affresco::cli {

namespace {

using format::SigningKey;

/// The options sign takes that have a value.
constexpr std::array<std::string_view, 3> signOptions = {"--key", "--new-key", "-o"};

/// The largest key file read: a key and a line break, with room to spare.
constexpr std::size_t maxKeyFile = 256;

/// Makes a key file only its owner can read, refusing to replace one.
/// @param file The file.
/// @return Success; the public key is printed.
/// @throws FileProblem If it exists or can't be written.
Exit newKey(const std::filesystem::path& file) {
	const SigningKey key = SigningKey::generate();
	// "x": never over an existing file; the permissions are set before the secret is written
	std::FILE* out = nullptr;
#ifdef _WIN32
	if(_wfopen_s(&out, file.c_str(), L"wx") != 0) out = nullptr;
#else
	out = std::fopen(file.c_str(), "wx"); // NOLINT(cppcoreguidelines-owning-memory): closed below
#endif
	if(!out) throw FileProblem(file.string() + ": exists already or can't be written");
	std::error_code error;
	std::filesystem::permissions(file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
	                             error);
	std::string text = key.toText();
	const bool written = !error && std::fwrite(text.data(), 1, text.size(), out) == text.size();
	format::wipe(text); // as readKey() does: the secret stays in memory no longer than it is needed
	if(std::fclose(out) != 0 || !written) throw FileProblem(file.string() + ": can't be written");
	std::cout << key.publisher() << '\n';
	return Exit::Success;
}

/// Reads a key file.
/// @param file The file.
/// @return The key.
/// @throws FileProblem If it isn't one.
SigningKey readKey(const std::filesystem::path& file) {
	std::string text = readFile(file);
	if(text.size() > maxKeyFile) throw FileProblem(file.string() + ": isn't a key file");
	try {
		SigningKey key = SigningKey::fromText(text);
		format::wipe(text);
		return key;
	} catch(const DocumentError&) {
		format::wipe(text);
		throw FileProblem(file.string() + ": isn't a key file (expected \"ed25519-secret:...\")");
	}
}

} // namespace

void refreshReleases(json& index, const std::filesystem::path& folder) {
	for(const char* part : {"features", "packages"}) {
		const auto entries = index.find(part);
		if(entries == index.end() || !entries->is_object()) continue;
		for(auto& [name, entry] : entries->items()) {
			const auto releases = entry.find("releases");
			if(releases == entry.end() || !releases->is_array()) continue;
			for(json& release : *releases) {
				if(!release.is_object() || !release.contains("url") || !release["url"].is_string()) continue;
				const std::string bytes = readFile(folder / release["url"].get<std::string>());
				release["digest"] = format::digestOf(bytes);
				release["size"] = bytes.size();
			}
		}
	}
}

namespace {

/// `sign`: signs a feature's manifest, a catalogue's index or a package, or makes a signing key.
/// @param args The arguments.
/// @return How it ended.
Exit signFile(std::span<const std::string_view> args) {
	const Arguments arguments(args, signOptions, {});
	if(const auto file = arguments.value("--new-key")) {
		if(!arguments.positional().empty() || arguments.value("--key"))
			throw UsageError("--new-key takes no other argument");
		return newKey(*file);
	}
	const std::filesystem::path file = arguments.file();
	const auto keyFile = arguments.value("--key");
	if(!keyFile) throw UsageError("sign needs --key KEYFILE (affrescoui sign --new-key KEYFILE makes one)");
	json document;
	try {
		document = notation::readData(readFile(file), file);
	} catch(const notation::NotationError& error) {
		throw FileProblem(error.what()); // which names the file
	} catch(const std::exception& error) {
		throw FileProblem(file.string() + ": isn't JSON (" + error.what() + ")");
	}
	if(!document.is_object()) throw FileProblem(file.string() + ": isn't a manifest, a catalogue's index or a package");
	if(document.value("format", json()) == "affrescoui-catalog") refreshReleases(document, file.parent_path());
	const SigningKey key = readKey(*keyFile);
	const bool package = document.value("format", json()) == json(std::string(format::packageFormat));
	const json signedDocument = key.sign(std::move(document));
	if(package) {
		try {
			static_cast<void>(format::parsePackage(signedDocument)); // its signature verifies, and the rest reads
		} catch(const DocumentError& error) {
			throw FileProblem(file.string() + ": isn't a package that can be signed (" + error.what() + ")");
		}
	}
	writeDocument(arguments.value("-o").value_or(file.string()), signedDocument, readFile(file));
	std::cerr << file.string() << ": signed by " << key.publisher() << '\n';
	return Exit::Success;
}

} // namespace

Command signCommand() {
	return {"sign", "<file> --key KEYFILE [-o out.json] | --new-key KEYFILE",
	        "Sign a feature's manifest, a catalogue's index (its digests first) or a package; --new-key makes a key",
	        signFile};
}

} // namespace affresco::cli
