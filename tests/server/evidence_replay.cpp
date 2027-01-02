/// @file
/// Calls recorded as they happen and asked of another program (RFC 0009 section 10.5, Replay).

#include "EvidenceHelpers.hpp"
#include "Ground.hpp"

#include <affresco/evidence/Recorder.hpp>

#include <filesystem>
#include <random>
#include <string>

using namespace affresco;
using namespace affresco::evidence;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// The example's server, with its calls recorded.
struct Taped {
	/// Opens it. @param program The program. @param keep How long runs are kept.
	explicit Taped(std::shared_ptr<const Program> program = osteria(), Runs::Keep keep = {})
	    : runs({}, keep), recorder(runs), server(std::move(program), recorder.around(environment())) {
		store.insert("dishes",
		             {{"id", "dish_1"}, {"name", "Carbonara"}, {"course", "main"}, {"price", 1400}, {"left", 5}},
		             "test");
		store.insert("dishes", {{"id", "dish_2"}, {"name", "Tiramisu"}, {"course", "dessert"}, {"price", 700}}, "test");
		store.insert("staff", {{"id", "staff_1"}, {"person", "p1"}, {"name", "Ada Secret"}, {"role", "owner"}}, "test");
	}
	/// What the server is handed. @return It.
	Environment environment() {
		Environment made = fixedEnvironment(clock, 3);
		made.stores.emplace("main", openRecords(store));
		return made;
	}
	/// Calls the server. @param viewer Who. @param verb How. @param name What. @param with The arguments.
	/// @return The answer.
	Answer ask(const Viewer& viewer, Verb verb, const std::string& name, const json& with = json::object()) {
		Request request;
		request.verb = verb;
		request.name = name;
		request.with = with;
		*clock += 1000;
		return server.call(viewer, request);
	}
	/// An evening: two tables, the kitchen and the owner.
	void evening() {
		const Viewer table = Room::guest(7);
		(void)ask(table, Verb::Read, "menu");
		const Answer placed = ask(table, Verb::Run, "placeOrder",
		                          {{"lines", json::array({{{"dish", "dish_1"}, {"count", 2}},
		                                                  {{"dish", "dish_2"}, {"count", 1}},
		                                                  {{"dish", "dish_1"}, {"count", 1}}})}});
		REQUIRE(std::holds_alternative<Result>(placed));
		(void)ask(Room::guest(8), Verb::Read, "tableOrder");
		(void)ask(table, Verb::Read, "tableOrder");
		const std::string line = store.query({.from = "lines"}).front().id;
		(void)ask(Room::staff("kitchen"), Verb::Run, "moveLine", {{"line", line}});
		(void)ask(table, Verb::Run, "cancelLine", {{"line", line}}); // too late
		(void)ask(Room::staff("owner"), Verb::Read, "tonight");
	}

	std::shared_ptr<std::int64_t> clock = std::make_shared<std::int64_t>(test::evening); ///< The time.
	data::Store store{{}};                                                               ///< The records.
	Runs runs;                                                                           ///< They.
	Recorder recorder;                                                                   ///< What records them.
	Server server;                                                                       ///< The server.
};

/// What is asked of a change to the example, over recorded runs. @param after The program. @param runs They.
/// @return The question.
Question over(std::shared_ptr<const Program> after, const Runs& runs) {
	Question question = questionOf(std::move(after), osteria());
	question.runs = &runs;
	return question;
}

} // namespace

TEST_CASE("replay: a program answers its own recorded calls as it did") {
	Taped taped;
	taped.evening();
	CHECK(taped.runs.size() == 7);
	Question question = questionOf(osteria());
	question.runs = &taped.runs;
	const Piece replay = pieceOf(question, "replay");
	CHECK(replay.verdict == Verdict::Sampled);
	CHECK(replay.line == "7 recorded calls asked again: 7 answered as before");
}

