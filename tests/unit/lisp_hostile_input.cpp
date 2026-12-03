/// @file
/// @brief Unit tests of the Lisp language on hostile input: the reader on text built to break it (numbers that fit
/// nothing, characters past Unicode, bytes that aren't UTF-8, huge tokens, deep discards, conditionals and metadata),
/// and every function that makes a large value charging the bytes budget before it allocates.
#include <affresco/lisp/Interpreter.hpp>
#include <doctest/doctest.h>

#include <string>
#include <string_view>

namespace lisp = affresco::lisp;

namespace {

/// @brief Evaluates a text and prints the result.
/// @param text The text.
/// @return The printed value.
std::string run(std::string_view text) {
	lisp::Interpreter interpreter;
	return interpreter.print(interpreter.eval(text, "test", "tester"));
}

/// @brief The error a text gives when it is evaluated.
/// @param text The text.
/// @return The error, or an empty one if it ran.
lisp::LispError errorOf(std::string_view text) {
	try {
		lisp::Interpreter interpreter;
		static_cast<void>(interpreter.eval(text, "test", "tester"));
	} catch(const lisp::LispError& error) {
		return error;
	}
	return {"", 0, 0, "", "it ran"};
}

/// @brief The error a text gives under a small bytes budget, so that a function making a large value meets it.
/// @param text The text.
/// @return The error, or an empty one if it ran.
lisp::LispError errorWithin(std::string_view text) {
	lisp::Limits limits;
	limits.budget.bytes = 1U << 20U;
	try {
		lisp::Interpreter interpreter(limits);
		interpreter.setBudget(limits.budget);
		static_cast<void>(interpreter.eval(text, "test", "tester"));
	} catch(const lisp::LispError& error) {
		return error;
	}
	return {"", 0, 0, "", "it ran"};
}

} // namespace

TEST_CASE("lisp_hostile_input numbers that fit nothing are refused as they are read") {
	CHECK(errorOf("1e400").message() == "a number too large: '1e400'");
	CHECK(errorOf("-1e400").message() == "a number too large: '-1e400'");
	CHECK(errorOf("0xFFFFFFFFFFFFFFFFF").message() == "the number '0xFFFFFFFFFFFFFFFFF' doesn't fit 64 bits");
	CHECK(errorOf("1/0").message() == "the ratio '1/0' divides by zero");
	CHECK(errorOf("0/0").message() == "the ratio '0/0' divides by zero");
	for(const char* text : {"##Inf", "##-Inf", "##NaN", "(+ ##Inf 1)"})
		CHECK(errorOf(text).message() == "JSON has no infinity or not-a-number");
	for(const char* text : {"2r", "37r1", "36rZZZZZZZZZZZZZZZZZZZZ", "0x", "-0x-1", "12NN", "1.5MM", "1/2/3"})
		CHECK(errorOf(text).message().starts_with("unexpected '"));
	CHECK(run("1e-400") == "0.0");
}

TEST_CASE("lisp_hostile_input characters past Unicode and bytes that aren't UTF-8 are refused") {
	const std::string notUtf8 =
	    "a string in quotes that JSON can't read: an unknown escape, a control character or bytes "
	    "that aren't UTF-8";
	for(const char* text :
	    {R"(\uD800)", R"(\uDFFF)", R"("\uD800")", "\"\xff\"", "\"\xed\xa0\x80\"", "\"\xf4\x90\x80\x80\""})
		CHECK(errorOf(text).message() == notUtf8);
	CHECK(errorOf("\\U0010FFFF").message().starts_with("unknown character '\\U0010FFFF'"));
	CHECK(errorOf("(quote a\xff)").message().starts_with("unexpected 'a\xff'"));
	CHECK(errorOf(":\xc3").message() == "expected a word or a string in quotes after ':', found ':\xc3'");
	CHECK(run("\"\\uD83D\\uDE00\"") == "\"\xf0\x9f\x98\x80\""); // a surrogate pair is one character
}

TEST_CASE("lisp_hostile_input discards and metadata stacked up read as one form each") {
	CHECK(run("#_ #_ 1 2 3") == "3");
	CHECK(run("^:a ^:b ^{:c 1} [1]") == "[1]");
	CHECK(errorOf("^^:a [1]").message() == "metadata (^) stands before a form, and found the end of the text");
	CHECK(run("#?(:clj 1)") == "nil");
	CHECK(run("#?(:clj 1 :default 2)") == "2");
}

