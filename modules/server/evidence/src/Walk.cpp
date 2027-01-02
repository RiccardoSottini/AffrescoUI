/// @file
/// The walk through the states of a server's records (Walk.hpp).

#include "Walk.hpp"

#include "Values.hpp"
#include "Viewers.hpp"

#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <chrono>
#include <optional>
#include <set>
#include <unordered_set>
#include <variant>

namespace affresco::evidence {

namespace {

constexpr std::size_t moreOfModel = 2; ///< Records of one model a walk goes on with, beyond those of its start.

constexpr std::size_t mostSteps = 100; ///< The steps of a path that is read.

/// What the ids of a step are made of, so that a path gives the same ones when it is run alone.
/// @param seed The seed. @param step Which step, from 1. @return Letters and digits.
std::string idsOf(std::uint64_t seed, std::size_t step) {
	return "s" + std::to_string(seed) + "n" + std::to_string(step);
}

/// Runs a step. @param ground Where. @param step It. @param seed The seed. @param nth Which step it is, from 1.
/// @return The answer.
server::Answer run(Ground& ground, const Step& step, std::uint64_t seed, std::size_t nth) {
	ground.ids({}, idsOf(seed, nth));
	server::Request request;
	request.verb = server::Verb::Run;
	request.name = step.command;
	request.with = step.with;
	request.trace = "evidence";
	return ground.call(step.viewer, request);
}

/// Changes the ids of records in a value. @param value It. @param names The new ones, by id.
void rename(json& value, const std::map<std::string, std::string>& names) {
	if(value.is_structured())
		for(json& member : value) rename(member, names);
	if(!value.is_string()) return;
	const auto name = names.find(value.get_ref<const std::string&>());
	if(name != names.end()) value = name->second;
}

/// What tells a state from another: its records, those made by the walk named by what they hold and not by their id.
/// Two states with one key are the same but for the ids of new records.
/// @param world The state. @param start Its start, whose ids a program may name. @return The key.
std::string keyOf(const World& world, const World& start) {
	struct Made {
		std::string id;     ///< Its id.
		std::string colour; ///< What it holds, and those around it.
	};
	std::vector<Made> made;
	std::map<std::string, std::string> names;
	for(const auto& [model, records] : world) {
		const auto first = start.find(model);
		for(const auto& [id, record] : records)
			if(first == start.end() || !first->second.contains(id)) names[id] = model;
	}
	const auto colours = [&] {
		made.clear();
		for(const auto& [model, records] : world)
			for(const auto& [id, record] : records) {
				if(!names.contains(id)) continue;
				json held = record;
				held.erase("id");
				rename(held, names);
				made.push_back({id, sha256::hex(model + held.dump())});
			}
		for(const Made& one : made) names[one.id] = one.colour;
	};
	for(int round = 0; round < 2 && !names.empty(); ++round) colours();
	std::ranges::stable_sort(made, {}, &Made::colour);
	for(std::size_t i = 0; i < made.size(); ++i) names[made[i].id] = "#" + std::to_string(i);
	std::string all;
	for(const auto& [model, records] : world) {
		std::vector<std::string> lines;
		for(const auto& [id, record] : records) {
			json held = record;
			rename(held, names);
			lines.push_back(held.dump());
		}
		std::ranges::sort(lines);
		all += model + "\n";
		for(const std::string& line : lines) all += line + "\n";
	}
	return sha256::hex(all);
}

/// Watches how the enum fields of records change.
class Lives {
public:
	/// Starts one. @param program The program.
	explicit Lives(const server::Program& program) : program_(program) {
		for(const auto& [name, model] : program.models())
			for(const auto& [field, type] : model.fields.fields)
				if(type.type == data::FieldType::Enum) lives_.push_back({name, field, {}, {}, {}});
	}

