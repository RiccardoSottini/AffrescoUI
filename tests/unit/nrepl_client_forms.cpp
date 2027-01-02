/// @file
/// The text nREPL clients evaluate for themselves (modules/shared/net/src/nrepl/ClientForms.hpp): each kind
/// recognised with and without leading comments and white space, answered without the program, and what must not be
/// recognised.

#ifndef __EMSCRIPTEN__ // a page can't listen for an editor: the protocol isn't built there

#include "nrepl/ClientForms.hpp" // modules/shared/net/src
#include "nrepl_fakes.hpp"

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <optional>
#include <ostream> // doctest prints a std::string_view with <<
#include <string>
#include <string_view>

using namespace nrepl_test;
using affresco::net::nrepl::ClientForm;
using affresco::net::nrepl::ClientFormKind;
using affresco::net::nrepl::recogniseClientForm;

namespace {

/// The same text, bare and behind leading comments and white space. @param text It. @return Both.
std::array<std::string, 3> spellings(std::string_view text) {
	return {std::string(text), "  \n\t" + std::string(text) + "  \n",
	        "; the client's own\n ;; again\n" + std::string(text) + " ; trailing"};
}

/// An eval request. @param id Its id. @param code Its text. @return It.
Value evalRequest(std::string_view id, std::string_view code) {
	return dictionary({{"op", text("eval")}, {"id", text(id)}, {"code", text(code)}});
}

/// Checks every spelling of a form (spellings()): its kind, and its name or how far back it reaches when given.
/// @param form The form. @param kind Its kind, or nullopt to leave it unchecked. @param name Its name, or empty.
/// @param back How far back it reaches, or 0.
void checkRecognised(std::string_view form, std::optional<ClientFormKind> kind, std::string_view name = {},
                     std::size_t back = 0) {
	for(const std::string& spelled : spellings(form)) {
		const ClientForm recognised = recogniseClientForm(spelled);
		if(kind) CHECK(recognised.kind == *kind);
		if(!name.empty()) CHECK(recognised.name == name);
		if(back != 0) CHECK(recognised.back == back);
	}
}

} // namespace

TEST_CASE("nrepl_client_forms: each kind is recognised, with and without leading comments and white space") {
	checkRecognised("*ns*", ClientFormKind::CurrentNamespace);
	checkRecognised("*2", ClientFormKind::RecentValue, {}, 2U);
	checkRecognised("*e", ClientFormKind::LastError);
	checkRecognised("#?(:clj 'clj :cljs 'cljs :default 'unknown)", ClientFormKind::ReaderConditional);
	checkRecognised("(ns proof.app\n  (:require [clojure.string :as s]))", ClientFormKind::SwitchNamespace,
	                "proof.app");
	checkRecognised("(in-ns 'other)", std::nullopt, "other");
	for(const char* form : {"(require 'clojure.repl)", "(use 'clojure.test)", "(clojure.core/require 'a.b)"})
		checkRecognised(form, ClientFormKind::Require);
	for(const char* form : {"(doc add-item)", "(clojure.repl/doc add-item)"})
		checkRecognised(form, ClientFormKind::Documentation, "add-item");
	for(const char* form : {"(when-let [requires (resolve 'clojure.main/repl-requires)]\n"
	                        "  (clojure.core/apply clojure.core/require @requires))",
	                        "(create-ns 'conjure.internal)\n(intern 'conjure.internal 'initial-ns (symbol (str *ns*)))",
	                        "(require 'cider.nrepl.pprint)"})
		checkRecognised(form, ClientFormKind::ClientSetup);
}

TEST_CASE("nrepl_client_forms: ten texts that are the program's, not a client's") {
	for(const char* text :
	    {"(defn ns-helper [] 1)", "(nsx foo)", "(required 1)", "(+ 1 2) (ns x)", "(clojure.string/upper-case \"a\")",
	     "*ns* *ns*", "(ns)", "\"(ns x)\"", "*4", "#?@(:clj [1])", "; only a comment\n", "(ns x", "(doc)"})
		CHECK_MESSAGE(recogniseClientForm(text).kind == ClientFormKind::None, text);
}

