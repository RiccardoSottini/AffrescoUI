/// @file
/// The shapes of the examples' collections (Runtime::collections()), in both notations of each app, against
/// tests/unit/data/shapes-expected.json: each expected collection is the first of its kind whose fields have the types
/// it lists, and its identity, data collection, roles, group and count are as written. A JSON app and its Lisp twin
/// meet the same expectations, and an app that expects none has none. Every other collection has a well-formed shape.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Shapes.hpp>
#include <affresco/lisp/Document.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::format::Collection;
using affresco::format::Shape;

namespace {

/// A file's text.
/// @param path The file.
/// @return Its text, empty if it can't be read.
std::string readText(const std::filesystem::path& path) {
	const std::ifstream file(path, std::ios::binary);
	std::stringstream text;
	text << file.rdbuf();
	return text.str();
}

/// A folder of an example, loaded as the host opens it: an app whole, else its index screen.
/// @param folder E.g. examples/flow/json.
/// @return The screen, not built.
affresco::Screen loaded(const std::filesystem::path& folder) {
	if(std::filesystem::exists(folder / "app.json") || std::filesystem::exists(folder / "app.lisp"))
		return affresco::Screen::fromApp(folder, {}, affresco::Screen::History::InMemory);
	if(std::filesystem::exists(folder / "index.screen.json"))
		return affresco::Screen::fromString(readText(folder / "index.screen.json"), folder);
	const std::filesystem::path program = folder / "index.screen.lisp";
	return affresco::Screen::fromString(affresco::lisp::jsonText(readText(program), program), folder);
}

/// A shape's kind as shapes-expected.json writes it.
/// @param kind The kind.
/// @return "records", "series" or "tree".
std::string_view kindName(affresco::format::ShapeKind kind) {
	switch(kind) {
	case affresco::format::ShapeKind::Series:
		return "series";
	case affresco::format::ShapeKind::Tree:
		return "tree";
	case affresco::format::ShapeKind::Records:
		break;
	}
	return "records";
}

/// A field's type as shapes-expected.json writes it.
/// @param type The type.
/// @return Its name.
std::string_view typeName(affresco::format::ShapeFieldType type) {
	using enum affresco::format::ShapeFieldType;
	switch(type) {
	case Number:
		return "number";
	case Integer:
		return "integer";
	case Boolean:
		return "boolean";
	case Date:
		return "date";
	case DateTime:
		return "dateTime";
	case Enum:
		return "enum";
	case Reference:
		return "reference";
	case List:
		return "list";
	case Object:
		return "object";
	case Image:
		return "image";
	case Text:
		break;
	}
	return "text";
}

/// Tells whether a shape has the fields an expectation names, with their types.
/// @param shape The shape.
/// @param fields `{name: type}`.
/// @return Whether it has each.
bool hasFields(const Shape& shape, const json& fields) {
	return std::ranges::all_of(fields.items(), [&](const auto& field) {
		return std::ranges::any_of(shape.fields, [&](const affresco::format::ShapeField& one) {
			return one.name == field.key() && typeName(one.type) == field.value().template get<std::string>();
		});
	});
}

/// A shape's roles, in the order of their names, to compare whatever order they were written in; but those read from
/// what its rows draw (Shape::fromView), whose expressions each notation writes its own way.
/// @param shape The shape.
/// @return `{role: field}`.
std::map<std::string, std::string> rolesOf(const Shape& shape) {
	std::map<std::string, std::string> roles;
	for(const auto& [role, field] : shape.roles)
		if(std::ranges::find(shape.fromView, role) == shape.fromView.end()) roles.emplace(role, field);
	return roles;
}

/// The collections of an example, built in a window never shown, after its state takes some values.
/// @param folder The example's folder.
/// @param state `{key: value}` to set in the state first, through a revision.
/// @return Them.
std::vector<Collection> collectionsOf(const std::filesystem::path& folder, const json& state) {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(1280, 800, clock);
	affresco::Screen screen = loaded(folder);
	screen.setPlaceholderTypes(true); // other apps' types, as `affrescoui shapes` builds them
	screen.build(*window);
	window->render();
	if(!state.empty()) {
		json set = json::object();
		for(const auto& [key, value] : state.items()) set["/state/" + key] = value;
		REQUIRE(screen.applyRevision(json{{"author", "user"}, {"set", set}}.dump()));
		window->render();
	}
	return screen.collections();
}

/// The collections an example has, one line each, for a failure's message.
/// @param collections Them.
/// @return Each one's address, count, kind and fields with their types.
std::string described(const std::vector<Collection>& collections) {
	std::string text;
	for(const Collection& one : collections) {
		text += "\n" + one.address + " " + std::to_string(one.shape.count) + " " +
		        std::string(kindName(one.shape.kind)) + ":";
		for(const auto& field : one.shape.fields) text += " " + field.name + ":" + std::string(typeName(field.type));
	}
	return text;
}

/// Checks the shape every collection must have, whatever it holds.
/// @param collection The collection.
void checkWellFormed(const Collection& collection) {
	CHECK(collection.address.starts_with('/'));
	CHECK(collection.shape.address == collection.address);
	CHECK(collection.shape.count == collection.items.size());
	CHECK(collection.panel != nullptr);
	for(const auto& [role, field] : collection.shape.roles) {
		// A role the `shape` key gives as an expression isn't a field: each item holds its value under the expression
		if(field.contains("{{")) {
			for(const json& item : collection.items) CHECK(item.contains(field));
			continue;
		}
		const auto played = std::ranges::find(collection.shape.fields, field, &affresco::format::ShapeField::name);
		REQUIRE(played != collection.shape.fields.end());
		CHECK(played->role == role);
	}
	if(collection.shape.kind == affresco::format::ShapeKind::Series) CHECK(collection.shape.roles.empty());
}

} // namespace

