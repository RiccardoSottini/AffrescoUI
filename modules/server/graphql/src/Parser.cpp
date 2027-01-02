/// @file
/// Reads a GraphQL document (Document.hpp): one function for each part of its grammar.

#include "affresco/graphql/Document.hpp"

#include "Lexer.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace affresco::graphql {

namespace {

/// The words that begin what describes a schema, which nobody sends to one.
constexpr auto schemaWords = std::to_array<std::string_view>(
    {"schema", "scalar", "type", "interface", "union", "enum", "input", "extend", "directive"});

/// Reads one document.
class Parser {
public:
	/// Starts one. @param text The document.
	explicit Parser(std::string_view text) : lexer_(text), token_(lexer_.next()) {}

	/// Reads it. @return It.
	Document document() {
		Document made;
		while(token_.kind != Token::Kind::End) {
			if(made.operations.size() + made.fragments.size() >= Limits::definitions)
				throw SyntaxError("This document has more than " + std::to_string(Limits::definitions) +
				                      " operations and fragments.",
				                  token_.at, true);
			definition(made);
		}
		if(made.operations.empty() && made.fragments.empty()) fail("This document is empty.");
		return made;
	}

private:
	/// One level further in, for as long as it lives.
	class Inside {
	public:
		/// Goes in. @param parser Whose. @throws SyntaxError If it is too deep.
		explicit Inside(Parser& parser) : parser_(parser) {
			if(++parser_.depth_ > Limits::nesting)
				throw SyntaxError("This document nests too deeply.", parser_.token_.at, true);
		}
		~Inside() { --parser_.depth_; }
		Inside(const Inside&) = delete;
		Inside& operator=(const Inside&) = delete;
		Inside(Inside&&) = delete;
		Inside& operator=(Inside&&) = delete;

	private:
		Parser& parser_; ///< Whose.
	};

	/// Says that the document is wrong here. @param message How.
	[[noreturn]] void fail(const std::string& message) const { throw SyntaxError(message, token_.at); }
	/// Whether a mark is next. @param mark It. @return true if so.
	[[nodiscard]] bool is(std::string_view mark) const {
		return token_.kind == Token::Kind::Mark && token_.text == mark;
	}
	/// Whether a word is next. @param word It. @return true if so.
	[[nodiscard]] bool isWord(std::string_view word) const {
		return token_.kind == Token::Kind::Name && token_.text == word;
	}
	/// Goes past the next token. @return It.
	Token take() {
		Token taken = std::move(token_);
		token_ = lexer_.next();
		return taken;
	}
	/// Goes past a mark if it is next. @param mark It. @return Whether it was.
	bool accept(std::string_view mark) {
		if(!is(mark)) return false;
		take();
		return true;
	}
	/// Goes past a mark, which must be next. @param mark It.
	void expect(std::string_view mark) {
		if(!accept(mark)) fail("Expected \"" + std::string(mark) + "\" here.");
	}
	/// Goes past a name, which must be next. @return It.
	std::string name() {
		if(token_.kind != Token::Kind::Name) fail("Expected a name here.");
		return take().text;
	}

	/// Reads an operation or a fragment. @param made Gets it.
	void definition(Document& made) {
		if(is("{")) {
			Operation operation;
			operation.at = token_.at;
			operation.selections = selections();
			made.operations.push_back(std::move(operation));
			return;
		}
		const bool described = token_.kind == Token::Kind::String;
		if(described) take();
		if(isWord("fragment")) return made.fragments.push_back(fragment());
		if(token_.kind == Token::Kind::Name && std::ranges::contains(schemaWords, std::string_view(token_.text)))
			fail("This describes a schema: only operations and fragments can be sent.");
		made.operations.push_back(operation());
	}
	/// Reads an operation that begins with its word. @return It.
	Operation operation() {
		Operation made;
		made.at = token_.at;
		if(isWord("mutation")) made.kind = Operation::Kind::Mutation;
		else if(isWord("subscription")) made.kind = Operation::Kind::Subscription;
		else if(!isWord("query")) fail("Expected a query, a mutation, a subscription or a fragment here.");
		take();
		if(token_.kind == Token::Kind::Name) made.name = take().text;
		if(is("(")) variables(made.variables);
		made.directives = directives(true);
		made.selections = selections();
		return made;
	}
	/// Reads the variables of an operation. @param made Gets them.
	void variables(std::vector<Variable>& made) {
		expect("(");
		do {
			if(made.size() >= Limits::variables)
				throw SyntaxError("An operation has at most " + std::to_string(Limits::variables) + " variables.",
				                  token_.at, true);
			if(token_.kind == Token::Kind::String) take(); // its description
			Variable one;
			one.at = token_.at;
			expect("$");
			one.name = name();
			expect(":");
			one.type = type();
			if(accept("=")) one.defaultValue = value(true);
			one.directives = directives(true);
			made.push_back(std::move(one));
		} while(!accept(")"));
	}
	/// Reads a fragment. @return It.
	Fragment fragment() {
		Fragment made;
		made.at = token_.at;
		take(); // its word
		if(isWord("on")) fail("A fragment isn't called \"on\".");
		made.name = name();
		if(!isWord("on")) fail("Expected \"on\" and the type this fragment is for.");
		take();
		made.on = name();
		made.directives = directives(false);
		made.selections = selections();
		return made;
	}

