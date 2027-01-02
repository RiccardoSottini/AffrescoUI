/// @file
/// Who can read or do more after a change than before (affresco/change/Access.hpp): every way to widen it is shown.

#include "Changed.hpp"

#include <affresco/change/Access.hpp>

#include <algorithm>

using namespace affresco;
using namespace affresco::server::test;
using affresco::change::Access;

namespace {

/// What an edit does to who may do what. @param edited The edit. @return It.
Access after(const Edited& edited) { return change::compareAccess(*osteria(), *edited.program()); }

/// Whether one of some lines holds a text. @param lines They. @param text The text. @return Whether.
bool says(const std::vector<std::string>& lines, const std::string& text) {
	return std::ranges::any_of(lines, [&](const std::string& line) { return line.contains(text); });
}

} // namespace

TEST_CASE("the same program widens nothing, and that is proven") {
	const Access access = after(Edited());
	CHECK_MESSAGE(!access.widened, access.toJson().dump(1));
	CHECK(access.verdict == "proven");
	CHECK(access.less.empty());
}

TEST_CASE("a field added to a rule is shown, and only that") {
	Edited edited;
	edited.replace("menu", "models.lisp", "dishes", ":fields {",
	               ":fields {:allergens (list :of (string :maxLength 20)) ");
	const Access unseen = after(edited);
	CHECK_MESSAGE(!unseen.widened, unseen.toJson().dump(1));
	edited.replace("menu", "rules.lisp", "menuIsOpen", "price photo", "price photo allergens");
	const Access access = after(edited);
	CHECK(access.widened);
	CHECK(access.verdict == "proven");
	CHECK_MESSAGE(access.more == std::vector<std::string>{"A guest may now read dishes: allergens."},
	              access.toJson().dump(1));
}

TEST_CASE("a rule's condition: narrower is less, wider is shown, written otherwise is the same") {
	Edited wider;
	wider.replace("menu", "rules.lisp", "menuIsOpen", ":when (not it.hidden)", "");
	CHECK(says(after(wider).more, "A guest may now read records they couldn't of dishes: "));
	Edited narrower;
	narrower.replace("menu", "rules.lisp", "menuIsOpen", "(not it.hidden)", "(and (not it.hidden) (< it.price 1000))");
	CHECK_FALSE(after(narrower).widened);
	Edited other;
	other.replace("orders", "rules.lisp", "ownTable", "(= it.table viewer.table)",
	              "(not (not= viewer.table it.table))");
	const Access same = after(other);
	CHECK_MESSAGE(!same.widened, same.toJson().dump(1));
	CHECK(same.verdict == "proven");
	Edited anyone;
	anyone.replace("orders", "rules.lisp", "ownTable", "(= it.table viewer.table)",
	               "(or (= it.table viewer.table) (= it.table 7))");
	CHECK(after(anyone).widened);
}

