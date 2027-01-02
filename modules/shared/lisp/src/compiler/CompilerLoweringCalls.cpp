/// @file
/// The calls in a binding's form written as the expression machine's text (Compiler.hpp): a set's membership,
/// a member of a value, the language's own functions the expressions have under another name (`count` is `length`) and
/// the program's functions, called as `lisp('name', ...)`.

#include "compiler/Compiler.hpp"
#include "compiler/CompilerLoweringParts.hpp"

#include <affresco/notation/Lexer.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::lisp {

namespace {

/// The language's functions of one argument that an expression writes as an operator around it: `(inc x)`
/// is `(x + 1)`.
constexpr std::array<AroundOperator, 11> aroundFunctions{{{"inc", "(", " + 1)"},
                                                          {"dec", "(", " - 1)"},
                                                          {"nil?", "(", " == null)"},
                                                          {"some?", "(", " != null)"},
                                                          {"zero?", "(", " == 0)"},
                                                          {"pos?", "(", " > 0)"},
                                                          {"neg?", "(", " < 0)"},
                                                          {"even?", "((", " % 2) == 0)"},
                                                          {"odd?", "((", " % 2) != 0)"},
                                                          {"true?", "(", " == true)"},
                                                          {"false?", "(", " == false)"}}};

/// One of the language's functions that an expression has under its own name, with the same arguments.
struct SameFunction {
	std::string_view word;       ///< The language's word.
	std::string_view expression; ///< The expression's function.
	std::size_t fewest = 1;      ///< The fewest arguments.
	std::size_t most = 1;        ///< The most.
};

/// The language's functions an expression has under its own name, with the same arguments.
constexpr std::array<SameFunction, 18> sameFunctions{{{"count", "length", 1, 1},
                                                      {"range", "range", 1, 1},
                                                      {"sort", "sort", 1, 1},
                                                      {"distinct", "distinct", 1, 1},
                                                      {"concat", "concat", 1, 16},
                                                      {"merge", "merge", 1, 16},
                                                      {"keys", "keys", 1, 1},
                                                      {"vals", "values", 1, 1},
                                                      {"reverse", "reverse", 1, 1},
                                                      {"min", "min", 1, 16},
                                                      {"max", "max", 1, 16},
                                                      {"abs", "abs", 1, 1},
                                                      {"upper-case", "upper", 1, 1},
                                                      {"lower-case", "lower", 1, 1},
                                                      {"empty?", "empty", 1, 1},
                                                      {"clojure.string/trim", "trim", 1, 1},
                                                      {"clojure.string/split", "split", 2, 2},
                                                      {"clojure.string/includes?", "contains", 2, 2}}};

/// Tells whether a set's member is one an expression's list holds as the set does, `=` being `==` for it: nil,
/// a number, a text, a keyword (the text of its name) or a boolean.
/// @param member The member.
/// @return true if it is.
bool isConstantMember(const Value& member) {
	switch(member.kind()) {
	case Kind::Nil:
	case Kind::Boolean:
	case Kind::Integer:
	case Kind::Unsigned:
	case Kind::Float:
	case Kind::String:
	case Kind::Keyword:
		return true;
	default:
		return false;
	}
}

/// The members of a set the reader made, as an expression's list: `#{:a :b}` is `['a', 'b']`.
/// @param machine The machine, which writes each member.
/// @param set The form.
/// @param truthful Whether to leave out nil and `false`: called as a function, the set gives them, which are no truth.
/// @return The list's text, or nothing if the form isn't such a set, a member isn't a constant (isConstantMember()),
/// or no member is left.
std::optional<std::string> setListText(Machine& machine, const Value& set, bool truthful) {
	if(set.kind() != Kind::Set) return std::nullopt;
	std::string text = "[";
	for(std::size_t at = 0; at < set.count(); ++at) {
		const Value member = set.at(at);
		if(!isConstantMember(member)) return std::nullopt;
		if(truthful && !member.truthy()) continue; // nil and false
		if(text.size() > 1) text += ", ";
		text += expressionOfValue(machine, member);
	}
	if(text.size() == 1) return std::nullopt;
	return text + "]";
}

/// Tells whether a form is a set with a number among its members.
/// @param set The form.
/// @return true if it is.
bool holdsNumber(const Value& set) {
	return set.kind() == Kind::Set && std::ranges::any_of(std::views::iota(std::size_t{0}, set.count()),
	                                                      [&](std::size_t at) { return set.at(at).isNumber(); });
}

} // namespace

