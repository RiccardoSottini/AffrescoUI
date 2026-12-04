/// @file
/// @brief `affrescoui lisp-binding`: an expression's text (`{{state.view == 'board'}}`, or a text with values in it)
/// written as the Lisp form a program writes for it (`~(= state.view "board")`), and `--prove`, which translates every
/// such text in some JSON files, builds each form back to a binding as a program does, and compares the two parsed
/// trees (SCREEN_FORMAT.md, "Writing an app as a program").

#include "Cli.hpp"

#include "ExpressionFunctions.hpp"
#include "ExpressionMachine.hpp"
#include "ExpressionParser.hpp"

#include <affresco/format/Evaluate.hpp>
#include <affresco/lisp/Interpreter.hpp>
#include <affresco/lisp/Program.hpp>
#include <affresco/notation/Words.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace affresco::cli {

namespace {

/// @brief What can't be written as a Lisp form, and why.
class Untranslatable : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

/// @brief An expression's operator and the language's word for it.
struct Operator {
	std::string_view name; ///< The operator: "$equals".
	std::string_view word; ///< The language's word: "=".
};

/// @brief The operators written as a call of the language's word, operands in order.
constexpr std::array<Operator, 13> operators{{{"$equals", "="},
                                              {"$notEquals", "not="},
                                              {"$less", "<"},
                                              {"$greater", ">"},
                                              {"$lessOrEqual", "<="},
                                              {"$greaterOrEqual", ">="},
                                              {"$multiply", "*"},
                                              {"$divide", "/"},
                                              {"$mod", "mod"},
                                              {"$and", "and"},
                                              {"$or", "or"},
                                              {"$coalesce", "or-else"},
                                              {"$not", "not"}}};

/// @brief The expression's functions the language has under another name, with the same arguments.
constexpr std::array<std::pair<std::string_view, std::string_view>, 5> renamed{
    {{"length", "count"}, {"values", "vals"}, {"upper", "upper-case"}, {"lower", "lower-case"}, {"empty", "empty?"}}};

/// @brief Tells whether a name is a plain word an expression and the language both read the same way.
/// @param name The name.
/// @return true if it is.
bool isPlainKey(std::string_view name) {
	const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
	return !name.empty() && letter(name.front()) &&
	       std::ranges::all_of(name, [&](char c) { return letter(c) || (c >= '0' && c <= '9'); });
}

/// @brief Tells whether a name is one an item function gives its function: `it`, `index` or `acc`.
/// @param name The name.
/// @return true if it is.
bool isItemName(std::string_view name) { return name == "it" || name == "index" || name == "acc"; }

/// @brief Writes an operator tree (ExpressionParser.hpp) as a Lisp form.
class Translator {
public:
	/// @brief Prepares to translate.
	/// @param language A fresh interpreter: what the language defines, which a path can't be named.
	explicit Translator(lisp::Interpreter& language) : language_(language) {}

	/// @brief Writes a tree.
	/// @param tree The tree.
	/// @return The form's text.
	/// @throws Untranslatable If it can't.
	std::string form(const json& tree) {
		if(!tree.is_object()) return literal(tree);
		if(tree.size() != 1 || !tree.begin().key().starts_with('$')) throw Untranslatable("not an operator tree");
		const auto only = tree.begin(); // held: a reference into a temporary iterator would dangle
		const std::string& name = only.key();
		const json& arguments = only.value();
		if(const Writer writer = writerOf(name)) return (this->*writer)(arguments);
		if((name == "$equals" || name == "$notEquals") && arguments.size() == 2 && arguments[1].is_null())
			return std::string(name == "$equals" ? "(nil? " : "(some? ") + form(arguments[0]) + ")";
		// std::array's iterator is a pointer only in some standard libraries
		// NOLINTNEXTLINE(readability-qualified-auto)
		if(const auto found = std::ranges::find(operators, name, &Operator::name); found != operators.end())
			return call(found->word, name == "$not" ? json::array({arguments}) : arguments);
		return function(name.substr(1), arguments);
	}

	/// @brief The names a path starts with that the language has too: they read the running app only as a local's,
	/// a `repeat`'s item or a component's parameter, which hides the language's.
	/// @return Them.
	[[nodiscard]] const std::set<std::string>& localNames() const noexcept { return localNames_; }

