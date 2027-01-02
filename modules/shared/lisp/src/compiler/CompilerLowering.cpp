/// @file
/// A binding's form written as the expression machine's text (Compiler.hpp): operators, the language's own
/// functions the expressions have under another name (`count` is `length`, `(:title card)` is `card.title`), and the
/// functions on each item (`(filter (fn [x] ...) list)` is `filter(list, ...)`, the item named `it`), so that a binding
/// runs at an expression's speed. What it can't write is a call of the program's function, `lisp('name', ...)`.

#include "compiler/Compiler.hpp"
#include "compiler/CompilerLoweringParts.hpp"

#include <affresco/notation/Lexer.hpp>

#include <algorithm>
#include <array>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::lisp {

namespace {

/// An operator of the language that an expression writes the same way.
struct InfixOperator {
	std::string_view word;       ///< The language's word.
	std::string_view expression; ///< What an expression writes.
	std::size_t fewest = 2;      ///< The fewest operands it takes as an operator.
	std::size_t most = 2;        ///< The most.
};

/// The language's operators an expression has. Another count of operands is a call of the language's function.
constexpr std::array<InfixOperator, 14> infixOperators{{{"=", "==", 2, 2},
                                                        {"not=", "!=", 2, 2},
                                                        {"<", "<", 2, 2},
                                                        {">", ">", 2, 2},
                                                        {"<=", "<=", 2, 2},
                                                        {">=", ">=", 2, 2},
                                                        {"+", "+", 2, 16},
                                                        {"-", "-", 2, 16},
                                                        {"*", "*", 2, 16},
                                                        {"/", "/", 2, 2},
                                                        {"mod", "%", 2, 2},
                                                        {"and", "&&", 1, 16},
                                                        {"or", "||", 1, 16},
                                                        {"or-else", "??", 2, 16}}};

/// The language's operators of one operand an expression has, written around it: `(not x)` is `!(x)`.
constexpr std::array<AroundOperator, 3> aroundOperators{{{"not", "!(", ")"},
                                                         {"truthy?", "!(!(", "))"}, // an expression's own truth
                                                         {"-", "-(", ")"}}};

/// Tells whether a call is `(sort-by f > list)`, which sorts from the greatest.
/// @param form The call.
/// @return true if it is.
bool isDescendingSort(const Value& form) {
	return headWord(form) == "sort-by" && form.count() == 4 && form.at(2).kind() == Kind::Symbol &&
	       form.at(2).text() == ">";
}

/// The functions of `clojure.string` the language also has bare, lowered as those. Not `join`: on nil the
/// function gives "", the expression an error (reference/bindings.md).
constexpr std::array<std::string_view, 2> sameAsBare = {"lower-case", "upper-case"};

/// A function on each item, and what its function is given, in order: `(reduce (fn [acc x] ...) init list)`.
struct ItemFunction {
	std::string_view word;                 ///< The language's word.
	std::string_view expression;           ///< The expression's function.
	std::array<std::string_view, 2> names; ///< What the expression calls the function's parameters.
	std::size_t parameters = 1;            ///< How many the function takes.
};

/// The functions on each item an expression has, and what it calls their function's parameters.
constexpr std::array<ItemFunction, 9> itemFunctions{{{"filter", "filter", {"it", "index"}, 2},
                                                     {"remove", "filter", {"it", "index"}, 2},
                                                     {"map", "map", {"it", "index"}, 2},
                                                     {"map-indexed", "map", {"index", "it"}, 2},
                                                     {"find", "find", {"it", "index"}, 2},
                                                     {"some", "some", {"it", "index"}, 2},
                                                     {"every?", "every", {"it", "index"}, 2},
                                                     {"sort-by", "sort", {"it", "index"}, 2},
                                                     {"groupBy", "groupBy", {"it", "index"}, 2}}};

/// Writes the members of a path after its first word: `.name`, `[0]`, `['my-key']`.
/// @param members The dotted members, without the first word.
/// @return The text.
std::string membersText(std::string_view members) {
	std::string text;
	std::size_t at = 0;
	while(at <= members.size() && !members.empty()) {
		const std::size_t end = std::min(members.find('.', at), members.size());
		const std::string_view segment = members.substr(at, end - at);
		if(!segment.empty() && std::ranges::all_of(segment, [](char c) { return c >= '0' && c <= '9'; }))
			text.append("[").append(segment).append("]");
		else if(isPlainName(segment)) text.append(".").append(segment);
		else text.append("[").append(expressionText(segment)).append("]");
		at = end + 1;
	}
	return text;
}

/// What a value the build works out counts for in that text: its own text is known only at the build.
constexpr std::size_t workedPartSize = 16;

/// Tells whether a character may stand outside brackets and quotes in one term.
/// @param c The character.
/// @return true for a letter, a digit, `_` or `.`.
bool isTermCharacter(char c) { return isPlainName(std::string_view(&c, 1)) || (c >= '0' && c <= '9') || c == '.'; }

/// How a character changes the depth of brackets.
/// @param c The character.
/// @return 1 for an opening bracket, -1 for a closing one, else 0.
constexpr int bracketStep(char c) noexcept {
	if(c == '(' || c == '[' || c == '{') return 1;
	return c == ')' || c == ']' || c == '}' ? -1 : 0;
}

/// Tells whether an expression's text is one term, which nothing around it can split: a path
/// (`state.user.name`, `it.cards[0]`), a call (`length(xs)`), a group (`(a + b)`), a text, a list or an object.
/// @param text The text.
/// @return true if it is: nothing outside brackets and quotes but letters, digits, `_` and `.`.
bool isOneTerm(std::string_view text) {
	int depth = 0;
	char quote = 0;
	for(std::size_t at = 0; at < text.size(); ++at) {
		const char c = text[at];
		if(quote) {
			if(c == '\\') ++at;
			else if(c == quote) quote = 0;
		} else if(c == '\'' || c == '"') {
			quote = c;
		} else if(const int step = bracketStep(c); step != 0) {
			depth += step;
		} else if(depth == 0 && !isTermCharacter(c)) {
			return false;
		}
	}
	return !text.empty() && depth == 0 && quote == 0;
}

/// The bit of what an expression calls a function's parameter (Compiler::Rename::uses).
/// @param name `it`, `index` or `acc`.
/// @return Its bit, or 0.
constexpr unsigned itemBit(std::string_view name) noexcept {
	if(name == "it") return 1U;
	if(name == "index") return 2U;
	return name == "acc" ? 4U : 0U;
}

/// Sets the flag of a test for the form being written, and puts it back once that form is written or fails.
class TestScope {
public:
	/// Sets it.
	/// @param flag The compiler's flag, which outlives this.
	/// @param test Its value for the form.
	TestScope(bool& flag, bool test) noexcept : flag_(flag), outer_(std::exchange(flag, test)) {}
	TestScope(const TestScope&) = delete;
	TestScope& operator=(const TestScope&) = delete;
	TestScope(TestScope&&) = delete;
	TestScope& operator=(TestScope&&) = delete;
	/// Puts it back.
	~TestScope() { flag_ = outer_; }

private:
	bool& flag_; ///< See the constructor.
	bool outer_; ///< What it was.
};

} // namespace

