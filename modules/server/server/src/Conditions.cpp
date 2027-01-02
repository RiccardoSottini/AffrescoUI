/// @file
/// Rules' conditions (Conditions.hpp).

#include "Conditions.hpp"

#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::server {

/// What a condition does.
using Op = Condition::Op;

bool Condition::small() const noexcept {
	return op != Op::Code && std::ranges::all_of(parts, [](const Condition& part) { return part.small(); });
}

namespace {

/// The words that compare two sides.
constexpr std::array<std::pair<std::string_view, Op>, 5> comparisons = {
    {{"=", Op::Equal}, {"<", Op::Less}, {"<=", Op::LessEqual}, {">", Op::Greater}, {">=", Op::GreaterEqual}}};

/// What a word compares for. @param word The word. @return The operation, or std::nullopt if it compares nothing.
std::optional<Op> comparisonOf(std::string_view word) {
	for(const auto& [written, op] : comparisons)
		if(written == word) return op;
	return std::nullopt;
}

/// The word of a comparison. @param op The comparison. @return It.
std::string wordOf(Op op) {
	for(const auto& [written, compares] : comparisons)
		if(compares == op) return std::string(written);
	return ""; // no other operation compares
}

/// Makes a condition of parts. @param op All, Any or Not. @param parts Its parts. @return It.
Condition joined(Op op, std::vector<Condition> parts) {
	Condition made;
	made.op = op;
	made.parts = std::move(parts);
	return made;
}

/// A condition that isn't so. @param part The condition. @return Its opposite.
Condition negated(Condition part) {
	std::vector<Condition> parts;
	parts.push_back(std::move(part));
	return joined(Op::Not, std::move(parts));
}

/// Whether a word is a value of its own, not a name. @param form It. @return true if so.
bool isConstant(const Form& form) {
	const std::string& text = form.text;
	const bool negative = text.size() > 1 && text[0] == '-' && text[1] >= '0' && text[1] <= '9';
	return !form.isWord() || negative || text == "nil" || text == "true" || text == "false";
}

/// Reads one side of a comparison. @param form Its source. @return It, or std::nullopt if it is code.
std::optional<Operand> operandOf(const Form& form) {
	Operand operand;
	if(isConstant(form)) {
		const char first = form.text.front();
		if(first == ':') { // a keyword is the text of its name
			operand.value = form.text.substr(1);
			return operand;
		}
		if(std::string_view("([{#~'`").contains(first)) return std::nullopt;
		try {
			operand.value = notation::read(form.text, notation::Notation::Lisp);
		} catch(const std::exception&) {
			return std::nullopt;
		}
		return operand;
	}
	std::size_t dot = form.text.find('.');
	const std::string root = form.text.substr(0, dot);
	if(root == "it") operand.from = Operand::From::It;
	else if(root == "was") operand.from = Operand::From::Was;
	else if(root == "viewer") operand.from = Operand::From::Viewer;
	else return std::nullopt;
	while(dot != std::string::npos) {
		const std::size_t next = form.text.find('.', dot + 1);
		operand.path.push_back(form.text.substr(dot + 1, next == std::string::npos ? next : next - dot - 1));
		dot = next;
	}
	return operand;
}

/// Reads the comparison a list says. @param items The list. @return It, or std::nullopt if it is code.
std::optional<Condition> comparisonOf(const std::vector<Form>& items) {
	Condition made;
	const std::string& head = items.front().text;
	if(items.size() == 2 && (head == "nil?" || head == "some?")) {
		std::optional<Operand> left = operandOf(items[1]);
		if(!left) return std::nullopt;
		made.op = Op::Nil;
		made.left = std::move(*left);
		return head == "nil?" ? made : negated(std::move(made));
	}
	if(items.size() != 3) return std::nullopt;
	const std::optional<Op> op = comparisonOf(head == "not=" ? std::string_view("=") : std::string_view(head));
	if(!op) return std::nullopt;
	std::optional<Operand> left = operandOf(items[1]);
	std::optional<Operand> right = operandOf(items[2]);
	if(!left || !right) return std::nullopt;
	made.op = *op;
	made.left = std::move(*left);
	made.right = std::move(*right);
	return head == "not=" ? negated(std::move(made)) : made;
}

/// Reads a list in the small form. @param items What it holds. @param keep Keeps the code of a part that isn't in it.
/// @return It, or std::nullopt if the list itself isn't in the small form.
std::optional<Condition> formOf(const std::vector<Form>& items, const KeepCode& keep) {
	const std::string& head = items.front().text;
	if(head == "and" || head == "or") {
		std::vector<Condition> parts;
		for(std::size_t i = 1; i < items.size(); ++i) parts.push_back(conditionOf(items[i], keep));
		return joined(head == "and" ? Op::All : Op::Any, std::move(parts));
	}
	if(head == "not" && items.size() == 2) return negated(conditionOf(items[1], keep));
	if(head == "deleted?" && items.size() == 2 && items[1].text == "it") {
		Condition made;
		made.op = Op::Deleted;
		return made;
	}
	return comparisonOf(items);
}

} // namespace

