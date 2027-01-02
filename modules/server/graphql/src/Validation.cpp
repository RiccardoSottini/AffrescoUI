/// @file
/// Checks a document against a schema (Validation.hpp).

#include "affresco/graphql/Validation.hpp"

#include "Checks.hpp"
#include "Cost.hpp"

#include <algorithm>
#include <utility>

namespace affresco::graphql {

namespace {

/// Checks one document.
class Validator {
public:
	/// Starts. @param document The document. @param schema The schema.
	Validator(const Document& document, const Schema& schema) : document_(document), schema_(schema) {}

	/// Checks it. @return What is wrong with it.
	std::vector<Error> checked() {
		if(bounded()) {
			names();
			fragments();
			for(const Operation& operation : document_.operations) check(operation);
			for(const Fragment& fragment : document_.fragments)
				if(!spread_.contains(fragment.name))
					errors_.add("The fragment \"" + fragment.name + "\" isn't used.", fragment.at);
		}
		return errors_.taken();
	}

private:
	/// Checks that everything is within the limits, before it is looked at. @return Whether it is.
	bool bounded() {
		Counter counter(document_);
		const auto within = [&](const std::vector<Selection>& selections) {
			std::optional<Error> error = counter.check(selections);
			if(error) errors_.add(std::move(*error));
			return errors_.none();
		};
		return std::ranges::all_of(document_.operations, [&](const auto& one) { return within(one.selections); }) &&
		       std::ranges::all_of(document_.fragments, [&](const auto& one) { return within(one.selections); });
	}
	/// Checks the names of the operations and of the fragments.
	void names() {
		std::set<std::string> operations;
		for(const Operation& one : document_.operations) {
			if(one.name.empty() && document_.operations.size() > 1)
				errors_.add("An operation with no name is the only one of its document.", one.at);
			if(!one.name.empty() && !operations.insert(one.name).second)
				errors_.add("Two operations are called \"" + one.name + "\".", one.at);
		}
		std::set<std::string> fragments;
		for(const Fragment& one : document_.fragments)
			if(!fragments.insert(one.name).second)
				errors_.add("Two fragments are called \"" + one.name + "\".", one.at);
	}
	/// Checks what the fragments are for.
	void fragments() {
		for(const Fragment& one : document_.fragments) {
			(void)conditionOf(one.on, one.at);
			directives(one.directives, "FRAGMENT_DEFINITION");
		}
	}
	/// The type a fragment is for. @param name Its name. @param at Where. @return It, or nullptr, and an error.
	const Type* conditionOf(const std::string& name, Location at) {
		const Type* type = schema_.type(name);
		if(!type) errors_.add("There is no type \"" + name + "\".", at, name);
		else if(!type->composite()) errors_.add("Nothing is taken of " + name + ".", at, name);
		return type && type->composite() ? type : nullptr;
	}