bool isItemFunction(const Value& item) {
	return headWord(item) == "fn" && item.count() >= 2 && item.at(1).kind() == Kind::Vector;
}

std::string_view tableWord(std::string_view called) {
	constexpr std::string_view strings = "clojure.string/";
	if(called.starts_with(strings) && std::ranges::contains(sameAsBare, called.substr(strings.size())))
		return called.substr(strings.size());
	return called;
}

const AroundOperator* aroundOf(std::span<const AroundOperator> table, const Value& form, std::string_view head) {
	if(form.count() != 2) return nullptr;
	if(head.empty()) head = headWord(form);
	const auto found = std::ranges::find(table, head, &AroundOperator::word);
	return found == table.end() ? nullptr : &*found;
}

bool isPlainName(std::string_view word) {
	const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
	return !word.empty() && letter(word.front()) &&
	       std::ranges::all_of(word, [&](char c) { return letter(c) || (c >= '0' && c <= '9'); });
}

std::string pathExpression(std::string_view word) {
	if(word.starts_with('(')) return std::string(word); // an expression a view was given (Compiler::compileLiveName())
	const std::size_t dot = word.find('.');
	const std::string_view first = word.substr(0, dot);
	const std::string text = isPlainName(first) ? std::string(first) : "[" + expressionText(first) + "]";
	return text + (dot == std::string_view::npos ? "" : membersText(word.substr(dot + 1)));
}

