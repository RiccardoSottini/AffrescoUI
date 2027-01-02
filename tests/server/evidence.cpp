/// @file
/// Evidence for a server program (RFC 0009 section 10.5): what each piece says of the example, and a fault planted for
/// each kind that it must find.

#include "EvidenceHelpers.hpp"

#include <affresco/evidence/App.hpp>
#include <affresco/evidence/Reads.hpp>

#include <algorithm>

using namespace affresco;
using namespace affresco::evidence;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// A theatre whose seats are sold: what is sold is a record of its own, so a rule about a show reads others.
/// @param sell The body of the command that sells. @return It.
std::shared_ptr<const Program> theatre(const std::string& sell) {
	const json program = {
	    {"index.server.lisp",
		 {{"theatre", "(defserver theatre \"Seats for shows.\" :signIn {:code {:gives visitor}})"},
		  {"main", "(defresource main \"Records.\" :is store)"}}},
	    {"seats",
		 {{"models.lisp",
		   {{"shows", "(defmodel shows \"A show.\" :one show :version 1\n"
		              "  :fields {:room (integer :minimum 0 :required true) :state (enum :values [open full]"
		              " :default open)}\n  :has {:sales (many :of sales :by show)})"},
		    {"sales", "(defmodel sales \"Seats sold.\" :one sale :version 1\n"
		              "  :fields {:show (reference :to shows :required true)"
		              " :seats (integer :minimum 1 :maximum 4 :required true)})"}}},
		  {"rules.lisp",
		   {{"visitor", "(defrole visitor \"Anyone.\" :from code)"},
		    {"visitorsBuy", "(defrule visitorsBuy \"Anyone buys.\" :who visitor :may [read sell] :on all)"},
		    {"neverOversold", "(defrule neverOversold \"No more seats are sold than the room has.\"\n"
		                      "  :on shows :always (<= (seats-sold it) it.room))"}}},
		  {"service.lisp",
		   {{"seats-sold", "(defn seats-sold \"The seats sold.\" [show] (reduce + (map :seats (:sales show))))"}}},
		  {"controller.lisp",
		   {{"sell",
		     "(defcommand sell \"Sells seats.\"\n  :arguments {:show {:type (reference :to shows :required true)}\n"
		     "              :seats {:type (integer :minimum 1 :maximum 4 :required true)}}\n"
		     "  :returns sale\n  [show seats]\n  " +
		         sell + ")"}}}}}};
	return std::make_shared<const Program>(json{{"format", serverFormat}, {"version", 1}, {"program", program}});
}

/// What is asked of the theatre: one show with room for five, and nobody wrote a case that sells too many.
/// @param after The program. @return The question.
Question about(std::shared_ptr<const Program> after) {
	Question question;
	question.after = std::move(after);
	Case one;
	one.name = "a visitor buys a seat";
	one.given = {{"shows", json::array({{{"id", "show_1"}, {"room", 5}}})}};
	one.at = evening;
	one.viewer = {.id = "visitor-1", .roles = {"visitor"}, .way = "case"};
	one.request.verb = Verb::Run;
	one.request.name = "sell";
	one.request.with = {{"show", "show_1"}, {"seats", 1}};
	one.expect = "allowed";
	question.cases = {one};
	question.budget = {.ms = 60000, .calls = 3000};
	return question;
}

} // namespace