	/// Notes a command that was let through. @param step It. @param was The records before. @param now After.
	void changed(const Step& step, const World& was, const World& now) {
		for(Life& life : lives_) {
			const auto& before = was.at(life.model);
			const auto& after = now.at(life.model);
			for(const auto& [id, record] : after) {
				const auto old = before.find(id);
				const std::string from = old == before.end() ? "" : valueOf(life, old->second);
				const std::string to = valueOf(life, record);
				if(from != to) life.to[{from, to}].insert(step.command);
			}
			for(const auto& [id, record] : before)
				if(!after.contains(id)) life.to[{valueOf(life, record), ""}].insert(step.command);
			each(life, step, was, [&](const std::string& value) { allowed_.insert({&life, step.command, value}); });
		}
	}
	/// Notes that every command was tried in a state. @param world The state.
	void tried(const World& world) {
		for(Life& life : lives_)
			for(const auto& [id, record] : world.at(life.model)) life.tried.insert(valueOf(life, record));
	}
	/// Notes a command a rule refused. @param step It. @param rule The rule. @param was The records.
	void refused(const Step& step, const std::string& rule, const World& was) {
		for(Life& life : lives_)
			each(life, step, was, [&](const std::string& value) { life.refused[{value, step.command}].insert(rule); });
	}
	/// What was seen. @return The lives that have a change.
	std::vector<Life> seen() {
		std::vector<Life> seen;
		for(Life& life : lives_) {
			if(life.to.empty()) continue;
			const auto elsewhere = life.refused;
			std::erase_if(life.refused, [&](auto& one) {
				const auto& [value, command] = one.first;
				if(allowed_.contains({&life, command, value})) return true; // it isn't the value that refuses it
				bool once = false; // whether it is let through at another value
				for(const auto& [other, by, at] : allowed_) {
					if(other != &life || by != command) continue;
					once = true;
					const auto there = elsewhere.find({at, command});
					if(there != elsewhere.end())
						for(const std::string& rule : there->second) one.second.erase(rule);
				}
				return !once || one.second.empty();
			});
			seen.push_back(life);
		}
		return seen;
	}

private:
	/// The value of a record's field. @param life Which. @param record The record. @return It; `none` for nothing.
	static std::string valueOf(const Life& life, const json& record) {
		return record.value(life.field, std::string("none"));
	}
	/// Finds the values of the records a command is given by name. @param life Which field. @param step The command.
	/// @param was The records. @param found Given each value.
	template <typename Found>
	void each(const Life& life, const Step& step, const World& was, const Found& found) const {
		for(const server::Argument& argument : program_.commands().at(step.command).arguments) {
			if(argument.type.type != data::FieldType::Reference || argument.type.to != life.model) continue;
			const auto& records = was.at(life.model);
			const auto record = records.find(step.with.value(argument.name, std::string()));
			if(record != records.end()) found(valueOf(life, record->second));
		}
	}

	const server::Program& program_;                                      ///< The program.
	std::vector<Life> lives_;                                             ///< Every enum field.
	std::set<std::tuple<const Life*, std::string, std::string>> allowed_; ///< The values commands were let through at.
};

/// A state on the way.
struct Node {
	World world;                       ///< The records.
	std::optional<std::size_t> before; ///< The state it comes from.
	Step step;                         ///< The command that led here.
	std::size_t depth = 0;             ///< How many commands from the start.
	std::size_t start = 0;             ///< Which start.
};

/// A walk under way.
class Walker {
public:
	/// Starts one. @param options What it needs.
	explicit Walker(const WalkOptions& options)
	    : options_(options), rules_(options.rules), ground_(options.program), lives_(*options.program),
	      until_(std::chrono::steady_clock::now() + std::chrono::milliseconds(options.budget.ms)) {
		found_.records = moreOfModel;
	}