void Compiler::lowerForm(const Value& written, int depth, std::vector<BindingPart>& parts, bool test) {
	const TestScope scope(test_, test);
	const Value form = written.kind() == Kind::List ? expanded(written) : written;
	if(depth > maxCompileDepth)
		fail(form, "nested too deeply to compile, more than " + std::to_string(maxCompileDepth) + " levels");
	if(headWord(form) == "throw") // as a case or a condp with no default has, when nothing matches
		fail(form, "a binding can't throw: give a value for when nothing matches, or define a function for this");
	if(!isLive(form, depth)) {
		addWorkedPart(form, depth, parts);
		return;
	}
	if(form.kind() == Kind::Symbol) {
		lowerWord(form, depth, parts);
	} else if(form.kind() == Kind::List) {
		lowerCall(form, depth, parts);
	} else if(form.kind() == Kind::Vector) {
		parts.push_back({"[", {}, false, {}, {}});
		for(std::size_t at = 0; at < form.count(); ++at) {
			if(at != 0) parts.push_back({", ", {}, false, {}, {}});
			lowerForm(form.at(at), depth + 1, parts);
		}
		parts.push_back({"]", {}, false, {}, {}});
	} else {
		parts.push_back({"{", {}, false, {}, {}});
		for(std::size_t at = 0; at < form.count(); ++at) {
			parts.push_back({(at != 0 ? ", " : "") + expressionText(form.keyAt(at)) + ": ", {}, false, {}, {}});
			lowerForm(form.valueAt(at), depth + 1, parts);
		}
		parts.push_back({"}", {}, false, {}, {}});
	}
}

void Compiler::lowerWord(const Value& word, int depth, std::vector<BindingPart>& parts) {
	const std::string_view text = word.text();
	const std::size_t dot = text.find('.');
	const std::string_view head = text.substr(0, dot);
	const std::string members = dot == std::string_view::npos ? "" : membersText(text.substr(dot + 1));
	if(const auto renamed = std::ranges::find(renames_ | std::views::reverse, head, &Rename::name);
	   renamed != (renames_ | std::views::reverse).end()) {
		if(renamed->hidden && !renamed->as.empty())
			fail(word, "a function inside another, in a binding, can't use the outer one's \"" +
			               notation::Lexer::excerpt(head) + "\": define a function for this");
		if(renamed->hidden)
			fail(word, "a function in a binding can't use \"" + notation::Lexer::excerpt(head) +
			               "\", whose value reads the item of a function around it: define a function for this");
		if(!renamed->as.empty()) {
			itemsRead_ |= itemBit(renamed->as);
			parts.push_back({renamed->as + members, {}, false, {}, {}});
			return;
		}
		substituted_ += renamed->size; // a let's name: its value, written again
		if(substituted_ > maxBindingText) failTooLarge(word);
		itemsRead_ |= renamed->uses;
		parts.insert(parts.end(), renamed->parts.begin(), renamed->parts.end());
		if(!members.empty()) parts.push_back({members, {}, false, {}, {}});
		return;
	}
	if(isLocalWord(head)) { // its value, or the name of the running app it holds
		addWorkedPart(machine_.heap.symbol(head, word.place()), depth, parts);
		if(!members.empty()) parts.push_back({members, {}, false, {}, {}});
		return;
	}
	parts.push_back({pathExpression(text), {}, false, {}, {}});
}

void Compiler::lowerList(const Value& form, int depth, std::vector<BindingPart>& parts, const std::string& open,
                         const std::string& separator, bool tests) {
	parts.push_back({open, {}, false, {}, {}});
	for(std::size_t at = 1; at < form.count(); ++at) {
		if(at != 1) parts.push_back({separator, {}, false, {}, {}});
		lowerForm(form.at(at), depth + 1, parts, tests);
	}
	parts.push_back({")", {}, false, {}, {}});
}

