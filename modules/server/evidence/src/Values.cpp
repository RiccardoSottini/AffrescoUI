/// @file
/// The values, arguments, viewers and records a walk tries (Values.hpp).

#include "Values.hpp"

#include <affresco/server/Zones.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <utility>

namespace affresco::evidence {

namespace {

constexpr std::size_t mostOfType = 6;     ///< Values of one type.
constexpr std::size_t mostArguments = 24; ///< Arguments one command is tried with, from one state.

/// Adds a value once. @param to Where. @param value It.
void add(std::vector<json>& to, json value) {
	if(to.size() < mostOfType && std::ranges::find(to, value) == to.end()) to.push_back(std::move(value));
}

/// Values for a number. @param type Its type. @return The one after the least, the least, and the greatest.
std::vector<json> numbers(const data::Field& type) {
	const bool whole = type.type == data::FieldType::Integer;
	const auto made = [&](double value) { return whole ? json(static_cast<std::int64_t>(value)) : json(value); };
	const double least = type.minimum ? std::ceil(*type.minimum) : 0;
	const double most = type.maximum.value_or(least + 2);
	std::vector<json> values;
	add(values, made(std::min(least > 0 ? least : least + 1, most)));
	add(values, made(std::min(least > 0 ? least + 1 : least, most)));
	if(type.maximum) add(values, made(std::floor(*type.maximum)));
	if(!type.minimum) add(values, made(-1));
	return values;
}

/// Combines the values of several names. @param all Values by name, the plainest first.
/// @param most The most combinations; where there are more, one name is changed at a time. @return Objects.
std::vector<json> combined(const std::vector<std::pair<std::string, std::vector<json>>>& all, std::size_t most) {
	std::size_t every = 1;
	json plain = json::object();
	for(const auto& [name, values] : all) {
		every = std::min(every * values.size(), most + 1);
		if(!values.front().is_null()) plain[name] = values.front();
	}
	std::vector<json> made = {plain};
	const auto with = [](json object, const std::string& name, const json& value) {
		if(value.is_null()) object.erase(name);
		else object[name] = value;
		return object;
	};
	for(const auto& [name, values] : all) {
		const std::size_t from = every <= most ? made.size() : 1;
		for(std::size_t i = 0; i < from; ++i)
			for(std::size_t value = 1; value < values.size() && made.size() < most; ++value)
				made.push_back(with(made[i], name, values[value]));
	}
	return made;
}

/// Values for a list. @param type Its type. @param items Values for one item. @return Lists.
std::vector<json> lists(const data::Field& type, const std::vector<json>& items) {
	const std::size_t least = type.minItems.value_or(0);
	const std::size_t most = type.maxItems.value_or(2);
	std::vector<json> values;
	const auto of = [&](std::vector<json> some) {
		while(!some.empty() && some.size() < least) some.push_back(some.back());
		if(some.size() >= least && some.size() <= most) add(values, json(std::move(some)));
	};
	for(const json& item : items) {
		if(values.size() + 3 > mostOfType) break;
		of({item});
	}
	if(!items.empty()) of({items.front(), items.front()}); // the same twice
	if(items.size() > 1) of({items.front(), items.back()});
	of({});
	return values;
}

/// Values for an object. @param type Its type. @param world The records. @param now The time.
/// @param breadth How many. @return Objects; none if a required field has no value.
std::vector<json> objects(const data::Field& type, const World& world, std::int64_t now, Breadth breadth) {
	std::vector<std::pair<std::string, std::vector<json>>> all;
	for(const auto& [name, field] : type.fields) {
		std::vector<json> values = valuesOf(field, world, now, breadth);
		if(values.empty() && field.required) return {};
		if(!field.required) values.insert(values.begin(), nullptr);
		if(!field.required && breadth == Breadth::Plain) values.resize(1);
		all.emplace_back(name, std::move(values));
	}
	return combined(all, mostOfType);
}

/// A text that fits a type. @param type The type. @return It.
std::string plainText(const data::Field& type) {
	return std::string(std::max<std::size_t>(type.minLength.value_or(1), 1), 'a');
}

/// The type of the field a condition compares with a name of the viewer: `(= it.order.table viewer.table)`.
/// @param program The program. @param model The model the condition is about. @param condition It.
/// @param name The viewer's name. @return The type, or nullptr.
const data::Field* comparedWith(const server::Program& program, std::string model, const server::Condition& condition,
                                const std::string& name) {
	for(const server::Condition& part : condition.parts)
		if(const data::Field* found = comparedWith(program, model, part, name)) return found;
	const auto viewer = [&](const server::Operand& side) {
		return side.from == server::Operand::From::Viewer && side.path == std::vector<std::string>{name};
	};
	const bool left = viewer(condition.left);
	if(!left && !viewer(condition.right)) return nullptr;
	const server::Operand& field = left ? condition.right : condition.left;
	const data::Field* type = nullptr;
	for(const std::string& step : field.path) {
		const auto of = program.models().find(model);
		if(of == program.models().end()) return nullptr;
		const auto found = of->second.fields.fields.find(step);
		if(found == of->second.fields.fields.end()) return nullptr;
		type = &found->second;
		model = type->to;
	}
	return type;
}

/// Two values for a name the program reads of a viewer. @param program The program. @param name The name.
/// @return They.
std::vector<json> namesFor(const server::Program& program, const std::string& name) {
	for(const server::Rule& rule : program.rules()) {
		if(!rule.holds) continue;
		const server::Condition& holds = *rule.holds;
		for(const std::string& model : rule.models) {
			const data::Field* type = comparedWith(program, model, holds, name);
			if(!type) continue;
			std::vector<json> values = valuesOf(*type, {}, 0);
			if(values.size() > 1) return values;
		}
	}
	return {"a", "b"};
}

/// Somebody of a role. @param program The program. @param role The role. @param nth Which of two. @return Them.
server::Viewer somebody(const server::Program& program, const std::string& role, std::size_t nth) {
	server::Viewer made;
	made.id = role + (nth == 0 ? "" : "-" + std::to_string(nth + 1));
	made.roles = {role};
	made.way = "case";
	for(const std::string& name : program.viewerNames())
		if(name != "id" && name != "roles" && name != "way" && name != "agent" && name != "*")
			made.names[name] = namesFor(program, name)[nth];
	return made;
}

/// The first of some values when only the plainest are wanted. @param values They. @param breadth How many are wanted.
/// @return They, or the first.
std::vector<json> fewer(std::vector<json> values, Breadth breadth) {
	if(breadth == Breadth::Plain && values.size() > 1) values.resize(1);
	return values;
}

/// The day of a time, as a date field has it. @param now The time. @return `2027-01-15`, in UTC.
std::string dayOf(std::int64_t now) {
	const server::WallTime day = server::wallTime(now, 0);
	return std::format("{:04}-{:02}-{:02}", day.year, day.month, day.day);
}

/// An enum's words, a few. @param words They. @return They.
std::vector<json> few(const std::vector<std::string>& words) {
	std::vector<json> values;
	for(const std::string& word : words) add(values, word);
	return values;
}

/// The records there are of a model. @param world All there are. @param model The model. @return Their ids, a few.
std::vector<json> idsIn(const World& world, const std::string& model) {
	std::vector<json> ids;
	if(const auto records = world.find(model); records != world.end())
		for(const auto& [id, record] : records->second) add(ids, id);
	return ids;
}

/// A map: empty, and with one member. @param type Its type. @param world The records there are. @param now The time.
/// @param breadth How many values are wanted. @return They.
std::vector<json> maps(const data::Field& type, const World& world, std::int64_t now, Breadth breadth) {
	std::vector<json> values = {json::object()};
	if(!type.of || breadth == Breadth::Plain) return values;
	for(json& value : valuesOf(*type.of, world, now, breadth)) add(values, {{"a", std::move(value)}});
	return values;
}

} // namespace

std::vector<json> valuesOf(const data::Field& type, const World& world, std::int64_t now, Breadth breadth) {
	switch(type.type) {
	case data::FieldType::Boolean:
		return {true, false};
	case data::FieldType::Number:
	case data::FieldType::Integer:
		return fewer(numbers(type), breadth);
	case data::FieldType::String:
		return {plainText(type)};
	case data::FieldType::Date:
		return {dayOf(now)};
	case data::FieldType::DateTime:
		return {now};
	case data::FieldType::Enum:
		return few(type.values);
	case data::FieldType::Reference:
		return idsIn(world, type.to);
	case data::FieldType::List:
		return fewer(lists(type, type.of ? valuesOf(*type.of, world, now, breadth) : std::vector<json>{}), breadth);
	case data::FieldType::Object:
		return objects(type, world, now, breadth);
	case data::FieldType::Map:
		return maps(type, world, now, breadth);
	}
	return {};
}

std::vector<json> argumentsFor(const std::vector<server::Argument>& arguments, const World& world, std::int64_t now,
                               Breadth breadth) {
	std::vector<std::pair<std::string, std::vector<json>>> all;
	for(const server::Argument& argument : arguments) {
		std::vector<json> values = valuesOf(argument.type, world, now, breadth);
		if(values.empty() && argument.type.required) return {};
		if(!argument.type.required) values.insert(values.begin(), nullptr);
		if(!argument.type.required && breadth == Breadth::Plain) values.resize(1);
		all.emplace_back(argument.name, std::move(values));
	}
	return combined(all, mostArguments);
}

std::vector<server::Viewer> viewersFor(const server::Program& program, const std::vector<server::Viewer>& cases) {
	constexpr std::size_t most = 2; // for each role
	std::vector<server::Viewer> viewers;
	std::map<std::string, std::size_t> of;
	const auto take = [&](const server::Viewer& viewer) {
		const auto same = [&](const server::Viewer& other) {
			return other.roles == viewer.roles && other.names == viewer.names;
		};
		if(viewer.roles.empty() || of[viewer.roles.front()] >= most || std::ranges::any_of(viewers, same)) return;
		if(!program.roles().contains(viewer.roles.front())) return;
		++of[viewer.roles.front()];
		viewers.push_back(viewer);
	};
	std::ranges::for_each(cases, take);
	for(const auto& [name, role] : program.roles())
		for(std::size_t nth = 0; nth < most; ++nth) {
			const server::Viewer viewer = somebody(program, name, nth);
			if(role.from == "code" || nth == 0) take(viewer); // staff of one role differ in nothing the program reads
		}
	return viewers;
}

json plainRecords(const server::Program& program, std::int64_t now) {
	World world;
	json given = json::object();
	for(std::size_t round = 0; round < program.models().size(); ++round) // a model's references need its record first
		for(const auto& [name, model] : program.models()) {
			if(given.contains(name)) continue;
			json record = {{"id", model.one + "_1"}};
			bool whole = true;
			for(const auto& [field, type] : model.fields.fields) {
				if(type.defaultValue) continue;
				const std::vector<json> values = valuesOf(type, world, now);
				if(!values.empty()) record[field] = values.front();
				else whole = whole && !type.required;
			}
			if(!whole) continue;
			world[name].emplace(record["id"].get<std::string>(), record);
			given[name] = json::array({record});
		}
	return given;
}

} // namespace affresco::evidence