	/// Goes through it. @return What it found.
	Walked go() {
		for(std::size_t i = 0; i < options_.starts.size(); ++i) begin(i);
		std::size_t at = 0;
		for(; at < nodes_.size() && !over(); ++at) {
			found_.depth = nodes_[at].depth;
			if(!expand(at)) break;
		}
		found_.whole = at == nodes_.size();
		if(found_.whole && !nodes_.empty()) found_.depth = nodes_.back().depth + 1;
		found_.states = seen_.size();
		found_.lives = lives_.seen();
		return std::move(found_);
	}

private:
	/// Whether the budget is spent. @return true if so.
	[[nodiscard]] bool over() const {
		return found_.calls >= options_.budget.calls || std::chrono::steady_clock::now() >= until_;
	}
	/// Takes a start, if its records can be stored and hold the rules. @param index Which.
	void begin(std::size_t index) {
		const auto& [given, at] = options_.starts[index];
		std::string why;
		Node node;
		node.world = worldOf(options_.program, given, at, why);
		node.start = index;
		if(!why.empty() || !seen_.insert(std::to_string(at) + keyOf(node.world, node.world)).second) return;
		ground_.at(at);
		if(!ground_.set(node.world).empty() || !unheld().empty()) return;
		++found_.starts;
		startOf_[index] = node.world;
		nodes_.push_back(std::move(node));
	}
	/// The rules the records don't hold now. @return They, and the records.
	std::vector<server::Unheld> unheld() {
		if(rules_.empty()) return {};
		try {
			return ground_.server().unheld(rules_);
		} catch(const std::exception& error) { // a rule that fails lets nothing be judged
			if(found_.unjudged.empty()) found_.unjudged = error.what();
			return {};
		}
	}
	/// Runs every command from a state. @param at The state. @return false if the budget ended it.
	bool expand(std::size_t at) {
		const std::int64_t now = options_.starts[nodes_[at].start].second;
		ground_.at(now);
		bool there = false; // whether the ground is in this state
		for(const server::Viewer& viewer : options_.viewers)
			for(const auto& [name, command] : options_.program->commands()) {
				if(!options_.program->offers(command, viewer.roles)) continue;
				for(json& with : argumentsFor(command.arguments, nodes_[at].world, now, options_.breadth)) {
					if(over()) return false;
					if(!there && !ground_.set(nodes_[at].world).empty()) return true;
					there = !takes(at, {viewer, name, std::move(with)});
				}
			}
		lives_.tried(nodes_[at].world);
		return true;
	}
	/// Runs a command, and keeps the state it leads to if it is new. @param at Where from. @param step It.
	/// @return Whether the records changed.
	bool takes(std::size_t at, Step step) {
		++found_.calls;
		const std::size_t depth = nodes_[at].depth + 1;
		const server::Answer answer = run(ground_, step, options_.seed, depth);
		if(const auto* refusal = std::get_if<server::Refusal>(&answer)) {
			if(refusal->kind == server::RefusalKind::Failed && found_.failure.empty())
				found_.failure = step.text() + ": " + ground_.failure();
			if(refusal->mustHold) lives_.refused(step, refusal->rule, nodes_[at].world);
			return false;
		}
		World world = ground_.read();
		lives_.changed(step, nodes_[at].world, world);
		if(world == nodes_[at].world) return false;
		const std::size_t start = nodes_[at].start;
		if(!seen_.insert(std::to_string(options_.starts[start].second) + keyOf(world, startOf_[start])).second)
			return true;
		Node node{std::move(world), at, std::move(step), depth, start};
		const std::vector<server::Unheld> broken = unheld();
		for(const server::Unheld& one : broken) {
			if(!rules_.contains(one.rule)) continue;
			rules_.erase(one.rule);
			found_.broken.emplace(one.rule, pathTo(node, one));
		}
		if(!broken.empty()) return true;
		if(large(node)) found_.cut = true;
		else nodes_.push_back(std::move(node));
		return true;
	}
	/// Whether a state has too many records to go on from. @param node It. @return true if so.
	[[nodiscard]] bool large(const Node& node) const {
		const World& start = startOf_.at(node.start);
		return std::ranges::any_of(node.world, [&](const auto& model) {
			return model.second.size() > start.at(model.first).size() + moreOfModel;
		});
	}
	/// The way to a state that breaks a rule. @param node The state. @param broken What it breaks. @return It.
	[[nodiscard]] Path pathTo(const Node& node, const server::Unheld& broken) const {
		Path path;
		path.rule = broken.rule;
		path.broken = broken.model + " " + broken.id;
		path.seed = options_.seed;
		path.at = options_.starts[node.start].second;
		for(const Node* on = &node; on->before; on = &nodes_[*on->before]) path.steps.push_back(on->step);
		std::ranges::reverse(path.steps);
		path.given = json::object();
		for(const auto& [model, records] : startOf_.at(node.start))
			for(auto [id, record] : records) {
				record.erase("created");
				record.erase("updated");
				path.given[model].push_back(std::move(record));
			}
		return path;
	}