TEST_CASE("evidence: of the example, piece by piece") {
	const std::vector<Piece> pieces = gather(questionOf(osteria()));
	REQUIRE(pieces.size() == 6);
	CHECK(pieces[0].line == "16 written cases got the answer they expect");
	CHECK(pieces[0].verdict == Verdict::Sampled);
	CHECK(pieces[1].line == "Without any one of its rules, a case gets another answer");
	CHECK(pieces[1].missed.empty());
	CHECK(pieces[2].verdict == Verdict::Bounded);
	CHECK(partOf(pieces[2], "totalsAddUp").verdict == Verdict::Bounded); // a total is judged by reading its lines
	for(const char* rule : {"neverOversell", "paidIsFinal", "cookedIsCooked"})
		CHECK(partOf(pieces[2], rule).verdict == Verdict::Proven);
	CHECK(pieces[3].verdict == Verdict::Unknown);
	CHECK(pieces[3].line == "No call was recorded");
	CHECK(pieces[4].verdict == Verdict::Sampled);
	CHECK(pieces[4].missed == std::vector<std::string>{"closeDay"});
	CHECK(pieces[5].verdict == Verdict::Unknown); // nobody here plays a client

	SUBCASE("summed at the prices of now, a price changed breaks the total of an order nobody writes") {
		const Piece states = pieceOf(questionOf(atTodaysPrices()), "states");
		CHECK(states.verdict == Verdict::Broken);
		CHECK(states.line.starts_with(R"(owner runs setPrice {"dish":"dish_carbonara","price":1}: then orders )"));
		CHECK(partOf(states, "totalsAddUp").verdict == Verdict::Broken);
		const Piece once = again(questionOf(atTodaysPrices()), states.again);
		CHECK(once.verdict == Verdict::Broken);
		CHECK(states.line.starts_with(once.line));
		CHECK(again(questionOf(osteria()), states.again).verdict == Verdict::Sampled); // a line keeps its price
	}
	SUBCASE("a piece is kept as JSON") {
		for(const Piece& piece : pieces)
			CHECK(Piece::fromJson(json::parse(piece.toJson().dump())).toJson() == piece.toJson());
		CHECK_THROWS_AS((void)Piece::fromJson({{"name", "states"}}), DocumentError);
	}
}

TEST_CASE("evidence: the life of a record is drawn from the walk") {
	Question question = questionOf(osteria());
	question.cases.clear(); // one table with one line, and what the kitchen does
	question.workCases.resize(1);
	question.workCases.front().given["lines"][0].erase("state");
	question.budget.calls = 6000;
	const Piece piece = pieceOf(question, "states");
	const json& lives = piece.details["lives"];
	const auto lines = std::ranges::find_if(lives, [](const json& life) { return life["model"] == "lines"; });
	REQUIRE(lines != lives.end());
	const auto drawn = (*lines)["mermaid"].get<std::string>();
	INFO(drawn);
	CHECK(drawn.starts_with("stateDiagram-v2\n"));
	for(const char* arrow :
	    {"[*] --> waiting: placeOrder", "waiting --> cooking: moveLine", "cooking --> ready: moveLine",
	     "ready --> served: moveLine", "waiting --> [*]: cancelLine"})
		CHECK(drawn.contains(arrow));
	CHECK(drawn.contains("note right of cooking\n        cancelLine is refused by cookedIsCooked\n"));
	CHECK(!drawn.contains("cooking --> [*]"));
}

TEST_CASE("evidence: a command that oversells is found, by the shortest way there") {
	const auto sells = theatre("(insert \"sales\" :fields {:show show :seats seats})");
	const Piece states = pieceOf(about(sells), "states");
	CHECK(states.verdict == Verdict::Broken);
	const Part part = partOf(states, "neverOversold");
	CHECK(part.verdict == Verdict::Broken);
	CHECK(part.line == R"(visitor-1 runs sell {"show":"show_1","seats":2}, then visitor-1 runs sell )"
	                   R"({"show":"show_1","seats":4}: then shows show_1 breaks neverOversold)");
	CHECK(again(about(sells), states.again).verdict == Verdict::Broken);

	// the same path on a program that asks first
	const auto asks =
	    theatre("(if (<= (+ seats (seats-sold (record \"shows\" show))) (:room (record \"shows\" show)))\n"
		        "    (insert \"sales\" :fields {:show show :seats seats})\n    (refuse))");
	const Piece mended = again(about(asks), states.again);
	CHECK(mended.verdict == Verdict::Sampled);
	CHECK(mended.line.ends_with("neverOversold isn't broken this way"));

	const Piece kept = pieceOf(about(asks), "states");
	CHECK(kept.verdict == Verdict::Bounded); // it reads other records, so it is never proven
	CHECK(kept.line.starts_with("neverOversold holds after every sequence of"));
	CHECK(kept.line.contains("records of a model"));
}

