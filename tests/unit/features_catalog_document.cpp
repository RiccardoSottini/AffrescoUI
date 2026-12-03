/// @file
/// @brief What a catalogue's index refuses in its publishers and packages, each with its place and the same words:
/// the messages of the index read in functions of their own, kept as they were.

#include "FeatureCatalog.hpp"

#include <affresco/core/Json.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <string>

using affresco::json;

namespace {

/// @brief What reading an unsigned index with one change refuses.
/// @param key The index's key to set.
/// @param value Its value.
/// @return The refusal, or "" if the index is read.
std::string refusal(const std::string& key, const json& value) {
	json index = {{"format", "affrescoui-catalog"}, {"version", 2}, {"name", "local"}, {"features", json::object()}};
	index[key] = value;
	try {
		static_cast<void>(affresco::format::readUnsignedCatalog(index.dump(), std::filesystem::path("catalog")));
	} catch(const affresco::DocumentError& error) {
		return error.what();
	}
	return {};
}

} // namespace

TEST_CASE("features catalog: an index's publishers and packages are refused with their place and the same words") {
	CHECK(refusal("publishers", json::object()).empty());
	CHECK(refusal("packages", json::object()).empty());
	CHECK(refusal("publishers", json::array()).find("catalog.publishers") != std::string::npos);
	CHECK(refusal("publishers", {{"someone", {{"name", "Someone"}}}})
	          .find("catalog.publishers.someone: expected \"ed25519:<public key>\"") != std::string::npos);
	CHECK(refusal("packages", json::array()).find("catalog.packages") != std::string::npos);
	CHECK(refusal("packages", {{"Bad", json::object()}})
	          .find("catalog.packages.Bad: expected a package's id (lower-case letters, digits and '-')") !=
	      std::string::npos);
}
