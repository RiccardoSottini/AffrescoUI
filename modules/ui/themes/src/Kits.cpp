/// @file
/// The themes' files made into one document (Kits.hpp).

#include "Kits.hpp"

#include <affresco/lisp/Document.hpp>

#include <string>
#include <string_view>

namespace affresco::themes {

namespace {

/// Adds what a file, or the Lisp files together, define, refusing a name another file already defines.
/// @param kits The document made so far.
/// @param document What to add.
/// @param path The file's path, for errors.
void add(json& kits, const json& document, std::string_view path) {
	for(const char* section : {"components", "tokens"}) {
		const auto found = document.find(section);
		if(found == document.end()) continue;
		json& into = kits[section];
		for(const auto& [name, value] : expect::object(*found, std::string(path) + "." + section).items()) {
			if(into.contains(name)) throw DocumentError(std::string(path) + ": '" + name + "' is defined twice");
			into[name] = value;
		}
	}
}

} // namespace

json builtKits(std::span<const EmbeddedFile> files) {
	json kits = {{"components", json::object()}, {"tokens", json::object()}};
	json program = json::object();
	for(const EmbeddedFile& file : files) {
		const std::string_view text(reinterpret_cast<const char*>(file.bytes.data()), file.bytes.size());
		const std::string path(file.path);
		// kits.json is what the build made of the Lisp files
		const json document = path.ends_with(".json") ? parseUntrusted(text) : lisp::readDocument(text, path, path);
		if(!document.is_object()) throw DocumentError(path + ": expected an object");
		if(const auto found = document.find("program"); found != document.end()) program.update(*found);
		else add(kits, document, path);
	}
	if(!program.empty()) add(kits, lisp::programOf(program).build(), "the kits' programs");
	return kits;
}

} // namespace affresco::themes
