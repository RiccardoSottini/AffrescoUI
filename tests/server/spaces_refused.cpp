/// @file
/// Spaces (spaces/Spaces.hpp): what one may not say, do, read or take. Everything here is refused.

#include "SpacesHelpers.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace affresco::spaces {

TEST_CASE("spaces: what a space may not say is refused where it stands, and what ran still does") {
	Town town;
	const Viewer cook = town.staff("carlo");
	const std::vector<std::pair<std::string, std::string>> wrong = {
	    // over what everyone shares
	    {"(defrule everyone \"All.\" :who kitchen :may [read run] :on orders)", "no model"},
	    {"(defrule everyone \"All.\" :who kitchen :may [read run] :on all)", "no :may rule"},
	    {"(defrule everyone \"All.\" :who owner :may [note] :on notes)", "no defrole"},
	    {"(defrule free \"No.\" :on dishes :always (= it.price 0))", "no model"},
	    {"(defquery bills \"All bills.\" :from orders)", "orders"},
	    {R"((defquery bills "A bill." [] (record "orders" "o1")))", "no such model"},
	    {R"((defcommand pay "Pays." [] (update-record "orders" :id "o1" :fields {:state "paid"})))", "no such model"},
	    {R"((defcommand cheap "Cheaper." [] (insert "dishes" :fields {:name "x" :price 0})))", "no such model"},
	    {R"((defcommand gone "Deletes." [] (delete "staff" :id "s1")))", "no such model"},
	    {"(defmodel links \"Links.\" :one link :fields {:order (reference :to orders)})", "order"},
	    {"(defmodel bills \"Bills.\" :one bill :store other :fields {:n (integer)})", "no store"},
	    {"(defmodel photos \"Photos.\" :one photo :fields {:picture (file :in photos)})", "photo"},
	    // reaching others, or outside
	    {R"((defroute page "A page." :get "/x" :public true :as kitchen [] {:status 200}))", "no route"},
	    {R"((defroute menuPage "The menu." :get "/menu.json" :public true :as owner [] {:status 200}))", "no defrole"},
	    {"(deftopic noted \"Noted.\" :fields {:text (string)} :who [kitchen])", "no topic"},
	    {R"((defconnection out "Out." :url "https://example.com"))", "no other system"},
	    {R"((defworker w "Calls." :from dishSoldOut [e] (request "printer.print" :with {})))", "no connection"},
	    {"(defresource more \"More.\" :is queue)", "no other resource"},
	    {"(defsecret key \"A key.\")", "no secret"},
	    {"(defmiddleware first \"First.\" [call] call)", "no middleware"},
	    {"(defworkflow long \"Long.\" :as kitchen [] nil)", "no workflow"},
	    // running as somebody else
	    {"(defworker w \"Works.\" :from dishSoldOut :as owner [e] nil)", "its people"},
	    {R"((defjob j "Nightly." :every "5m" :as owner [] nil))", "its people"},
	    {"(defrole owner \"Me too.\" :from code)", "who is who"},
	    {"(defserver other \"Mine.\" :signIn {:code {:gives kitchen}})", "one defserver"},
	    {"(defworker w \"Takes tickets.\" :from tickets [t] nil)", "queue"},
	    {"(defquery bad \"Bad.\" [] data.nothing)", "no query"},
	    {"(defquery step \"Counted.\" [] 1)", "a word of the server's own"},
	    {"(defcommand propose \"Proposes.\" [] nil)", "a word of the server's own"},
	    // what the server has, and doesn't offer the kitchen: as if it weren't there
	    {"(defquery bad \"Bad.\" [] data.tableOrder)", "no query"},
	    {R"((defjob j "Nightly." :every "5m" [] (run setPrice {:dish "d" :price 1})))", "nothing is called"},
	    {"(defworker w \"Hears.\" :from billPaid [e] nil)", "a topic"},
	};
	for(const auto& [text, why] : wrong) {
		INFO(text);
		const Refusal refusal = refused(town.change(cook, "kitchen", 1, aList(text)));
		CHECK(refusal.kind == RefusalKind::Shape);
		CHECK_MESSAGE(refusal.message.find(why) != std::string::npos, refusal.message);
	}
	CHECK(done(town.at.room.read(cook, "kitchen/toPrepare")).value.is_array());

	// A name worked out as it runs reaches no further than one that is written
	CHECK(done(town.change(cook, "kitchen", 1, aList(R"lisp(
(defquery sly "Anything." :arguments {:model {:type (string :maxLength 20) :description "Which."}
                                      :id {:type (string :maxLength 40) :description "Which."}}
  [model id] (record (str model) id))
(defcommand write "Anything." :arguments {:model {:type (string :maxLength 20) :description "Which."}}
  [model] (insert (str model) :fields {:name "x"}))
(defcommand say "Says." [] (publish (str "dish" "SoldOut") {:dish "x"}))
(defcommand hold "Queues." [] (enqueue (str "tick" "ets") {:order "x"}))
(defcommand order "Orders, in a command." [] (run (str "mark" "SoldOut") {:dish "dish_carbonara"}))
)lisp")))
	          .value["version"] == 2);
	for(const char* model : {"orders", "dishes", "staff", "nothing"}) {
		CHECK(
		    refused(town.server().call(cook, {.name = "kitchen/sly", .with = {{"model", model}, {"id", "s1"}}})).kind ==
		    RefusalKind::Failed);
		CHECK(refused(town.server().call(
		                  cook, {.verb = Verb::Run, .name = "kitchen/write", .node = {}, .with = {{"model", model}}}))
		          .kind == RefusalKind::Failed);
	}
	for(const char* command : {"kitchen/say", "kitchen/hold", "kitchen/order"})
		CHECK(refused(town.server().call(cook, {.verb = Verb::Run, .name = command})).kind == RefusalKind::Failed);
	CHECK(town.at.room.store.size("dishes") == 3);
}

TEST_CASE("spaces: files that aren't a space's are refused before they are read") {
	Town town;
	const Viewer cook = town.staff("carlo");
	const auto sent = [&](const json& files) {
		return refused(
		           town.spaces->ask(
		               cook, {{"do", "change"}, {"space", "kitchen"}, {"base", 1}, {"about", "x"}, {"files", files}}))
		    .kind;
	};
	const std::string text = file("kitchen", aList());
	for(const char* name :
	    {"space.lisp", "../list.lisp", "a/list.lisp", "list.txt", ".lisp", "", "list.lisp\n", "C:list.lisp"})
		CHECK_MESSAGE(sent({{name, text}}) == RefusalKind::Shape, name);
	for(const json& files : {json(), json::object(), json::array({1}), json{{"list.lisp", 1}}, json{{"list.lisp", ""}},
	                         json{{"list.lisp", "(defquery x)"}}, json{{"list.lisp", "(ns x"}},
	                         json{{"list.lisp", text + std::string(70000, ' ')}}})
		CHECK_MESSAGE(sent(files) == RefusalKind::Shape, files.dump().substr(0, 100));
	// It can't pass for a file of the server's
	CHECK(sent({{"list.lisp", "(ns osteria.server.menu.rules)\n(defquery a \"A.\" [] 1)"},
	            {"more.lisp", "(ns osteria.spaces.kitchen.more)\n(defquery b \"B.\" [] 1)"}}) == RefusalKind::Shape);
	CHECK(sent({{"list.lisp", "(ns osteria.spaces.kitchen.list (:require [osteria.server.orders.service :as o]))\n"
	                          "(defcommand x \"X.\" [] (o/cancel-line \"l1\"))"}}) == RefusalKind::Shape);
	json many = json::object();
	for(int i = 0; i < 40; ++i) many["f" + std::to_string(i) + ".lisp"] = text;
	CHECK(sent(many) == RefusalKind::Shape);
}

TEST_CASE("spaces: nobody else gets in, and nobody is told that there is something") {
	Town town;
	const Viewer cook = town.staff("carlo");
	const Viewer owner = town.staff("ana");
	const Viewer guest = town.at.table(7);
	const Refusal nothing = refused(town.at.room.read(cook, "nowhere/toPrepare"));
	for(const Viewer& who : {guest, owner})
		for(const char* name :
		    {"kitchen/toPrepare", "kitchen/nothing", "kitchen/", "kitchen/a/b", "/toPrepare", "my/x"}) {
			CHECK(refused(town.at.room.read(who, name)).toJson() == nothing.toJson());
			CHECK(refused(town.at.room.run(who, name)).toJson() == nothing.toJson());
			std::uint64_t id = 0;
			CHECK(refused(town.server().watch(
			                  who, {.verb = Verb::Watch, .name = name}, "c", [](const Change&) {}, id))
			          .toJson() == nothing.toJson());
			CHECK(refused(town.server().undo(who, name, "")).toJson() == nothing.toJson());
			CHECK_FALSE(town.server().offers(who, name));
		}
	CHECK(refused(town.at.room.read({}, "kitchen/toPrepare")).kind == RefusalKind::SignIn);
	Viewer liar = guest; // a role that a viewer says they have is looked at again on every call
	liar.roles = {"kitchen"};
	CHECK(refused(town.at.room.read(liar, "kitchen/toPrepare")).kind == RefusalKind::SignIn);

	// Nor is a space of more than its people
	for(const char* verb : {"show", "change", "restore", "accept", "switch"})
		CHECK(refused(town.spaces->ask(guest, {{"do", verb}, {"space", "kitchen"}, {"about", "x"}, {"on", false}}))
		          .kind == RefusalKind::Missing);
	CHECK(done(town.spaces->ask(guest, {{"do", "list"}})).value == json::array());
	CHECK(refused(town.change(guest, "guest", 0, aList())).kind == RefusalKind::Missing); // the app gives none
	CHECK(refused(town.change(guest, "my", 0, aList())).kind == RefusalKind::Missing);
	CHECK(refused(town.change(owner, "kitchen", 1, aList())).kind == RefusalKind::Missing); // it is theirs to change
	CHECK(refused(town.spaces->ask(cook, {{"do", "switch"}, {"space", "kitchen"}, {"on", false}})).kind ==
	      RefusalKind::Rule);
}

TEST_CASE("spaces: one reads through its people's rules, each of them their own") {
	Town town([](Options& options) { options.teams = {"guest"}; });
	const Viewer first = town.at.table(7);
	const Viewer second = town.at.table(8);
	(void)done(town.at.room.run(first, "placeOrder", server::test::carbonara()));
	REQUIRE(done(town.change(first, "guest", 0, aList(R"lisp(
(defquery ours "Our order, doubled." [] {:total (* 2 (or data.tableOrder.total 0))})
)lisp")))
	            .value["version"] == 1);
	CHECK(done(town.at.room.read(first, "guest/ours")).value == json{{"total", 5600}});
	CHECK(done(town.at.room.read(second, "guest/ours")).value == json{{"total", 0}});

	// Two who watch the same of it are each told their own
	json told = json::object();
	std::array<std::uint64_t, 2> ids{};
	const auto watch = [&](const Viewer& who, std::uint64_t& id) {
		return done(town.server().watch(
		                who, {.verb = Verb::Watch, .name = "guest/ours"}, who.id,
		                [&told, name = who.id](const Change& change) { told[name].push_back(change.patch); }, id))
		    .value;
	};
	CHECK(watch(first, ids[0]) == json{{"total", 5600}});
	CHECK(watch(second, ids[1]) == json{{"total", 0}});
	CHECK(ids[0] != ids[1]);
	(void)done(town.at.room.run(second, "placeOrder", server::test::carbonara(1)));
	town.work();
	CHECK_FALSE(told.contains("table-7"));
	CHECK(told["table-8"].size() == 1);
}

TEST_CASE("spaces: its work does what its people may, and no more") {
	Town town;
	const Viewer cook = town.staff("carlo");
	(void)done(town.change(cook, "kitchen", 1, aList(R"lisp(
(defworker itsOwn "Notes it." :from dishSoldOut [event] (run note {:text (:dish event)}))
(defworker finish "Says another is finished." :from lineReady [event]
  (run markSoldOut {:dish (:dish event)}))
(defworker cheapen "Changes a price, which is the owner's to do." :from lineReady [event]
  (run "setPrice" {:dish (:dish event) :price 1}))
(defworker itself "Calls itself from outside." :from lineReady [event]
  (run "kitchen/note" {:text "again"}))
)lisp")));
	town.server().tell("dishSoldOut", {{"dish", "Carbonara"}}, "e1");
	town.server().tell("dishSoldOut", {{"dish", "Carbonara"}}, "e1"); // as delivery may
	town.server().tell("lineReady", {{"dish", "dish_tiramisu"}, {"table", 7}}, "e2");
	town.server().tell("orderPlaced", {{"order", "o1"}}, "e3");
	town.work();
	town.work();
	const json notes = done(town.at.room.read(cook, "kitchen/all")).value;
	REQUIRE(notes.size() == 1);
	CHECK(notes[0]["text"] == "Carbonara");
	const json dish = the(town.at.room.store.get("dishes", "dish_tiramisu")).fields;
	CHECK(dish["price"] == 700);
	CHECK(dish["left"] == 0); // what a cook may do, it did
	const json cost = done(town.spaces->ask(town.staff("ana"), {{"do", "list"}})).value[0]["cost"];
	CHECK(cost["waiting"] == 2); // they are tried again later, and then set aside
}

TEST_CASE("spaces: what a space asks of the server, it asks as its people, whoever runs it") {
	Town town([](Options& options) { options.alone = {"kitchen"}; });
	json document = town.server().running()->document(); // here the kitchen reads what dishes are called, and no price
	json& rules = document["program"]["kitchen"]["rules.lisp"];
	std::string works = rules["kitchenWorksTonight"];
	rules["kitchenWorksTonight"] = works.replace(works.find("lines dishes"), 12, "lines");
	rules["cooksReadNames"] = R"((defrule cooksReadNames "Names." :who kitchen :may [read] :on dishes :fields [name]))";
	document["program"]["people"]["rules.lisp"]["kitchen"] =
	    R"((defrole kitchen "A cook, or the owner." :from staff :where {:person ~viewer.id :role {:in [kitchen owner]}}))";
	town.server().use(std::make_shared<const server::Program>(document, "c2"));
	const Viewer cook = town.staff("carlo");
	const Viewer both = town.staff("ana"); // one of the kitchen, who runs the place too
	CHECK(done(town.at.room.read(both, "menu")).value.dump().contains("price"));

	const std::string looks = aList(R"lisp(
(defquery prices "What dishes cost." [] (mapv :price data.menu))
(defcommand tidy "Puts the list in order." [] (insert "notes" :fields {:text (str data.menu)}))
(defcommand more "Reads what only the owner may." [] (insert "notes" :fields {:text (str (get data "tonight"))}))
)lisp");
	REQUIRE(done(town.change(cook, "kitchen", 1, looks)).value["running"] == true);
	(void)done(town.at.room.run(both, "kitchen/tidy"));
	CHECK(refused(town.at.room.run(both, "kitchen/more")).kind != RefusalKind::Limit);
	const json kept = done(town.at.room.read(cook, "kitchen/all")).value;
	REQUIRE(kept.size() == 1);
	CHECK(kept[0]["text"].get<std::string>().contains("Carbonara"));
	CHECK_FALSE(kept[0]["text"].get<std::string>().contains("1400"));
	CHECK(done(town.at.room.read(both, "kitchen/prices")).value == json::array({nullptr, nullptr}));
	// A space of one's own too is for what somebody is as one of those who may have one
	REQUIRE(done(town.change(both, "my", 0, looks)).value["running"] == true);
	CHECK(done(town.at.room.read(both, "my/prices")).value == json::array({nullptr, nullptr}));
}

TEST_CASE("spaces: what is built for somebody is counted, whether it can run or not") {
	Town town([](Options& options) {
		options.alone = {"kitchen"};
		options.limits.changesPerHour = 2;
	});
	const Viewer cook = town.staff("carlo");
	const std::string broken = "(defquery all \"All.\" :from nothing)";
	CHECK(refused(town.change(cook, "my", 0, broken)).kind == RefusalKind::Shape);
	CHECK(refused(town.change(cook, "my", 0, broken)).kind == RefusalKind::Shape);
	CHECK(refused(town.change(cook, "my", 0, aList())).kind == RefusalKind::Limit);
	(void)done(town.change(town.staff("dora"), "my", 0, aList())); // another's hour is another's

	const auto again = [&] {
		return town.spaces->ask(cook, {{"do", "restore"}, {"space", "kitchen"}, {"version", 1}});
	};
	(void)done(again());
	(void)done(again());
	CHECK(refused(again()).kind == RefusalKind::Limit);
	*town.at.room.clock += 3'600'000;
	(void)done(town.change(cook, "my", 0, aList()));
	(void)done(again());
}

TEST_CASE("spaces: a space keeps to its limits") {
	Town town([](Options& options) {
		options.limits.records = 3;
		options.limits.recordBytes = 200;
		options.limits.runsPerHour = 8;
		options.limits.changesPerHour = 3;
		options.limits.waiting = 2;
		options.limits.msPerHour = 50;
	});
	const Viewer cook = town.staff("carlo");
	(void)done(town.change(cook, "kitchen", 1, aList(R"lisp(
(defcommand many "Notes many." [] (doseq [n (range 5)] (insert "notes" :fields {:text (str n)})))
(defcommand forever "Never ends." [] (loop [n 0] (recur (inc n))))
(defworker hears "Hears." :from dishSoldOut [event] (run note {:text (:dish event)}))
)lisp")));
	const auto note = [&](const std::string& text) { return town.at.room.run(cook, "kitchen/note", {{"text", text}}); };
	CHECK(refused(note(std::string(300, 'x'))).kind == RefusalKind::Limit);
	CHECK(refused(town.at.room.run(cook, "kitchen/many")).kind == RefusalKind::Limit);
	CHECK(refused(town.at.room.run(cook, "kitchen/forever")).kind != RefusalKind::Rule);
	CHECK(done(town.at.room.read(cook, "kitchen/all")).value == json::array()); // nothing of any was kept
	for(int i = 0; i < 3; ++i) (void)done(note(std::to_string(i)));
	CHECK(refused(note("one too many")).kind == RefusalKind::Limit);

	for(int i = 0; i < 5; ++i) town.server().tell("dishSoldOut", {{"dish", "x"}}, "e" + std::to_string(i));
	CHECK(done(town.spaces->ask(town.staff("ana"), {{"do", "list"}})).value[0]["cost"]["waiting"] == 2);
	CHECK(refused(note("four")).message == "The server keeps no more of these.");
	const Refusal spent = refused(note("the ninth run of the hour"));
	CHECK(spent.kind == RefusalKind::Limit);
	CHECK(spent.later);
	CHECK_FALSE(town.spaces->turn());                               // its work waits too
	CHECK(done(town.at.room.read(cook, "menu")).value.size() == 2); // the server goes on
	*town.at.room.clock += 3'600'000;
	CHECK(done(town.at.room.read(cook, "kitchen/all")).value.size() == 3);

	(void)town.change(cook, "kitchen", 9, aList());
	(void)town.change(cook, "kitchen", 9, aList());
	(void)town.change(cook, "kitchen", 9, aList());
	CHECK(refused(town.change(cook, "kitchen", 2, aList())).kind == RefusalKind::Limit);
}

TEST_CASE("spaces: the time of an hour is a limit, and what it reads of the server counts") {
	Town town([](Options& options) { options.limits.msPerHour = 50; });
	const Viewer cook = town.staff("carlo");
	town.given.ids = {};
	CHECK(done(town.at.room.read(cook, "kitchen/toPrepare")).value == json::array());
	town.spaces.reset();
	town.server().stand(nullptr);
	Options slow = town.given;
	slow.ids = [] { return std::string("x"); };
	slow.stopwatch = [&town] { return town.time += 4'000; }; // every look at it takes 4 ms
	const auto spaces = std::make_shared<Spaces>(town.server(), slow);
	town.server().stand(spaces);
	int answered = 0;
	while(answered < 100 && std::holds_alternative<Result>(town.at.room.read(cook, "kitchen/toPrepare"))) ++answered;
	CHECK(answered < 20);
	CHECK(refused(town.at.room.read(cook, "kitchen/toPrepare")).later);
}

TEST_CASE("spaces: a grant into a space is for what it names, and ends at once") {
	Town town;
	const Viewer cook = town.staff("carlo");
	CHECK(std::holds_alternative<Refusal>(
	    town.at.signIn.handOn(town.server(), cook, {{"to", "helper"}, {"may", {"kitchen/nothing"}}})));
	CHECK(std::holds_alternative<Refusal>(
	    town.at.signIn.handOn(town.server(), town.at.table(7), {{"to", "helper"}, {"may", {"kitchen/addPrep"}}})));
	const auto given =
	    town.at.signIn.handOn(town.server(), cook, {{"to", "helper"}, {"may", {"kitchen/addPrep"}}, {"runs", 2}});
	REQUIRE(std::holds_alternative<signin::HandedOn>(given));
	const Viewer helper = town.at.in("token", std::get<signin::HandedOn>(given).secret);
	(void)done(town.at.room.run(helper, "kitchen/addPrep", {{"what", "Basil"}}));
	CHECK(refused(town.at.room.read(helper, "kitchen/toPrepare")).kind == RefusalKind::Missing);
	CHECK(refused(town.at.room.run(helper, "kitchen/donePrep", {{"task", "x"}})).kind == RefusalKind::Missing);
	CHECK(refused(town.at.room.run(helper, "markSoldOut", {{"dish", "dish_carbonara"}})).kind == RefusalKind::Missing);
	(void)done(town.at.room.run(helper, "kitchen/addPrep", {{"what", "Flour"}}));
	CHECK(refused(town.at.room.run(helper, "kitchen/addPrep", {{"what", "Eggs"}})).kind ==
	      RefusalKind::Rule); // counted
	CHECK(refused(town.change(helper, "kitchen", 1, aList())).kind == RefusalKind::Rule);

	// For the menu only: nothing of a space's
	const Viewer some = town.at.handed(cook, {{"to", "friend"}, {"when", "(= it.course \"main\")"}});
	CHECK(refused(town.at.room.read(some, "kitchen/toPrepare")).rule == "grant");
	CHECK(refused(town.at.room.run(some, "kitchen/addPrep", {{"what", "Eggs"}})).rule == "grant");

	// Taken back: who watches is told so then, not at the next change
	const auto reader = town.at.signIn.handOn(town.server(), cook, {{"to", "reader"}, {"may", {"read"}}});
	const Viewer reads = town.at.in("token", std::get<signin::HandedOn>(reader).secret);
	std::vector<Change> told;
	std::uint64_t id = 0;
	(void)done(town.server().watch(
	    reads, {.verb = Verb::Watch, .name = "kitchen/toPrepare"}, "c",
	    [&](const Change& change) { told.push_back(change); }, id));
	REQUIRE(town.at.signIn.takeBack(cook, std::get<signin::HandedOn>(reader).place));
	town.server().endGrants();
	REQUIRE(told.size() == 1);
	CHECK(the(told[0].ended).kind == RefusalKind::SignIn);
	(void)done(town.at.room.run(cook, "kitchen/addPrep", {{"what", "Salt"}}));
	CHECK(told.size() == 1);
	CHECK(refused(town.at.room.read(reads, "kitchen/toPrepare")).kind == RefusalKind::SignIn);
}

TEST_CASE("spaces: who is of the kitchen no longer is of its space no longer") {
	Town town;
	const Viewer cook = town.staff("carlo");
	std::vector<Change> told;
	std::uint64_t id = 0;
	(void)done(town.server().watch(
	    cook, {.verb = Verb::Watch, .name = "kitchen/toPrepare"}, "c",
	    [&](const Change& change) { told.push_back(change); }, id));
	town.at.room.store.remove("staff", "s2", "test");
	town.server().wrote({"staff"});
	REQUIRE(told.size() == 1);
	CHECK(told[0].ended);
	CHECK(refused(town.at.room.read(cook, "kitchen/toPrepare")).kind == RefusalKind::SignIn);
	CHECK(refused(town.at.room.run(cook, "kitchen/addPrep", {{"what", "Salt"}})).kind == RefusalKind::SignIn);
}

TEST_CASE("spaces: a folder that isn't a role's, or holds a link, is no space") {
	const std::filesystem::path folder = std::filesystem::temp_directory_path() / "affrescoui-test-spaces-folder";
	std::filesystem::remove_all(folder);
	std::filesystem::create_directories(folder / "nobody");
	std::filesystem::create_directories(folder / "my");
	std::filesystem::create_directories(folder / "kitchen");
	std::ofstream(folder / "nobody" / "list.lisp") << file("nobody", aList());
	std::ofstream(folder / "my" / "list.lisp") << file("my", aList());
	std::error_code error;
	std::filesystem::create_symlink(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/spaces/kitchen/prep.lisp",
	                                folder / "kitchen" / "prep.lisp", error);
	if(error) std::filesystem::create_directories(folder / "kitchen" / "prep.lisp"); // a system without links
	Town town([&](Options& options) { options.folder = folder; });
	CHECK(town.spaces->problems().size() == 3);
	CHECK(refused(town.at.room.read(town.staff("carlo"), "kitchen/toPrepare")).kind == RefusalKind::Behind);
	CHECK(refused(town.at.room.read(town.at.table(7), "nobody/all")).kind == RefusalKind::Missing);
	std::filesystem::remove_all(folder);
}

} // namespace affresco::spaces