bool Compiler::lowerIf(const Value& form, int depth, std::vector<BindingPart>& parts) {
	const std::string_view head = headWord(form);
	const std::size_t operands = form.count() - 1;
	if((head != "if" || (operands != 2 && operands != 3)) && (head != "when" || operands != 2)) return false;
	parts.push_back({"(", {}, false, {}, {}});
	lowerForm(form.at(1), depth + 1, parts, true);
	parts.push_back({" ? ", {}, false, {}, {}});
	lowerForm(form.at(2), depth + 1, parts);
	parts.push_back({" : ", {}, false, {}, {}});
	if(operands == 3) lowerForm(form.at(3), depth + 1, parts);
	else parts.push_back({"null", {}, false, {}, {}});
	parts.push_back({")", {}, false, {}, {}});
	return true;
}

bool Compiler::lowerCond(const Value& form, int depth, std::vector<BindingPart>& parts) {
	const std::size_t operands = form.count() - 1;
	if(headWord(form) != "cond" || operands < 2 || operands % 2 != 0) return false;
	// (cond a x b y :else z): a ? x : (b ? y : z)
	std::size_t closing = 0;
	for(std::size_t at = 1; at < form.count(); at += 2) {
		const bool last = at + 2 >= form.count();
		if(last && form.at(at).kind() == Kind::Keyword) {
			lowerForm(form.at(at + 1), depth + 1, parts);
			break;
		}
		parts.push_back({"(", {}, false, {}, {}});
		lowerForm(form.at(at), depth + 1, parts, true);
		parts.push_back({" ? ", {}, false, {}, {}});
		lowerForm(form.at(at + 1), depth + 1, parts);
		parts.push_back({" : ", {}, false, {}, {}});
		++closing;
		if(last) parts.push_back({"null", {}, false, {}, {}});
	}
	parts.push_back({std::string(closing, ')'), {}, false, {}, {}});
	return true;
}

bool Compiler::standsAlone(const std::vector<BindingPart>& parts) {
	std::string text;
	for(const BindingPart& part : parts) {
		if(!part.worked) text += part.text;
		else if(part.locals.empty() || standsAlone(part.inner)) text += "(0)"; // a value of the build: one term
		else return false; // or, holding a name of the running app, its text
	}
	return isOneTerm(text);
}

std::size_t Compiler::textSize(const std::vector<BindingPart>& parts) {
	std::size_t size = 0;
	for(const BindingPart& part : parts) size += part.worked ? workedPartSize + textSize(part.inner) : part.text.size();
	return size;
}

bool Compiler::lowerLet(const Value& form, int depth, std::vector<BindingPart>& parts) {
	if(headWord(form) != "let") return false;
	if(form.count() != 3) fail(form, std::string(notAnExpression)); // a binding is one value
	const Value pairs = form.at(1);
	if(pairs.kind() != Kind::Vector || pairs.count() % 2 != 0)
		fail(pairs, "expected a vector of names and values, in pairs");
	const std::size_t before = renames_.size();
	for(std::size_t at = 0; at < pairs.count(); at += 2) { // each value sees the names before it
		if(pairs.at(at).kind() != Kind::Symbol || pairs.at(at).text() == "&")
			fail(pairs.at(at), "a let in a binding names plain values: define a function for a pattern");
		Rename name{pairs.at(at).text(), ""};
		// What the value reads counts only where the name is written (lowerWord())
		const unsigned read = std::exchange(itemsRead_, 0U);
		lowerForm(pairs.at(at + 1), depth + 1, name.parts);
		name.uses = std::exchange(itemsRead_, read);
		if(!standsAlone(name.parts)) {
			name.parts.insert(name.parts.begin(), {"(", {}, false, {}, {}});
			name.parts.push_back({")", {}, false, {}, {}});
		}
		name.size = textSize(name.parts);
		renames_.push_back(std::move(name));
	}
	lowerForm(form.at(2), depth + 1, parts);
	renames_.resize(before);
	return true;
}

void Compiler::checkLetText(const Value& form, const std::vector<BindingPart>& parts) const {
	if(substituted_ > 0 && textSize(parts) > maxBindingText) failTooLarge(form);
}