TEST_CASE("replay: whatever was called, a program answers it as it did") {
	Taped taped;
	std::mt19937 random(5); // NOLINT(bugprone-random-generator-seed): fixed, so a failure reproduces
	const auto one = [&](std::size_t of) { return static_cast<std::size_t>(random()) % of; };
	const auto idOf = [&](const std::string& model) {
		const std::vector<data::Record> found = taped.store.query({.from = model});
		return found.empty() ? "none" : found[one(found.size())].id;
	};
	const auto viewer = [&] -> Viewer {
		if(one(3) > 0) return Room::guest(static_cast<int>(one(3)) + 1);
		return Room::staff(one(2) == 0 ? "owner" : "kitchen");
	};
	const std::vector<std::string> queries = {"menu", "tableOrder", "tonight", "todaysOrders", "todaysLines"};
	for(int i = 0; i < 300; ++i) {
		*taped.clock += static_cast<std::int64_t>(one(3)) * 1000;
		if(const std::size_t which = one(8); which < 2) {
			json lines = json::array();
			for(std::size_t line = 0, count = one(3) + 1; line < count; ++line)
				lines.push_back({{"dish", idOf("dishes")}, {"count", one(3) + 1}});
			(void)taped.ask(viewer(), Verb::Run, "placeOrder", {{"lines", lines}});
		} else if(which == 2) {
			(void)taped.ask(viewer(), Verb::Run, "cancelLine", {{"line", idOf("lines")}});
		} else if(which == 3) {
			(void)taped.ask(viewer(), Verb::Run, "moveLine", {{"line", idOf("lines")}});
		} else if(which == 4) {
			(void)taped.ask(viewer(), Verb::Run, "markPaid", {{"order", idOf("orders")}, {"amount", 1400}});
		} else {
			(void)taped.ask(viewer(), Verb::Read, queries[one(queries.size())]);
		}
	}
	CHECK(taped.recorder.withheld() == 0);
	const std::size_t kept = taped.runs.size();
	CHECK(kept > 200); // but for those that came too often
	Question question = questionOf(osteria());
	question.runs = &taped.runs;
	const Piece replay = pieceOf(question, "replay");
	INFO(replay.line);
	CHECK(replay.details["same"] == kept);
}

TEST_CASE("replay: a different answer is found, and what the change doesn't touch isn't asked") {
	Taped taped;
	taped.evening();

	SUBCASE("dearer dishes for guests") {
		const auto after = changed(
		    {{"orders/service.lisp/sum-of-lines", "(defn sum-of-lines \"What lines come to, with service.\" [order]\n"
			                                      "  (reduce + (map #(* 2 (:count %) (:price %)) (:lines order))))"}});
		const Question question = over(after, taped.runs);
		const Piece replay = pieceOf(question, "replay");
		CHECK(replay.verdict == Verdict::Broken);
		CHECK(replay.carried == 1); // the menu reads no order
		CHECK(replay.line.contains("The smallest: "));
		CHECK(replay.line.contains("4900"));
		CHECK(again(question, replay.again).verdict == Verdict::Broken);
	}
	SUBCASE("a page nobody called") {
		const auto after = changed({{"menu/controller.lisp/menuPage", ""}});
		const Piece replay = pieceOf(over(after, taped.runs), "replay");
		CHECK(replay.tried == 0);
		CHECK(replay.carried == 7);
		CHECK(replay.verdict == Verdict::Sampled);
	}
	SUBCASE("a query that reads what wasn't recorded can't be judged") {
		const auto after = changed({{"menu/controller.lisp/menu",
		                             "(defquery menu \"All.\" :from dishes :where {:course main} :sort [name])"}});
		const Piece replay = pieceOf(over(after, taped.runs), "replay");
		CHECK(replay.verdict == Verdict::Sampled); // the others, carried over or asked again
		CHECK(replay.line.contains("1 can't be judged: it reads what wasn't recorded"));
	}
	SUBCASE("records follow new models first") {
		const std::string dishes = "(defmodel dishes \"What the kitchen cooks.\" :one dish :version 1\n"
		                           "  :fields {:name (string :required true :maxLength 120)\n"
		                           "           :course (enum :values [starter main dessert drink] :required true)\n"
		                           "           :price (integer :minimum 0 :required true)\n           :left (integer)\n"
		                           "           :hidden (boolean :default false)\n           :photo (file :in photos)\n"
		                           "           :spicy (boolean :default false)})";
		const std::string open = "(defrule menuIsOpen \"Anyone reads the menu.\" :who guest :may [read] :on dishes\n"
		                         "  :when (not it.hidden) :fields [name course price photo spicy])";
		const auto after = changed({{"menu/models.lisp/dishes", dishes}, {"menu/rules.lisp/menuIsOpen", open}});
		const Piece replay = pieceOf(over(after, taped.runs), "replay");
		INFO(replay.line);
		CHECK(replay.verdict == Verdict::Sampled);
		CHECK(replay.details["other"] == 0);
		CHECK(replay.tried == 7);
	}
}