TEST_CASE("evidence: a program with no case is walked from plain records") {
	Question question = about(theatre("(insert \"sales\" :fields {:show show :seats seats})"));
	question.cases.clear();
	const Piece states = pieceOf(question, "states");
	CHECK(states.verdict == Verdict::Broken);
	CHECK(pieceOf(question, "cases").verdict == Verdict::Unknown);
	CHECK(pieceOf(question, "watching").verdict == Verdict::Unknown);
}

TEST_CASE("evidence: a rule nobody watches, and a case that fails") {
	const std::string cheap =
	    "(defrule cheapEnough \"No dish costs more than fifty.\" :on dishes :always (<= it.price 5000))";
	const Piece watching = pieceOf(questionOf(changed({{"menu/rules.lisp/cheapEnough", cheap}})), "watching");
	CHECK(watching.verdict == Verdict::Sampled);
	CHECK(std::ranges::contains(watching.missed, "cheapEnough"));
	CHECK(!std::ranges::contains(watching.missed, "neverOversell"));
	CHECK(watching.line == "No case watches cheapEnough");

	const auto loose = changed({{"menu/rules.lisp/neverOversell", ""}});
	const Piece cases = pieceOf(questionOf(loose), "cases");
	CHECK(cases.verdict == Verdict::Broken);
	CHECK(cases.line.starts_with("\"nobody orders a dish that is finished\": it expects refused, and got allowed"));
	CHECK(again(questionOf(loose), cases.again).verdict == Verdict::Broken);
	CHECK(again(questionOf(osteria()), cases.again).verdict == Verdict::Sampled);
}

TEST_CASE("evidence: a worker that charges twice is found") {
	const std::string bare =
	    "(defconnection payments \"A provider.\" :url \"https://payments.example.com\"\n"
	    "  (operation charge \"Charges.\" :post \"/charges\" :body {:amount amount})\n"
	    "  (operation refund \"Gives back.\" :post \"/refund\" :headers {\"Idempotency-Key\" key}))";
	const std::string charges =
	    "(defworker printTicket \"Charges for each ticket.\" :from tickets :as kitchen [ticket]\n"
	    "  (request \"payments.charge\" :with {:amount 100}))";
	const auto careless =
	    changed({{"payments/connections.lisp/payments", bare}, {"kitchen/work.lisp/printTicket", charges}});
	const Piece twice = pieceOf(questionOf(careless), "twice");
	CHECK(twice.verdict == Verdict::Broken);
	CHECK(twice.line.contains("payments.charge is done "));
	CHECK(again(questionOf(careless), twice.again).verdict == Verdict::Broken);
	CHECK(again(questionOf(osteria()), twice.again).verdict == Verdict::Sampled);
}

TEST_CASE("evidence: a change runs again only what reads something it touches") {
	const std::vector<Piece> earlier = gather(questionOf(osteria()));

	SUBCASE("tonight's takings: only the closing of the day reads them, and the cases of the work may start it") {
		const auto after = changed({{"days/controller.lisp/tonight",
		                             "(defquery tonight \"Tonight's takings.\" :for [owner] [] (takings-so-far))"}});
		Question second = questionOf(after, osteria());
		second.earlier = earlier;
		CHECK(pieceOf(second, "cases").line == "16 written cases got the answer they expect; 14 of them carried over: "
		                                       "the change touches nothing they read");
		CHECK(pieceOf(second, "watching").tried == 0);
		CHECK(pieceOf(second, "watching").missed == earlier[1].missed);
	}
	SUBCASE("the menu: only what reads it is tried") {
		const auto after = changed(
		    {{"menu/controller.lisp/menu", "(defquery menu \"The dishes.\" :from dishes :where {:hidden false})"}});
		Question second = questionOf(after, osteria());
		second.earlier = earlier;
		const Piece cases = pieceOf(second, "cases");
		CHECK(cases.tried == 4); // the two that read it, and the two of the work: closing the day reads it
		CHECK(cases.carried == 12);
		CHECK(cases.verdict == Verdict::Sampled);
	}
	SUBCASE("a page of the website: no state can change by it") {
		const auto after = changed(
		    {{"menu/controller.lisp/menuPage", "(defroute menuPage \"The menu.\" :get \"/menu.json\" :public true"
			                                   " :as guest [] {:status 200 :body {:dishes data.menu}})"}});
		Question second = questionOf(after, osteria());
		second.earlier = earlier;
		const Piece states = pieceOf(second, "states");
		CHECK(states.tried == 0);
		CHECK(states.carried == earlier[2].tried);
		CHECK(states.verdict == Verdict::Bounded);
	}
}