TEST_CASE("nrepl_client_forms: an accepted limit: a text that only quotes a client's namespace is answered nil") {
	// The scanner reads names, not strings' meaning: "conjure.internal" inside a string still reads as a client's
	// own setup. Nothing runs, and the answer is nil (modules/shared/net/README.md says so too).
	CHECK(recogniseClientForm("(println \"conjure.internal\")").kind == ClientFormKind::ClientSetup);
}

TEST_CASE("nrepl_client_forms: answered before pairing, without the program, from the session") {
	FakeHost fake;
	Connection connection(fake);
	const std::string session = connection.clone();
	const auto value = [&](std::string_view code) {
		Value::Dictionary entries{
		    {"op", text("eval")}, {"id", text("v")}, {"code", text(code)}, {"session", text(session)}};
		const std::vector<Value> replies = connection.send(Value(std::move(entries)));
		REQUIRE(replies.size() == 2U);
		CHECK(statusOf(replies.back()) == std::vector<std::string>{"done"});
		return textOf(replies.front(), "value");
	};
	CHECK(value("*ns*") == "user");
	CHECK(value("*1") == "nil");
	CHECK(value("*e") == "nil");
	CHECK(value("#?(:clj 'clj :default 'unknown)") == "unknown");
	CHECK(value("(ns proof.forms)") == "nil");
	CHECK(value("*ns*") == "proof.forms");
	CHECK(value("; back\n(in-ns 'user)") == "nil");
	CHECK(value("*ns*") == "user");
	CHECK(value("(require '[clojure.string :as s])") == "nil");
	CHECK(value("(create-ns 'conjure.internal)") == "nil");
	CHECK(fake.questions.empty());
	CHECK(fake.console.requests.empty());
	CHECK(fake.console.lookups == 0U);
}

TEST_CASE("nrepl_client_forms: doc needs the app: asked, then answered as out and nil") {
	FakeHost fake;
	fake.console.known = {{.name = "add-item",
	                       .kind = "defn",
	                       .use = affresco::ConsoleUse::Call,
	                       .doc = "Adds an item.",
	                       .file = "",
	                       .line = 0,
	                       .arguments = {"[item]"}}};
	Connection connection(fake);
	CHECK(connection.send(evalRequest("d", "(clojure.repl/doc add-item)")).empty());
	CHECK(fake.console.lookups == 0U);
	REQUIRE(fake.questions.size() == 1U);
	fake.answer(true);
	const std::vector<Value> replies = connection.repliesTo("d");
	REQUIRE(replies.size() == 3U);
	CHECK(textOf(replies[0], "out") == "-------------------------\nadd-item\n[item]\n  Adds an item.\n");
	CHECK(textOf(replies[1], "value") == "nil");
	CHECK(statusOf(replies[2]) == std::vector<std::string>{"done"});
	CHECK(fake.console.requests.empty());
}

TEST_CASE("nrepl_client_forms: what isn't recognised goes to the console and fails there") {
	FakeHost fake;
	fake.console.answer = [](const affresco::ConsoleRequest&) {
		return affresco::ConsoleResult{
		    .values = {}, .error = "no such name: clojure.string/upper-case", .line = 0, .column = 0, .proposal = {}};
	};
	Connection connection(fake);
	connection.send(evalRequest("u", "(clojure.string/upper-case \"a\")"));
	fake.answer(true);
	REQUIRE(fake.console.requests.size() == 1U);
	const std::vector<Value> replies = connection.repliesTo("u");
	REQUIRE_FALSE(replies.empty());
	CHECK(textOf(replies.front(), "err") == "no such name: clojure.string/upper-case\n");
	CHECK(textOf(connection.send(evalRequest("e", "*e")).front(), "value") ==
	      "\"no such name: clojure.string/upper-case\"");
}

#endif