	/// @brief Tells whether a word is a special form or a definition's, which no local can hide.
	/// @param word The word.
	/// @return true if it is.
	static bool isForm(std::string_view word) {
		static const std::set<std::string_view> forms = {"quote",
		                                                 "backquote",
		                                                 "if",
		                                                 "do",
		                                                 "when",
		                                                 "cond",
		                                                 "and",
		                                                 "or",
		                                                 "let",
		                                                 "loop",
		                                                 "recur",
		                                                 "fn",
		                                                 "try",
		                                                 "throw",
		                                                 "catch",
		                                                 "unquote",
		                                                 "unquote-splicing",
		                                                 "def",
		                                                 "defn",
		                                                 "defmacro",
		                                                 "defscreen",
		                                                 "defcommand",
		                                                 "defkey",
		                                                 "defcustom",
		                                                 "defhook",
		                                                 "add-hook",
		                                                 "remove-hook",
		                                                 "advice",
		                                                 "defview",
		                                                 "defcomponent",
		                                                 "defstate",
		                                                 "defcomputed",
		                                                 "defstyle",
		                                                 "defmenu",
		                                                 "deftokens",
		                                                 "include",
		                                                 "repeat"};
		return forms.contains(word);
	}

	/// @brief The names of the program's functions the text calls through `lisp(...)`.
	/// @return Them.
	[[nodiscard]] const std::set<std::string>& programNames() const noexcept { return programNames_; }

private:
	/// @brief A member that writes one operator's tree, given its arguments.
	using Writer = std::string (Translator::*)(const json&);

	/// @brief The member that writes an operator the language has a form of its own for.
	/// @param name The operator: "$get".
	/// @return It, or nullptr for an operator written as a call.
	static Writer writerOf(std::string_view name) {
		static constexpr std::array<std::pair<std::string_view, Writer>, 7> writers{
		    {{"$value", &Translator::literal},
			 {"$get", &Translator::path},
			 {"$object", &Translator::object},
			 {"$if", &Translator::conditional},
			 {"$add", &Translator::add},
			 {"$subtract", &Translator::subtract},
			 {"$lisp", &Translator::programCall}}};
		// std::array's iterator is a pointer only in some standard libraries
		// NOLINTNEXTLINE(readability-qualified-auto)
		const auto found = std::ranges::find(writers, name, &std::pair<std::string_view, Writer>::first);
		return found == writers.end() ? nullptr : found->second;
	}

	/// @brief `-`: `(- x)` for `0 - x`, else `(- a b ...)`.
	/// @param arguments The operands.
	/// @return The form.
	std::string subtract(const json& arguments) {
		return arguments.size() == 2 && arguments[0] == 0 ? "(- " + form(arguments[1]) + ")" : call("-", arguments);
	}

	/// @brief A literal: text, a number, true, false, nil, or a list.
	/// @param value The value.
	/// @return Its form.
	std::string literal(const json& value) {
		if(value.is_null()) return "nil";
		if(value.is_array()) {
			std::string text = "[";
			for(const json& item : value) text.append(text.size() > 1 ? " " : "").append(form(item));
			return text + "]";
		}
		if(value.is_object()) throw Untranslatable("an object where a value was expected");
		if(value.is_number_float()) { // 0.000001, not 1e-06
			std::array<char, 400> digits{};
			const auto end = std::to_chars(digits.data(), digits.data() + digits.size(), value.get<double>(),
			                               std::chars_format::fixed);
			const std::string text(digits.data(), end.ptr);
			return text.contains('.') ? text : text + ".0";
		}
		return value.dump(-1, ' ', false, json::error_handler_t::replace);
	}

	/// @brief `(word a b ...)`.
	/// @param word The head.
	/// @param arguments The operands.
	/// @return The form.
	std::string call(std::string_view word, const json& arguments) {
		std::string text = "(" + std::string(word);
		for(const json& argument : arguments) text.append(" ").append(form(argument));
		return text + ")";
	}

	/// @brief A path: `state.items`, `(get state.items state.at)`, `(get-in x [a :b c])`.
	/// @param keys Its root, then its keys.
	/// @return The form.
	std::string path(const json& keys) {
		if(keys.empty()) throw Untranslatable("an empty path");
		std::string base = keys[0].is_string() ? rootName(keys[0].get_ref<const std::string&>()) : form(keys[0]);
		bool word = keys[0].is_string();
		std::vector<std::string> rest;
		for(std::size_t at = 1; at < keys.size(); ++at) {
			const json& key = keys[at];
			if(word && rest.empty() && dotted(key, base)) continue;
			word = false;
			rest.push_back(key.is_string() ? keyword(key.get_ref<const std::string&>()) : form(key));
		}
		return access(base, rest);
	}

	/// @brief A path's root name, checked: a name the language has too is noted as a local.
	/// @param root The name.
	/// @return It.
	/// @throws Untranslatable If it isn't a plain word, or is a form of the language.
	std::string rootName(const std::string& root) {
		if(!isPlainKey(root)) throw Untranslatable("the name \"" + root + "\" isn't a plain word");
		if(isLanguageName(root) && !isItemName(root)) {
			if(notation::isLanguageWord(root) && Translator::isForm(root))
				throw Untranslatable("the name \"" + root + "\" is a form of the language: rename it");
			localNames_.insert(root); // only as a repeat's or a component's name, which hides the language's
		}
		return root;
	}