TEST_CASE("lisp_hostile_input a function making a large value meets the bytes budget before it allocates") {
	for(const char* text : {
	        "(count (str (apply str (repeat 2000000 \"x\"))))",
	        "(count (apply str (repeat 300000 \"xxxx\")))",
	        "(count (clojure.string/join (repeat 300000 \"xxxx\")))",
	        R"((count (clojure.string/join "," (repeat 300000 "xxxx"))))",
	        "(count (clojure.string/join (repeat 2000000 \"\")))",
	        R"((count (clojure.string/replace (apply str (repeat 1000 "x")) "x" (apply str (repeat 1000 "y")))))",
	        R"((count (clojure.string/replace (apply str (repeat 1000 "a")) "" (apply str (repeat 2000 "b")))))",
	        R"((count (clojure.string/split (apply str (repeat 400000 ",")) ",")))",
	        "(count (clojure.string/upper-case (apply str (repeat 400000 \"\xc3\x9f\"))))",
	        "(count (concat (vec (range 100000)) (vec (range 100000))))",
	        "(count (into #{} (range 1000000)))",
	        "(count (into {} (map (fn [i] [i i]) (range 1000000))))",
	        "(count (reduce conj #{} (range 1000000)))",
	        "(count (reduce (fn [m i] (assoc m i i)) {} (range 1000000)))",
	        "(count (mapcat (fn [_] (range 1000)) (range 10000)))",
	        "(count (pr-str (reduce (fn [a _] [a a]) 1 (range 40))))",
	        "(count (str (reduce (fn [a _] (list a)) 1 (range 100000))))",
	        "(count (sort (range 1000000)))",
	        "(count (frequencies (range 1000000)))",
	        "(count (group-by identity (range 1000000)))",
	        "(count (partition 1 (range 1000000)))",
	        "(count (flatten (repeat 1000000 [1 2])))",
	        "(count (keys (zipmap (range 1000000) (range 1000000))))",
	    }) {
		INFO(text);
		const lisp::LispError error = errorWithin(text);
		CHECK(error.exhausted());
		CHECK(error.message() == "out of memory: the budget for allocation ran out");
	}
	for(const char* text : {"(count (range 100000000))", "(count (vec (repeat 100000000 1)))",
	                        "(count (into [] (range 100000000)))", "(count (interpose 1 (range 10000000)))",
	                        "(= (reduce (fn [a _] [a a]) 1 (range 40)) (reduce (fn [a _] [a a]) 1 (range 40)))"}) {
		INFO(text);
		const lisp::LispError error = errorWithin(text);
		CHECK(error.exhausted());
		CHECK(error.message() == "the budget for work ran out");
	}
}

TEST_CASE("lisp_hostile_input sizes and indexes past any collection are refused, not allocated") {
	CHECK(errorOf("(assoc [] 1000000000 1)").message() == "\"assoc\": an index outside the vector");
	CHECK(errorOf("(subvec (vec (range 10)) 2 1000000000)").message() == "\"subvec\": an index outside the vector");
	CHECK(errorOf("(nth [1 2] 9223372036854775807)").message() == "\"nth\": an index outside the collection");
	CHECK(errorOf("(nth [1 2] -9223372036854775808)").message() == "\"nth\": an index outside the collection");
	for(const char* text : {"(subs \"abc\" 10)", "(subs \"abc\" 1 10)", "(subs \"abc\" 2 1)"})
		CHECK(errorOf(text).message() == "\"subs\": indexes outside the string");
	for(const char* text :
	    {R"((format "%100000000s" ""))", R"((format "%.100000000f" 1.0))", R"((format "%0100000000d" 1))"})
		CHECK(errorOf(text).message() == "format takes a width or a precision up to 1,000");
	CHECK(errorOf("(repeat -1 1)").message() == "\"repeat\" takes a count, a whole number 0 or more, then a value");
	CHECK(errorOf("(range 0 10 0)").message() == "\"range\": a step of zero never ends");
	for(const char* text : {"(bit-shift-left 1 64)", "(bit-shift-left 1 -1)"})
		CHECK(errorOf(text).message() == "\"bit-shift-left\" shifts by 0 to 63 places");
	CHECK(run("(get [1 2] 9223372036854775808)") == "nil");
	CHECK(run("(count (take 9223372036854775807 (range 3)))") == "3");
	CHECK(run("(count (drop -9223372036854775808 (range 3)))") == "3");
}

TEST_CASE("lisp_hostile_input a range is exact at the 64-bit limits and with a large step") {
	// Counted in floating point, the first was empty and the second one short
	CHECK(run("(range 9223372036854775800 9223372036854775807 3)") ==
	      "[9223372036854775800 9223372036854775803 9223372036854775806]");
	CHECK(run("(range 0 100000001 100000000)") == "[0 100000000]");
	CHECK(run("(range -9223372036854775801 -9223372036854775808 -3)") ==
	      "[-9223372036854775801 -9223372036854775804 -9223372036854775807]");
	// Counted in floating point, it had a second integer, past the end, wrapped round to the most negative
	CHECK(run("(range 9223372036854774785 9223372036854775807 1023)") == "[9223372036854774785]");
	CHECK(run("(range -9223372036854775808 9223372036854775807 9223372036854775807)") ==
	      "[-9223372036854775808 -1 9223372036854775806]");
	CHECK(run("(range 3)") == "[0 1 2]");
	CHECK(run("(range 3 0 -1)") == "[3 2 1]");
	CHECK(run("(range 0 3 -1)") == "[]");
	CHECK(run("(count (range 0 10 3))") == "4");
	CHECK(run("(count (range -9223372036854775807 9223372036854775807 4611686018427387904))") == "4");
}
