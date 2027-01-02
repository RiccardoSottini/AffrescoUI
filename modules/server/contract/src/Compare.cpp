/// @file
/// Two contracts compared: what a client is given may only grow, what is asked of it may only shrink (Compare.hpp).

#include "affresco/contract/Compare.hpp"

#include "Types.hpp"

#include <affresco/data/Migration.hpp>
#include <affresco/server/Program.hpp>

#include <algorithm>
#include <array>
#include <optional>

namespace affresco::contract {

namespace {

/// A type's bounds, and which way each narrows.
struct BoundKey {
	const char* key; ///< `maximum`.
	bool most;       ///< The greatest there may be; else the least.
};
/// The bounds.
constexpr auto boundKeys = std::to_array<BoundKey>({{"minimum", false},
                                                    {"minLength", false},
                                                    {"minItems", false},
                                                    {"maximum", true},
                                                    {"maxLength", true},
                                                    {"maxItems", true}});

/// The place of something in something. @param at The outer's. @param name The inner's name. @return It.
std::string memberOf(const std::string& at, const std::string& name) { return at + "." + name; }

/// Compares two contracts, noting what differs.
class Comparer {
public:
	/// Starts one. @param bridges What still answers the old shapes.
	explicit Comparer(const std::vector<Bridge>& bridges) : bridges_(bridges) {}