	/// @brief Adds a key to a path written with dots (`state.items.0`), if it can be.
	/// @param key The key.
	/// @param base The path so far; gets `.key`.
	/// @return true if it was added: a plain word, or an index.
	static bool dotted(const json& key, std::string& base) {
		const bool name = key.is_string() && isPlainKey(key.get_ref<const std::string&>());
		const bool index = key.is_number_unsigned() || (key.is_number_integer() && key.get<std::int64_t>() >= 0);
		if(!name && !index) return false;
		base += "." + (name ? key.get<std::string>() : key.dump());
		return true;
	}

	/// @brief A path's key written out: `:name` for a plain word, else the text in quotes.
	/// @param key The key.
	/// @return Its form.
	static std::string keyword(const std::string& key) { return isPlainKey(key) ? ":" + key : json(key).dump(); }

	/// @brief The form that reads keys from a value: the value itself, `(:key x)`, `(get x k)` or `(get-in x [...])`.
	/// @param base The value's form.
	/// @param rest The keys' forms.
	/// @return The form.
	static std::string access(const std::string& base, const std::vector<std::string>& rest) {
		if(rest.empty()) return base;
		if(rest.size() == 1 && rest[0].starts_with(':')) return "(" + rest[0] + " " + base + ")";
		if(rest.size() == 1) return "(get " + base + " " + rest[0] + ")";
		std::string text = "(get-in " + base + " [";
		for(std::size_t at = 0; at < rest.size(); ++at) text.append(at ? " " : "").append(rest[at]);
		return text + "])";
	}

	/// @brief `{:key value ...}`.
	/// @param fields The object's fields.
	/// @return The form.
	std::string object(const json& fields) {
		std::string text = "{";
		for(const auto& [key, value] : fields.items()) {
			text.append(text.size() > 1 ? " " : "")
			    .append(isPlainKey(key) ? ":" + key : json(key).dump())
			    .append(" ")
			    .append(form(value));
		}
		return text + "}";
	}

	/// @brief `(if c a b)`, or `(cond ...)` for a chain.
	/// @param arguments Condition, then, otherwise.
	/// @return The form.
	std::string conditional(const json& arguments) {
		if(arguments.size() != 3) throw Untranslatable("a condition without two branches");
		const json& otherwise = arguments[2];
		if(!(otherwise.is_object() && otherwise.contains("$if")))
			return "(if " + form(arguments[0]) + " " + form(arguments[1]) + " " + form(otherwise) + ")";
		std::string text = "(cond " + form(arguments[0]) + " " + form(arguments[1]);
		const json* next = &otherwise;
		while(next->is_object() && next->contains("$if") && (*next)["$if"].size() == 3) {
			text.append(" ").append(form((*next)["$if"][0])).append(" ").append(form((*next)["$if"][1]));
			next = &(*next)["$if"][2];
		}
		return text + " :else " + form(*next) + ")";
	}

	/// @brief `+`: `(str "a" x)` when one of its first two operands is text, so it joins text; else `(+ ...)`.
	/// @param arguments The operands.
	/// @return The form.
	std::string add(const json& arguments) {
		const auto isText = [&](std::size_t at) {
			return arguments.size() > at && arguments[at].is_object() && arguments[at].contains("$value") &&
			       arguments[at]["$value"].is_string();
		};
		return call(isText(0) || isText(1) ? "str" : "+", arguments); // text in the first two: it joins text
	}

	/// @brief `lisp('name', ...)`: a call of the program's function.
	/// @param arguments Its name, then its arguments.
	/// @return The form.
	std::string programCall(const json& arguments) {
		if(!arguments.is_array() || arguments.empty() || !arguments[0].is_object() ||
		   !arguments[0].contains("$value") || !arguments[0]["$value"].is_string())
			throw Untranslatable("lisp() with a name that isn't written out");
		const std::string name = arguments[0]["$value"].get<std::string>();
		programNames_.insert(name);
		return call(name, json(arguments.begin() + 1, arguments.end()));
	}

	/// @brief `(fn [it] body)`, or with more parameters.
	/// @param names Its parameters.
	/// @param body Its body.
	/// @return The form.
	std::string lambda(std::string_view names, const json& body) {
		return "(fn [" + std::string(names) + "] " + form(body) + ")";
	}

	/// @brief Tells whether an item's expression reads `index`.
	/// @param tree The expression.
	/// @return true if it does.
	static bool readsIndex(const json& tree) {
		if(tree.is_object() && tree.size() == 1 && tree.contains("$get") && !tree["$get"].empty() &&
		   tree["$get"][0] == "index")
			return true;
		if(tree.is_object() || tree.is_array())
			return std::ranges::any_of(tree, [](const json& item) { return readsIndex(item); });
		return false;
	}

