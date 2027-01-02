/// @file
/// A watched answer as its server's patches change it (remote::applyPatch): it never nests without end.

#include <affresco/core/Json.hpp>
#include <affresco/remote/Messages.hpp>

#include <doctest/doctest.h>

#include <string>

using affresco::json;
using affresco::remote::applyPatch;

namespace {

/// A patch of one operation that adds. @param path Where. @param value What. @return It.
json adding(const std::string& path, const json& value) {
	return json::array({{{"op", "add"}, {"path", path}, {"value", value}}});
}
/// A value that nests. @param levels How many levels. @return It.
json nested(int levels) {
	json value = 1;
	for(int i = 0; i < levels; ++i) value = json{{"a", value}};
	return value;
}

} // namespace

TEST_CASE("an answer's patch is refused when its place isn't a text, is too long or is too deep") {
	json value = {{"a", 1}};
	const json before = value;
	CHECK_FALSE(applyPatch(value, json::array({{{"op", "add"}, {"path", 3}, {"value", 1}}})));
	CHECK_FALSE(applyPatch(value, json::array({{{"op", "add"}, {"value", 1}}})));
	CHECK_FALSE(applyPatch(value, adding("/" + std::string(5000, 'k'), 1)));
	std::string deep;
	for(int i = 0; i < 65; ++i) deep += "/a";
	CHECK_FALSE(applyPatch(value, adding(deep, 1)));
	CHECK(value == before);
	CHECK(applyPatch(value, adding("/b", 2)));
	CHECK(value == json{{"a", 1}, {"b", 2}});
	CHECK(applyPatch(value, adding("", nullptr))); // the whole answer
	CHECK(value.is_null());
}

TEST_CASE("an answer never nests deeper than a document may, however many patches add to it") {
	json value = json::object();
	REQUIRE(applyPatch(value, adding("/a", nested(affresco::maxDocumentNesting - 1))));
	const json before = value;
	CHECK_FALSE(applyPatch(value, adding("/b", nested(affresco::maxDocumentNesting))));
	CHECK(value == before);
	// A level at a time, by places longer than a name may be
	const std::string key(100, 'k');
	std::string path;
	int levels = 0;
	value = json::object();
	while(levels < 1000 && applyPatch(value, adding(path += "/" + key, json::object()))) ++levels;
	CHECK(levels < 64);
	CHECK(affresco::nestingDepth(value) <= affresco::maxDocumentNesting);
}
