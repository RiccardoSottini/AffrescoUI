#pragma once

/// @file
/// Osteria with its changes: a server that runs, an owner, their partner and an assistant, each with what they sign.

#include "Changed.hpp"

#include <affresco/change/Changes.hpp>

#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::server::test {

/// The example, running, and the people who change it.
struct Asked {
	/// Starts it. @param source The server's document. @param clients Its clients.
	explicit Asked(const json& source = osteria()->document(), const json& clients = json::object())
	    : room(std::make_shared<const Program>(source)), changes(change::appOf(source, clients), host()),
	      first(changes.program()->commit()) {
		for(const auto& [who, key] : signing) REQUIRE_FALSE(changes.addKey(who, key->key()));
	}

	/// What the changes are handed. @return It.
	change::Host host() {
		change::Host made;
		made.now = [this] { return *room.clock; };
		made.records = [this] { return &room.store; };
		made.use = [this](std::shared_ptr<const Program> program) {
			if(refuses) throw std::runtime_error("no");
			room.server.use(std::move(program));
		};
		made.keep = [this](const std::string& name, const json& value) { room.store.keep(name, value); };
		made.kept = [this](const std::string& name) { return room.store.kept(name); };
		made.tell = [this](const json& notice) { told.push_back(notice); };
		return made;
	}

	/// Sends a proposal. @param viewer Who. @param why Its message. @param revision It. @return The answer.
	json propose(const Viewer& viewer, const std::string& why, const json& revision) {
		return changes.take(viewer, {{"type", "propose"}, {"id", 1}, {"message", why}, {"revision", revision}});
	}
	/// Lands a person's own change, signed over what they were shown. @param viewer Who. @param shown The review.
	/// @param revision The same revision again. @return The answer.
	json land(const Viewer& viewer, const json& shown, const json& revision) {
		json message = {{"type", "propose"}, {"id", 2}, {"message", shown["message"]}, {"revision", revision}};
		return changes.take(viewer, signedFor(viewer, shown, std::move(message)));
	}
	/// Signs a message that lands a person's own change. @param viewer Who. @param shown The review. @param message The
	/// message. @return It, signed.
	json signedFor(const Viewer& viewer, const json& shown, json message) {
		message["saw"] = change::hashOf(shown);
		message["signature"] = signing.at(viewer.id)->sign({.server = "osteria",
		                                                    .proposal = "",
		                                                    .decision = "commit",
		                                                    .saw = message["saw"],
		                                                    .words = shown["message"],
		                                                    .by = viewer.id});
		return message;
	}
	/// A decision on what was shown. @param viewer Who. @param shown The review. @param what The decision.
	/// @param words What is said with it. @return The message.
	json decision(const Viewer& viewer, const json& shown, const std::string& what, const std::string& words = "") {
		const std::string saw = change::hashOf(shown);
		const auto key = signing.find(viewer.id);
		const std::string signature = (key == signing.end() ? signing.begin() : key)
		                                  ->second->sign({.server = "osteria",
		                                                  .proposal = shown["proposal"],
		                                                  .decision = what,
		                                                  .saw = saw,
		                                                  .words = words,
		                                                  .by = viewer.id});
		return {{"type", "decide"}, {"id", 4},        {"proposal", shown["proposal"]}, {"decision", what},
		        {"saw", saw},       {"words", words}, {"signature", signature}};
	}
	/// Decides on what was shown. @param viewer Who. @param shown The review. @param what The decision.
	/// @param words What is said with it. @return The answer.
	json decide(const Viewer& viewer, const json& shown, const std::string& what, const std::string& words = "") {
		return changes.take(viewer, decision(viewer, shown, what, words));
	}

	/// The assistant proposes that dishes have allergens. @return What is shown of it.
	json allergens() {
		Edited edited;
		edited.replace("menu", "models.lisp", "dishes", ":fields {",
		               ":fields {:allergens (list :of (string :maxLength 20)) ");
		json shown = propose(
		    assistant, "Allergens on dishes",
		    {{"set", {{"/server/program/menu/models.lisp/dishes", edited.text("menu", "models.lisp", "dishes")}}}});
		REQUIRE_MESSAGE(shown["type"] == "proposed", shown.dump(1));
		return shown;
	}
	/// A small change of a query, which asks nothing of any rule. @return The revision.
	static json dearer() {
		Edited edited;
		const std::string text = edited.text("menu", "controller.lisp", "menu");
		const std::string about =
		    text.substr(text.find('"') + 1, text.find('"', text.find('"') + 1) - text.find('"') - 1);
		return {{"set",
		         {{"/server/program/menu/controller.lisp/menu",
		           edited.replace("menu", "controller.lisp", "menu", about, about + " Dearest first.")
		               .text("menu", "controller.lisp", "menu")}}}};
	}
	/// Another small change, of the server's limits. @return The revision.
	static json limit() {
		Edited edited;
		return {{"set",
		         {{"/server/program/index.server.lisp/osteria",
		           edited.replace("", "index.server.lisp", "osteria", ":watches 32", ":watches 16")
		               .text("", "index.server.lisp", "osteria")}}}};
	}

	/// Who owns the restaurant.
	Viewer owner{.id = "anna", .roles = {"owner"}, .way = "token", .agent = "", .names = json::object()};
	/// Who owns it with them.
	Viewer partner{.id = "bruno", .roles = {"owner"}, .way = "token", .agent = "", .names = json::object()};
	/// The owner's assistant.
	Viewer assistant{.id = "anna", .roles = {"owner"}, .way = "token", .agent = "assistant", .names = json::object()};
	std::map<std::string, std::shared_ptr<change::SigningKey>> signing{
	    {"anna", std::make_shared<change::SigningKey>(std::array<std::uint8_t, 32>{1})},
	    {"bruno", std::make_shared<change::SigningKey>(std::array<std::uint8_t, 32>{2})}}; ///< What each signs with.
	std::vector<json> told;  ///< What those who are connected were told.
	bool refuses = false;    ///< Whether the server refuses the next program.
	Room room;               ///< The server.
	change::Changes changes; ///< Its changes.
	std::string first;       ///< The commit it began with.
};

} // namespace affresco::server::test