	/// @brief The function an item's value is worked out by: a keyword for one of its members, as in Clojure
	/// (`it.title` is `:title`), else a function of the item.
	/// @param body The value, of `it`.
	/// @return The form.
	std::string keyOrLambda(const json& body) {
		std::string function = lambda("it", body);
		static const std::regex member(R"(\(fn \[it\] it\.([A-Za-z_][A-Za-z0-9_]*)\))");
		if(std::smatch found; std::regex_match(function, found, member)) return ":" + found[1].str();
		return function;
	}

	/// @brief A function on each item: `filter(list, c)` is `(filter (fn [it] c) list)`.
	/// @param name The function.
	/// @param arguments Its arguments.
	/// @return The form, or "" if it is no such function.
	std::string itemFunction(std::string_view name, const json& arguments) {
		if(arguments.is_array() && arguments.size() == 1 && (name == "sort" || name == "sum" || name == "count"))
			return "(" + std::string(name) + " " + form(arguments[0]) + ")";
		if(!arguments.is_array() || arguments.size() < 2) return "";
		const json& body = arguments[1];
		// The language's filter, find, sort-by... give their function the item only: an item's index is map-indexed's
		// alone, so a form that reads it would mean something else in a function than in a binding
		if(readsIndex(body) && name != "map" && name != "sum" && name != "scan")
			throw Untranslatable(std::string(name) + "() reading index: only map has the index in Lisp "
			                                         "(map-indexed); write a function of the program for it");
		const std::string params = readsIndex(body) ? "it index" : "it"; // sum's own function takes both
		return itemCall(name, arguments, params);
	}

	/// @brief A function on each item, given its list and its function at least.
	/// @param name The function.
	/// @param arguments Its list, its function of the item, and what else it takes.
	/// @param params The parameters of its function: "it", or "it index".
	/// @return The form, or "" if it is no such function, or not with these arguments.
	std::string itemCall(std::string_view name, const json& arguments, const std::string& params) {
		static const std::map<std::string_view, std::string_view> same = {
		    {"filter", "filter"}, {"find", "find"}, {"some", "some"}, {"every", "every?"}};
		const json& list = arguments[0];
		const json& body = arguments[1];
		const std::size_t size = arguments.size();
		if(const auto found = same.find(name); found != same.end())
			return size == 2 ? "(" + std::string(found->second) + " " + lambda(params, body) + " " + form(list) + ")"
			                 : "";
		if(name == "map") return size == 2 ? mapOf(list, body) : "";
		if(name == "count") return size == 2 ? "(count (filter " + lambda(params, body) + " " + form(list) + "))" : "";
		if(name == "sort") return size <= 3 ? sortBy(arguments, params) : "";
		if(name == "reduce")
			return size <= 3 ? "(reduce " + lambda("acc it", body) + " " + (size == 3 ? form(arguments[2]) : "nil") +
			                       " " + form(list) + ")"
			                 : "";
		if(name == "sum" || name == "scan") return sumOrScan(name, arguments, params);
		return "";
	}

	/// @brief `map(list, value)`: `(map f list)`, or `(map-indexed f list)` when the value reads `index`.
	/// @param list The list.
	/// @param body The value, of `it` and `index`.
	/// @return The form.
	std::string mapOf(const json& list, const json& body) {
		return readsIndex(body) ? "(map-indexed " + lambda("index it", body) + " " + form(list) + ")"
		                        : "(map " + keyOrLambda(body) + " " + form(list) + ")";
	}

	/// @brief `sort(list, key)` or `sort(list, key, order)`: `(sort-by f list)`, with `>` for 'desc'.
	/// @param arguments The list, the key, and maybe the order.
	/// @param params The parameters of the key's function.
	/// @return The form.
	/// @throws Untranslatable If the order isn't written 'asc' or 'desc'.
	std::string sortBy(const json& arguments, const std::string& params) {
		const json& list = arguments[0];
		const json& body = arguments[1];
		const json order = arguments.size() == 3 ? arguments[2] : json{{"$value", "asc"}};
		if(order != json{{"$value", "asc"}} && order != json{{"$value", "desc"}})
			throw Untranslatable("sort with an order that isn't written 'asc' or 'desc'");
		const bool descending = order == json{{"$value", "desc"}};
		return "(sort-by " + (params == "it" ? keyOrLambda(body) : lambda(params, body)) + (descending ? " > " : " ") +
		       form(list) + ")";
	}

	/// @brief `sum(list, value, ...)` or `scan(list, value, ...)`: the same call, its value as a function.
	/// @param name "sum" or "scan".
	/// @param arguments The list, the value, and what else it takes.
	/// @param params The parameters of sum's function; scan's takes "acc it".
	/// @return The form.
	std::string sumOrScan(std::string_view name, const json& arguments, const std::string& params) {
		const json& list = arguments[0];
		const json& body = arguments[1];
		std::string text =
		    "(" + std::string(name) + " " + form(list) + " " + lambda(name == "scan" ? "acc it" : params, body);
		for(std::size_t at = 2; at < arguments.size(); ++at) text.append(" ").append(form(arguments[at]));
		return text + ")";
	}

