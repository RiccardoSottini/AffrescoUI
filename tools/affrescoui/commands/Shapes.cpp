/// @file
/// `affrescoui shapes`: what each collection of a screen or an app holds (format::Shape), as lenses read it: its
/// address, how many items, its kind, its fields' roles, its group and the data collection its records are in. The
/// screen loads as `source` loads it and is built in a window never shown; nothing is written. `--time` finds them
/// five more times and prints the median time it took to stderr.

#include "Cli.hpp"

#include <affresco/affresco.hpp>
#include <affresco/core/Log.hpp>
#include <affresco/format/Shapes.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>

namespace affresco::cli {

namespace {

/// A shape's kind, as the command writes it.
/// @param kind The kind.
/// @return "records", "series" or "tree".
std::string_view kindName(format::ShapeKind kind) {
	switch(kind) {
	case format::ShapeKind::Series:
		return "series";
	case format::ShapeKind::Tree:
		return "tree";
	case format::ShapeKind::Records:
		break;
	}
	return "records";
}

/// A field's type, as the command writes it.
/// @param type The type.
/// @return Its name: "text", "dateTime", ...
std::string_view typeName(format::ShapeFieldType type) {
	using enum format::ShapeFieldType;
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

/// A screen or an app, loaded with nothing kept on disk, as `source` loads it.
/// @param file The file or folder.
/// @return The screen, not built.
/// @throws std::runtime_error If a file can't be read; DocumentError if it isn't a valid screen or app.
Screen loaded(const std::filesystem::path& file) {
	std::filesystem::path manifest;
	if(std::filesystem::is_directory(file)) manifest = notation::namedDocument(file, "app");
	else if(notation::isNamedDocument(file, "app")) manifest = file;
	else manifest = Screen::appOf(file);
	if(!manifest.empty()) return Screen::fromApp(manifest, {}, Screen::History::InMemory);
	return Screen::fromString(lisp::jsonText(readFile(file), file), file.parent_path());
}

/// A collection as JSON: what `--json` prints for it.
/// @param collection The collection.
/// @param source Where a program writes it (Screen::source()), or null.
/// @return The object.
json describe(const format::Collection& collection, const json& source) {
	const format::Shape& shape = collection.shape;
	json fields = json::array();
	for(const format::ShapeField& field : shape.fields) {
		json one = {{"name", field.name}, {"type", typeName(field.type)}};
		if(!field.values.empty()) one["values"] = field.values;
		if(!field.role.empty()) one["role"] = field.role;
		fields.push_back(std::move(one));
	}
	json roles = json::object();
	for(const auto& [role, field] : shape.roles) roles[role] = field;
	json described = {{"address", collection.address}, {"count", shape.count},   {"kind", kindName(shape.kind)},
	                  {"identity", shape.identity},    {"record", shape.record}, {"roles", std::move(roles)},
	                  {"fields", std::move(fields)}};
	if(shape.group) described["group"] = {{"field", shape.group->field}, {"labels", shape.group->labels}};
	if(!shape.fromView.empty()) described["fromView"] = shape.fromView;
	if(shape.written) described["written"] = true;
	if(!source.is_null()) described["source"] = source;
	return described;
}

/// Where a program writes a collection: its definition and line, or null for a JSON document's node.
/// @param screen The screen.
/// @param address The collection's address.
/// @return `{"address", "file", "line"}`, or null.
json programSource(const Screen& screen, const std::string& address) {
	try {
		const json source = screen.source(address);
		if(source.value("notation", "") != "lisp") return nullptr;
		return {{"address", source.value("address", "")},
		        {"file", source.value("file", "")},
		        {"line", source.value("line", 0)}};
	} catch(const std::exception&) {
		return nullptr;
	}
}

/// Prints one collection for a person.
/// @param described The collection (describe()).
void print(const json& described) {
	std::cout << described["address"].get<std::string>() << "  " << described["count"].get<std::size_t>() << ' '
	          << described["kind"].get<std::string>();
	if(const std::string& record = described["record"].get_ref<const std::string&>(); !record.empty())
		std::cout << "  records of " << record;
	if(const std::string& identity = described["identity"].get_ref<const std::string&>(); !identity.empty())
		std::cout << "  by " << identity;
	if(described.contains("written")) std::cout << "  written out";
	std::cout << '\n';
	if(described.contains("source"))
		std::cout << "  written in " << described["source"]["address"].get<std::string>() << "  "
		          << described["source"]["file"].get<std::string>() << ':' << described["source"]["line"].get<int>()
		          << '\n';
	if(!described["roles"].empty()) {
		std::cout << "  roles:";
		for(const auto& [role, field] : described["roles"].items())
			std::cout << ' ' << role << '=' << field.get<std::string>();
		if(described.contains("fromView")) {
			std::cout << "  (as the app shows it:";
			for(const json& role : described["fromView"]) std::cout << ' ' << role.get<std::string>();
			std::cout << ')';
		}
		std::cout << '\n';
	}
	if(described.contains("group")) {
		std::cout << "  group: " << described["group"]["field"].get<std::string>() << " (";
		const json& labels = described["group"]["labels"];
		for(std::size_t i = 0; i < labels.size(); ++i) std::cout << (i ? ", " : "") << labels[i].get<std::string>();
		std::cout << ")\n";
	}
	std::cout << "  fields:";
	for(const json& field : described["fields"])
		std::cout << ' ' << field["name"].get<std::string>() << ':' << field["type"].get<std::string>();
	std::cout << '\n';
}

/// How long finding a screen's collections takes: the median of five finds, the screen built.
/// @param screen The screen, built.
/// @return The median, in milliseconds.
double medianFind(const Screen& screen) {
	constexpr std::size_t runs = 5;
	std::array<double, runs> took{};
	for(double& one : took) {
		const auto start = std::chrono::steady_clock::now();
		static_cast<void>(screen.collections());
		one = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}
	std::ranges::sort(took);
	return took[runs / 2];
}

/// `shapes`: what each collection of a screen or an app holds, as lenses read it (commands/Shapes.cpp).
/// @param args The arguments.
/// @return How it ended.
Exit printShapes(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 2> flags = {"--json", "--time"};
	const Arguments arguments(args, {}, flags);
	if(arguments.positional().size() != 1) throw UsageError("expected a screen file or an app");
	const std::filesystem::path file = arguments.positional()[0];
	if(!std::filesystem::exists(file)) throw std::runtime_error(file.string() + ": no such file");

	json described = json::array();
	setLogSink([](LogLevel, std::string_view) {}); // a screen's load warnings aren't the answer
	try {
		Application app(ApplicationOptions{nullptr, true}); // never on screen
		Screen screen = loaded(file);
		registerApplicationTypes(screen);
		screen.createWindow(app);
		for(const format::Collection& collection : screen.collections())
			described.push_back(describe(collection, programSource(screen, collection.address)));
		if(arguments.flag("--time")) std::cerr << "found in " << medianFind(screen) << " ms (median of 5)\n";
	} catch(const DocumentError& error) {
		setLogSink({});
		throw FileProblem(error.what());
	} catch(...) {
		setLogSink({});
		throw;
	}
	setLogSink({});
	if(arguments.flag("--json")) std::cout << described.dump() << '\n';
	else
		for(const json& collection : described) print(collection);
	return Exit::Success;
}

} // namespace

Command shapesCommand() {
	return {"shapes", "<file | app> [--json] [--time]",
	        "Print what each collection of a screen holds, as lenses read it: its address, count, kind, roles, group "
	        "and the data collection its records are in; --time: how long finding them takes",
	        printShapes};
}

} // namespace affresco::cli