TEST_CASE("where the server sends things, and with which secret, is part of who gets what") {
	Edited elsewhere;
	elsewhere.replace("payments", "connections.lisp", "payments", "https://payments.example.com",
	                  "https://other.example");
	const Access moved = after(elsewhere);
	CHECK(moved.widened);
	CHECK_MESSAGE(
	    says(moved.more, "What is sent to payments now goes to https://other.example, with the secret paymentsKey."),
	    moved.toJson().dump(1));
	Edited carrying;
	carrying.replace("kitchen", "connections.lisp", "printer", ":url \"https://printer.local\"",
	                 ":url \"https://printer.local\" :auth {:secret paymentsKey}");
	CHECK(says(after(carrying).more, "The calls to printer now carry the secret paymentsKey."));
	Edited body;
	body.replace("payments", "connections.lisp", "payments", ":currency \"EUR\"", ":currency \"USD\"");
	CHECK(says(after(body).more, "What is sent to payments is decided in another way."));
	Edited added;
	added.put(
	    "kitchen", "connections.lisp", "another",
	    R"((defconnection another "Another." :url "https://another.example" (operation tell "Tells." :post "/")))");
	CHECK(says(after(added).more, "The server may now call https://another.example (another)."));
}

TEST_CASE("a function a rule calls is part of the rule") {
	Edited edited;
	edited.put("menu", "service.lisp", "on-show", "(defn on-show [dish] (not (:hidden dish)))");
	edited.replace("menu", "rules.lisp", "menuIsOpen", "(not it.hidden)", "(on-show it)");
	const Access rewritten = after(edited);
	CHECK(rewritten.widened); // code instead of a comparison: it can't be said that it lets no more through
	CHECK(rewritten.verdict == "unknown");

	const std::shared_ptr<const server::Program> before = edited.program();
	CHECK_FALSE(change::compareAccess(*before, *edited.program()).widened);
	edited.put("menu", "service.lisp", "on-show", "(defn on-show [dish] true)");
	const Access through = change::compareAccess(*before, *edited.program());
	CHECK(through.widened);
	CHECK(says(through.more, "A guest may be able to read records they couldn't of dishes"));
}

TEST_CASE("a rule that must hold can't be loosened quietly") {
	Edited gone;
	gone.drop("orders", "rules.lisp", "paidIsFinal");
	CHECK(says(after(gone).more, "This no longer has to hold: A paid order never changes."));
	Edited loose;
	loose.replace("menu", "rules.lisp", "neverOversell", "(>= it.left 0)", "(>= it.left -5)");
	const Access access = after(loose);
	CHECK_MESSAGE(says(access.more, "Less is refused by the rule neverOversell"), access.toJson().dump(1));
	Edited never;
	never.replace("orders", "rules.lisp", "cookedIsCooked", "(not= was.state \"waiting\")", "(= was.state \"served\")");
	CHECK(says(after(never).more, "cookedIsCooked"));
	Edited tighter;
	tighter.replace("menu", "rules.lisp", "neverOversell", "(>= it.left 0)", "(>= it.left 1)");
	CHECK_FALSE(after(tighter).widened);
}

TEST_CASE("what a command may write is compared, and a command that is new") {
	Edited fields;
	fields.replace("menu", "rules.lisp", "orderingTakesPortions", "[left]", "[left price]");
	CHECK(says(after(fields).more, "A guest may now change dishes: price by running placeOrder."));
	Edited more;
	more.replace("orders", "rules.lisp", "ownTable", "payBill]", "payBill moveLine]");
	const Access access = after(more);
	CHECK_MESSAGE(says(access.more, "A guest may now run moveLine"), access.toJson().dump(1));
}

TEST_CASE("a check taken off the server's list is shown, though no definition of it changed") {
	Edited edited;
	const std::string server = edited.text("", "index.server.lisp", "osteria").get<std::string>();
	REQUIRE(server.contains(":middleware"));
	const std::string name = osteria()->middleware().front().name;
	std::string list = server.substr(server.find(":middleware"));
	list = list.substr(0, list.find(']') + 1);
	std::string less = list;
	less.erase(less.find(name), name.size());
	edited.replace("", "index.server.lisp", "osteria", list, less);
	CHECK(says(after(edited).more, "The check " + name + " no longer stands before any call."));
}

TEST_CASE("roles and ways to sign in") {
	Edited role;
	role.replace("people", "rules.lisp", "owner", ":role owner", ":role kitchen");
	const Access access = after(role);
	CHECK(says(access.more, "Who is an owner is decided in another way."));
	CHECK(access.verdict == "unknown");
	Edited origin;
	origin.replace("", "index.server.lisp", "osteria", ":origins [", ":origins [\"https://elsewhere.example\" ");
	CHECK(says(after(origin).more, "Pages of https://elsewhere.example may now call the server."));
}

TEST_CASE("a rule on a field whose records the change rewrites may let others through") {
	Edited edited;
	edited.replace("menu", "models.lisp", "dishes", ":hidden (boolean :default false)", ":hidden (string)");
	const Access access = after(edited);
	CHECK(access.widened);
	CHECK(access.verdict == "unknown");
}

TEST_CASE("a route anyone may call: what it asks for and runs is compared, not a query's own words") {
	Edited words;
	words.replace("menu", "controller.lisp", "menu", "The dishes on the menu", "All dishes on the menu");
	CHECK_FALSE(after(words).widened);
	Edited more;
	more.replace("menu", "controller.lisp", "menuPage", "{:dishes data.menu}",
	             "{:dishes data.menu :tonight data.tonight}");
	CHECK(says(after(more).more, "The route menuPage, which runs as a guest, does something else."));
}
