/// @file
/// Who uses what of a server (affresco/change/Uses.hpp).

#include "affresco/change/Uses.hpp"

#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <exception>
#include <iterator>
#include <string_view>
#include <utility>

namespace affresco::change {

namespace {

/// The day of a time. @param now Ms since 1970. @return Days since 1970.
std::int64_t dayOf(std::int64_t now) { return now / 86'400'000; }

/// Whether one place is inside another, or the same. @param inner `queries.menu.pull`. @param outer `queries.menu`.
/// @return Whether.
bool within(std::string_view inner, std::string_view outer) {
	return inner.starts_with(outer) && (inner.size() == outer.size() || inner[outer.size()] == '.');
}

/// A text of someone else's, cut where it would be too long. @param text It. @return It.
std::string cut(const std::string& text) { return text.substr(0, Uses::itemBytes); }

/// Collects the places of a client's uses.
class Places {
public:
	/// Starts one. @param contract The contract the client follows.
	explicit Places(const contract::Contract& contract) : contract_(contract) {}

	/// Adds a query. @param name Its name. @param fields What is asked of it; none for all.
	void query(const std::string& name, const std::set<std::string>& fields) {
		const std::string at = "queries." + name;
		const contract::Query* const query = contract_.query(name);
		const contract::Model* const model = query ? contract_.model(query->returns) : nullptr;
		if(fields.empty()) {
			found_.insert(at);
			if(model && query->pull.is_array()) pulled(*model, query->pull, 0);
			else if(model)
				for(const contract::Field& field : model->fields) found_.insert(placeOf(*model, field.name));
			return;
		}
		found_.insert({at + ".arguments", at + ".returns"});
		for(const std::string& field : fields) {
			found_.insert(std::string(at).append(".pull.").append(field));
			if(model) path(*model, field);
		}
	}
	/// Adds a command or a topic. @param at Its place.
	void whole(const std::string& at) { found_.insert(at); }
	/// The places. @return They.
	std::set<std::string> take() { return std::move(found_); }

private:
	/// The place of a model's field. @param model The model. @param field The field. @return It.
	static std::string placeOf(const contract::Model& model, const std::string& field) {
		return std::string("models.").append(model.name).append(".fields.").append(field);
	}
	/// The model a name of a record leads to. @param model The record's. @param name The name. @return It, or nullptr.
	[[nodiscard]] const contract::Model* behind(const contract::Model& model, const std::string& name) const {
		const auto relation = std::ranges::find(model.has, name, &contract::Relation::name);
		const auto field = std::ranges::find(model.fields, name, &contract::Field::name);
		const std::string to = relation != model.has.end()   ? relation->model
		                       : field != model.fields.end() ? field->type.value("to", "")
		                                                     : "";
		const auto found = std::ranges::find_if(
		    contract_.models, [&](const contract::Model& one) { return one.name == to || one.one == to; });
		return to.empty() || found == contract_.models.end() ? nullptr : &*found;
	}
	/// Adds the fields on the way to one: `lines.dish.name`. @param model Where it starts. @param field It.
	void path(const contract::Model& model, std::string_view field) {
		for(const contract::Model* at = &model; at;) {
			const std::size_t dot = field.find('.');
			const std::string name(field.substr(0, dot));
			found_.insert(placeOf(*at, name));
			if(dot == std::string_view::npos) return;
			field.remove_prefix(dot + 1);
			at = behind(*at, name);
		}
	}
	/// Adds the fields of a pull. @param model Its model. @param pull It. @param depth How deep it is.
	void pulled(const contract::Model& model, const json& pull, int depth) {
		for(const json& part : pull) {
			if(part.is_string()) found_.insert(placeOf(model, part.get<std::string>()));
			if(!part.is_object() || depth >= contract::Limits::depth) continue;
			for(const auto& [name, inner] : part.items()) {
				found_.insert(placeOf(model, name));
				if(const contract::Model* const next = behind(model, name)) pulled(*next, inner, depth + 1);
			}
		}
	}

