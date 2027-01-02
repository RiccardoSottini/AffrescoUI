/// @file
/// What the records decide about who may do what, and what a change writes in them (AccessLines.hpp).

#include "AccessLines.hpp"

#include <affresco/data/Changes.hpp>
#include <affresco/data/Migration.hpp>
#include <affresco/data/Model.hpp>

#include <algorithm>

namespace affresco::change {

namespace {

using data::MigrationStep;
using server::Role;

/// The migrations a store would follow between two versions of a model: forwards, or taken back. @param was The old.
/// @param is The new. @return They.
std::vector<data::Migration> between(const data::Model& was, const data::Model& is) {
	if(is.version >= was.version) return data::migrationsFrom(is, was.version, is.name);
	return data::migrationsFrom(was, is.version, was.name);
}

/// The fields of a role's model that say who has the role. @param where The role's `:where`, or a part of it.
/// @param names Gets them.
void decidingFields(const json& where, std::set<std::string>& names) {
	if(where.is_array())
		for(const json& part : where) decidingFields(part, names);
	if(!where.is_object()) return;
	for(const auto& [name, value] : where.items()) {
		std::size_t from = 0;
		for(std::size_t dot = name.find('.'); dot != std::string::npos; dot = name.find('.', from)) {
			names.insert(name.substr(from, dot - from));
			from = dot + 1;
		}
		names.insert(name.substr(from));
		decidingFields(value, names);
	}
}

/// Says whose role a change may decide, by writing the records that say who has it. @param versions The two.
/// @param written See writtenBy(). @param more See compareDoors().
void compareWhoIs(const Versions& versions, const Written& written, const More& more) {
	const std::vector<std::string> changed = newCode(versions);
	for(const auto& [name, role] : versions.after.roles()) {
		if(!versions.after.models().contains(role.from)) continue;
		if(const auto fields = written.find(role.from); fields != written.end()) {
			std::set<std::string> deciding;
			decidingFields(role.where, deciding);
			if(std::ranges::any_of(deciding, [&](const auto& field) { return fields->second.contains(field); }))
				more("Who is " + withArticle(name) + " is read from " + role.from + ", which the change writes.",
				     false);
		}
		for(const std::string& command : changed)
			if(versions.after.effects(versions.after.commands().at(command)).writes.contains(role.from))
				more("Who is " + withArticle(name) + " is read from " + role.from + ", which the new code of " +
				         command + " writes.",
				     false);
	}
}

/// Says which fields agents may now read, and which no more. @param versions The two. @param more See compareDoors().
/// @param less See there.
void comparePrivate(const Versions& versions, const More& more, const Less& less) {
	for(const auto& [name, model] : versions.after.models()) {
		const auto was = versions.before.models().find(name);
		if(was == versions.before.models().end()) continue;
		const auto without = [&](const server::Model& one, const server::Model& other) {
			std::vector<std::string> fields;
			for(const std::string& field : one.privateFields)
				if(!other.privateFields.contains(field) && other.fields.fields.contains(field)) fields.push_back(field);
			return fields;
		};
		if(const auto fields = without(was->second, model); !fields.empty())
			more("Agents, logs and recordings may now hold what was private in " + name + ": " + listed(fields) + ".",
			     true);
		if(const auto fields = without(model, was->second); !fields.empty())
			less("Agents may no longer read " + name + ": " + listed(fields) + ".");
	}
}

} // namespace

Written writtenBy(const Versions& versions) {
	Written written;
	const data::Models before = data::parseModels(versions.before.storeModels());
	const data::Models after = data::parseModels(versions.after.storeModels());
	for(const data::ModelChange& change : data::compareModels(before, after).changes)
		if(change.kind != data::ChangeClass::Compatible && !change.field.empty())
			written[change.collection].insert(change.field);
	for(const auto& [name, model] : after) {
		const auto was = before.find(name);
		if(was == before.end()) continue;
		for(const data::Migration& migration : between(was->second, model))
			for(const MigrationStep& step : migration.steps) {
				written[name].insert(step.fields.begin(), step.fields.end());
				written[name].insert(step.into.begin(), step.into.end());
			}
	}
	return written;
}

void compareRecords(const Versions& versions, const Written& written, const More& more, const Less& less) {
	const data::Models before = data::parseModels(versions.before.storeModels());
	for(const auto& [name, model] : data::parseModels(versions.after.storeModels())) {
		const auto was = before.find(name);
		if(was == before.end()) continue;
		std::set<std::string> fields; // those a step works out: what is only taken away tells nobody more
		for(const data::Migration& migration : between(was->second, model))
			for(const MigrationStep& step : migration.steps) {
				if(step.kind == MigrationStep::Kind::Drop && model.version >= was->second.version) continue;
				fields.insert(step.fields.begin(), step.fields.end());
				fields.insert(step.into.begin(), step.into.end());
			}
		std::erase_if(fields, [&](const std::string& field) { return !model.fields.contains(field); });
		if(!fields.empty())
			more("The change writes every record of " + name + ": " + listed({fields.begin(), fields.end()}) +
			         ". Whoever reads them reads what it writes there, which isn't judged.",
			     false);
	}
	compareWhoIs(versions, written, more);
	comparePrivate(versions, more, less);
}

std::vector<std::string> newCode(const Versions& versions) {
	std::vector<std::string> names;
	for(const auto& [name, command] : versions.after.commands()) {
		const auto was = versions.before.commands().find(name);
		if(was == versions.before.commands().end() || doneBy(versions.before, versions.reachBefore, was->second) !=
		                                                  doneBy(versions.after, versions.reachAfter, command))
			names.push_back(name);
	}
	return names;
}

} // namespace affresco::change
