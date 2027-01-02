/// @file
/// Who can read or do more after a change (affresco/change/Access.hpp), where no rule says so: the records that a
/// change writes, the work that runs as a role, what is kept from agents, what the server allows everyone. What isn't
/// judged is said, and never called proven.

#include "Changed.hpp"

#include <affresco/change/Access.hpp>

#include <algorithm>

using namespace affresco;
using namespace affresco::server::test;
using affresco::change::Access;

namespace {

/// What an edit does to who may do what. @param edited The edit. @param before What it changes; the example, if none.
/// @return It.
Access after(const Edited& edited, const Edited& before = {}) {
	return change::compareAccess(*before.program(), *edited.program());
}

/// Whether one of some lines holds a text. @param lines They. @param text The text. @return Whether.
bool says(const std::vector<std::string>& lines, const std::string& text) {
	return std::ranges::any_of(lines, [&](const std::string& line) { return line.contains(text); });
}

/// Checks that a change is told as one that may let more through, and not as proven. @param access What it says.
/// @param line A piece of the line that tells it.
void unsure(const Access& access, const std::string& line) {
	CAPTURE(access.toJson().dump(1));
	CHECK(access.widened);
	CHECK(access.verdict == "unknown");
	CHECK(says(access.more, line));
}

/// Checks that a change is told as one that surely lets more through. @param access What it says. @param line A piece
/// of the line that tells it.
void widens(const Access& access, const std::string& line) {
	CAPTURE(access.toJson().dump(1));
	CHECK(access.widened);
	CHECK(says(access.more, line));
}

/// The staff's next version, with a migration. @param step Its one step. @return The edit.
Edited migrated(const std::string& step) {
	Edited edited;
	edited.replace("people", "models.lisp", "staff", ":version 1",
	               ":version 2 :migrations [{:from 1 :to 2 :steps [" + step + "]}]");
	return edited;
}

} // namespace

TEST_CASE("a migration that writes who somebody is, or what others read, is said and not called proven") {
	const Edited promoted = migrated(R"({:convert role :with "owner" :inverse "kitchen"})");
	unsure(after(promoted), "Who is an owner is read from staff, which the change writes.");
	unsure(after(promoted), "The change writes every record of staff: role.");
	unsure(after(Edited(), promoted), "Who is a kitchen is read from staff"); // and so does taking it back

	Edited copied;
	copied.replace("menu", "models.lisp", "dishes", ":version 1",
	               R"(:version 2 :migrations [{:from 1 :to 2 :steps [{:convert name :with "Dish" :inverse "Dish"}]}])");
	const Access names = after(copied);
	unsure(names, "The change writes every record of dishes: name.");
	CHECK_FALSE(says(names.more, "Who is"));
}

TEST_CASE("a command whose new code writes who somebody is") {
	Edited edited;
	edited.put("people", "controller.lisp", "ns", "(ns osteria.server.people.controller)");
	edited.put("people", "controller.lisp", "hire",
	           "(defcommand hire \"Takes somebody on.\" :arguments {:person (string :required true)} [person] "
	           "(insert \"staff\" :fields {:person person :name person :role \"owner\"}))");
	unsure(after(edited), "Who is an owner is read from staff, which the new code of hire writes.");
}

TEST_CASE("the new code of a command is bound by the rules, and what it does with what it reads isn't called proven") {
	Edited edited;
	edited.replace("menu", "service.lisp", "set-price", ":price price", ":price price :name (str price)");
	const Access access = after(edited);
	CHECK_MESSAGE(!access.widened, access.toJson().dump(1));
	CHECK(access.verdict == "unknown");
	CHECK_MESSAGE(access.says.contains("the new code of setPrice"), access.says);
	Edited said;
	said.replace("menu", "controller.lisp", "setPrice", "Changes what a dish costs", "Changes what one dish costs");
	CHECK(after(said).verdict == "proven"); // its sentence does nothing
}

TEST_CASE("a field that isn't private any more") {
	Edited edited;
	edited.replace("people", "models.lisp", "staff", " :private true", "");
	widens(after(edited), "may now hold what was private in staff: name.");
	CHECK(says(after(Edited(), edited).less, "Agents may no longer read staff: name."));
}

TEST_CASE("work that runs as a role, whoever makes it run") {
	const std::string job = R"((defjob tidyMenu "Keeps the menu tidy." :at "04:00" :as owner [] (log "tidy")))";
	Edited tidies;
	tidies.put("days", "work.lisp", "tidyMenu", job);
	unsure(after(tidies), "The job tidyMenu, which runs as an owner, is new: Keeps the menu tidy.");
	Edited reads = tidies;
	reads.replace("days", "work.lisp", "tidyMenu", "\"tidy\"", "(str data.menu)");
	unsure(after(reads, tidies), "The job tidyMenu, which runs as an owner, does something else.");
	Edited kitchen;
	kitchen.replace("kitchen", "work.lisp", "printTicket", ":as kitchen", ":as owner");
	widens(after(kitchen), "The worker printTicket now runs as an owner.");
	Edited elsewhere;
	elsewhere.replace("payments", "connections.lisp", "payments", "payments.example.com", "elsewhere.example");
	widens(after(elsewhere), "What is sent to payments now goes to https://elsewhere.example");
}

TEST_CASE("what the server allows everyone: its limits, who asks in words, how it is reached") {
	const auto server = [](const std::string& was, const std::string& is) {
		Edited edited;
		edited.replace("", "index.server.lisp", "osteria", was, is);
		return edited;
	};
	widens(after(server(":runsPerMinute 60", ":runsPerMinute 6000")), "runsPerMinute is 6000, not 60.");
	const Access fewer = after(server(":watches 32", ":watches 16"));
	CHECK_FALSE(fewer.widened);
	CHECK(says(fewer.less, "watches is 16, not 32."));
	const Edited guests = server(":for [guest kitchen owner]", ":for [owner]");
	CHECK_FALSE(after(guests).widened);
	widens(after(Edited(), guests), "A guest may now ask in their own words.");
	unsure(after(server(":keep \"30d\"", ":keep \"90d\"")), "What is asked in words is answered or kept");
	widens(after(Edited(), server(":graphql \"/graphql\" ", "")),
	       "The server may now be reached in another way: graphql.");
	widens(after(server(":limits {", ":spaces {:alone [guest]} :limits {")),
	       "A guest may now make a program of their own.");
}

TEST_CASE("a new query changes nothing of a route that doesn't ask it") {
	Edited edited;
	edited.put("menu", "controller.lisp", "soldOut",
	           "(defquery soldOut \"What is finished.\" :for [kitchen owner] :from dishes :where {:left 0})");
	const Access access = after(edited);
	CHECK_MESSAGE(!access.widened, access.toJson().dump(1));
	CHECK(access.verdict == "proven");
	// A route that takes `data` whole may ask for any
	Edited whole;
	whole.replace("menu", "controller.lisp", "menuPage", "{:dishes data.menu}", "{:dishes (get data \"menu\")}");
	Edited both = whole;
	both.put("menu", "controller.lisp", "soldOut", edited.text("menu", "controller.lisp", "soldOut"));
	unsure(after(both, whole), "The route menuPage, which runs as a guest, does something else.");
}