TEST_CASE("replay: what is private is never recorded") {
	const std::string hire =
	    "(defcommand hire \"Takes someone on.\"\n  :arguments {:name {:type (string :required true)}}\n"
	    "  [name]\n  (insert \"staff\" :fields {:person \"p9\" :name name :role \"kitchen\"}))";
	const std::string people = "(defquery everyone \"Who works here.\" :from staff)";
	Taped taped(changed({{"people/controller.lisp/hire", hire}, {"people/controller.lisp/everyone", people}}));
	const Viewer owner = Room::staff("owner");
	CHECK(std::holds_alternative<Result>(taped.ask(owner, Verb::Run, "hire", {{"name", "Grace Hidden"}})));
	CHECK(taped.recorder.withheld() == 1); // its argument is what is private
	CHECK(taped.runs.size() == 0);
	const Answer all = taped.ask(owner, Verb::Read, "everyone");
	CHECK(done(all).value.dump().contains("Grace Hidden")); // the caller is answered whole
	REQUIRE(taped.runs.size() == 1);
	const std::string kept = taped.runs.newest(1).front().toJson().dump();
	CHECK(kept.contains("p9"));
	CHECK(!kept.contains("Grace Hidden"));
	CHECK(!kept.contains("Ada Secret"));

	Question question = questionOf(taped.server.running()); // and it can be asked again without it
	question.runs = &taped.runs;
	const Piece replay = pieceOf(question, "replay");
	INFO(replay.line);
	CHECK(replay.verdict == Verdict::Sampled);
}

TEST_CASE("replay: runs are kept for a stated time, and no more than so many") {
	Taped taped(osteria(), {.ms = 10000, .most = 5});
	for(int i = 0; i < 8; ++i) (void)taped.ask(Room::guest(7), Verb::Read, "menu");
	CHECK(taped.runs.size() == 5);
	*taped.clock += 9500;
	(void)taped.ask(Room::guest(7), Verb::Read, "menu");
	CHECK(taped.runs.size() == 1);
	CHECK_THROWS_AS((void)taped.runs.one("1"), DocumentError);
	CHECK(taped.runs.newest(10).front().request.name == "menu");
	const Recorded run = taped.runs.newest(1).front();
	CHECK(Recorded::fromJson(run.toJson()).toJson() == run.toJson());
	CHECK_THROWS_AS((void)Recorded::fromJson({{"at", 1}}), DocumentError);
}

TEST_CASE("replay: runs take no more than so much, and go when nobody calls") {
	const std::filesystem::path file = std::filesystem::temp_directory_path() / "affrescoui-recorded-runs.sqlite";
	const auto clear = [&] {
		for(const char* end : {"", "-wal", "-shm"}) std::filesystem::remove(std::filesystem::path(file) += end);
	};
	clear();
	Recorded run;
	run.request.name = "menu";
	const std::size_t each = [&] {
		Recorded longer = run;
		longer.at = 1000;
		longer.answer = std::string(1000, 'x');
		return longer.toJson().dump().size();
	}();
	{
		Runs runs(file, {.ms = 10000, .most = 100, .bytes = each * 4 + 10});
		run.answer = std::string(1000, 'x');
		for(int i = 0; i < 7; ++i) {
			run.at = 1000 + i;
			runs.add(run);
		}
		CHECK(runs.size() == 4);
		CHECK(runs.newest(1).front().id == "7");
		run.answer = std::string(Runs::mostBytes, 'x'); // one too large alone isn't kept, and pushes none out
		runs.add(run);
		CHECK(runs.size() == 4);
	}
	{
		Runs runs(file, {.ms = 10000}); // opened again, by whoever reads them
		CHECK(runs.size() == 4);
		runs.tidy(5000);
		CHECK(runs.size() == 4);
		runs.tidy(20000);
		CHECK(runs.size() == 0);
		run.answer = nullptr;
		runs.add(run);
		CHECK(runs.newest(1).front().id == "8"); // a number is never given again
	}
	clear();
}