TEST_CASE("evidence: whatever a call doesn't read can go, and its answer stays") {
	const Question question = questionOf(osteria());
	const Reads reads(*osteria());
	std::size_t apart = 0;
	std::size_t gone = 0;
	for(const std::string& address : reads.all()) {
		json document = readServer(osteriaFolder() + "/server/index.server.lisp");
		const json::json_pointer place("/program/" + address);
		document.at(place.parent_pointer()).erase(place.back());
		std::shared_ptr<const Program> without;
		try {
			without = std::make_shared<const Program>(document);
		} catch(const ProgramError&) { // something else can't be built without it
			continue;
		}
		++gone;
		for(const Case& one : question.cases) {
			if(one.request.name.empty() || reads.ofCall(one.request.name).contains(address)) continue;
			++apart;
			CHECK_MESSAGE(play(without, one).holds, address << ": " << one.name);
		}
	}
	CHECK(gone > 15); // most others are needed by something else
	CHECK(apart > 80);
}

TEST_CASE("evidence: the same seed gives the same piece, and an unreadable line is refused") {
	Question asked = questionOf(atTodaysPrices());
	asked.budget.ms = 600'000; // its calls end it, and not the clock, which a busy machine would reach first
	const Piece once = pieceOf(asked, "states");
	CHECK(pieceOf(asked, "states").toJson() == once.toJson());
	Question other = questionOf(atTodaysPrices());
	other.seed = 8;
	CHECK(pieceOf(other, "states").again.contains(R"("seed":8)"));
	for(const char* line :
	    {"", "states", "states {", "states {}", "watching {}", "nothing {}", R"(cases {"name":"x","file":""})"})
		CHECK_THROWS_AS((void)again(other, line), DocumentError);
}

TEST_CASE("evidence: an app is read from its folder, and its evidence told in lines") {
	const App app = readApp(osteriaFolder());
	CHECK(app.cases.size() == 14);
	CHECK(app.workCases.size() == 2);
	CHECK(app.answers.size() == 2);                               // not the assistant's: no work calls it
	CHECK(app.cases.front().file == "kitchen/access.cases.lisp"); // so that a line that runs it again tells no path
	CHECK(readApp(osteriaFolder() + "/app.lisp").server == app.server);
	CHECK(readApp(osteriaFolder() + "/server/index.server.lisp").cases.size() == 14);
	CHECK_THROWS_AS((void)readApp(osteriaFolder() + "/clients/guest"), DocumentError);
	CHECK_THROWS_AS((void)readApp(osteriaFolder() + "/nothing"), DocumentError);

	Question question = evidence::questionOf(app);
	question.budget = {.ms = 60000, .calls = 1500};
	question.after = atTodaysPrices();
	const std::string told = print(gather(question));
	INFO(told);
	CHECK(told.starts_with("cases       sampled: 16 written cases got the answer they expect\n"));
	CHECK(told.contains("\nwatching    sampled: Without any one of its rules, a case gets another answer\n"));
	CHECK(told.contains("\nstates      broken: owner runs setPrice "));
	CHECK(told.contains("\n            the life of orders, by state:\n              stateDiagram-v2\n"));
	CHECK(told.contains("\n            again: states {"));
	CHECK(!told.contains(osteriaFolder()));
}