Condition conditionOf(const Form& form, const KeepCode& keep) {
	if(!form.starts('(')) {
		if(form.text == "true") return {};
		if(form.text == "false") return joined(Op::Any, {});
		if(std::optional<Operand> alone = operandOf(form); alone && alone->from != Operand::From::Value) {
			Condition made;
			made.op = Op::Truthy;
			made.left = std::move(*alone);
			return made;
		}
	} else if(const std::vector<Form> items = inside(form); !items.empty()) {
		if(std::optional<Condition> made = formOf(items, keep)) return std::move(*made);
	}
	Condition made;
	made.op = Op::Code;
	made.code = keep(form);
	return made;
}

const json& valueAt(const json& value, const std::vector<std::string>& path) {
	static const json none;
	const json* at = &value;
	for(const std::string& name : path) {
		if(!at->is_object()) return none;
		const auto found = at->find(name);
		if(found == at->end()) return none;
		at = &*found;
	}
	return *at;
}

namespace {

/// The value an operand has. @param operand It. @param facts On what. @return The value, or null.
const json& valueOf(const Operand& operand, const Facts& facts) {
	static const json none;
	if(operand.from == Operand::From::Value) return operand.value;
	if(facts.given) return facts.given(operand);
	if(operand.from == Operand::From::Viewer) return facts.viewer ? valueAt(*facts.viewer, operand.path) : none;
	const json* at = operand.from == Operand::From::It ? facts.it : facts.was;
	std::string model = facts.model;
	for(std::size_t i = 0; at && i < operand.path.size(); ++i) {
		if(!at->is_object()) return none;
		const auto found = at->find(operand.path[i]);
		if(found == at->end()) return none;
		if(i + 1 == operand.path.size()) return *found;
		if(found->is_object()) {
			at = &*found; // inside the record itself
			continue;
		}
		if(!found->is_string() || !facts.refer) return none;
		at = facts.refer(model, operand.path[i], found->get_ref<const std::string&>());
	}
	return at ? *at : none;
}

/// Compares by size. @param op Which comparison. @param left One. @param right The other.
/// @return It, or std::nullopt if they can't be compared.
std::optional<bool> compared(Op op, const json& left, const json& right) {
	const bool numbers = left.is_number() && right.is_number();
	const bool texts = left.is_string() && right.is_string();
	if(!numbers && !texts) return std::nullopt;
	if(op == Op::Less) return left < right;
	if(op == Op::LessEqual) return left <= right;
	if(op == Op::Greater) return left > right;
	return left >= right;
}

/// Whether an `and` or an `or` holds. @param condition It. @param facts What it is about. @return Whether it does, or
/// std::nullopt if it can't be said.
std::optional<bool> listHolds(const Condition& condition, const Facts& facts) {
	const bool ends = condition.op == Op::Any; // the value that decides it
	bool unknown = false;
	for(const Condition& part : condition.parts) {
		const std::optional<bool> said = holds(part, facts);
		if(said == ends) return ends;
		unknown = unknown || !said;
	}
	if(unknown) return std::nullopt;
	return !ends;
}

} // namespace

std::optional<bool> holds(const Condition& condition, const Facts& facts) {
	switch(condition.op) {
	case Op::All:
	case Op::Any:
		return listHolds(condition, facts);
	case Op::Not: {
		const std::optional<bool> said = holds(condition.parts.front(), facts);
		if(!said) return std::nullopt;
		return !*said;
	}
	case Op::Equal:
		return valueOf(condition.left, facts) == valueOf(condition.right, facts);
	case Op::Truthy: {
		const json& value = valueOf(condition.left, facts);
		return !value.is_null() && value != false;
	}
	case Op::Nil:
		return valueOf(condition.left, facts).is_null();
	case Op::Deleted:
		return facts.deleted;
	case Op::Code:
		return facts.run && facts.run(condition.code);
	default:
		return compared(condition.op, valueOf(condition.left, facts), valueOf(condition.right, facts));
	}
}

std::optional<bool> holdsWith(const Condition& condition, const std::function<const json&(const Operand&)>& valueOf,
                              const std::function<bool(const Expression&)>& run, bool deleted) {
	Facts facts;
	facts.given = valueOf;
	facts.run = run;
	facts.deleted = deleted;
	return holds(condition, facts);
}