void Compiler::failTooLarge(const Value& form) const {
	fail(form, "this binding is too large as an expression: define a function for it");
}

bool Compiler::lowerOperator(const Value& form, int depth, std::vector<BindingPart>& parts) {
	if(lowerLet(form, depth, parts) || lowerIf(form, depth, parts) || lowerCond(form, depth, parts)) return true;
	if(const AroundOperator* around = aroundOf(aroundOperators, form)) {
		lowerList(form, depth, parts, std::string(around->open), "", around->word != "-"); // not and truthy? test
		parts.back().text = around->close;
		return true;
	}
	const std::string_view head = headWord(form);
	const std::size_t operands = form.count() - 1;
	// NOLINTNEXTLINE(readability-qualified-auto): std::array's iterator is a pointer only in some standard libraries
	const auto infix = std::ranges::find(infixOperators, head, &InfixOperator::word);
	if(infix == infixOperators.end() || operands < infix->fewest || operands > infix->most) return false;
	// (if (and a b) ...) tests a and b; (str (or a b)) gives one of them
	lowerList(form, depth, parts, "(", " " + std::string(infix->expression) + " ",
	          test_ && (head == "and" || head == "or"));
	return true;
}

void Compiler::lowerKey(const Value& key, int depth, std::vector<BindingPart>& parts) {
	if((key.kind() == Kind::Keyword || key.kind() == Kind::String) && isPlainName(key.text())) {
		parts.push_back({"." + std::string(key.text()), {}, false, {}, {}});
		return;
	}
	parts.push_back({"[", {}, false, {}, {}});
	if(key.kind() == Kind::Keyword) parts.push_back({expressionText(key.text()), {}, false, {}, {}});
	else lowerForm(key, depth + 1, parts);
	parts.push_back({"]", {}, false, {}, {}});
}

void Compiler::lowerStr(const Value& form, int depth, std::vector<BindingPart>& parts) {
	parts.push_back({"(", {}, false, {}, {}});
	// '+' joins text once one side is text: one of the first two being written as text says so
	const bool text = (form.count() > 1 && form.at(1).kind() == Kind::String) ||
	                  (form.count() > 2 && form.at(2).kind() == Kind::String);
	if(!text) parts.push_back({form.count() > 1 ? "'' + " : "''", {}, false, {}, {}});
	for(std::size_t at = 1; at < form.count(); ++at) {
		if(at != 1) parts.push_back({" + ", {}, false, {}, {}});
		lowerForm(form.at(at), depth + 1, parts);
	}
	parts.push_back({")", {}, false, {}, {}});
}

void Compiler::lowerFunctionBody(const Value& function, std::span<const std::string_view> names, int depth,
                                 std::vector<BindingPart>& parts, bool test) {
	const Value params = function.at(1);
	if(function.count() != 3 || params.count() == 0 || params.count() > names.size() ||
	   std::ranges::any_of(std::views::iota(std::size_t{0}, params.count()),
	                       [&](std::size_t at) { return params.at(at).kind() != Kind::Symbol; }))
		fail(function, "a function in a binding takes 1 to " + std::to_string(names.size()) +
		                   " plain parameters and has one form: define a function for more");
	const std::size_t before = renames_.size();
	std::vector<bool> hidden; // an outer item named as one of this function's is out of reach inside it
	unsigned bits = 0;
	for(const std::string_view name : names) bits |= itemBit(name); // all an expression's function gives, named or not
	for(Rename& outer : renames_) {
		hidden.push_back(outer.hidden);
		// A let's name too, when its value reads an item this function names again
		if((outer.as.empty() ? outer.uses : itemBit(outer.as)) & bits) outer.hidden = true;
	}
	for(std::size_t at = 0; at < params.count(); ++at)
		renames_.push_back({params.at(at).text(), std::string(names[at])});
	// A text written alone is a field's name to groupBy, distinct and sort (`groupBy(xs, 'status')`): a function that
	// gives the same text for every item is a call, which they evaluate for each
	const Value body = function.at(2);
	const bool constantText = body.kind() == Kind::String || body.kind() == Kind::Keyword;
	if(constantText) parts.push_back({"coalesce(", {}, false, {}, {}});
	lowerForm(body, depth + 1, parts, test);
	if(constantText) parts.push_back({")", {}, false, {}, {}});
	renames_.resize(before);
	for(std::size_t at = 0; at < before; ++at) renames_[at].hidden = hidden[at];
}

