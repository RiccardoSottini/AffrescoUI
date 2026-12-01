/// @file
/// @brief Unit tests for a `:refer` of the language's namespaces in a fresh interpreter: the language's functions are
/// made on first use, and a refer must find one that nothing has called yet.

#include <affresco/lisp/Interpreter.hpp>

#include <doctest/doctest.h>

#include <string>

namespace lisp = affresco::lisp;

namespace {

/// @brief Evaluates a text in a fresh interpreter, as a REPL would.
/// @param text The program text.
/// @return The error's message, or "" when it ran.
std::string errorOf(const std::string& text) {
	lisp::Interpreter interpreter;
	try {
		static_cast<void>(interpreter.eval(text, "repl", "repl"));
	} catch(const lisp::LispError& error) {
		return error.message();
	}
	return "";
}

} // namespace

TEST_CASE("lisp namespaces: a :refer of clojure.core finds functions nothing has called yet") {
	CHECK(errorOf("(ns app (:require [clojure.core :refer [seq first str = into vector]]))") == "");
	CHECK(errorOf("(ns app (:require [clojure.core :refer [seq]])) (seq [1])") == "");
}

TEST_CASE("lisp namespaces: a :refer of clojure.set and clojure.string finds functions nothing has called yet") {
	CHECK(errorOf("(ns app (:require [clojure.string :refer [join]]))") == "");
	// clojure.set's union has no plain name: the refer finds it, and says to write it qualified
	CHECK(errorOf("(ns app (:require [clojure.set :refer [union]]))") ==
	      "\"union\" isn't a plain name here: write set/union");
}

TEST_CASE("lisp namespaces: a :refer of a name the language doesn't have is still refused") {
	CHECK(errorOf("(ns app (:require [clojure.core :refer [no-such-function]]))") ==
	      "\"no-such-function\" isn't a function of clojure.core");
}