	/// @brief An expression's function: `(name args...)`, under the language's name when it has another.
	/// @param name The function.
	/// @param arguments Its argument, or its arguments.
	/// @return The form.
	std::string function(const std::string& name, const json& arguments) {
		const format::detail::Function* row = format::detail::findOperator("$" + name);
		if(!row) throw Untranslatable("the unknown function " + name);
		if(row->group == format::detail::Group::Items) {
			std::string text = itemFunction(name, arguments);
			if(text.empty()) throw Untranslatable(name + " in a way the language has no form for");
			return text;
		}
		const json list = row->takes == format::detail::Takes::One ? json::array({arguments}) : arguments;
		if(name == "join" && list.size() == 2) return "(join " + form(list[1]) + " " + form(list[0]) + ")";
		if(name == "count" && list.size() == 1) return "(count " + form(list[0]) + ")";
		return namedCall(name, list);
	}

	/// @brief `(name args...)`, under the language's name when it has another.
	/// @param name The function.
	/// @param list Its arguments.
	/// @return The form.
	/// @throws Untranslatable If the language has the name for something else.
	std::string namedCall(const std::string& name, const json& list) {
		static constexpr std::array<std::string_view, 8> sameMeaning = {"concat", "merge", "keys", "reverse",
		                                                                "min",    "max",   "abs",  "range"};
		// std::array's iterator is a pointer only in some standard libraries
		// NOLINTNEXTLINE(readability-qualified-auto)
		if(const auto found = std::ranges::find(renamed, name, &std::pair<std::string_view, std::string_view>::first);
		   found != renamed.end())
			return call(found->second, list);
		if(isLanguageName(name) && std::ranges::find(sameMeaning, name) == sameMeaning.end())
			throw Untranslatable("the function " + name +
			                     ", which the language has under the same name for "
			                     "something else");
		return call(name, list);
	}

	/// @brief Tells whether the language defines a name, so that a path can't be called by it.
	/// @param name The name.
	/// @return true if it does.
	bool isLanguageName(const std::string& name) const {
		return notation::isLanguageWord(name) || language_.global(name).has_value() || name == "true" ||
		       name == "false" || name == "nil";
	}

