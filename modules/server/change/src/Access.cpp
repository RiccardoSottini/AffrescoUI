/// @file
/// Who can read or do more after a change than before (affresco/change/Access.hpp).

#include "affresco/change/Access.hpp"

#include "AccessLines.hpp"
#include "Compared.hpp"

#include <affresco/data/Changes.hpp>
#include <affresco/data/Model.hpp>

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace affresco::change {

namespace {

using server::Command;
using server::Condition;
using server::Program;
using server::Rule;

/// A word with its article, starting a sentence. @param role It. @return `A guest`.
std::string someone(const std::string& role) {
	std::string who = withArticle(role);
	who.front() = 'A';
	return who;
}

/// Whether a condition reads one of some fields, of whatever record. @param condition It. @param fields The names.
/// @return Whether.
bool readsOne(const Condition& condition, const std::set<std::string>& fields) {
	const auto one = [&](const server::Operand& operand) {
		return std::ranges::any_of(operand.path, [&](const std::string& name) { return fields.contains(name); });
	};
	return one(condition.left) || one(condition.right) ||
	       std::ranges::any_of(fields, [&](const std::string& name) { return condition.code.text.contains(name); }) ||
	       std::ranges::any_of(condition.parts, [&](const Condition& part) { return readsOne(part, fields); });
}

/// Compares two versions of the rules, and keeps what it finds.
class Comparing {
public:
	~Comparing() = default;
	Comparing(const Comparing&) = delete;
	Comparing& operator=(const Comparing&) = delete;
	Comparing(Comparing&&) = delete;
	Comparing& operator=(Comparing&&) = delete;
	/// Between two versions. @param versions They. @param seed Where a sample's cases come from.
	Comparing(const Versions& versions, std::uint64_t seed)
	    : versions_(versions), seed_(seed),
	      nameBefore_([this](const std::string& code) { return versions_.reachBefore.digest(code); }),
	      nameAfter_([this](const std::string& code) { return versions_.reachAfter.digest(code); }) {
		found_.seed = seed;
		const data::ModelDiff models = data::compareModels(data::parseModels(versions.before.storeModels()),
		                                                   data::parseModels(versions.after.storeModels()));
		for(const data::ModelChange& change : models.changes)
			if(change.kind != data::ChangeClass::Compatible && !change.field.empty()) rewritten_.insert(change.field);
	}

	/// Compares everything. @return What it found.
	Access all() {
		for(const auto& [role, definition] : versions_.after.roles()) {
			for(const auto& [name, model] : versions_.after.models()) reads(role, name);
			for(const auto& [name, command] : versions_.after.commands()) runs(role, name, command);
		}
		gone();
		for(const Rule& rule : versions_.before.rules())
			if(rule.says != Rule::Kind::May) holds(rule);
		for(const Rule& rule : versions_.after.rules()) {
			if(rule.says != Rule::Kind::May && !named(versions_.before, rule.name))
				less("Something must now hold that didn't have to: " + rule.about);
			if(rule.holds && !rule.holds->small() &&
			   spaceOf(versions_.before, rule.file) != spaceOf(versions_.after, rule.file))
				more("The rule " + rule.name + " may call other functions than before: " + rule.about, false);
		}
		compareDoors(
		    versions_, [this](const std::string& line, bool proven) { more(line, proven); },
		    [this](const std::string& line) { less(line); });
		return finish();
	}

private:
	/// Notes something let through. @param line It. @param proven Whether it surely is.
	void more(const std::string& line, bool proven) {
		if(!proven) unsure_ = true;
		if(std::ranges::find(found_.more, line) == found_.more.end()) found_.more.push_back(line);
	}
	/// Notes something no longer let through. @param line It.
	void less(const std::string& line) {
		if(std::ranges::find(found_.less, line) == found_.less.end()) found_.less.push_back(line);
	}

	/// A model's fields, its id first. @param program Where. @param model It. @return Their names.
	static std::vector<std::string> fieldsOf(const Program& program, const std::string& model) {
		std::vector<std::string> fields{"id"};
		const auto at = program.models().find(model);
		if(at == program.models().end()) return fields;
		for(const auto& [name, field] : at->second.fields.fields) fields.push_back(name);
		return fields;
	}
	/// The `ns` of a file, which says which functions its words are. @param program Where. @param file
	/// `menu/rules.lisp`.
	/// @return Its text, or "".
	static std::string spaceOf(const Program& program, const std::string& file) {
		std::string text;
		eachDefinition(program.document().value("program", json::object()),
		               [&](const std::string& in, const std::string& name, const std::string& written) {
			               if(in == file && name == "ns") text = written;
		               });
		return text;
	}
	/// A rule by its name. @param program Where. @param name It. @return The rule, or nullptr.
	static const Rule* named(const Program& program, const std::string& name) {
		const auto at = std::ranges::find(program.rules(), name, &Rule::name);
		return at == program.rules().end() ? nullptr : &*at;
	}
	/// The conditions of the rules that cover a field. @param rules The rules. @param field The field, "" for any.
	/// @param nameOf Whose code. @return They.
	static std::vector<Side> sides(const std::vector<const Rule*>& rules, const std::string& field,
	                               const std::function<std::string(const std::string&)>& nameOf) {
		std::vector<Side> found;
		for(const Rule* rule : rules)
			if(field.empty() || !rule->fields || rule->fields->contains(field))
				found.push_back({rule->holds ? &*rule->holds : nullptr, &nameOf});
		return found;
	}

	/// What a comparison of two sides says.
	enum class Said : std::uint8_t { Same, MayBeMore, More };
	/// Compares two sides, and counts what was looked at. @param before The old. @param after The new. @return It.
	Said compareSides(const std::vector<Side>& before, const std::vector<Side>& after) {
		const auto touched = [&](const Side& side) { return side.condition && readsOne(*side.condition, rewritten_); };
		if(!rewritten_.empty() && std::ranges::any_of(after, touched)) return Said::MayBeMore;
		const Compared compared = letsMore(before, after, seed_);
		found_.tried += compared.tried;
		if(!compared.decided) sampled_ = true;
		if(!compared.more) return Said::Same;
		const auto small = [](const Side& side) { return !side.condition || side.condition->small(); };
		const bool sure = std::ranges::all_of(before, small) && std::ranges::all_of(after, small);
		return sure ? Said::More : Said::MayBeMore;
	}

	/// Compares what a role reads of a model, field by field. @param role The role. @param name The model.
	void reads(const std::string& role, const std::string& name) {
		const std::vector<const Rule*> old = versions_.before.letting({role}, "read", name);
		const std::vector<const Rule*> now = versions_.after.letting({role}, "read", name);
		const auto was = versions_.before.models().find(name);
		std::vector<std::string> gained, wider, unsure, lost;
		const std::vector<std::string> fields = fieldsOf(versions_.after, name);
		for(const std::string& field : fields) {
			const std::vector<Side> before = sides(old, field, nameBefore_), after = sides(now, field, nameAfter_);
			if(after.empty() && !before.empty()) lost.push_back(field);
			if(after.empty()) continue;
			if(before.empty()) {
				gained.push_back(field);
				continue;
			}
			const Said said = compareSides(before, after);
			if(said == Said::More) wider.push_back(field);
			if(said == Said::MayBeMore) unsure.push_back(field);
		}
		const std::string who = someone(role);
		const auto of = [&](const std::vector<std::string>& some) {
			return some.size() == fields.size() ? name : name + ": " + listed(some);
		};
		if(!gained.empty()) more(who + " may now read " + of(gained) + ".", true);
		if(!wider.empty()) more(who + " may now read records they couldn't of " + of(wider) + ".", true);
		if(!unsure.empty()) more(who + " may be able to read records they couldn't of " + of(unsure) + ".", false);
		if(!lost.empty() && was != versions_.before.models().end()) less(who + " may no longer read " + of(lost) + ".");
	}

	/// Compares what a role may do with a command. @param role The role. @param name The command. @param command It,
	/// after the change.
	void runs(const std::string& role, const std::string& name, const Command& command) {
		if(!versions_.after.offers(command, {role})) return;
		const auto was = versions_.before.commands().find(name);
		const std::string who = someone(role);
		if(was == versions_.before.commands().end() || !versions_.before.offers(was->second, {role}))
			return more(who + " may now run " + name + ": " + command.about, true);
		const std::set<std::string> wrote = versions_.before.effects(was->second).writes;
		for(const std::string& model : versions_.after.effects(command).writes) {
			const std::vector<const Rule*> now = versions_.after.letting({role}, name, model);
			if(now.empty()) continue;
			if(!wrote.contains(model)) {
				more(std::string(who).append(" may now change ").append(model).append(" by running ").append(name) +
				         ".",
				     true);
				continue;
			}
			writes(who, name, model, versions_.before.letting({role}, name, model), now);
		}
	}
	/// Compares what a role's command may write of a model, field by field. @param who The role, as a sentence starts.
	/// @param name The command. @param model The model. @param old The rules before. @param now The rules after.
	void writes(const std::string& who, const std::string& name, const std::string& model,
	            const std::vector<const Rule*>& old, const std::vector<const Rule*>& now) {
		std::vector<std::string> gained;
		Said worst = Said::Same;
		for(const std::string& field : fieldsOf(versions_.after, model)) {
			const std::vector<Side> before = sides(old, field, nameBefore_), after = sides(now, field, nameAfter_);
			if(after.empty()) continue;
			if(before.empty()) gained.push_back(field);
			else worst = std::max(worst, compareSides(before, after));
		}
		if(!gained.empty())
			more(who + " may now change " + model + ": " + listed(gained) + " by running " + name + ".", true);
		if(worst == Said::More) more(who + " may now run " + name + " on " + model + " they couldn't.", true);
		if(worst == Said::MayBeMore)
			more(who + " may be able to run " + name + " on " + model + " they couldn't.", false);
	}
	/// Notes the commands and models that roles no longer have.
	void gone() {
		for(const auto& [role, definition] : versions_.after.roles())
			for(const auto& [name, command] : versions_.before.commands()) {
				if(!versions_.before.offers(command, {role})) continue;
				const auto is = versions_.after.commands().find(name);
				if(is == versions_.after.commands().end() || !versions_.after.offers(is->second, {role}))
					less(someone(role) + " may no longer run " + name + ".");
			}
	}

	/// Compares a rule that must hold, or must not, with what is left of it. @param rule It, before the change.
	void holds(const Rule& rule) {
		const Rule* is = named(versions_.after, rule.name);
		if(!is || is->says != rule.says) return more("This no longer has to hold: " + rule.about, true);
		const auto covers = [&](const std::string& model) {
			return is->models.empty() || std::ranges::find(is->models, model) != is->models.end();
		};
		if(!is->models.empty() && (rule.models.empty() || !std::ranges::all_of(rule.models, covers)))
			more("This has to hold of less than it did: " + rule.about, true);
		if(!rule.holds || !is->holds) return;
		const auto broken = [&](const Condition& condition) {
			Condition passes = condition;
			if(rule.says != Rule::Kind::Never) return passes;
			Condition denied;
			denied.op = Condition::Op::Not;
			denied.parts.push_back(std::move(passes));
			return denied;
		};
		const Condition before = broken(*rule.holds), after = broken(*is->holds);
		const Said said = compareSides({{&before, &nameBefore_}}, {{&after, &nameAfter_}});
		if(said == Said::More) more("Less is refused by the rule " + rule.name + ": " + is->about, true);
		if(said == Said::MayBeMore) more("Less may be refused by the rule " + rule.name + ": " + is->about, false);
	}

	/// Says how strong it all is. @return What was found.
	Access finish() {
		found_.widened = !found_.more.empty();
		if(unsure_) {
			found_.verdict = "unknown";
			found_.says =
			    "it depends on code or on records that the change rewrites, so it counts as letting more through";
		} else if(sampled_) {
			found_.verdict = "sampled";
			found_.says = std::to_string(found_.tried) + " cases of a record and a viewer, made from the seed " +
			              std::to_string(seed_) + (found_.widened ? "" : ": none is let through that wasn't");
		} else
			found_.says = found_.widened ? "nothing else is widened, for any viewer and any record"
			                             : "nothing is widened, for any viewer and any record";
		return std::move(found_);
	}

	const Versions& versions_;                                  ///< What is compared.
	std::uint64_t seed_;                                        ///< See Access::seed.
	std::function<std::string(const std::string&)> nameBefore_; ///< Names the old program's code.
	std::function<std::string(const std::string&)> nameAfter_;  ///< Names the new program's.
	std::set<std::string> rewritten_;                           ///< Fields whose stored values the change rewrites.
	Access found_;                                              ///< What is found.
	bool unsure_ = false;                                       ///< Something may be let through.
	bool sampled_ = false;                                      ///< Not every case was looked at.
};

} // namespace

json Access::toJson() const {
	return {{"widened", widened}, {"more", more},   {"less", less}, {"verdict", verdict},
	        {"says", says},       {"tried", tried}, {"seed", seed}};
}

Access compareAccess(const Program& before, const Program& after, std::uint64_t seed) {
	const Reach reachBefore(before.document().value("program", json::object()), before);
	const Reach reachAfter(after.document().value("program", json::object()), after);
	const Versions versions{before, after, reachBefore, reachAfter};
	return Comparing(versions, seed).all();
}

} // namespace affresco::change
