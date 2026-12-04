/// @file
/// @brief A document's program changed by a revision, in place or in a new interpreter: the program is built once,
/// with its authors, and runs as a fresh load of the same document does.

#include "LispApp.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <string>

using affresco::Key;
using lispapp::App;

namespace {

/// @brief What each test starts from: the person's commands on keys, one through a macro.
constexpr const char* kProgram = R"lisp(
(defmacro twice "Gives its value twice." [x] `(str ~x ~x))
(defn show "" [] (set "state.got" "one"))
(defn helper "" [] 1)
(defn shout "" [] (set "state.got" (twice "a")))
(defcommand a "" :title "A" [] (show))
(defcommand b "" :title "B" [] (helper) (call "hit"))
(defcommand c "" :title "C" [] (shout))
(defkey "ctrl+a" a)
(defkey "ctrl+b" b)
(defkey "ctrl+c" c)
(defscreen main :state {:got ""} (panel#root))
)lisp";

/// @brief The program with one definition's text replaced.
/// @param from The text replaced.
/// @param to Its replacement.
/// @return The program.
std::string programWith(const std::string& from, const std::string& to) {
	std::string text = kProgram;
	text.replace(text.find(from), from.size(), to);
	return text;
}

} // namespace

TEST_CASE("program redefine: a function changed in place runs as a fresh load of the same program does") {
	App changed(kProgram);
	changed.press(Key::A);
	CHECK(changed.state("got") == "one");
	changed.write("show", R"lisp((defn show "" [] (set "state.got" "two")))lisp", "user");
	changed.press(Key::A);

	const App fresh(programWith(R"((set "state.got" "one"))", R"((set "state.got" "two"))"));
	fresh.press(Key::A);
	CHECK(changed.state("got") == "two");
	CHECK(changed.state("got") == fresh.state("got"));
}

TEST_CASE("program redefine: the program changed in place keeps who wrote each definition") {
	App app(kProgram);
	app.press(Key::B);
	CHECK(app.hits == 1);
	app.write("helper", R"lisp((defn helper "Only reads." [] 2))lisp"); // an agent's, in place
	app.press(Key::B);
	CHECK(app.hits == 1);
	CHECK(app.reported("agent/x"));
}

TEST_CASE("program redefine: a change it can't make in place loads the same program in a new interpreter") {
	App app(kProgram);
	app.press(Key::C);
	CHECK(app.state("got") == "aa");
	// A macro changed: never in place
	app.write("twice", R"lisp((defmacro twice "Gives its value three times." [x] `(str ~x ~x ~x)))lisp", "user");
	app.press(Key::C);
	CHECK(app.state("got") == "aaa");
	app.press(Key::A);
	CHECK(app.state("got") == "one");
}
