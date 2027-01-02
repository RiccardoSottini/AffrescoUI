/// @file
/// A space's program as a change of the shared server's (Text.hpp).

#include "Text.hpp"

#include <affresco/server/Forms.hpp>
#include <affresco/server/Reading.hpp>

#include <algorithm>
#include <utility>

namespace affresco::spaces {

using server::Finding;
using server::ProgramError;

namespace {

/// Puts one text in place of another, everywhere. @param text Where. @param from It. @param to The other.
void replaceAll(std::string& text, const std::string& from, const std::string& to) {
	for(std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
		text.replace(at, from.size(), to);
}

/// The namespace of a program's entry file, without its last name. @param program A document's `program`.
/// @return `osteria.server`, or "".
std::string rootOf(const json& program) {
	for(const auto& [file, definitions] : program.items()) {
		if(!file.ends_with(".lisp") || !definitions.is_object() || definitions.empty()) continue;
		const auto forms = server::formsOfFile(definitions.begin().value().get<std::string>(), file);
		if(forms.empty() || !forms.front().text.starts_with("(ns ")) continue;
		const std::string name = server::namespaceParts(forms.front()).name;
		return name.substr(0, std::min(name.rfind('.'), name.size()));
	}
	return "";
}

/// A list of names as Lisp writes it. @param names They. @return `[kitchen owner]`.
std::string listed(const std::vector<std::string>& names) {
	std::string text = "[";
	for(const std::string& name : names) text += (text.size() > 1 ? " " : "") + name;
	return text + "]";
}

/// Says whom a piece of work runs as, which a space doesn't. @param text Its definition. @param file Its file.
/// @param role The role. @return It with `:as`.
std::string runningAs(std::string text, const std::string& file, const std::string& role) {
	const auto items = server::inside(server::formsOfFile(text, file).front());
	const std::size_t name = text.find(items.at(1).text, text.find(items.at(0).text));
	const std::size_t about = text.find(items.at(2).text, name);
	return text.insert(about + items.at(2).text.size(), "\n  :as " + role);
}

/// Whether the shared server has something of a name already. @param shared It. @param own The space's program.
/// @param name The name, as the space defined it. @return true if so.
bool isThere(const server::Program& shared, const server::Program& own, const std::string& name) {
	return shared.queries().contains(name) || shared.commands().contains(name) || shared.roles().contains(name) ||
	       (own.models().contains(name) && shared.models().contains(name));
}

/// The rule that lets a space's people go on with what was theirs. @param name Its name. @param own The space's
/// program. @param who The roles. @return Its definition.
std::string ruleOf(const std::string& name, const server::Program& own, const std::vector<std::string>& who) {
	std::vector<std::string> models;
	for(const auto& [model, about] : own.models()) models.push_back(model);
	std::vector<std::string> may = {"read"};
	for(const auto& [command, about] : own.commands()) may.push_back(command);
	std::string text = "(defrule " + name;
	text += " \"Who made this for themselves reads and does all of it.\"\n  :who ";
	text += listed(who);
	text += " :may ";
	text += listed(may);
	text += " :on ";
	text += listed(models);
	return text + ")";
}

} // namespace

json adopted(const Files& files, const std::string& area, const Making& making, const server::Program& own) {
	const json& there = making.with->document().at("program");
	const auto place = there.find(area);
	std::vector<Finding> wrong;
	const auto say = [&](const std::string& why, const std::string& file, const std::string& name) {
		wrong.push_back({true, why, file, 0, 0, name});
	};
	if(place == there.end() || area.ends_with(".lisp"))
		throw ProgramError({{true, "the server has no area \"" + area + "\" to put it in", "", 0, 0, ""}});

	const std::string root = rootOf(there) + "." + area;
	const json program = server::readTexts(files);
	const std::string rule = making.name + "MadeThis";
	json set = json::object();
	for(const auto& [file, definitions] : program.items()) {
		if(place->contains(file)) say("the area has a file of this name", file, "");
		const auto head = definitions.begin().value().get<std::string>();
		const std::string mine = server::namespaceParts(server::formsOfFile(head, file).front()).name;
		const std::string from = mine.substr(0, mine.rfind('.'));
		std::string at = "/server/program/";
		at.append(area).append("/").append(file).append("/");
		for(const auto& [name, source] : definitions.items()) {
			auto text = source.get<std::string>();
			if(definitions.begin().key() == name) replaceAll(text, from + ".", root + ".");
			if(own.find("defworker", name) || own.find("defjob", name))
				text = runningAs(std::move(text), file, making.as.front());
			if(isThere(*making.with, own, name)) say("the server has something of this name", file, name);
			set[at + name] = std::move(text);
		}
		if(set.contains(at + rule)) say("this name is taken", file, rule);
		if(!own.models().empty() && file == program.begin().key()) set[at + rule] = ruleOf(rule, own, making.as);
	}
	if(!wrong.empty()) throw ProgramError(std::move(wrong));
	return {
	    {"message", "What the space " + making.name + " made for itself, for everyone of " + listed(making.as) + "."},
	    {"revision", {{"set", std::move(set)}}}};
}

} // namespace affresco::spaces