TEST_CASE("shapes examples: every app's collections, in both notations, as shapes-expected.json says") {
	const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	const json expected =
	    json::parse(readText(examples.parent_path() / "tests" / "unit" / "data" / "shapes-expected.json"));
	const json& apps = expected.at("apps");

	// Every example folder with an app, and every template, has its expectations
	std::vector<std::string> names;
	for(const auto& entry : std::filesystem::directory_iterator(examples))
		if(std::filesystem::exists(entry.path() / "json") || std::filesystem::exists(entry.path() / "lisp"))
			names.push_back(entry.path().filename().string());
	std::ranges::sort(names);
	REQUIRE(names.size() == apps.size());
	const json templates = json::parse(readText(examples / "templates.json")); // held: the loop reads its members
	for(const auto& [name, folder] : templates.at("templates").items()) {
		INFO(name);
		CHECK(apps.contains(folder.get<std::string>().substr(0, folder.get<std::string>().find('/'))));
	}

	for(const std::string& name : names) {
		REQUIRE(apps.contains(name));
		const json& app = apps.at(name);
		for(const std::string notation : {"json", "lisp"}) {
			const std::filesystem::path folder = examples / name / notation;
			if(!std::filesystem::exists(folder)) continue;
			INFO(name, "/", notation);
			const std::vector<Collection> collections = collectionsOf(folder, app.value("state", json::object()));
			CHECK(collections.empty() == app.at("collections").empty());
			for(const Collection& collection : collections) checkWellFormed(collection);
			for(const json& wanted : app.at("collections")) {
				INFO(wanted.dump());
				const auto found = std::ranges::find_if(collections, [&](const Collection& one) {
					return kindName(one.shape.kind) == wanted.at("kind").get<std::string>() &&
					       hasFields(one.shape, wanted.at("fields"));
				});
				INFO("the collections:", described(collections));
				REQUIRE(found != collections.end());
				const Shape& shape = found->shape;
				CHECK(shape.identity == wanted.value("identity", ""));
				CHECK(shape.record == wanted.value("record", ""));
				CHECK(rolesOf(shape) == wanted.at("roles").get<std::map<std::string, std::string>>());
				CHECK(json(shape.fromView) == wanted.value("fromView", json::array()));
				if(wanted.contains("count")) CHECK(shape.count == wanted["count"].get<std::size_t>());
				if(const auto group = wanted.find("group"); group != wanted.end()) {
					REQUIRE(shape.group);
					const affresco::format::ShapeGroup by = shape.group.value_or(affresco::format::ShapeGroup{});
					CHECK(by.field == group->at("field").get<std::string>());
					CHECK(json(by.labels) == group->at("labels"));
				} else CHECK_FALSE(shape.group);
			}
		}
	}
}