	/// Compares. @param before The old one. @param after The new one. @return What differs.
	Comparison compared(const Contract& before, const Contract& after) {
		before_ = &before;
		each(before.models, after.models, "models", "model",
		     [&](const Model& old, const Model& now, const std::string& at) { models(old, now, at); });
		each(before.queries, after.queries, "queries", "query",
		     [&](const Query& old, const Query& now, const std::string& at) { queries(old, now, at); });
		each(before.commands, after.commands, "commands", "command",
		     [&](const Command& old, const Command& now, const std::string& at) { commands(old, now, at); });
		each(before.topics, after.topics, "topics", "topic",
		     [&](const Topic& old, const Topic& now, const std::string& at) { fields(old.fields, now.fields, at); });
		if(before.ask && !after.ask) breaks("ask", "The role may no longer ask in words.");
		if(!before.ask && after.ask) adds("ask", "The role may now ask in words.");
		Comparison made;
		for(const Difference& one : found_) made.change = std::max(made.change, one.change);
		made.differences = std::move(found_);
		return made;
	}

private:
	/// Notes more than before. @param at The place. @param why The reason.
	void adds(const std::string& at, std::string why) { found_.push_back({Change::Additive, at, std::move(why)}); }
	/// Notes less than before, which a bridge may still answer. @param at The place. @param why The reason.
	void breaks(const std::string& at, std::string why) {
		for(const Bridge& bridge : bridges_) {
			if(!bridge.to.empty()) continue;
			if(at != bridge.at && !at.starts_with(bridge.at + ".")) continue;
			found_.push_back({Change::Bridged, at, std::move(why) + " " + bridge.how});
			return;
		}
		found_.push_back({Change::Breaking, at, std::move(why)});
	}
	/// Compares named things, those of a name with one another. @param before The old. @param after The new.
	/// @param at Their place. @param word What one is called. @param inside Compares two of a name.
	template <typename Kind, typename Inside>
	void each(const std::vector<Kind>& before, const std::vector<Kind>& after, const std::string& at,
	          const std::string& word, const Inside& inside) {
		for(const Kind& old : before) {
			const auto now = std::ranges::find(after, old.name, &Kind::name);
			const std::string place = at + "." + old.name;
			if(now == after.end()) {
				const auto bridge = std::ranges::find_if(
				    bridges_, [&](const Bridge& one) { return one.at == place && !one.to.empty(); });
				const auto renamed =
				    bridge == bridges_.end() ? after.end() : std::ranges::find(after, bridge->to, &Kind::name);
				if(renamed != after.end()) {
					found_.push_back(
					    {Change::Bridged, place, "\"" + old.name + "\" is now \"" + bridge->to + "\". " + bridge->how});
					inside(old, *renamed, at + "." + bridge->to);
					continue;
				}
			}
			if(now == after.end()) breaks(place, "The " + word + " \"" + old.name + "\" is gone.");
			else inside(old, *now, place);
		}
		for(const Kind& now : after)
			if(!std::ranges::contains(before, now.name, &Kind::name))
				adds(at + "." + now.name, "A new " + word + ", \"" + now.name + "\".");
	}
	/// Compares models. @param old The old. @param now The new. @param at Their place.
	void models(const Model& old, const Model& now, const std::string& at) {
		fields(old.fields, now.fields, at);
		each(old.has, now.has, at + ".has", "relation",
		     [&](const Relation& was, const Relation& is, const std::string& place) {
			     if(!(was == is)) breaks(place, "\"" + was.name + "\" leads to other records than before.");
		     });
	}
	/// Compares fields that are given. @param old The old. @param now The new. @param at Their place.
	void fields(const std::vector<Field>& old, const std::vector<Field>& now, const std::string& at) {
		each(old, now, at + ".fields", "field", [&](const Field& was, const Field& is, const std::string& place) {
			given(was.type, is.type, place, was.name);
		});
	}
	/// Whether two types are of another kind altogether, which is noted. @param was The old. @param is The new.
	/// @param at Their place. @param name What has it. @return Whether they are.
	bool another(const json& was, const json& is, const std::string& at, const std::string& name) {
		const std::string old = kindOf(was);
		const std::string now = kindOf(is);
		if(old != now) {
			breaks(at, "\"" + name + "\" was of the type " + old + ", and is of the type " + now + ".");
			return true;
		}
		if(was.value("to", "") == is.value("to", "")) return false;
		breaks(at, "\"" + name + "\" refers to other records than before.");
		return true;
	}
	/// Compares the types of a value that is given. @param was The old. @param is The new. @param at Their place.
	/// @param name What has it.
	void given(const json& was, const json& is, const std::string& at, const std::string& name) {
		if(another(was, is, at, name)) return;
		if(flagOf(was, "required") && !flagOf(is, "required"))
			breaks(at, "\"" + name + "\" was always given, and may now be missing.");
		if(!flagOf(was, "required") && flagOf(is, "required")) adds(at, "\"" + name + "\" is now always given.");
		if(!flagOf(was, "private") && flagOf(is, "private"))
			breaks(at, "\"" + name + "\" is private now: an agent isn't given it.");
		values(was, is, at, name, true);
		if(was.contains("of") && is.contains("of")) given(was["of"], is["of"], at + ".of", name);
		members(was, is, at, true);
	}
	/// Compares the types of a value that is asked for. @param was The old. @param is The new. @param at Their place.
	/// @param name What has it.
	void asked(const json& was, const json& is, const std::string& at, const std::string& name) {
		if(another(was, is, at, name)) return;
		if(!mustGive(was) && mustGive(is)) breaks(at, "\"" + name + "\" must now be given.");
		if(mustGive(was) && !mustGive(is)) adds(at, "\"" + name + "\" may now be left out.");
		values(was, is, at, name, false);
		for(const BoundKey& bound : boundKeys) bounds(was, is, bound, at, name);
		if(was.contains("of") && is.contains("of")) asked(was["of"], is["of"], at + ".of", name);
		members(was, is, at, false);
	}
	/// Whether a caller must give a value. @param type Its type. @return Whether it must.
	static bool mustGive(const json& type) { return flagOf(type, "required") && !type.contains("default"); }
	/// Compares the values of an enum. @param was The old type. @param is The new. @param at Their place.
	/// @param name What has it. @param given Whether a caller is given them; else it gives them.
	void values(const json& was, const json& is, const std::string& at, const std::string& name, bool given) {
		const json old = was.value("values", json::array());
		const json now = is.value("values", json::array());
		for(const json& value : old)
			if(!given && !std::ranges::contains(now, value))
				breaks(at, "\"" + name + "\" no longer takes \"" + value.get<std::string>() + "\".");
		for(const json& value : now)
			if(!std::ranges::contains(old, value))
				adds(at, "\"" + name + "\" may now be \"" + value.get<std::string>() + "\".");
	}
	/// Compares one bound of what is asked for. @param was The old type. @param is The new. @param bound Which.
	/// @param at Their place. @param name What has it.
	void bounds(const json& was, const json& is, const BoundKey& bound, const std::string& at,
	            const std::string& name) {
		const auto valueOf = [&](const json& type) {
			return type.contains(bound.key) ? std::optional(type[bound.key].get<double>()) : std::nullopt;
		};
		const std::optional<double> old = valueOf(was);
		const std::optional<double> now = valueOf(is);
		if(old == now) return;
		const bool narrower = now && (!old || (bound.most ? *now < *old : *now > *old));
		const std::string said = "\"" + name + "\": its " + bound.key;
		if(narrower) breaks(at, said + " is now " + is[bound.key].dump() + ", so less is taken than before.");
		else adds(at, said + " takes more than before.");
	}
	/// Compares an object's members. @param was The old type. @param is The new. @param at Their place.
	/// @param areGiven Whether a caller is given them; else it gives them.
	void members(const json& was, const json& is, const std::string& at, bool areGiven) {
		if(!was.contains("fields") || !is.contains("fields")) return;
		for(const auto& [name, old] : was["fields"].items()) {
			const auto now = is["fields"].find(name);
			const std::string place = memberOf(at, name);
			if(now == is["fields"].end()) breaks(place, "\"" + name + "\" is gone.");
			else if(areGiven) given(old, *now, place, name);
			else asked(old, *now, place, name);
		}
		for(const auto& [name, now] : is["fields"].items()) {
			if(was["fields"].contains(name)) continue;
			const std::string place = memberOf(at, name);
			if(!areGiven && mustGive(now)) breaks(place, "\"" + name + "\" is new, and must be given.");
			else adds(place, "\"" + name + "\" is new.");
		}
	}
	/// Compares arguments. @param old The old. @param now The new. @param at Their place.
	void arguments(const std::vector<Argument>& old, const std::vector<Argument>& now, const std::string& at) {
		for(const Argument& was : old) {
			const auto is = std::ranges::find(now, was.name, &Argument::name);
			const std::string place = at + ".arguments." + was.name;
			if(is == now.end()) breaks(place, "The argument \"" + was.name + "\" is gone.");
			else asked(was.type, is->type, place, was.name);
		}
		for(const Argument& is : now) {
			if(std::ranges::contains(old, is.name, &Argument::name)) continue;
			const std::string place = at + ".arguments." + is.name;
			if(mustGive(is.type)) breaks(place, "A new argument, \"" + is.name + "\", must be given.");
			else adds(place, "A new argument, \"" + is.name + "\", which may be left out.");
		}
	}
	/// Compares the rules that can refuse a call. @param old The old. @param now The new. @param at Its place.
	void refusals(const std::vector<std::string>& old, const std::vector<std::string>& now, const std::string& at) {
		for(const std::string& rule : now)
			if(!std::ranges::contains(old, rule)) breaks(at + ".refuses", "\"" + rule + "\" can now refuse it.");
		for(const std::string& rule : old)
			if(!std::ranges::contains(now, rule)) adds(at + ".refuses", "\"" + rule + "\" no longer refuses it.");
	}
	/// Compares pulls. @param old The old. @param now The new; null: a record's own fields. @param at Their place.
	/// @param model The old model of the records, or nullptr.
	void pulls(const json& old, const json& now, const std::string& at, const Model* model) {
		if(!old.is_array() || !now.is_array()) return;
		for(const json& part : old) {
			if(part.is_string() && !std::ranges::contains(now, part)) ungiven(part.get<std::string>(), at, model);
			if(!part.is_object()) continue;
			for(const auto& [name, inner] : part.items()) {
				const json* further = through(now, name);
				const std::string place = std::string(at).append(".").append(name);
				if(further) pulls(inner, *further, place, model ? behind(*model, name) : nullptr);
				else breaks(place, "\"" + name + "\" is no longer given.");
			}
		}
		pullsMore(old, now, at);
	}
	/// Notes what a pull gives that it didn't. @param old The old. @param now The new. @param at Their place.
	void pullsMore(const json& old, const json& now, const std::string& at) {
		for(const json& part : now) {
			if(part.is_string() && !std::ranges::contains(old, part))
				adds(at + "." + part.get<std::string>(), "\"" + part.get<std::string>() + "\" is now given.");
			if(!part.is_object()) continue;
			for(const auto& [name, inner] : part.items())
				if(!through(old, name)) adds(memberOf(at, name), "\"" + name + "\" is now given.");
		}
	}
	/// Notes a field a query gave, which a bridge of its model may still answer. @param name The field. @param at The
	/// query's place. @param model The old model, or nullptr.
	void ungiven(const std::string& name, const std::string& at, const Model* model) {
		const std::string why = "\"" + name + "\" is no longer given.";
		const std::string field =
		    model ? std::string("models.").append(model->name).append(".fields.").append(name) : "";
		for(const Bridge& bridge : bridges_)
			if(bridge.to.empty() && bridge.at == field)
				return found_.push_back({Change::Bridged, std::string(at).append(".").append(name),
				                         std::string(why).append(" ").append(bridge.how)});
		breaks(at + "." + name, why);
	}
	/// The model of the old contract by either of its names. @param name `dishes` or `dish`. @return It, or nullptr.
	const Model* oldModel(const std::string& name) const {
		if(!before_) return nullptr;
		const auto found = std::ranges::find_if(
		    before_->models, [&](const Model& model) { return model.name == name || model.one == name; });
		return found == before_->models.end() ? nullptr : &*found;
	}
	/// The records a name leads to from a model's. @param model The model. @param name The name. @return Their model.
	const Model* behind(const Model& model, const std::string& name) const {
		if(const auto to = std::ranges::find(model.has, name, &Relation::name); to != model.has.end())
			return oldModel(to->model);
		const auto field = std::ranges::find(model.fields, name, &Field::name);
		return field == model.fields.end() ? nullptr : oldModel(field->type.value("to", ""));
	}
	/// What a pull takes beyond a name. @param pull The pull. @param name The name. @return It, or nullptr.
	static const json* through(const json& pull, const std::string& name) {
		for(const json& part : pull)
			if(part.is_object() && part.contains(name)) return &part[name];
		return nullptr;
	}
	/// Compares queries. @param old The old. @param now The new. @param at Their place.
	void queries(const Query& old, const Query& now, const std::string& at) {
		arguments(old.arguments, now.arguments, at);
		if(old.returns != now.returns || old.one != now.one) breaks(at + ".returns", "It answers with something else.");
		else if(old.pull.is_null() != now.pull.is_null())
			breaks(at + ".pull", "It gives its records in another shape.");
		else pulls(old.pull, now.pull, at + ".pull", oldModel(old.returns));
		refusals(old.refuses, now.refuses, at);
	}
	/// Compares how commands are taken back. @param old The old. @param now The new. @param at Their place.
	void undoing(const Command& old, const Command& now, const std::string& at) {
		if(old.undo && !now.undo) breaks(at + ".undo", "It can no longer be taken back.");
		if(!old.undo && now.undo) adds(at + ".undo", "It can now be taken back.");
		if(old.undo && now.undo && old.undo->empty() && !now.undo->empty())
			breaks(at + ".undo", "It can be taken back only for a while now.");
	}
	/// Compares commands. @param old The old. @param now The new. @param at Their place.
	void commands(const Command& old, const Command& now, const std::string& at) {
		arguments(old.arguments, now.arguments, at);
		if(old.returns.empty() && !now.returns.empty()) adds(at + ".returns", "It now answers with a record.");
		else if(old.returns != now.returns) breaks(at + ".returns", "It answers with something else.");
		undoing(old, now, at);
		if(old.reads && !now.reads) breaks(at + ".reads", "It changed nothing before, and does now.");
		for(const std::string& sentence : now.outside)
			if(!std::ranges::contains(old.outside, sentence))
				adds(at + ".outside", "It now reaches outside the server: " + sentence);
		refusals(old.refuses, now.refuses, at);
	}