	const contract::Contract& contract_; ///< The contract.
	std::set<std::string> found_;        ///< The places so far.
};

/// The worst a change does to one caller.
struct Worst {
	contract::Change change = contract::Change::Same; ///< It.
	std::string at;                                   ///< Where.
};

/// Finds it. @param places What the caller uses. @param comparison The change. @return It.
Worst worstOf(const std::set<std::string>& places, const contract::Comparison& comparison) {
	Worst worst;
	for(const contract::Difference& difference : comparison.differences) {
		if(difference.change <= worst.change) continue;
		const bool uses = std::ranges::any_of(places, [&](const std::string& place) {
			return within(place, difference.at) || within(difference.at, place);
		});
		if(uses) worst = {.change = difference.change, .at = difference.at};
	}
	return worst;
}

/// The key of a list. @param role Who sent it. @param hash Its hash. @return It.
std::string keyOf(const std::string& role, const std::string& hash) { return role + "\n" + hash; }

} // namespace

std::set<std::string> placesOf(const remote::Uses& uses, const contract::Contract& contract) {
	Places places(contract);
	for(const auto& [name, fields] : uses.queries) places.query(name, fields);
	for(const std::string& name : uses.commands) places.whole("commands." + name);
	for(const std::string& name : uses.topics) places.whole("topics." + name);
	return places.take();
}

// The key begins with the person's hash: what one person can add is bounded, so that nobody can push the others out
Uses::Caller& Uses::callerOf(bool client, const std::string& person, const std::string& name, const std::string& role,
                             std::int64_t day) {
	constexpr std::size_t half = 16;
	const std::string who = sha256::hex(person).substr(0, half);
	const std::string key = who + sha256::hex((client ? "client\n" : "caller\n") + role + "\n" + name).substr(0, half);
	if(!callers_.contains(key)) {
		const auto seen = [](const auto& entry) { return entry.second.day; };
		const auto first = callers_.lower_bound(who);
		const auto last =
		    std::find_if(first, callers_.end(), [&](const auto& entry) { return !entry.first.starts_with(who); });
		if(std::cmp_greater_equal(std::distance(first, last), mostOfOne))
			callers_.erase(std::ranges::min_element(first, last, {}, seen));
		else if(callers_.size() >= mostCallers) callers_.erase(std::ranges::min_element(callers_, {}, seen));
	}
	Caller& caller = callers_[key];
	caller.name = cut(name);
	caller.role = role;
	caller.day = day;
	return caller;
}

void Uses::tidyLists() {
	std::set<std::string> had;
	for(const auto& [key, caller] : callers_) had.insert(caller.list);
	std::erase_if(lists_, [&](const auto& list) { return !had.contains(list.first); });
}

bool Uses::has(const std::string& person, const std::string& client, const std::string& role, const std::string& hash,
               std::int64_t now) {
	const auto list = lists_.find(keyOf(role, hash));
	if(list == lists_.end()) return false;
	list->second.day = dayOf(now);
	Caller& caller = callerOf(true, person, client, role, dayOf(now));
	if(std::exchange(caller.list, list->first) != list->first) tidyLists();
	return true;
}

std::optional<std::string> Uses::said(const std::string& person, const std::string& client, const std::string& role,
                                      const std::string& hash, const json& list, std::int64_t now) {
	remote::Uses uses;
	try {
		uses = remote::Uses::fromJson(list);
	} catch(const DocumentError& error) {
		return error.what();
	}
	if(uses.hash() != hash) return "That isn't the hash of this list.";
	if(uses.toJson().dump().size() > listBytes) return "The list is too long.";
	lists_.insert_or_assign(keyOf(role, hash), List{.uses = std::move(uses), .day = dayOf(now)});
	(void)has(person, client, role, hash, now);
	tidyLists();
	if(lists_.size() > mostLists)
		lists_.erase(std::ranges::min_element(lists_, {}, [](const auto& entry) { return entry.second.day; }));
	return std::nullopt;
}

void Uses::called(const std::string& person, const std::string& name, const std::string& role, const std::string& item,
                  std::int64_t now) {
	Caller& caller = callerOf(false, person, name, role, dayOf(now));
	if(item.size() <= itemBytes && (caller.items.size() < mostItems || caller.items.contains(item)))
		caller.items[item] = dayOf(now);
}

json Uses::meaning(const contract::Contract& contract, const contract::Comparison& comparison, std::int64_t now) const {
	json said = {{"clients", {{"known", 0}, {"break", 0}, {"bridged", 0}, {"who", json::array()}}},
	             {"callers", {{"known", 0}, {"break", 0}, {"bridged", 0}, {"who", json::array()}}}};
	const std::int64_t since = dayOf(now) - days;
	std::map<std::string, std::set<std::string>> places; // of each list, worked out once
	for(const auto& [key, caller] : callers_) {
		if(caller.role != contract.role || caller.day < since) continue;
		const bool client = !caller.list.empty();
		std::set<std::string> seen;
		if(client) {
			const auto list = lists_.find(caller.list);
			if(list == lists_.end()) continue; // it is asked for it again
			if(!places.contains(caller.list)) places[caller.list] = placesOf(list->second.uses, contract);
		} else
			for(const auto& [item, day] : caller.items)
				if(day >= since) seen.insert(item);
		const Worst worst = worstOf(client ? places.at(caller.list) : seen, comparison);
		json& count = said[client ? "clients" : "callers"];
		count["known"] = count["known"].get<int>() + 1;
		if(worst.change == contract::Change::Bridged) count["bridged"] = count["bridged"].get<int>() + 1;
		if(worst.change != contract::Change::Breaking) continue;
		count["break"] = count["break"].get<int>() + 1;
		if(count["who"].size() < 20) count["who"].push_back({{"name", caller.name}, {"at", worst.at}});
	}
	return said;
}

json Uses::seen() const {
	std::vector<std::pair<const std::string*, const Caller*>> callers;
	callers.reserve(callers_.size());
	for(const auto& [key, caller] : callers_) callers.emplace_back(&key, &caller);
	std::ranges::stable_sort(callers, std::greater(), [](const auto& one) { return one.second->day; });
	constexpr std::size_t most = 200;
	if(callers.size() > most) callers.resize(most);
	json rows = json::array();
	for(const auto& [key, caller] : callers) {
		json items = json::array();
		for(const auto& [item, day] : caller->items) items.push_back(item);
		if(const auto list = lists_.find(caller->list); list != lists_.end()) {
			for(const auto& [name, fields] : list->second.uses.queries) items.push_back("queries." + name);
			for(const std::string& name : list->second.uses.commands) items.push_back("commands." + name);
			for(const std::string& name : list->second.uses.topics) items.push_back("topics." + name);
		}
		rows.push_back({{"id", sha256::hex(*key).substr(0, 12)},
		                {"name", caller->name},
		                {"client", !caller->list.empty()},
		                {"role", caller->role},
		                {"day", caller->day},
		                {"items", std::move(items)}});
	}
	return rows;
}

json Uses::toJson() const {
	json callers = json::object();
	for(const auto& [key, caller] : callers_)
		callers[key] = {{"list", caller.list},
		                {"name", caller.name},
		                {"role", caller.role},
		                {"day", caller.day},
		                {"items", caller.items}};
	json lists = json::object();
	for(const auto& [key, list] : lists_) lists[key] = {{"uses", list.uses.toJson()}, {"day", list.day}};
	return {{"callers", std::move(callers)}, {"lists", std::move(lists)}};
}

Uses Uses::fromJson(const json& kept) {
	Uses uses;
	const auto each = [&](const char* part, const auto& read) {
		if(!kept.is_object() || !kept.contains(part) || !kept[part].is_object()) return;
		for(const auto& [key, value] : kept[part].items()) {
			try {
				read(key, value);
			} catch(const std::exception&) { // NOLINT(bugprone-empty-catch): what nobody can read is counted by nobody
			}
		}
	};
	each("lists", [&](const std::string& key, const json& value) {
		if(uses.lists_.size() >= mostLists) return;
		uses.lists_[key] = {.uses = remote::Uses::fromJson(value.at("uses")), .day = value.at("day")};
	});
	each("callers", [&](const std::string& key, const json& value) {
		if(uses.callers_.size() >= mostCallers) return;
		Caller caller{.list = value.at("list"),
		              .name = value.at("name"),
		              .role = value.at("role"),
		              .day = value.at("day"),
		              .items = {}};
		for(const auto& [item, day] : value.at("items").items())
			if(caller.items.size() < mostItems) caller.items[item] = day.get<std::int64_t>();
		uses.callers_[key] = std::move(caller);
	});
	return uses;
}

} // namespace affresco::change