bool Compiler::lowerReduce(const Value& form, int depth, std::vector<BindingPart>& parts) {
	if(tableWord(calledName(form)) != "reduce" || form.count() != 4 || !isItemFunction(form.at(1))) return false;
	parts.push_back({"reduce(", {}, false, {}, {}});
	lowerForm(form.at(3), depth + 1, parts);
	parts.push_back({", ", {}, false, {}, {}});
	const std::array<std::string_view, 2> names = {"acc", "it"};
	lowerFunctionBody(form.at(1), names, depth, parts);
	parts.push_back({", ", {}, false, {}, {}});
	lowerForm(form.at(2), depth + 1, parts);
	parts.push_back({")", {}, false, {}, {}});
	return true;
}

namespace {

/// Tells whether a call of a function on each item has the shape a binding writes: a list after the function,
/// or `(sort-by f > list)`, and the function a keyword or `(fn [params] ...)`.
/// @param form The call.
/// @param function Its function, as a binding writes it.
/// @param keyword Whether its function is a keyword that looks the item's member up.
/// @param descending Whether it is `(sort-by f > list)`.
/// @return true if it has.
bool hasItemFunctionShape(const Value& form, const Value& function, bool keyword, bool descending) {
	return (form.count() == 3 || descending) && (keyword || isItemFunction(function));
}

/// The text that closes a call of a function on each item.
/// @param head The function's word.
/// @param descending Whether it is `(sort-by f > list)`, which sorts from the greatest.
/// @return The text.
std::string_view itemFunctionEnd(std::string_view head, bool descending) {
	if(head == "remove") return "))";
	return descending ? ", 'desc')" : ")";
}

} // namespace

Value Compiler::writtenItemFunction(const Value& function) {
	if(function.kind() != Kind::Symbol || isBindingName(function.text())) return function;
	const std::string_view name = function.text();
	if(!namesFunction(machine_.findGlobal(name))) return function;
	Heap& heap = machine_.heap;
	const Place place = function.place();
	const Value item = heap.symbol("it", place);
	return heap.sequence(Kind::List,
	                     {heap.symbol("fn", place), heap.sequence(Kind::Vector, {item}, place),
	                      heap.sequence(Kind::List, {function, item}, place)},
	                     place);
}

bool Compiler::lowerItemFunction(const Value& form, int depth, std::vector<BindingPart>& parts) {
	if(lowerSetGiven(form, depth, parts) || lowerReduce(form, depth, parts)) return true;
	const std::string_view head = tableWord(calledName(form));
	// NOLINTNEXTLINE(readability-qualified-auto): std::array's iterator is a pointer only in some standard libraries
	const auto found = std::ranges::find(itemFunctions, head, &ItemFunction::word);
	const bool descending = isDescendingSort(form);
	// A keyword is the function that looks it up, as in Clojure: (sort-by :d xs) is sort(xs, it.d)
	const bool keyword = form.at(1).kind() == Kind::Keyword && head != "map-indexed";
	if(found == itemFunctions.end()) return false;
	const Value function = head == "map-indexed" ? form.at(1) : writtenItemFunction(form.at(1));
	if(!hasItemFunctionShape(form, function, keyword, descending)) return false;
	parts.push_back({std::string(found->expression) + "(", {}, false, {}, {}});
	lowerForm(form.at(form.count() - 1), depth + 1, parts);
	parts.push_back({head == "remove" ? ", !(" : ", ", {}, false, {}, {}});
	if(keyword) {
		parts.push_back({"it", {}, false, {}, {}});
		lowerKey(form.at(1), depth, parts);
	} else {
		const bool test = std::ranges::contains(testingItemFunctions, head) || (head == "some" && test_);
		lowerFunctionBody(function, std::span(found->names).first(found->parameters), depth, parts, test);
	}
	parts.push_back({std::string(itemFunctionEnd(head, descending)), {}, false, {}, {}});
	return true;
}

} // namespace affresco::lisp
