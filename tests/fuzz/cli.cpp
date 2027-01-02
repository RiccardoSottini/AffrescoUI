/// @file
/// Fuzzes what the affrescoui tool reads from a screen file (tools/affrescoui), which people, agents and CI run
/// on files nobody reviewed: the text reader and printer behind every command that prints JSON, the places ids are
/// written at, and the shape check behind `check`.
///
/// Any text either isn't JSON (parseText throws std::runtime_error, which the tool reports) or: printText writes it
/// as the same JSON value, and formatting that again changes nothing; and the schema check reports problems, never
/// throws.

#include "../../tools/affrescoui/JsonText.hpp" // by their paths: the tool's sources, not a library's
#include "../../tools/affrescoui/Schema.hpp"
#include "Fuzz.hpp"

#include <affresco/format/NodeIds.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/vcs/Repository.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

using affresco::json;

namespace {

/// The screen format's schema, built once from the registries, as `check` builds it.
/// @return The schema, ready to check with.
affresco::cli::Schema& screenSchema() {
	static affresco::cli::Schema schema = [] {
		const affresco::format::Rules rules;
		affresco::vcs::Repository repository(rules, affresco::fuzz::jsonTemplate());
		const affresco::format::Runtime runtime(
		    repository,
		    std::filesystem::path(AFFRESCOUI_FUZZ_TEMPLATE).parent_path()); // its fonts are named from there
		return affresco::cli::Schema(runtime.schema());
	}();
	return schema;
}

/// Finds, in the text tree, each node `ids` would name, as the command does before it writes the ids.
/// @param tree The text tree.
/// @param document The same document, as the library reads it.
/// @return Whether the namer named them (else it threw what `ids` reports as a failure).
bool findNamedNodes(affresco::cli::TextValue& tree, json document) {
	try {
		for(const auto& [pointer, id] : affresco::format::NodeNamer::nameAll(document))
			static_cast<void>(affresco::cli::valueAt(tree, pointer));
		return true;
	} catch(const json::exception&) {
		return false;
	} catch(const affresco::DocumentError&) {
		return false;
	}
}

} // namespace

/// libFuzzer's entry point.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view text = affresco::fuzz::text(data, size);
	affresco::cli::TextValue tree;
	try {
		tree = affresco::cli::parseText(text);
	} catch(const std::runtime_error&) {
		return 0; // not JSON, or nested too deep: fmt and ids report it
	}
	const json document = affresco::parseUntrusted(text); // parseText read it with this, so it can't throw

	const std::string formatted = affresco::cli::printText(tree);
	if(affresco::parseUntrusted(formatted) != document) affresco::fuzz::broken("fmt writes the same JSON value");
	if(affresco::cli::printText(affresco::cli::parseText(formatted)) != formatted)
		affresco::fuzz::broken("formatting a formatted file changes nothing");

	static_cast<void>(findNamedNodes(tree, document));
	try {
		static_cast<void>(screenSchema().check(document));
	} catch(const std::exception&) {
		affresco::fuzz::broken("the schema check reports problems, never throws");
	}
	return 0;
}
