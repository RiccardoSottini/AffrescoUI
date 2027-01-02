/// @file
/// Spaces (spaces/Spaces.hpp): what the kitchen made for itself works, has a history that its people undo, is seen and
/// switched off by the owner, and is there again after a restart.

#include "SpacesHelpers.hpp"

#include <affresco/data/Store.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace affresco::spaces {
namespace {

/// A folder of a test's own, gone after it.
struct Folder {
	/// Makes it. @param name Its name.
	explicit Folder(const std::string& name) : path(std::filesystem::temp_directory_path() / name) {
		std::filesystem::remove_all(path);
	}
	~Folder() {
		std::error_code error;
		std::filesystem::remove_all(path, error);
	}
	Folder(const Folder&) = delete;
	Folder& operator=(const Folder&) = delete;
	Folder(Folder&&) = delete;
	Folder& operator=(Folder&&) = delete;

	std::filesystem::path path; ///< It.
};

} // namespace

TEST_CASE("spaces: the kitchen's prep list, from the app's folder") {
	Town town;
	const Viewer carlo = town.staff("carlo");
	const Viewer dora = town.staff("dora");
	std::vector<Change> told;
	std::uint64_t id = 0;
	CHECK(done(town.server().watch(
	               dora, {.verb = Verb::Watch, .name = "kitchen/toPrepare"}, "tablet",
	               [&](const Change& change) { told.push_back(change); }, id))
	          .value == json::array());
	const Result added = done(town.at.room.run(carlo, "kitchen/addPrep", {{"what", "Basil"}}, "k1"));
	CHECK(done(town.at.room.run(carlo, "kitchen/addPrep", {{"what", "Basil"}}, "k1")).again);
	REQUIRE(told.size() == 1); // another of the kitchen sees it at once
	CHECK(told[0].patch[0]["value"]["what"] == "Basil");

	// A dish runs out: tonight's command of the server's, and tomorrow's line in the kitchen's own list
	(void)done(town.at.room.run(carlo, "markSoldOut", {{"dish", "dish_carbonara"}}));
	town.server().tell("dishSoldOut", {{"dish", "Carbonara"}}, "e1"); // what delivery does with what it published
	town.work();
	const json list = done(town.at.room.read(carlo, "kitchen/toPrepare")).value;
	REQUIRE(list.size() == 2);
	CHECK(list[1]["what"] == "More Carbonara");
	(void)done(town.at.room.run(dora, "kitchen/donePrep", {{"task", list[0]["id"]}}));
	CHECK(done(town.at.room.read(carlo, "kitchen/toPrepare")).value.size() == 1);

	// Its records are its own: the server has no such model, and its journal says nothing of them
	CHECK_FALSE(town.server().program().models().contains("prep"));
	CHECK_FALSE(town.at.room.store.models().contains("prep"));
	town.server().leave("tablet");
	const std::size_t before = told.size();
	(void)done(town.at.room.run(carlo, "kitchen/addPrep", {{"what", "Flour"}}));
	CHECK(told.size() == before);
}

TEST_CASE("spaces: a run is taken back by who ran it, and a program by its people") {
	Town town;
	const Viewer carlo = town.staff("carlo");
	const Viewer dora = town.staff("dora");
	REQUIRE(done(town.change(carlo, "kitchen", 1, aList())).value["version"] == 2);
	const Result noted = done(town.at.room.run(carlo, "kitchen/note", {{"text", "Basil"}}));
	REQUIRE(noted.undo.starts_with("kitchen/"));
	CHECK(refused(town.server().undo(dora, noted.undo, "")).kind == RefusalKind::Missing);
	(void)done(town.server().undo(carlo, noted.undo, ""));
	CHECK(done(town.at.room.read(dora, "kitchen/all")).value == json::array());

	CHECK(refused(town.change(dora, "kitchen", 1, aList())).kind == RefusalKind::Behind); // somebody else changed it
	(void)done(town.at.room.run(carlo, "kitchen/note", {{"text", "Kept"}}));
	const Answer back =
	    town.spaces->ask(dora, {{"do", "restore"}, {"space", "kitchen"}, {"version", 1}}); // its people undo it
	CHECK(done(back).value["version"] == 3);
	(void)done(town.at.room.read(dora, "kitchen/toPrepare"));
	CHECK(refused(town.at.room.read(dora, "kitchen/all")).kind == RefusalKind::Missing);
	(void)done(town.spaces->ask(dora, {{"do", "restore"}, {"space", "kitchen"}, {"version", 2}}));
	CHECK(done(town.at.room.read(dora, "kitchen/all")).value.size() == 1); // no record went with the definition

	const json shown = done(town.spaces->ask(carlo, {{"do", "show"}, {"space", "kitchen"}})).value;
	REQUIRE(shown["versions"].size() == 4);
	CHECK(shown["versions"][0]["by"] == "dora");
	CHECK(shown["versions"][0]["about"] == "Version 2 again.");
	CHECK(shown["versions"][3]["by"] == "app");
	CHECK(shown["files"]["list.lisp"] == file("kitchen", aList()));
}

