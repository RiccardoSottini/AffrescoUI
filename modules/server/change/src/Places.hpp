#pragma once

/// @file
/// The places where two versions of an app differ, a definition or a value at a time.

#include <affresco/core/Json.hpp>

#include <functional>
#include <string>

namespace affresco::change {

/// Goes through the places where two values differ, down through objects: a definition's text, a list, a new folder's
/// members. @param before It before. @param after It after. @param at Where it is, as the wire writes it.
/// @param each Told of each place, and what was and is there; nullptr for nothing.
inline void eachPlace(const json& before, const json& after, const std::string& at,
                      const std::function<void(const std::string&, const json*, const json*)>& each) {
	if(before == after) return;
	const json none = json::object();
	const auto walks = [](const json& value) { return value.is_object() || value.is_null(); };
	if(!walks(before) || !walks(after) || (before.is_null() && after.is_null())) {
		each(at, before.is_null() ? nullptr : &before, after.is_null() ? nullptr : &after);
		return;
	}
	const json &was = before.is_object() ? before : none, &is = after.is_object() ? after : none;
	const auto inside = [&](const std::string& name) { return at + (json::json_pointer() / name).to_string(); };
	for(const auto& [name, value] : was.items()) {
		const auto now = is.find(name);
		eachPlace(value, now == is.end() ? json() : *now, inside(name), each);
	}
	for(const auto& [name, value] : is.items())
		if(!was.contains(name)) eachPlace(json(), value, inside(name), each);
}

/// eachPlace() of two versions of an app, by the addresses the wire writes. @param before The app before.
/// @param after The app after. @param each See there.
inline void eachPlaceOf(const json& before, const json& after,
                        const std::function<void(const std::string&, const json*, const json*)>& each) {
	eachPlace(before.value("program", json::object()), after.value("program", json::object()), "/server/program", each);
	eachPlace(before.value("clients", json::object()), after.value("clients", json::object()), "/clients", each);
}

} // namespace affresco::change
