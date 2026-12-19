/// @file
/// Unit tests for forms under permissions (VERSION_CONTROL.md, "Permissions" and "Budgets"): a form's tree is checked
/// like root, so a rule on "#id" covers each form's copy of the node, a node locked in a form stays locked, and a
/// form's nodes count against a budget.

#include "Helpers.hpp"

#include <affresco/Screen.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <optional>
#include <string>

using affresco::json;
using affresco::test::permissionsScreen;

namespace {

/// Finds the node with an id in a tree, depth first.
/// @param node The tree.
/// @param id The id.
/// @param at The tree's JSON Pointer.
/// @return The node's JSON Pointer, or std::nullopt if there is none.
std::optional<std::string> pointerOf(const json& node, const std::string& id, const std::string& at) {
	if(!node.is_object()) return std::nullopt;
	if(node.value("id", "") == id) return at;
	if(node.contains("children") && node["children"].is_array())
		for(std::size_t i = 0; i < node["children"].size(); ++i)
			if(auto found = pointerOf(node["children"][i], id, at + "/children/" + std::to_string(i))) return found;
	return std::nullopt;
}

/// A revision with one operation.
/// @param author Its author.
/// @param operation The operation.
/// @return The revision.
json single(const std::string& author, const json& operation) {
	return {{"author", author}, {"patch", json::array({operation})}};
}

/// The permissions screen (studio allowed, "*(#statusBar)" denied) with a compact form that has its own copy of the
/// status bar and a note locked in the form only.
/// @return The screen.
json formedPermissions() {
	json screen = permissionsScreen();
	screen["forms"]["compact"] = {{"when", "{{window.width <= 400}}"},
	                              {"node",
	                               {{"type", "panel"},
	                                {"id", "main"},
	                                {"children",
	                                 {{{"type", "label"}, {"id", "title"}, {"text", "Tasks"}},
	                                  {{"type", "label"}, {"id", "note"}, {"text", "Compact"}, {"locked", true}},
	                                  {{"type", "panel"}, {"id", "statusBar"}, {"color", "#202020"}}}}}}};
	return screen;
}

/// A form whose tree is a column of panels.
/// @param count How many panels.
/// @return The form, chosen at every width.
json formOfPanels(int count) {
	json children = json::array();
	for(int i = 0; i < count; ++i) children.push_back({{"type", "panel"}, {"id", "p" + std::to_string(i)}});
	return {{"when", "{{true}}"}, {"node", {{"type", "column"}, {"id", "main"}, {"children", children}}}};
}

} // namespace

TEST_CASE("forms permissions: Tempo's deny rule on #statusBar covers its forms' status bars") {
	const affresco::Screen tempo = affresco::Screen::fromFile(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) /
	                                                          "tempo/json/index.screen.json");
	const json document = json::parse(tempo.documentJson());
	REQUIRE(document.contains("forms"));
	const affresco::format::Rules rules;
	const affresco::vcs::Repository repository(rules, document);

	// Root's own status bar, as Tempo's policy cases have it
	CHECK(repository.judge(single("studio", {{"op", "remove"}, {"path", "#statusBar"}})).decision == "deny");
	int copies = 0;
	for(const auto& [name, form] : document["forms"].items()) {
		const std::string tree = "/forms/" + name + "/node";
		const std::optional<std::string> statusBar = pointerOf(form["node"], "statusBar", tree);
		if(!statusBar) continue;
		++copies;
		CAPTURE(*statusBar);
		const affresco::vcs::Repository::Judgement removed =
		    repository.judge(single("studio", {{"op", "remove"}, {"path", *statusBar}}));
		CHECK(removed.decision == "deny");
		CHECK(removed.reason.find("#statusBar") != std::string::npos);
		CHECK(repository
		          .judge(single("studio", {{"op", "replace"}, {"path", *statusBar + "/when"}, {"value", "{{true}}"}}))
		          .decision == "deny");
		// The rest of the form stays the studio's
		CHECK(repository.judge(single("studio", {{"op", "add"}, {"path", "/forms/" + name + "/note"}, {"value", "x"}}))
		          .decision == "allow");
	}
	CHECK(copies >= 1); // the compact form has its own status bar
}

TEST_CASE("forms permissions: a rule on #id covers root's node and each form's copy; a lock holds in a form") {
	const affresco::format::Rules rules;
	const affresco::vcs::Repository repository(rules, formedPermissions());
	const auto decision = [&](const json& operation) { return repository.judge(single("studio", operation)).decision; };

	CHECK(decision({{"op", "replace"}, {"path", "/root/children/2/color"}, {"value", "#000000"}}) == "deny");
	CHECK(decision({{"op", "replace"}, {"path", "/forms/compact/node/children/2/color"}, {"value", "#000000"}}) ==
	      "deny");
	CHECK(decision({{"op", "remove"}, {"path", "/forms/compact/node/children/2"}}) == "deny");
	CHECK(decision({{"op", "remove"}, {"path", "/forms/compact"}}) == "deny"); // the copy goes with its form
	// Locked in the form: denied to everyone, the studio included
	CHECK(decision({{"op", "replace"}, {"path", "/forms/compact/node/children/1/text"}, {"value", "x"}}) == "deny");
	// What no rule covers stays the studio's
	CHECK(decision({{"op", "replace"}, {"path", "/forms/compact/node/children/0/text"}, {"value", "x"}}) == "allow");
	CHECK(decision({{"op", "replace"}, {"path", "/root/children/1/text"}, {"value", "x"}}) == "allow");
}

TEST_CASE("forms permissions: a form's nodes count against a budget") {
	json screen = permissionsScreen();
	screen["permissions"]["allow"] = {"studio", "agent(/forms)"};
	screen["permissions"]["budgets"] = {{{"author", "agent"}, {"added", 20}}};
	const affresco::format::Rules rules;
	const affresco::vcs::Repository repository(rules, screen);

	// The screen has no forms yet: each revision adds the section with one form
	const auto addForm = [&](const char* name, int panels) {
		return repository.judge(
		    single("agent", {{"op", "add"}, {"path", "/forms"}, {"value", {{name, formOfPanels(panels)}}}}));
	};
	const affresco::vcs::Repository::Judgement small = addForm("small", 10);
	CAPTURE(small.reason);
	CHECK(small.decision == "allow");
	const affresco::vcs::Repository::Judgement large = addForm("large", 500);
	CAPTURE(large.reason);
	CHECK(large.decision == "deny");
	CHECK(large.reason.find("over the budget") != std::string::npos);
}