TEST_CASE("spaces: an agent proposes, and a person of the space decides") {
	Town town;
	const Viewer carlo = town.staff("carlo");
	const Viewer agent = town.at.handed(carlo, {{"to", "agent/assistant"}});
	REQUIRE(agent.grant != carlo.grant);
	const json proposed = done(town.change(agent, "kitchen", 1, aList())).value;
	CHECK(proposed["waiting"] == true);
	CHECK(refused(town.at.room.read(carlo, "kitchen/all")).kind == RefusalKind::Missing); // nothing has changed
	const json accept = {{"do", "accept"}, {"space", "kitchen"}, {"hash", proposed["hash"]}};
	CHECK(refused(town.spaces->ask(agent, accept)).kind == RefusalKind::Rule);
	CHECK(refused(town.spaces->ask(town.staff("ana"), accept)).kind == RefusalKind::Rule);
	CHECK(refused(town.spaces->ask(carlo, {{"do", "accept"}, {"space", "kitchen"}, {"hash", "0"}})).kind ==
	      RefusalKind::Behind);
	const json shown = done(town.spaces->ask(carlo, {{"do", "show"}, {"space", "kitchen"}})).value;
	CHECK(shown["proposed"]["hash"] == proposed["hash"]);
	CHECK(shown["proposed"]["files"]["list.lisp"] == file("kitchen", aList()));
	CHECK(done(town.spaces->ask(carlo, accept)).value["version"] == 2);
	CHECK(done(town.at.room.read(carlo, "kitchen/all")).value == json::array());
	CHECK(refused(town.spaces->ask(carlo, accept)).kind == RefusalKind::Behind); // once

	const json second = done(town.change(agent, "kitchen", 2, aList())).value;
	(void)done(town.change(carlo, "kitchen", 2, aList(R"((defjob nightly "Nothing." :every "5m" [] nil))")));
	CHECK(
	    refused(town.spaces->ask(carlo, {{"do", "accept"}, {"space", "kitchen"}, {"hash", second["hash"]}})).message ==
	    "The space has changed since that was proposed: ask for it again.");
	(void)done(town.spaces->ask(carlo, {{"do", "reject"}, {"space", "kitchen"}, {"hash", second["hash"]}}));
	CHECK_FALSE(done(town.spaces->ask(carlo, {{"do", "show"}, {"space", "kitchen"}})).value.contains("proposed"));
}

TEST_CASE("spaces: the owner sees what a space is and costs, and switches it off") {
	Town town;
	const Viewer carlo = town.staff("carlo");
	const Viewer owner = town.staff("ana");
	(void)done(town.at.room.run(carlo, "kitchen/addPrep", {{"what", "Basil"}}));
	const json all = done(town.spaces->ask(owner, {{"do", "list"}})).value;
	REQUIRE(all.size() == 1);
	CHECK(all[0]["space"] == "kitchen");
	CHECK(all[0]["people"] == "kitchen");
	CHECK(all[0]["cost"]["records"] == 1);
	CHECK(all[0]["cost"]["runs"] == 1);
	const json shown = done(town.spaces->ask(owner, {{"do", "show"}, {"space", "kitchen"}})).value;
	CHECK(shown["files"]["prep.lisp"].get<std::string>().contains("(defworker prepWhenSoldOut"));
	CHECK_FALSE(shown.dump().contains("Basil")); // what it says, never what it holds

	std::vector<Change> told;
	std::uint64_t id = 0;
	(void)done(town.server().watch(
	    carlo, {.verb = Verb::Watch, .name = "kitchen/toPrepare"}, "c",
	    [&](const Change& change) { told.push_back(change); }, id));
	CHECK(done(town.spaces->ask(owner, {{"do", "switch"}, {"space", "kitchen"}, {"on", false}})).value["on"] == false);
	REQUIRE(told.size() == 1);
	CHECK(the(told[0].ended).rule == "switch");
	CHECK(refused(town.at.room.read(carlo, "kitchen/toPrepare")).rule == "switch");
	CHECK(refused(town.at.room.run(carlo, "kitchen/addPrep", {{"what", "Salt"}})).rule == "switch");
	CHECK(refused(town.change(carlo, "kitchen", 1, aList())).rule == "switch");
	CHECK(refused(town.spaces->ask(carlo, {{"do", "restore"}, {"space", "kitchen"}, {"version", 1}})).rule == "switch");
	town.server().tell("dishSoldOut", {{"dish", "Carbonara"}}, "e1");
	CHECK_FALSE(town.spaces->turn());

	(void)done(town.spaces->ask(owner, {{"do", "switch"}, {"space", "kitchen"}, {"on", true}}));
	CHECK(done(town.at.room.read(carlo, "kitchen/toPrepare")).value.size() == 1); // as it was
}