TEST_CASE("evidence: what is kept may be damaged, and is refused, never obeyed") {
	Taped taped;
	taped.evening();
	Question question = questionOf(osteria());
	question.runs = &taped.runs;
	const std::string line = pieceOf(questionOf(atTodaysPrices()), "states").again;
	const std::vector<std::string> texts = {taped.runs.newest(1).front().toJson().dump(),
	                                        pieceOf(questionOf(osteria()), "cases").toJson().dump(), line};
	std::mt19937 random(3); // NOLINT(bugprone-random-generator-seed): fixed, so a failure reproduces
	std::size_t refused = 0;
	const auto damaged = [&](std::string text) {
		for(int times = 0; times < 3; ++times) {
			const std::size_t at = random() % text.size();
			if(random() % 2 == 0) text[at] = static_cast<char>(' ' + random() % 95);
			else text.erase(at, random() % 12 + 1);
		}
		return text;
	};
	const auto attempt = [&](const auto& read) {
		try {
			read();
		} catch(const std::exception&) {
			++refused;
		}
	};
	for(int i = 0; i < 400; ++i) {
		attempt([&] { (void)Recorded::fromJson(parseUntrusted(damaged(texts[0]))); });
		attempt([&] { (void)Piece::fromJson(parseUntrusted(damaged(texts[1]))); });
		attempt([&] { (void)again(question, damaged(texts[2])); });
	}
	CHECK(refused > 600);
}

TEST_CASE("evidence: a ground can be put in any state, from any other") {
	const auto program = osteria();
	Ground ground(program);
	ground.at(evening);
	std::mt19937 random(11); // NOLINT(bugprone-random-generator-seed): fixed, so a failure reproduces
	const auto one = [&](std::uint32_t of) { return static_cast<std::uint32_t>(random() % of); };
	std::vector<World> worlds = {{}};
	for(int i = 0; i < 30; ++i) {
		json given = json::object();
		for(std::uint32_t dish = 0, dishes = one(3); dish <= dishes; ++dish)
			given["dishes"].push_back({{"id", "d" + std::to_string(dish)},
			                           {"name", "n" + std::to_string(one(3))},
			                           {"course", "main"},
			                           {"price", one(5)}});
		for(std::uint32_t order = 0, orders = one(3); order < orders; ++order) {
			const std::string id = "o" + std::to_string(order);
			given["orders"].push_back({{"id", id}, {"table", order + 1}, {"placedAt", evening}});
			for(std::uint32_t line = 0, lines = one(4); line < lines; ++line)
				given["lines"].push_back({{"id", id + "l" + std::to_string(line)},
				                          {"order", id},
				                          {"dish", "d0"},
				                          {"count", one(3) + 1},
				                          {"price", one(5)},
				                          {"placedAt", evening}});
		}
		std::string why;
		worlds.push_back(worldOf(program, given, evening + std::int64_t{one(3)}, why));
		CHECK(why == "");
	}
	for(int i = 0; i < 200; ++i) {
		const World& world = worlds[one(static_cast<std::uint32_t>(worlds.size()))];
		CHECK(ground.set(world) == "");
		World now = ground.read();
		std::erase_if(now, [](const auto& model) { return model.second.empty(); });
		World wanted = world;
		std::erase_if(wanted, [](const auto& model) { return model.second.empty(); });
		CHECK(now == wanted);
	}
}