	lisp::Interpreter& language_;        ///< See the constructor.
	std::set<std::string> programNames_; ///< See programNames().
	std::set<std::string> localNames_;   ///< See localNames().
};

/// @brief A text's parts: text as it is, and the expressions inside `{{ }}`.
struct TextPart {
	std::string text;        ///< The text, or the expression.
	bool expression = false; ///< It is an expression.
};

/// @brief Cuts a text into its parts, as a template is read (a `}}` inside quotes or an object doesn't close one).
/// @param text The text.
/// @return The parts.
std::vector<TextPart> partsOf(std::string_view text) {
	std::vector<TextPart> parts;
	std::size_t at = 0;
	while(at < text.size()) {
		const std::size_t open = text.find("{{", at);
		const std::size_t close = open == std::string_view::npos ? open : format::detail::closing(text, open + 2);
		if(close == std::string_view::npos) {
			parts.push_back({std::string(text.substr(at)), false});
			break;
		}
		if(open > at) parts.push_back({std::string(text.substr(at, open - at)), false});
		parts.push_back({std::string(text.substr(open + 2, close - open - 2)), true});
		at = close + 2;
	}
	return parts;
}

/// @brief Writes a value's text as the form a program writes for it: `~form`, or the text itself without `{{`.
/// @param text The text.
/// @param translator The translator.
/// @return The form, after `~`.
/// @throws Untranslatable If it can't.
std::string translate(std::string_view text, Translator& translator) {
	const std::vector<TextPart> parts = partsOf(text);
	if(parts.size() == 1 && parts[0].expression) {
		const json tree = format::detail::parse(parts[0].text, "text");
		// "{{'reorderBody'}}" is an expression whose value is a constant: a value a reader evaluates again (a feature's
		// export) tells it from the text "reorderBody", which ~"reorderBody" would build, so it stays as written
		if(tree.is_object() && tree.size() == 1 && tree.contains("$value") && !tree["$value"].is_structured())
			return json(std::string(text)).dump(-1, ' ', false, json::error_handler_t::replace);
		return translator.form(tree);
	}
	std::string form = "(str";
	for(const TextPart& part : parts)
		form.append(" ").append(part.expression ? translator.form(format::detail::parse(part.text, "text"))
		                                        : json(part.text).dump(-1, ' ', false, json::error_handler_t::replace));
	return form + ")";
}

/// @brief Tells whether a tree reads nothing but the names an item function gives (`it`, `index`, `acc`).
/// @param tree The tree.
/// @return true if it does.
bool readsNothing(const json& tree);

/// @brief Tells whether a path reads nothing but an item function's names, with keys that read nothing either.
/// @param keys The path: its root, then its keys.
/// @return true if it does.
bool readsItemOnly(const json& keys) {
	if(keys.empty() || !keys[0].is_string()) return false;
	return isItemName(keys[0].get_ref<const std::string&>()) &&
	       std::all_of(keys.begin() + 1, keys.end(), [](const json& key) { return readsNothing(key); });
}

/// @brief Tells whether an operator reads something outside its tree: the program, the clock or the locale.
/// @param name The operator: "$now".
/// @return true if it does.
bool readsOutside(std::string_view name) {
	return name == "$lisp" || name == "$now" || name == "$today" || name == "$t";
}

/// @brief Tells whether a tree reads nothing but the names an item function gives (`it`, `index`, `acc`).
/// @param tree The tree.
/// @return true if it does.
bool readsNothing(const json& tree) {
	if(tree.is_object() && tree.size() == 1) {
		const auto only = tree.begin();
		if(only.key() == "$get") return readsItemOnly(only.value());
		if(readsOutside(only.key())) return false;
	}
	if(tree.is_structured()) return std::ranges::all_of(tree, [](const json& item) { return readsNothing(item); });
	return true;
}

/// @brief A value as the tree of a literal.
/// @param value The value.
/// @return The tree.
json literalTree(const json& value) {
	if(value.is_string()) return {{"$value", value}};
	if(value.is_array()) {
		json items = json::array();
		for(const json& item : value) items.push_back(literalTree(item));
		return items;
	}
	if(value.is_object()) {
		json fields = json::object();
		for(const auto& [key, member] : value.items()) fields[key] = literalTree(member);
		return {{"$object", fields}};
	}
	return value;
}

/// @brief The value of an operator that reads nothing, which the build may work out: compared as its value.
/// @param tree An operator tree of one operator, its operands made comparable.
/// @return Its value as a literal's tree; nullopt for a literal, a path, or what can't be worked out alone.
std::optional<json> workedOut(const json& tree) {
	const auto only = tree.begin();
	if(only.key() == "$value" || only.key() == "$get" || !readsNothing(tree)) return std::nullopt;
	try {
		return literalTree(format::evaluateExpression(tree, json::object(), "proof"));
	} catch(const std::exception&) {
		return std::nullopt; // it can't be worked out alone, as an item's part
	}
}

/// @brief Tells whether a tree is a literal text: `{"$value": "..."}`.
/// @param tree The tree.
/// @return true if it is.
bool isLiteralText(const json& tree) {
	return tree.is_object() && tree.contains("$value") && tree["$value"].is_string();
}

/// @brief `range(n)` worked out: the list 0, 1, ... n - 1.
/// @param count n.
/// @return The list.
json numbersTo(const json& count) {
	json items = json::array();
	for(std::size_t at = 0; at < count.get<std::size_t>(); ++at) items.push_back(at);
	return items;
}

/// @brief Literal texts joined with `+`, worked out: the joined text's tree.
/// @param texts The texts' trees.
/// @return The tree.
json joinedText(const json& texts) {
	std::string text;
	for(const json& item : texts) text += item["$value"].get<std::string>();
	return {{"$value", text}};
}

/// @brief The value the build works out for `range(n)`, text joined with `+`, or `0 - n`.
/// @param key The operator: "$range".
/// @param value Its operands, made comparable.
/// @return The value's tree; nullopt for any other operator, or other operands.
std::optional<json> builtValue(const std::string& key, const json& value) {
	if(key == "$range" && value.is_number_unsigned() && value.get<std::size_t>() <= 10000) return numbersTo(value);
	if(key == "$add" && value.is_array() && std::ranges::all_of(value, isLiteralText)) return joinedText(value);
	if(key == "$subtract" && value.is_array() && value.size() == 2 && value[0] == 0 && value[1].is_number())
		return value[1].is_number_float() ? json(-value[1].get<double>()) : json(-value[1].get<std::int64_t>());
	return std::nullopt;
}

/// @brief An operator the language writes another way, as it is written: `count(l)` as `length(l)`, `count(l, c)`
/// as `length(filter(l, c))`, `reduce(l, e)` with a null start, and `sort(l, k, 'asc')` as `sort(l, k)`.
/// @param tree An operator tree of one operator, its operands made comparable.
/// @return It, rewritten if it is one of those.
json asTheLanguageWrites(json tree) {
	const std::string key = tree.begin().key();
	const auto only = tree.begin();
	json& value = only.value();
	if(!value.is_array()) return tree;
	if(key == "$count" && value.size() == 1) return {{"$length", value[0]}};
	if(key == "$count" && value.size() == 2) return {{"$length", {{"$filter", value}}}};
	if(key == "$reduce" && value.size() == 2) value.push_back(nullptr);
	if(key == "$sort" && value.size() == 3 && value[2] == json{{"$value", "asc"}}) value.erase(2);
	return tree;
}

/// @brief An operator tree, made comparable: the forms the language writes another way, as they are written.
/// @param tree The tree.
/// @return It, with `count(l)` as `length(l)`, `count(l, c)` as `length(filter(l, c))`, `reduce(l, e)` with a null
/// start, and `sort(l, k, 'asc')` as `sort(l, k)`.
json normal(const json& tree) {
	if(tree.is_array()) {
		json items = json::array();
		for(const json& item : tree) items.push_back(normal(item));
		return items;
	}
	if(!tree.is_object()) return tree;
	json result = json::object();
	for(const auto& [key, value] : tree.items()) result[key] = normal(value);
	if(result.size() != 1) return result;
	if(std::optional<json> value = workedOut(result)) return *std::move(value);
	const auto only = result.begin();
	if(std::optional<json> value = builtValue(only.key(), only.value())) return *std::move(value);
	return asTheLanguageWrites(std::move(result));
}

/// @brief Builds a form back to what a program puts in the tree for it.
/// @param form The form's text.
/// @param calls The program's functions it calls, defined as functions that read the app.
/// @param locals The names it reads that the language has: each a repeat's item.
/// @return The value built.
json buildBack(const std::string& form, const std::set<std::string>& calls, const std::set<std::string>& locals) {
	std::string text;
	for(const std::string& name : calls) text += "(defn " + name + " \"\" [& a] state.x)\n";
	// A name the language has is a repeat's item there, as in a program
	std::string node = "`(node :x ~" + form + ")";
	for(const std::string& name : locals)
		node = std::string("`(node :child ~(repeat [").append(name).append(" state.list] ").append(node).append("))");
	text.append("(defscreen main (node :child ~").append(node).append("))\n");
	lisp::Program program;
	program.addFile(text, "proof.lisp");
	json built = program.build()["root"];
	while(built.contains("child")) built = json(built["child"]);
	return built["x"];
}

/// @brief Tells whether an expression means what a text built back with text in it does (`'a' + x` built as
/// `a{{x}}`): the expression, and the built text's parts joined with `+`, are the same trees.
/// @param expression The original expression.
/// @param got The built text's parts.
/// @return true if they are.
bool sameJoined(const std::string& expression, const std::vector<TextPart>& got) {
	json joined = json::array();
	for(const TextPart& part : got)
		joined.push_back(part.expression ? format::detail::parse(part.text, "b") : json{{"$value", part.text}});
	return normal(format::detail::parse(expression, "a")) == normal(json{{"$add", joined}});
}

/// @brief Tells whether a part of a text built back means what the original's part does: the same text, or the
/// same tree.
/// @param want The original's part.
/// @param got The built text's part.
/// @return true if it does.
bool samePart(const TextPart& want, const TextPart& got) {
	if(want.expression != got.expression) return false;
	if(!want.expression) return want.text == got.text;
	return normal(format::detail::parse(want.text, "a")) == normal(format::detail::parse(got.text, "b"));
}

/// @brief Tells whether a text built back means what the original does: the same trees, part by part; a form the
/// build worked out must be the value the original gives.
/// @param original The original text.
/// @param built What the form built.
/// @return An empty string if it does, else what differs.
std::string compare(const std::string& original, const json& built) {
	const std::vector<TextPart> want = partsOf(original);
	if(!built.is_string() || !built.get_ref<const std::string&>().contains("{{")) {
		const json value = format::evaluateExpression(original, json::object(), "proof");
		return value == built ? "" : "built to the value " + built.dump() + ", not " + value.dump();
	}
	const std::vector<TextPart> got = partsOf(built.get_ref<const std::string&>());
	if(want.size() == 1 && want[0].expression && got.size() > 1) // 'a' + x, written as the text a{{x}}
		return sameJoined(want[0].text, got) ? "" : "built to " + built.dump();
	if(want.size() != got.size()) return "built to " + built.dump();
	for(std::size_t at = 0; at < want.size(); ++at)
		if(!samePart(want[at], got[at])) return "built to " + built.dump();
	return "";
}

/// @brief Adds every text with `{{` in a JSON value.
/// @param value The value.
/// @param texts Gets them.
void textsIn(const json& value, std::vector<std::string>& texts) {
	if(value.is_string()) {
		if(value.get_ref<const std::string&>().contains("{{")) texts.push_back(value.get<std::string>());
	} else if(value.is_structured()) {
		for(const json& item : value) textsIn(item, texts);
	}
}

/// @brief The files `--prove` reads, in order.
/// @param paths The files, or folders to search for `.json` files (a locale's messages aren't searched).
/// @return Them, sorted.
std::vector<std::filesystem::path> filesToProve(const std::vector<std::string>& paths) {
	std::vector<std::filesystem::path> files;
	for(const std::string& path : paths) {
		if(!std::filesystem::is_directory(path)) {
			files.emplace_back(path);
			continue;
		}
		for(const auto& entry : std::filesystem::recursive_directory_iterator(path)) // a locale's messages aren't
			if(entry.is_regular_file() && entry.path().extension() == ".json" &&
			   entry.path().parent_path().filename() != "locales")
				files.push_back(entry.path());
	}
	std::ranges::sort(files);
	return files;
}

/// @brief Translates a text and builds it back.
/// @param text The text.
/// @param language A fresh interpreter (see Translator).
/// @return An empty string if it is proven, else why not.
std::string problemOf(const std::string& text, lisp::Interpreter& language) {
	try {
		Translator translator(language);
		const std::string form = translate(text, translator);
		return compare(text, buildBack(form, translator.programNames(), translator.localNames()));
	} catch(const std::exception& error) {
		return error.what();
	}
}

/// @brief What `--prove` has counted so far.
struct Tally {
	std::size_t total = 0;                      ///< The texts.
	std::size_t proven = 0;                     ///< The texts proven.
	std::map<std::string, std::size_t> reasons; ///< How many texts failed for each reason.
};

/// @brief Translates and proves every text with `{{` in a JSON file; a file that isn't JSON has none.
/// @param file The file.
/// @param language A fresh interpreter (see Translator).
/// @param verbose Whether to list each text that fails.
/// @param tally Counts them.
void proveFile(const std::filesystem::path& file, lisp::Interpreter& language, bool verbose, Tally& tally) {
	std::vector<std::string> texts;
	try {
		textsIn(json::parse(readFile(file)), texts);
	} catch(const std::exception&) {
		return; // not JSON: nothing to translate
	}
	for(const std::string& text : texts) {
		++tally.total;
		const std::string problem = problemOf(text, language);
		if(problem.empty()) {
			++tally.proven;
			continue;
		}
		const std::string reason = problem.substr(0, problem.find(':'));
		++tally.reasons[reason.size() > 80 ? reason.substr(0, 80) : reason];
		if(verbose) std::cout << file.generic_string() << ": " << text << "\n    " << problem << '\n';
	}
}

/// @brief Translates and proves every text with `{{` in some JSON files.
/// @param paths The files, or folders to search for `.json` files.
/// @param verbose Whether to list each text that fails.
/// @return Success if every one is proven.
Exit prove(const std::vector<std::string>& paths, bool verbose) {
	const std::vector<std::filesystem::path> files = filesToProve(paths);
	lisp::Interpreter language;
	Tally tally;
	for(const std::filesystem::path& file : files) proveFile(file, language, verbose, tally);
	const double share =
	    tally.total ? std::floor(static_cast<double>(tally.proven) * 1000.0 / static_cast<double>(tally.total)) / 10.0
		            : 100.0;
	std::cout << tally.proven << " of " << tally.total << " texts proven (" << share << "%)\n";
	for(const auto& [reason, count] : tally.reasons) std::cout << "  " << count << "  " << reason << '\n';
	return tally.proven == tally.total ? Exit::Success : Exit::Problems;
}

} // namespace