	/// Reads a selection. @return Its parts, at least one.
	std::vector<Selection> selections() {
		const Inside inside(*this);
		std::vector<Selection> made;
		expect("{");
		do made.push_back(is("...") ? spread() : field());
		while(!accept("}"));
		return made;
	}
	/// Reads a field. @return It.
	Selection field() {
		Selection made;
		made.at = token_.at;
		made.name = name();
		if(accept(":")) {
			made.alias = std::move(made.name);
			made.name = name();
		}
		if(is("(")) made.arguments = arguments(false);
		made.directives = directives(false);
		if(is("{")) made.selections = selections();
		return made;
	}
	/// Reads what follows `...`. @return It.
	Selection spread() {
		Selection made;
		made.at = token_.at;
		take(); // the dots
		if(token_.kind == Token::Kind::Name && token_.text != "on") {
			made.kind = Selection::Kind::Spread;
			made.name = take().text;
			made.directives = directives(false);
			return made;
		}
		made.kind = Selection::Kind::Inline;
		if(isWord("on")) {
			take();
			made.on = name();
		}
		made.directives = directives(false);
		made.selections = selections();
		return made;
	}
	/// Reads arguments. @param constant Whether they hold no variable. @return They, at least one.
	std::vector<Given> arguments(bool constant) {
		std::vector<Given> made;
		expect("(");
		do {
			Given one;
			one.at = token_.at;
			one.name = name();
			expect(":");
			one.value = value(constant);
			made.push_back(std::move(one));
		} while(!accept(")"));
		return made;
	}
	/// Reads the directives that follow. @param constant Whether they hold no variable. @return They.
	std::vector<Directive> directives(bool constant) {
		std::vector<Directive> made;
		while(is("@")) {
			Directive one;
			one.at = token_.at;
			take();
			one.name = name();
			if(is("(")) one.arguments = arguments(constant);
			made.push_back(std::move(one));
		}
		return made;
	}

	/// Reads a type. @return It.
	TypeRef type() {
		const Inside inside(*this);
		TypeRef made;
		if(accept("[")) {
			made.of = std::make_shared<const TypeRef>(type());
			expect("]");
		} else {
			made.name = name();
		}
		made.required = accept("!");
		return made;
	}
	/// Reads a value. @param constant Whether it holds no variable. @return It.
	Value value(bool constant) {
		const Inside inside(*this);
		Value made;
		made.at = token_.at;
		switch(token_.kind) {
		case Token::Kind::Int:
			made.kind = Value::Kind::Int;
			break;
		case Token::Kind::Float:
			made.kind = Value::Kind::Float;
			break;
		case Token::Kind::String:
			made.kind = Value::Kind::String;
			break;
		case Token::Kind::Name:
			return word(std::move(made));
		case Token::Kind::Mark:
			return structure(std::move(made), constant);
		case Token::Kind::End:
			fail("Expected a value here.");
		}
		made.text = take().text;
		return made;
	}
	/// Reads a value that is a word. @param made It, begun. @return It.
	Value word(Value made) {
		made.text = take().text;
		made.truth = made.text == "true";
		made.kind = made.truth || made.text == "false" ? Value::Kind::Boolean
		            : made.text == "null"              ? Value::Kind::Null
		                                               : Value::Kind::Enum;
		return made;
	}
	/// Reads a list, an object or a variable. @param made It, begun. @param constant Whether it holds no variable.
	/// @return It.
	Value structure(Value made, bool constant) {
		if(accept("[")) {
			made.kind = Value::Kind::List;
			while(!accept("]")) made.items.push_back(value(constant));
			return made;
		}
		if(accept("{")) {
			made.kind = Value::Kind::Object;
			while(!accept("}")) {
				std::string key = name();
				expect(":");
				made.fields.emplace_back(std::move(key), value(constant));
			}
			return made;
		}
		if(!is("$")) fail("Expected a value here.");
		if(constant) fail("A variable can't be used here.");
		take();
		made.kind = Value::Kind::Variable;
		made.text = name();
		return made;
	}

	Lexer lexer_;   ///< Gives the tokens.
	Token token_;   ///< The next one.
	int depth_ = 0; ///< How far in it is.
};

} // namespace

std::string TypeRef::text() const { return (of ? "[" + of->text() + "]" : name) + (required ? "!" : ""); }

const std::string& TypeRef::named() const noexcept { return of ? of->named() : name; }

std::string_view wordOf(Operation::Kind kind) noexcept {
	switch(kind) {
	case Operation::Kind::Mutation:
		return "mutation";
	case Operation::Kind::Subscription:
		return "subscription";
	case Operation::Kind::Query:
		break;
	}
	return "query";
}

const Fragment* Document::fragment(std::string_view name) const noexcept {
	const auto found = std::ranges::find(fragments, name, &Fragment::name);
	return found == fragments.end() ? nullptr : &*found;
}

Document parse(std::string_view text) { return Parser(text).document(); }

} // namespace affresco::graphql