bool Compiler::lowerSetGiven(const Value& form, int depth, std::vector<BindingPart>& parts) {
	const std::string_view head = tableWord(calledName(form));
	// (some #{:a} xs) gives the member, which the expression's some doesn't: only its truth is the same
	const bool testing = std::ranges::contains(testingItemFunctions, head) && head != "find";
	if(form.count() != 3 || !(testing || (head == "some" && test_))) return false;
	const std::optional<std::string> members = setListText(machine_, form.at(1), true);
	if(!members) return false;
	parts.push_back({std::string(head == "every?" ? "every"
	                             : head == "some" ? "some"
	                                              : "filter") +
	                     "(",
	                 {},
	                 false,
	                 {},
	                 {}});
	lowerForm(form.at(2), depth + 1, parts);
	parts.push_back(
	    {(head == "remove" ? ", !(contains(" : ", contains(") + *members + ", it)" + (head == "remove" ? "))" : ")"),
		 {},
		 false,
		 {},
		 {}});
	return true;
}

bool Compiler::lowerSetMember(const Value& form, int depth, std::vector<BindingPart>& parts) {
	if(form.count() != 3 && form.count() != 2) return false;
	const bool called = form.count() == 2; // (#{:a} x), else (contains? #{:a} x)
	if(!called && tableWord(calledName(form)) != "contains?") return false;
	const Value set = form.at(called ? 0 : 1);
	// Called, the set gives its member: the expression's x where they are equal, but 1.0 is not 1, and false no truth
	const bool test = called && test_;
	const bool chosen = called && !test_;
	if(chosen && holdsNumber(set)) return false;
	const std::optional<std::string> members = setListText(machine_, set, test);
	if(!members) return false;
	writeSetMember(*members, form.at(called ? 1 : 2), chosen, depth, parts);
	return true;
}

void Compiler::writeSetMember(const std::string& members, const Value& value, bool chosen, int depth,
                              std::vector<BindingPart>& parts) {
	std::vector<BindingPart> written;
	lowerForm(value, depth + 1, written);
	if(!chosen) { // contains(L, x)
		parts.push_back({"contains(" + members + ", ", {}, false, {}, {}});
		parts.insert(parts.end(), written.begin(), written.end());
		parts.push_back({")", {}, false, {}, {}});
		return;
	}
	// x is written twice, so nested tests would double the text at each level: bounded as a let's names are
	if(2 * textSize(written) > maxBindingText) failTooLarge(value);
	parts.push_back({"(contains(" + members + ", ", {}, false, {}, {}}); // (contains(L, x) ? x : null)
	parts.insert(parts.end(), written.begin(), written.end());
	parts.push_back({") ? ", {}, false, {}, {}});
	parts.insert(parts.end(), written.begin(), written.end());
	parts.push_back({" : null)", {}, false, {}, {}});
}

bool Compiler::lowerMember(const Value& form, int depth, std::vector<BindingPart>& parts) {
	const std::string_view head = headWord(form);
	const std::size_t arguments = form.count() - 1;
	if((head == "get" && arguments == 2) || (head == "first" && arguments == 1)) { // x[k], x.k
		lowerForm(form.at(1), depth + 1, parts);
		if(head == "first") parts.push_back({"[0]", {}, false, {}, {}});
		else lowerKey(form.at(2), depth, parts);
		return true;
	}
	if(head == "get-in" && arguments == 2 && form.at(2).kind() == Kind::Vector) {
		lowerForm(form.at(1), depth + 1, parts);
		for(std::size_t at = 0; at < form.at(2).count(); ++at) lowerKey(form.at(2).at(at), depth, parts);
		return true;
	}
	return false;
}

bool Compiler::lowerLibrary(const Value& form, int depth, std::vector<BindingPart>& parts) {
	const std::string_view head = tableWord(calledName(form));
	const std::size_t arguments = form.count() - 1;
	if(lowerItemFunction(form, depth, parts) || lowerSetMember(form, depth, parts)) return true;
	// NOLINTNEXTLINE(readability-qualified-auto): std::array's iterator is a pointer only in some standard libraries
	if(const auto same = std::ranges::find(sameFunctions, head, &SameFunction::word);
	   same != sameFunctions.end() && arguments >= same->fewest && arguments <= same->most) {
		lowerList(form, depth, parts, std::string(same->expression) + "(", ", ");
		return true;
	}
	if(lowerMember(form, depth, parts)) return true;
	if(const AroundOperator* around = aroundOf(aroundFunctions, form, head)) {
		lowerList(form, depth, parts, std::string(around->open), "");
		parts.back().text = around->close;
		return true;
	}
	if(lowerReordered(form, head, depth, parts)) return true;
	if(head == "str" && arguments >= 1) {
		lowerStr(form, depth, parts);
		return true;
	}
	return false;
}