	const Contract* before_ = nullptr;   ///< The old contract, while it is compared.
	const std::vector<Bridge>& bridges_; ///< What still answers the old shapes.
	std::vector<Difference> found_;      ///< What differs.
};

/// Adds the bridges of one migration. @param migration It. @param model Its model. @param bridges Gets them.
void bridge(const data::Migration& migration, const std::string& model, std::vector<Bridge>& bridges) {
	const std::string how = "The migration from version " + std::to_string(migration.from) + " to " +
	                        std::to_string(migration.to) + ", read backwards, answers it.";
	const std::string fields = "models." + model + ".fields.";
	for(const data::MigrationStep& step : migration.steps) {
		using Kind = data::MigrationStep::Kind;
		const bool back = step.kind == Kind::Rename || !step.inverse.is_null();
		if(!back || step.kind == Kind::Fill || step.kind == Kind::Drop) continue;
		for(const std::string& field : step.fields) bridges.push_back({std::string(fields).append(field), how});
	}
}

} // namespace

std::string_view nameOf(Change change) noexcept {
	switch(change) {
	case Change::Same:
		return "same";
	case Change::Additive:
		return "additive";
	case Change::Bridged:
		return "bridged";
	case Change::Breaking:
		break;
	}
	return "breaking";
}

Comparison compare(const Contract& before, const Contract& after, const std::vector<Bridge>& bridges) {
	return Comparer(bridges).compared(before, after);
}

std::vector<Bridge> bridgesOf(const server::Program& before, const server::Program& after) {
	std::vector<Bridge> bridges;
	const auto renamed = [&](const auto& all, const char* group) {
		for(const auto& [name, one] : all)
			if(const auto was = one.options.find("was"); was != one.options.end())
				for(const json& old : *was)
					bridges.push_back(
					    {std::string(group) + "." + old.get<std::string>(), "The old name is still answered.", name});
	};
	renamed(after.queries(), "queries");
	renamed(after.commands(), "commands");
	for(const auto& [name, now] : after.models()) {
		const auto old = before.models().find(name);
		if(old == before.models().end()) continue;
		for(const data::Migration& migration : data::migrationsOf(now.fields, "models." + name))
			if(migration.from >= old->second.fields.version) bridge(migration, name, bridges);
	}
	return bridges;
}

} // namespace affresco::contract