	/// Checks an operation. @param operation It.
	void check(const Operation& operation) {
		variables_ = {};
		rootFields_ = 0;
		variables(operation);
		std::string location(wordOf(operation.kind));
		std::ranges::transform(location, location.begin(), [](char c) { return static_cast<char>(c - 32); });
		directives(operation.directives, location);
		const Type* root = schema_.root(operation.kind);
		if(!root) return errors_.add("There is no " + std::string(wordOf(operation.kind)) + " here.", operation.at);
		walk(*root, operation.selections, 1, false);
		if(operation.kind == Operation::Kind::Subscription) alone(operation);
		for(const auto& [name, variable] : variables_.declared)
			if(!variables_.used.contains(name)) errors_.add("The variable \"$" + name + "\" isn't used.", variable->at);
		if(!errors_.none()) return; // what follows goes by what is right so far
		checkMerging(document_, schema_, *root, operation.selections, errors_);
		checkTaking(document_, schema_, *root, operation.selections, errors_);
		if(rootFields_ > Limits::rootFields)
			errors_.add("An operation asks the server at most " + std::to_string(Limits::rootFields) + " things.",
			            operation.at, "", server::RefusalKind::Limit);
	}
	/// Checks the variables an operation declares. @param operation It.
	void variables(const Operation& operation) {
		for(const Variable& one : operation.variables) {
			if(!variables_.declared.emplace(one.name, &one).second)
				errors_.add("Two variables are called \"$" + one.name + "\".", one.at);
			const Type* type = schema_.type(one.type.named());
			if(!type) errors_.add("There is no type \"" + one.type.named() + "\".", one.at, one.type.named());
			else if(!type->input()) errors_.add(type->name + " can't be given.", one.at, type->name);
			else if(one.defaultValue)
				ValueCheck(schema_, errors_, nullptr).value(one.type, *one.defaultValue, false, "$" + one.name);
			directives(one.directives, "VARIABLE_DEFINITION");
		}
	}
	/// Checks that a subscription hears one thing, whatever its variables are. @param operation It.
	void alone(const Operation& operation) {
		std::vector<const Selection*> fields;
		gather(operation.selections, fields);
		for(const Selection* one : fields) {
			if(one->key() != fields.front()->key()) errors_.add("A subscription asks for one thing.", one->at);
			if(one->name.starts_with("__")) errors_.add("A subscription asks for something that changes.", one->at);
		}
	}
	/// Gathers the fields a subscription begins with. @param selections What it takes. @param into Gets them.
	void gather(const std::vector<Selection>& selections, std::vector<const Selection*>& into) {
		for(const Selection& one : selections) {
			if(!one.directives.empty()) errors_.add("What a subscription asks for isn't left out or put in.", one.at);
			const Fragment* fragment = one.kind == Selection::Kind::Spread ? document_.fragment(one.name) : nullptr;
			if(one.kind == Selection::Kind::Field) into.push_back(&one);
			else if(fragment) gather(fragment->selections, into);
			else gather(one.selections, into);
		}
	}
	/// Checks directives. @param given They. @param location Where they are: `FIELD`.
	void directives(const std::vector<Directive>& given, const std::string& location) {
		std::set<std::string> seen;
		for(const Directive& one : given) {
			const std::string name = "@" + one.name;
			const auto known = std::ranges::find(schema_.directives, one.name, &DirectiveType::name);
			if(known == schema_.directives.end()) {
				errors_.add("There is no directive \"" + name + "\".", one.at, name);
				continue;
			}
			if(!std::ranges::contains(known->locations, location))
				errors_.add("\"" + name + "\" can't be here.", one.at, name);
			if(!seen.insert(one.name).second) errors_.add("\"" + name + "\" is here twice.", one.at, name);
			ValueCheck(schema_, errors_, &variables_).arguments(known->arguments, one.arguments, one.at, name);
		}
	}

	/// Checks a selection. @param type Of what. @param selections It. @param depth How many fields it is inside of,
	/// and one. @param describes Whether it is about the schema.
	void walk(const Type& type, const std::vector<Selection>& selections, int depth, bool describes) {
		for(const Selection& one : selections) {
			if(errors_.full()) return;
			if(one.kind == Selection::Kind::Field) {
				directives(one.directives, "FIELD");
				field(type, one, depth, describes);
			} else {
				part(type, one, depth, describes);
			}
		}
	}
	/// Checks a fragment where it is used. @param type Of what. @param one It. @param depth As for walk().
	/// @param describes As for walk().
	void part(const Type& type, const Selection& one, int depth, bool describes) {
		const bool named = one.kind == Selection::Kind::Spread;
		directives(one.directives, named ? "FRAGMENT_SPREAD" : "INLINE_FRAGMENT");
		const Fragment* fragment = named ? document_.fragment(one.name) : nullptr;
		if(named && !fragment) return errors_.add("There is no fragment \"" + one.name + "\".", one.at);
		if(named) spread_.insert(one.name);
		const std::string& on = named ? fragment->on : one.on;
		const Type* to = on.empty() ? &type : named ? schema_.type(on) : conditionOf(on, one.at);
		if(!to || !to->composite()) return;
		if(!Schema::is(type, *to) && !Schema::is(*to, type))
			return errors_.add(type.name + " is never " + to->name + ".", one.at, to->name);
		walk(*to, named ? fragment->selections : one.selections, depth, describes);
	}
	/// Checks a field. @param type Of what. @param one Where it is asked. @param depth As for walk().
	/// @param describes As for walk().
	void field(const Type& type, const Selection& one, int depth, bool describes) {
		const std::string place = type.name + "." + one.name;
		const Field* field = Schema::field(type, one.name);
		if(!field) return errors_.add("There is no \"" + one.name + "\" in " + type.name + ".", one.at, place);
		if(depth == 1 && field->does != Does::Name) ++rootFields_;
		describes = describes || field->does == Does::Schema || field->does == Does::Type;
		if(depth > (describes ? Limits::schemaDepth : Limits::depth))
			return errors_.add("This asks for fields inside fields too deeply.", one.at, "",
			                   server::RefusalKind::Limit);
		ValueCheck(schema_, errors_, &variables_).arguments(field->arguments, one.arguments, one.at, place);
		const Type* inner = schema_.type(field->type.named());
		if(!inner) return;
		if(inner->composite() && one.selections.empty())
			return errors_.add("Say what to take of " + place + ", in braces.", one.at, place);
		if(!inner->composite() && !one.selections.empty())
			return errors_.add("Nothing is taken of " + place + ", which is a value.", one.at, place);
		walk(*inner, one.selections, depth + 1, describes);
	}