Exit lispBinding(std::span<const std::string_view> args) {
	const std::array<std::string_view, 0> valued{};
	const std::array<std::string_view, 3> flags = {"--prove", "--verbose", "--batch"};
	const Arguments arguments(args, valued, flags);
	lisp::Interpreter language;
	if(arguments.flag("--batch")) { // a JSON list of texts in, a list of {form} or {error} out, for a tool
		const std::string input((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
		json answers = json::array();
		for(const json& text : json::parse(input)) {
			try {
				Translator translator(language);
				answers.push_back(
				    {{"form", translate(text.get<std::string>(), translator)}, {"locals", translator.localNames()}});
			} catch(const std::exception& error) {
				answers.push_back({{"error", error.what()}});
			}
		}
		std::cout << answers.dump() << '\n';
		return Exit::Success;
	}
	if(arguments.positional().empty()) throw UsageError("give a text, or --prove and files or folders");
	if(arguments.flag("--prove")) return prove(arguments.positional(), arguments.flag("--verbose"));
	for(const std::string& text : arguments.positional()) {
		try {
			Translator translator(language);
			std::cout << (text.contains("{{") ? "~" + translate(text, translator) : json(text).dump()) << '\n';
		} catch(const std::exception& error) {
			throw FileProblem(text + ": " + error.what());
		}
	}
	return Exit::Success;
}

} // namespace affresco::cli