	const WalkOptions& options_;                  ///< What it needs.
	std::set<std::string> rules_;                 ///< The rules nothing has broken yet.
	Ground ground_;                               ///< Where it runs.
	Lives lives_;                                 ///< The lives it sees.
	std::chrono::steady_clock::time_point until_; ///< When its time is spent.
	std::vector<Node> nodes_;                     ///< The states, in the order met.
	std::map<std::size_t, World> startOf_;        ///< The records of each start.
	std::unordered_set<std::string> seen_;        ///< The states' keys.
	Walked found_;                                ///< What it found.
};

} // namespace

std::string Step::text() const { return viewer.id + " runs " + command + " " + with.dump(); }

json Path::toJson() const {
	json all = json::array();
	for(const Step& step : steps)
		all.push_back({{"as", viewerJson(step.viewer)}, {"run", step.command}, {"with", step.with}});
	return {{"rule", rule}, {"seed", seed}, {"at", at}, {"given", given}, {"steps", all}};
}

Path Path::fromJson(const json& written) {
	Path path;
	path.rule = written.at("rule").get<std::string>();
	path.seed = written.at("seed").get<std::uint64_t>();
	path.at = written.at("at").get<std::int64_t>();
	path.given = written.at("given");
	for(const json& step : written.at("steps"))
		path.steps.push_back({viewerOf(step.at("as")), step.at("run").get<std::string>(), step.at("with")});
	if(path.steps.size() > mostSteps) throw DocumentError("a path has " + std::to_string(mostSteps) + " steps at most");
	return path;
}

Walked walk(const WalkOptions& options) { return Walker(options).go(); }

bool breaks(const std::shared_ptr<const server::Program>& program, Path& path) {
	std::string why;
	const World world = worldOf(program, path.given, path.at, why);
	if(!why.empty()) return false;
	Ground ground(program);
	ground.at(path.at);
	if(!ground.set(world).empty()) return false;
	const std::set<std::string> rules = {path.rule};
	if(!ground.server().unheld(rules).empty()) return false; // it didn't hold before
	std::size_t nth = 0;
	for(const Step& step : path.steps)
		if(std::holds_alternative<server::Refusal>(run(ground, step, path.seed, ++nth))) return false;
	const std::vector<server::Unheld> broken = ground.server().unheld(rules);
	if(broken.empty()) return false;
	path.broken = broken.front().model + " " + broken.front().id;
	return true;
}

Path shortened(const std::shared_ptr<const server::Program>& program, Path path) {
	std::vector<std::string> models;
	for(const auto& [model, records] : path.given.items()) models.push_back(model);
	bool again = true;
	while(again) { // a record may go only once those that refer to it have
		again = false;
		for(const std::string& model : models)
			for(std::size_t i = path.given.contains(model) ? path.given[model].size() : 0; i-- > 0;) {
				Path fewer = path;
				fewer.given[model].erase(i);
				if(fewer.given[model].empty()) fewer.given.erase(model);
				if(!breaks(program, fewer)) continue;
				path = std::move(fewer);
				again = true;
				if(!path.given.contains(model)) break;
			}
	}
	return path;
}

} // namespace affresco::evidence