	const Document& document_;     ///< The document.
	const Schema& schema_;         ///< The schema.
	Errors errors_;                ///< What is wrong.
	Variables variables_;          ///< Those of the operation that is looked at.
	std::set<std::string> spread_; ///< The fragments that are used.
	std::size_t rootFields_ = 0;   ///< What the operation that is looked at asks of the server.
};

/// Adds the parts of all that something may hold. @param schema The schema. @param inputs It. @param into Gets them.
void addAll(const Schema& schema, const std::vector<InputValue>& inputs, std::set<std::string>& into) {
	for(const InputValue& input : inputs) {
		if(!input.address.empty()) into.insert(input.address);
		if(const Type* type = schema.type(input.type.named())) addAll(schema, type->inputs, into);
	}
}

/// Adds the parts of the server's program that a value uses. @param schema The schema. @param inputs What it may hold.
/// @param given Its members. @param into Gets them.
template <typename Members>
void addInputs(const Schema& schema, const std::vector<InputValue>& inputs, const Members& given,
               std::set<std::string>& into);

/// Adds the parts that one value uses. @param schema The schema. @param type Its type. @param value It.
/// @param into Gets them.
void addValue(const Schema& schema, const TypeRef& type, const Value& value, std::set<std::string>& into) {
	for(const Value& item : value.items) addValue(schema, type.of ? *type.of : type, item, into);
	const Type* named = schema.type(type.named());
	if(named && value.kind == Value::Kind::Object) addInputs(schema, named->inputs, value.fields, into);
	if(named && value.kind == Value::Kind::Variable) addAll(schema, named->inputs, into); // it may hold any of them
}

template <typename Members>
void addInputs(const Schema& schema, const std::vector<InputValue>& inputs, const Members& given,
               std::set<std::string>& into) {
	for(const auto& [name, value] : given) {
		const auto input = std::ranges::find(inputs, name, &InputValue::name);
		if(input == inputs.end()) continue;
		if(!input->address.empty() && !input->part.empty()) into.insert(input->address);
		addValue(schema, input->type, value, into);
	}
}

/// Adds the parts that a selection uses. @param document The document. @param schema The schema. @param type Of what.
/// @param selections The selection. @param into Gets them.
void addParts(const Document& document, const Schema& schema, const Type& type,
              const std::vector<Selection>& selections, std::set<std::string>& into) {
	for(const Selection& one : selections) {
		if(one.kind == Selection::Kind::Field) {
			const Field* field = Schema::field(type, one.name);
			if(!field) continue;
			if(!field->address.empty()) into.insert(field->address);
			std::vector<std::pair<std::string, Value>> given;
			given.reserve(one.arguments.size());
			for(const Given& argument : one.arguments) given.emplace_back(argument.name, argument.value);
			addInputs(schema, field->arguments, given, into);
			if(const Type* inner = schema.type(field->type.named()))
				addParts(document, schema, *inner, one.selections, into);
			continue;
		}
		const Fragment* fragment = one.kind == Selection::Kind::Spread ? document.fragment(one.name) : nullptr;
		const std::string& on = fragment ? fragment->on : one.on;
		const Type* to = on.empty() ? &type : schema.type(on);
		if(to) addParts(document, schema, *to, fragment ? fragment->selections : one.selections, into);
	}
}

} // namespace

std::vector<Error> validate(const Document& document, const Schema& schema) {
	return Validator(document, schema).checked();
}

std::set<std::string> partsUsed(const Document& document, const Schema& schema) {
	std::set<std::string> parts;
	for(const Operation& operation : document.operations)
		if(const Type* root = schema.root(operation.kind))
			addParts(document, schema, *root, operation.selections, parts);
	return parts;
}

} // namespace affresco::graphql