namespace {

/// A path as a query's field. @param path The names. @return `order.table`.
std::string dotted(const std::vector<std::string>& path) {
	std::string field;
	for(const std::string& name : path) field += (field.empty() ? "" : ".") + name;
	return field;
}

/// Every record. @return `{}`.
json everything() { return json::object(); }

/// The comparison that is so when another isn't. @param op It. @return The other.
Op opposite(Op op) {
	if(op == Op::Less) return Op::GreaterEqual;
	if(op == Op::LessEqual) return Op::Greater;
	if(op == Op::Greater) return Op::LessEqual;
	return Op::Less;
}

/// The comparison with its sides changed. @param op It. @return The other.
Op turned(Op op) {
	if(op == Op::Less) return Op::Greater;
	if(op == Op::LessEqual) return Op::GreaterEqual;
	if(op == Op::Greater) return Op::Less;
	if(op == Op::GreaterEqual) return Op::LessEqual;
	return op;
}

/// Turns conditions into a store's.
class Wheres {
public:
	/// Starts one. @param viewer The viewer. @param fits See whereOf().
	Wheres(const json& viewer, bool& fits) : viewer_(viewer), fits_(fits) {}

	/// A condition, or its opposite. @param condition It. @param so Whether it must hold; else it mustn't.
	/// @return See whereOf().
	std::optional<json> of(const Condition& condition, bool so) {
		if(condition.op == Op::Not) return of(condition.parts.front(), !so);
		if(condition.op == Op::All || condition.op == Op::Any) return parts(condition, so);
		if(condition.op == Op::Deleted) return constant(!so);
		if(condition.op == Op::Code) return leftOut();
		if(condition.op == Op::Truthy || condition.op == Op::Nil) return alone(condition, so);
		return comparison(condition, so);
	}

private:
	/// Everything or nothing. @param all Which. @return It.
	static std::optional<json> constant(bool all) { return all ? std::optional<json>(everything()) : std::nullopt; }
	/// A part a store can't say. @return Everything.
	std::optional<json> leftOut() {
		fits_ = false;
		return everything();
	}
	/// Whether an operand has its value now. @param operand It. @return true for a constant or the viewer's.
	static bool known(const Operand& operand) { return operand.from != Operand::From::It; }
	/// A known operand's value. @param operand It. @return It; `was` is nothing in a read.
	const json& now(const Operand& operand) const {
		static const json none;
		if(operand.from == Operand::From::Value) return operand.value;
		return operand.from == Operand::From::Viewer ? valueAt(viewer_, operand.path) : none;
	}
	/// `and` and `or`, or their opposites. @param condition It. @param so Whether it must hold. @return It.
	std::optional<json> parts(const Condition& condition, bool so) {
		const bool all = (condition.op == Op::All) == so; // not (a or b) is (not a) and (not b)
		json made = json::array();
		for(const Condition& part : condition.parts) {
			std::optional<json> one = of(part, so);
			if(all && !one) return std::nullopt;
			if(!all && one && one->empty()) return everything();
			if(one && !one->empty()) made.push_back(std::move(*one));
		}
		if(made.empty()) return constant(all);
		if(made.size() == 1) return made.front();
		return json{{all ? "all" : "any", std::move(made)}};
	}
	/// `it.hidden` or `(nil? it.left)`. @param condition It. @param so Whether it must hold. @return It.
	std::optional<json> alone(const Condition& condition, bool so) {
		if(known(condition.left)) {
			const json& value = now(condition.left);
			const bool is = condition.op == Op::Nil ? value.is_null() : !value.is_null() && value != false;
			return constant(is == so);
		}
		if(condition.left.path.empty()) return constant((condition.op == Op::Truthy) == so); // the record itself
		const std::string field = dotted(condition.left.path);
		if(condition.op == Op::Nil) return json{{field, {{so ? "==" : "!=", nullptr}}}};
		if(!so) return json{{"any", {{{field, nullptr}}, {{field, false}}}}};
		return json{{"all", {{{field, {{"!=", nullptr}}}}, {{field, {{"!=", false}}}}}}};
	}
	/// A comparison. @param condition It. @param so Whether it must hold. @return It.
	std::optional<json> comparison(const Condition& condition, bool so) {
		const bool left = known(condition.left);
		const bool right = known(condition.right);
		if(left && right) {
			Facts facts;
			facts.viewer = &viewer_;
			const std::optional<bool> said = holds(condition, facts);
			return constant(said && *said == so);
		}
		if(!left && !right) return leftOut(); // one field with another
		const Operand& field = left ? condition.right : condition.left;
		const json& value = now(left ? condition.left : condition.right);
		if(field.path.empty() || value.is_structured()) return leftOut();
		const std::string name = dotted(field.path);
		if(condition.op == Op::Equal) return json{{name, {{so ? "==" : "!=", value}}}};
		if(value.is_null()) return std::nullopt; // neither true nor false
		Op op = left ? turned(condition.op) : condition.op;
		if(!so) op = opposite(op);
		return json{{name, {{wordOf(op), value}}}};
	}

	const json& viewer_; ///< The viewer.
	bool& fits_;         ///< See whereOf().
};

} // namespace

std::optional<json> whereOf(const Condition& condition, const json& viewer, bool& fits) {
	fits = true;
	return Wheres(viewer, fits).of(condition, true);
}

} // namespace affresco::server
