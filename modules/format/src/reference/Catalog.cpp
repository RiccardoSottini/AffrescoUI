/// @file
/// format::catalog(): the catalog built from the registries.

#include "Catalog.hpp"
#include "Engine.hpp"

#include "affresco/core/ComponentLibrary.hpp"

namespace affresco::format {

namespace {

/// The names of a map's entries, in its order.
/// @param map The map.
/// @return The names.
json names(const auto& map) {
	json list = json::array();
	for(const auto& [name, value] : map) list.push_back(name);
	return list;
}

/// The property names of a type, in catalog order.
/// @param type The type.
/// @return The names.
json propertyNames(const NodeType& type) {
	json list = json::array();
	for(const PropertySpec& property : type.own->properties) list.push_back(property.name);
	return list;
}

/// The properties of a type that a person reads, which belong in the language files.
/// @param type The type.
/// @return The names.
json visibleTextNames(const NodeType& type) {
	json list = json::array();
	for(const PropertySpec& property : type.own->properties)
		if(property.visibleText) list.push_back(property.name);
	return list;
}

/// The node types, with their properties and what they are.
/// @param registry The types.
/// @return {name: {"properties", "about"}}, with "text" naming the properties a person reads, if it has any.
json typesOf(const TypeRegistry& registry) {
	json types = json::object();
	for(const NodeType* type : registry.inOrder()) {
		types[type->name] = {{"properties", propertyNames(*type)}, {"about", type->about}};
		if(json text = visibleTextNames(*type); !text.empty()) types[type->name]["text"] = std::move(text);
	}
	return types;
}

/// The steps the catalog lists under "steps", and the control steps, in registration order.
/// @param registry The steps.
/// @return {"steps", "controlSteps"}.
json stepsOf(const StepRegistry& registry) {
	json steps = json::array(), control = json::array();
	for(const StepGroup& group : registry.groups()) {
		for(const StepType& step : group.steps) {
			if(step.listed) steps.push_back(step.name);
			if(step.control) control.push_back(step.name);
		}
	}
	return {{"steps", steps}, {"controlSteps", control}};
}

/// The installed library's materials, each with what it is for: the names a node's `material` may use without a
/// document's `materials` defining them. Their values stay out, as an agent reads them from the reference.
/// @return {name: about}, in the library's order; empty without a library.
json libraryMaterials() {
	json materials = json::object();
	if(const ComponentLibrary* library = componentLibrary())
		for(const auto& [name, material] : library->materials().items()) {
			const auto about = material.is_object() ? material.find("about") : material.end();
			materials[name] = about != material.end() && about->is_string() ? *about : json(std::string());
		}
	return materials;
}

} // namespace

json catalog(const Engine& engine) {
	json events = json::array();
	for(const std::string_view name : handlerNames) events.push_back(std::string(name));

	json sections = json::array();
	for(const SectionType& section : engine.sections->sections())
		if(section.listed) sections.push_back(section.name);

	json customTypes = json::array(); // by name
	for(const auto& [name, type] : engine.types.types())
		if(type.application) customTypes.push_back(name);

	const NodeType* panel = engine.types.find("panel");
	json steps = stepsOf(*engine.steps);
	return {{"types", typesOf(engine.types)},
	        {"common", panel ? propertyNames(*panel) : json::array()},
	        {"events", events},
	        {"steps", std::move(steps["steps"])},
	        {"controlSteps", std::move(steps["controlSteps"])},
	        {"operators", operatorNames()},
	        {"variables",
	         {"state",    "event",       "window", "revision", "proposals", "history", "preview",  "mode",
	          "computed", "theme",       "locale", "screen",   "nodes",     "context", "commands", "keybindings",
	          "services", "connections", "auth",   "requests", "peers",     "data",    "windows",  "form"}},
	        {"sections", sections},
	        {"customTypes", customTypes},
	        {"materials", libraryMaterials()},
	        {"nativeActions", names(engine.nativeActions)},
	        {"nativeCalls", names(engine.nativeCalls)},
	        {"models", engine.models.outline()},
	        {"data", engine.data.outline()}}; // each collection's version, fields and count: never a record
}

} // namespace affresco::format