TEST_CASE("spaces: one goes on with another program of the server, or says why it can't") {
	Town town;
	const Viewer carlo = town.staff("carlo");
	(void)done(town.change(carlo, "kitchen", 1, aList(R"lisp(
(defquery names "The dishes' names." [] (mapv :name data.menu))
(defquery busy "How much there is to cook." [] (count data.kitchenBoard))
)lisp")));
	CHECK(done(town.at.room.read(carlo, "kitchen/names")).value == json({"Tiramisu", "Carbonara"}));
	std::vector<Change> told;
	std::uint64_t id = 0;
	(void)done(town.server().watch(
	    carlo, {.verb = Verb::Watch, .name = "kitchen/names"}, "c",
	    [&](const Change& change) { told.push_back(change); }, id));
	town.at.room.give("dishes", {{"id", "dish_soup"}, {"name", "Soup"}, {"course", "starter"}, {"price", 900}});
	town.server().wrote({"dishes"});
	town.work(); // what it reads of the server is read again in the space's own time
	REQUIRE(told.size() == 1);
	CHECK_FALSE(told[0].ended);

	const std::shared_ptr<const server::Program> before = town.server().running();
	json without = before->document();
	REQUIRE(without["program"]["kitchen"]["controller.lisp"].erase("kitchenBoard") == 1);
	town.server().use(std::make_shared<const server::Program>(without, "c2"));
	REQUIRE(told.size() == 2);
	CHECK(told[1].ended);
	CHECK(refused(town.at.room.read(carlo, "kitchen/names")).kind == RefusalKind::Behind);
	REQUIRE(town.spaces->problems().size() == 1);
	CHECK(town.spaces->problems()[0].contains("data.kitchenBoard"));
	REQUIRE(done(town.change(carlo, "kitchen", 2, aList())).value["running"] == true); // its people mend it
	town.server().use(before);
	(void)done(town.spaces->ask(carlo, {{"do", "restore"}, {"space", "kitchen"}, {"version", 2}}));
	CHECK(done(town.at.room.read(carlo, "kitchen/names")).value.size() == 3);
}

TEST_CASE("spaces: what is kept is there again, and nothing but what was kept") {
	const Folder folder("affrescoui-test-spaces-kept");
	Town town([&](Options& options) {
		options.kept = folder.path;
		options.alone = {"kitchen"};
		options.limits.versions = 3;
	});
	const Viewer carlo = town.staff("carlo");
	const Viewer dora = town.staff("dora");
	(void)done(town.at.room.run(carlo, "kitchen/addPrep", {{"what", "Basil"}}));
	for(int version = 1; version <= 4; ++version)
		(void)done(town.change(carlo, "kitchen", version, aList("(def n " + std::to_string(version) + ")")));
	(void)done(town.change(dora, "my", 0,
	                       aList("(defworker hears \"Hears.\" :from dishSoldOut [e] (run note {:text (:dish e)}))")));
	town.stand();
	json shown = done(town.spaces->ask(carlo, {{"do", "show"}, {"space", "kitchen"}})).value;
	CHECK(shown["version"] == 5); // the app's folder doesn't come over what its people made of it
	CHECK(shown["versions"].size() == 3);
	CHECK(refused(town.spaces->ask(carlo, {{"do", "restore"}, {"space", "kitchen"}, {"version", 2}})).at == "version");

	town.server().tell("dishSoldOut", {{"dish", "Soup"}}, "e1"); // work of a person's own, who isn't here
	town.work();
	CHECK(done(town.at.room.read(dora, "my/all")).value.size() == 1);
	(void)done(town.spaces->ask(town.staff("ana"), {{"do", "switch"}, {"space", "my/dora"}, {"on", false}}));
	town.stand();
	CHECK(refused(town.at.room.read(dora, "my/all")).rule == "switch");

	{ // a version that somebody wrote over on the disk isn't run
		data::Store store(folder.path / "kitchen.sqlite");
		json version = store.kept("space/version/5");
		version["files"]["list.lisp"] = file("kitchen", aList("(def sly 1)"));
		store.keep("space/version/5", version);
	}
	town.stand();
	CHECK(refused(town.at.room.read(carlo, "kitchen/all")).kind == RefusalKind::Behind);
	CHECK(town.spaces->problems()[0].contains("isn't what was kept"));
}

TEST_CASE("spaces: each has a space of their own, if the server lets them") {
	Town town([](Options& options) { options.alone = {"kitchen"}; });
	const Viewer carlo = town.staff("carlo");
	const Viewer dora = town.staff("dora");
	CHECK(refused(town.change(town.at.handed(carlo, {{"to", "agent/assistant"}}), "my", 0, aList())).kind ==
	      RefusalKind::Missing); // an agent begins none
	CHECK(
	    refused(town.change(carlo, "my", 0, aList("(defroute r \"R.\" :get \"/r\" :public true :as me [] 1)"))).kind ==
	    RefusalKind::Shape);
	(void)done(town.change(carlo, "my", 0, aList()));
	(void)done(town.at.room.run(carlo, "my/note", {{"text", "Carlo's"}}));
	CHECK(refused(town.at.room.read(dora, "my/all")).kind == RefusalKind::Missing);
	CHECK(refused(town.at.room.read(dora, "my/carlo/all")).kind == RefusalKind::Missing);
	CHECK(refused(town.spaces->ask(dora, {{"do", "show"}, {"space", "my/carlo"}})).kind == RefusalKind::Missing);
	(void)done(town.change(dora, "my", 0, aList()));
	CHECK(done(town.at.room.read(dora, "my/all")).value == json::array());
	CHECK(done(town.at.room.read(carlo, "my/all")).value.size() == 1);
	CHECK(done(town.spaces->ask(town.staff("ana"), {{"do", "list"}})).value.size() == 3);
	CHECK(done(town.spaces->ask(dora, {{"do", "list"}})).value.size() == 2); // the kitchen's, and hers
}

TEST_CASE("spaces: what a space made is the whole server's once its owner proposes it") {
	Town town;
	const Viewer carlo = town.staff("carlo");
	const Viewer owner = town.staff("ana");
	const json adopt = {{"do", "adopt"}, {"space", "kitchen"}, {"area", "kitchen"}};
	CHECK(refused(town.spaces->ask(carlo, adopt)).kind == RefusalKind::Rule);
	CHECK(refused(town.spaces->ask(town.at.handed(owner, {{"to", "agent/assistant"}}), adopt)).kind ==
	      RefusalKind::Rule);
	CHECK(refused(town.spaces->ask(owner, {{"do", "adopt"}, {"space", "kitchen"}, {"area", "cellar"}})).at == "area");
	const json proposal = done(town.spaces->ask(owner, adopt)).value;
	const json& set = proposal["revision"]["set"];
	CHECK(set["/server/program/kitchen/prep.lisp/prepWhenSoldOut"].get<std::string>().contains(":as kitchen"));
	CHECK(refused(town.at.room.run(carlo, "addPrep", {{"what", "x"}})).kind == RefusalKind::Missing); // nothing changed

	json document = town.server().program().document();
	for(const auto& [place, text] : set.items()) {
		const std::string name = place.substr(place.rfind('/') + 1);
		REQUIRE(place == "/server/program/kitchen/prep.lisp/" + name);
		document["program"]["kitchen"]["prep.lisp"][name] = text;
	}
	const auto with = std::make_shared<const server::Program>(document, "c2");
	town.server().use(with);
	(void)done(town.at.room.run(carlo, "addPrep", {{"what", "Basil"}}));
	CHECK(done(town.at.room.read(carlo, "toPrepare")).value.size() == 1);
	for(const Viewer& other : {town.at.table(7)}) {
		CHECK(refused(town.at.room.read(other, "toPrepare")).kind == RefusalKind::Missing);
		CHECK(refused(town.at.room.run(other, "addPrep", {{"what", "x"}})).kind == RefusalKind::Missing);
	}
	const server::Definition* worker = with->find("defworker", "prepWhenSoldOut");
	REQUIRE(worker);
	CHECK(worker->options["as"] == "kitchen");
	CHECK(refused(town.spaces->ask(owner, adopt)).message.contains("something of this name")); // once
}

} // namespace affresco::spaces