bool Compiler::lowerReordered(const Value& form, std::string_view head, int depth, std::vector<BindingPart>& parts) {
	const std::size_t arguments = form.count() - 1;
	if(head == "not-empty" && arguments == 1) { // (not-empty x) is (empty(x) ? null : x)
		std::vector<BindingPart> value;
		lowerForm(form.at(1), depth + 1, value);
		parts.push_back({"(empty(", {}, false, {}, {}});
		parts.insert(parts.end(), value.begin(), value.end());
		parts.push_back({") ? null : ", {}, false, {}, {}});
		parts.insert(parts.end(), value.begin(), value.end());
		parts.push_back({")", {}, false, {}, {}});
		return true;
	}
	if(head == "join" && arguments == 2) { // (join sep list) is join(list, sep)
		parts.push_back({"join(", {}, false, {}, {}});
		lowerForm(form.at(2), depth + 1, parts);
		parts.push_back({", ", {}, false, {}, {}});
		lowerForm(form.at(1), depth + 1, parts);
		parts.push_back({")", {}, false, {}, {}});
		return true;
	}
	return false;
}

bool Compiler::lowerCalledValue(const Value& form, int depth, std::vector<BindingPart>& parts) {
	if(form.count() != 2) return false;
	if(form.at(0).kind() == Kind::Keyword) { // (:title card) is card.title
		lowerForm(form.at(1), depth + 1, parts);
		lowerKey(form.at(0), depth, parts);
		return true;
	}
	return form.at(0).kind() == Kind::Set && lowerSetMember(form, depth, parts); // (#{:a} x)
}

void Compiler::lowerCall(const Value& form, int depth, std::vector<BindingPart>& parts) {
	if(lowerCalledValue(form, depth, parts)) return;
	const std::string_view written = headWord(form);
	if(written.empty()) fail(form, std::string(notAnExpression)); // ((fn ...) x)
	// An item's name the binding writes, or a local's
	const bool bound = isItemOrLocal(written);
	const std::string_view head = calledName(form);
	const Global* global = bound ? nullptr : machine_.findGlobal(head);
	if(!bound && lowerBuiltIn(form, global, depth, parts)) return;
	if(isSpecial(head) || bound) fail(form, std::string(notAnExpression));
	if(global && global->state != Global::State::Undefined) {
		for(std::size_t at = 1; at < form.count(); ++at) // no expression holds a function to give it
			if(headWord(expanded(form.at(at))) == "fn")
				fail(form.at(at), "a binding can't give a function to \"" + notation::Lexer::excerpt(head) +
				                      "\": define a function for this");
		lowerList(form, depth, parts, "lisp(" + expressionText(head) + (form.count() > 1 ? ", " : ""), ", ");
		return;
	}
	lowerOwnFunction(form, depth, parts);
}

bool Compiler::lowerBuiltIn(const Value& form, const Global* global, int depth, std::vector<BindingPart>& parts) {
	const bool defined = global && global->state != Global::State::Undefined;
	// A program's own function of that name isn't the expression's operator
	if(!isSpecial(calledName(form)) && !(defined && global->library)) return false;
	return lowerOperator(form, depth, parts) || (defined && lowerLibrary(form, depth, parts));
}

void Compiler::lowerOwnFunction(const Value& form, int depth, std::vector<BindingPart>& parts) {
	const std::string_view head = headWord(form);
	if(!isPlainName(head))
		fail(form, "nothing defines \"" + notation::Lexer::excerpt(head) + "\", and no expression can call it");
	// (groupBy :status xs): one on each item written function first, as Clojure's are, takes the list first
	if(form.count() == 3 && lowerItemFunction(form, depth, parts)) return;
	// An expression's own function: one on each item takes a function whose parameters are named as it names them
	parts.push_back({std::string(head) + "(", {}, false, {}, {}});
	for(std::size_t at = 1; at < form.count(); ++at) {
		if(at != 1) parts.push_back({", ", {}, false, {}, {}});
		const Value item = form.at(at);
		if(!isItemFunction(item)) {
			lowerForm(item, depth + 1, parts);
			continue;
		}
		std::vector<std::string_view> names;
		for(std::size_t name = 0; name < item.at(1).count(); ++name) {
			const std::string_view word = item.at(1).at(name).kind() == Kind::Symbol ? item.at(1).at(name).text() : "";
			if(word != "it" && word != "index" && word != "acc")
				fail(item, "a function given to an expression's own function names its parameters it, index or acc");
			names.push_back(word);
		}
		lowerFunctionBody(item, names, depth, parts);
	}
	parts.push_back({")", {}, false, {}, {}});
}

} // namespace affresco::lisp
