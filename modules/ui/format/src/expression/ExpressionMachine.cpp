/// @file
/// The machine that evaluates typed expressions: nodes, function calls, paths, variables and templates.

#include "ExpressionMachine.hpp"

#include "DeviceMarks.hpp"
#include "ExpressionParser.hpp"
#include "Models.hpp"
#include "Reads.hpp"
#include "ScopeLayers.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <charconv>
#include <ranges>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace affresco::format::detail {

/// A key of a path, ready to follow: a name, a position, or neither (which gives null).
struct PathKey {
	/// What a key is.
	enum class Kind : std::uint8_t { Name, Index, Missing };
	Kind kind = Kind::Missing; ///< What it is.
	std::string_view name;     ///< Kind::Name; a view into the node or an evaluated Value.
	std::int64_t index = 0;    ///< Kind::Index.
};

namespace {

/// An evaluated key: a text is a name, an integer a position, anything else leads nowhere.
/// @param value The key's value; must outlive the PathKey.
/// @return The key.
PathKey keyOf(const Value& value) noexcept {
	if(value.isText()) return {PathKey::Kind::Name, value.text(), 0};
	if(value.isInteger()) return {PathKey::Kind::Index, {}, value.integer()};
	return {};
}

/// The value at a place of the state.
/// @param state The state.
/// @param pointer The place, as a JSON Pointer.
/// @return The value, or nullptr if there is none.
const json* lying(const json& state, std::string_view pointer) {
	const json* current = &state;
	while(!pointer.empty()) {
		pointer.remove_prefix(1); // the '/'
		const std::size_t end = std::min(pointer.find('/'), pointer.size());
		std::string key(pointer.substr(0, end));
		pointer.remove_prefix(end);
		for(std::size_t at = key.find('~'); at != std::string::npos; at = key.find('~', at + 1))
			key.replace(at, 2, key[at + 1] == '1' ? "/" : "~");
		if(current->is_array()) {
			std::size_t index = 0;
			const auto [last, error] = std::from_chars(key.data(), key.data() + key.size(), index);
			if(error != std::errc() || last != key.data() + key.size() || index >= current->size()) return nullptr;
			current = &(*current)[index];
		} else if(const auto it = current->find(key); it != current->end()) {
			current = &*it;
		} else {
			return nullptr;
		}
	}
	return current;
}

/// Follows keys from a value.
/// @param current The value.
/// @param keys The keys.
/// @return The value they lead to, or null if it doesn't exist. `length` gives a list's or a text's size.
Value follow(Value current, std::span<const PathKey> keys) {
	for(const PathKey& key : keys) {
		if(key.kind == PathKey::Kind::Name) {
			if(current.isObject())
				if(std::optional<Value> member = current.member(key.name)) {
					current = std::move(*member);
					continue;
				}
			if(key.name == "length" && current.isList())
				return Value::fromInteger(static_cast<std::int64_t>(current.size()));
			if(key.name == "length" && current.isText())
				return Value::fromInteger(static_cast<std::int64_t>(current.text().size()));
			return {};
		}
		if(key.kind == PathKey::Kind::Index && current.isList() && key.index >= 0 &&
		   static_cast<std::size_t>(key.index) < current.size()) {
			current = current.item(static_cast<std::size_t>(key.index));
			continue;
		}
		return {};
	}
	return current;
}

/// A few values on the stack, more on the heap: a call's arguments or a path's keys.
/// @tparam T The element.
template <typename T> class SmallList {
public:
	/// Makes room.
	/// @param size How many there will be.
	explicit SmallList(std::size_t size) : size_(size) {
		if(size > inline_.size()) heap_.resize(size);
	}
	/// The elements.
	[[nodiscard]] std::span<T> items() noexcept {
		return size_ > inline_.size() ? std::span<T>(heap_) : std::span<T>(inline_.data(), size_);
	}

private:
	std::array<T, 4> inline_{}; ///< Up to four.
	std::vector<T> heap_;       ///< More.
	std::size_t size_;          ///< How many.
};

/// Tells whether a function takes a number of arguments.
/// @param function The function.
/// @param count The number.
/// @return Whether it is within the function's fewest and most.
bool takesCount(const Function& function, std::size_t count) noexcept {
	return count >= function.fewest && count <= function.most;
}

/// What a call with the wrong number of arguments says.
/// @param function The function.
/// @return "expected 2 arguments", "expected at least one argument", "expected 2 to 3 arguments".
std::string arityProblem(const Function& function) {
	if(function.fewest == function.most) return "expected " + std::to_string(function.fewest) + " arguments";
	if(function.most == unlimited) return "expected at least one argument";
	return "expected " + std::to_string(function.fewest) + " to " + std::to_string(function.most) + " arguments";
}

} // namespace

/* Places */

std::string Place::text() const {
	std::vector<const Place*> chain;
	for(const Place* place = this; place; place = place->parent) chain.push_back(place);
	std::string result;
	for(const Place* place : chain | std::views::reverse) {
		if(place->root) result += *place->root;
		if(!place->key.empty()) result.append(".").append(place->key);
		if(place->index != noIndex) result += "[" + std::to_string(place->index) + "]";
	}
	return result;
}

void Machine::fail(const Place& place, const std::string& message) { expect::fail(place.text(), message); }

void Machine::appendText(std::string& text, std::string_view piece, const Place& place) {
	// A few operations can build a long text (a join of joins): its length is limited, not only the work
	if(piece.size() > textLimit - text.size())
		fail(place, "text too long (more than " + std::to_string(textLimit >> 20) + " MiB)");
	text += piece;
}

/* Calls */

std::size_t Call::size() const noexcept {
	return node_.function && node_.function->decide ? node_.children.size() : values_.size();
}

double Call::number(std::size_t index) const {
	if(!values_[index].isNumber()) fail("expected a number, got " + values_[index].dump());
	return values_[index].number();
}

bool Call::allIntegers() const noexcept { return std::ranges::all_of(values_, &Value::isInteger); }

Value Call::evaluate(std::size_t index) const { return machine_.run(node_.children[index], at_); }

Value Call::evaluateToChoose(std::size_t index) const { return machine_.runToChoose(node_.children[index], at_); }

Value Call::firstThat(bool (*gives)(const Value& value), Value none) const {
	Value last = std::move(none);
	for(std::size_t i = 0; i < node_.children.size(); ++i) {
		const Machine::ChoiceScope choice(machine_);
		last = evaluate(i);
		if(i + 1 == node_.children.size() || gives(last)) {
			choice.given();
			break;
		}
	}
	return last;
}

const Value* Call::literal(std::size_t index) const noexcept {
	const Node& argument = node_.children[index];
	return argument.kind == Node::Kind::Literal ? &argument.value : nullptr;
}

Value Call::evaluateFor(std::size_t index, const Value& item, std::size_t position) const {
	return machine_.runFor(node_.children[index], at_, item, position);
}

Value Call::evaluateFold(std::size_t index, const Value& item, std::size_t position, const Value& accumulator) const {
	return machine_.runFor(node_.children[index], at_, item, position, &accumulator);
}

void Call::fail(const std::string& message) const { Machine::fail(at_, message); }

void Call::spend(std::size_t operations) const { machine_.spend(operations, at_); }

void Call::appendText(std::string& text, std::string_view piece) const { Machine::appendText(text, piece, at_); }

const Strings* Call::strings() const noexcept { return machine_.context().strings; }

json Call::callProgram(const std::string& name, std::vector<json> arguments) const {
	const Context& context = machine_.context();
	if(!context.program || !*context.program) fail("this screen has no program, so lisp() has nothing to call");
	return (*context.program)(name, std::move(arguments), context.locals, context.event, "lisp('" + name + "')");
}

json Call::callLens(std::string_view address, std::string_view part) const {
	const Context& context = machine_.context();
	if(!context.lenses || !*context.lenses) fail("lensItems() is the lens layer's own");
	return (*context.lenses)(address, part, context.locals, at_.text());
}

/* The machine */

json Machine::evaluateDocument(const json& value, const Place& place) {
	if(value.is_string()) {
		const std::string& text = value.get_ref<const std::string&>();
		return text.contains("{{") ? runTemplate(text, place).toJson() : value;
	}
	if(value.is_object()) {
		if(value.size() == 1 && value.begin().key().starts_with('$')) return run(lower(value), place).toJson();
		// Written straight into the members: the document's keys are already each there once
		json result = json::object();
		auto& members = result.get_ref<json::object_t&>();
		members.reserve(value.size()); // a member's key is const: growing would copy every one
#ifndef NDEBUG
		std::unordered_set<std::string_view> seen;
#endif
		for(const auto& [key, item] : value.items()) {
#ifndef NDEBUG
			[[maybe_unused]] const bool fresh = seen.insert(key).second;
			assert(fresh && "a JSON object holds each key once");
#endif
			members.emplace_back(key, evaluateDocument(item, Place(place, key)));
		}
		return result;
	}
	if(value.is_array()) {
		json result = json::array();
		result.get_ref<json::array_t&>().reserve(value.size());
		for(std::size_t i = 0; i < value.size(); ++i) result.push_back(evaluateDocument(value[i], Place(place, i)));
		return result;
	}
	return value;
}

namespace {

/// Whether a text is one path and nothing else, so that it gives what lies there as it is.
/// @param text The text.
/// @param place Its place, for errors.
/// @return It.
bool isOnePath(std::string_view text, const Place& place) {
	const std::shared_ptr<const Template> shape = templateOf(text, place);
	if(!shape->whole) return false;
	const Node& program = shape->pieces.front().expression->program;
	return program.kind == Node::Kind::Path || (program.kind == Node::Kind::Get && !program.fromValue);
}

} // namespace

json Machine::evaluateMarked(const json& value, const Place& place, const std::string& inside, MarkedParts& parts) {
	const bool operation = value.is_object() && value.size() == 1 && value.begin().key().starts_with('$');
	if(value.is_string() || operation) {
		if(value.is_string() && !value.get_ref<const std::string&>().contains("{{")) return value;
		const bool before = context_.marked->any;
		*context_.marked = {.marks = context_.marked->marks};
		json result = evaluateDocument(value, place);
		const bool path =
		    value.is_string() && context_.marked->any && isOnePath(value.get_ref<const std::string&>(), place);
		addParts(parts, context_.marked->parts(path), inside);
		context_.marked->any = before || context_.marked->any;
		return result;
	}
	if(!value.is_structured()) return value;
	const auto below = [&inside](std::string_view key) {
		std::string pointer = inside;
		appendKey(pointer, key);
		return pointer;
	};
	if(value.is_array()) {
		json list = json::array();
		for(std::size_t i = 0; i < value.size(); ++i)
			list.push_back(evaluateMarked(value[i], Place(place, i), below(std::to_string(i)), parts));
		return list;
	}
	json object = json::object();
	auto& members = object.get_ref<json::object_t&>(); // as evaluateDocument(): each key is there once
	members.reserve(value.size());
	for(const auto& [key, item] : value.items())
		members.emplace_back(key, evaluateMarked(item, Place(place, key), below(key), parts));
	return object;
}

// NOLINTNEXTLINE(readability-make-member-function-const): it spends the event's budget, which the machine holds
void Machine::spend(std::size_t operations, const Place& place) {
	WorkBudget* budget = context_.budget;
	if(budget == nullptr) return;
	if(budget->operations < operations) {
		budget->operations = 0; // spent: what follows in the event stops too
		fail(place, "the event did more than " + std::to_string(operationsPerEvent) +
		                " operations, its work budget: what was running stopped");
	}
	budget->operations -= operations;
}

void Machine::charge(const Value& value, const Place& place) {
	// What a function builds costs its size, so a loop can't fill memory in a few operations. It is charged where it
	// is, not passed through: a move and a destruction per call cost a tenth of a loop over a list
	if(context_.budget == nullptr) return;
	constexpr std::size_t bytesPerOperation = 64;
	if(value.isText()) spend(value.text().size() / bytesPerOperation, place);
	else spend(value.size(), place);
}

Value Machine::run(const Node& node, const Place& place) {
	if(context_.budget != nullptr) spend(1, place); // checked here too: most runs have none, and run() is the hot loop
	switch(node.kind) {
	case Node::Kind::Literal:
		return node.value;
	case Node::Kind::Template:
		return runTemplate(node.text, place);
	case Node::Kind::Get:
		return get(node, place);
	case Node::Kind::Path:
		return lookup(node.text, place);
	case Node::Kind::Call:
		return call(node, place);
	case Node::Kind::Fail:
		fail(Place(place, node.label), node.text);
	case Node::Kind::List: {
		std::vector<Value> items;
		items.reserve(node.children.size());
		for(std::size_t i = 0; i < node.children.size(); ++i) items.push_back(run(node.children[i], Place(place, i)));
		return Value::fromList(std::move(items));
	}
	case Node::Kind::Object:
		break;
	}
	const Place labelled(place, node.label);
	const Place& at = node.label.empty() ? place : labelled; // "$object": its fields are "<at>.$object.<key>"
	std::vector<Value::Field> fields;
	fields.reserve(node.children.size());
	for(std::size_t i = 0; i < node.children.size(); ++i)
		fields.push_back({node.names[i], run(node.children[i], Place(at, node.names[i]))});
	return Value::fromObject(std::move(fields));
}

Value Machine::runFor(const Node& node, const Place& place, const Value& item, std::size_t position,
                      const Value* accumulator) {
	const Item frame{item_, item, position, accumulator};
	const ItemScope scope(item_, frame);
	return run(node, place);
}

const Value* Machine::accumulator() const noexcept {
	// An inner map or filter inside a fold still sees the fold's acc
	for(const Item* item = item_; item; item = item->parent)
		if(item->accumulator) return item->accumulator;
	return nullptr;
}

Value Machine::call(const Node& node, const Place& place) {
	const Place at(place, node.label);
	const Function* function = node.function;
	if(function && function->changes && context_.reads) context_.reads->addAlways(AlwaysReason::Clock); // the clock
	if(function && function->decide) return decide(*function, node, at);

	// Arguments first, then their number, as evaluating the JSON form did
	SmallList<Value> arguments(node.children.size());
	const std::span<Value> values = arguments.items();
	for(std::size_t i = 0; i < values.size(); ++i) values[i] = run(node.children[i], node.indexed ? Place(at, i) : at);
	if(!function) fail(at, "unknown operator '" + node.label + "'");
	if(function->takes != Takes::One) {
		if(function->spreads && values.size() == 1 && values[0].isList()) return spread(*function, node, at, values[0]);
		if(!takesCount(*function, values.size())) fail(at, arityProblem(*function));
	}
	Value result = function->apply(Call(*this, node, at, values));
	charge(result, at);
	return result;
}

Value Machine::runToChoose(const Node& node, const Place& place) {
	const ChoiceScope choice(*this);
	return run(node, place);
}

Machine::ChoiceScope::ChoiceScope(Machine& machine) : marked_(machine.context_.marked) {
	if(marked_ && marked_->choices) given();
	if(marked_) before_ = *marked_;
}

Machine::ChoiceScope::~ChoiceScope() {
	if(marked_) *marked_ = std::move(before_);
}

Value Machine::decide(const Function& function, const Node& node, const Place& at) {
	if(!takesCount(function, node.children.size())) fail(at, std::string(function.shape));
	return function.decide(Call(*this, node, at, {}));
}

// max(list): the list's items are the arguments
Value Machine::spread(const Function& function, const Node& node, const Place& at, const Value& list) {
	std::vector<Value> items;
	items.reserve(list.size());
	for(std::size_t i = 0; i < list.size(); ++i) items.push_back(list.item(i));
	if(items.size() < function.fewest) fail(at, arityProblem(function));
	Value result = function.apply(Call(*this, node, at, items));
	charge(result, at);
	return result;
}

Value Machine::get(const Node& node, const Place& place) {
	const Place at(place, node.label);
	// The evaluated keys first, then the variable, as evaluating the JSON form did
	std::vector<Value> evaluated(node.children.size()); // most paths have only names and positions: nothing allocated
	for(const Key& key : node.keys)
		if(key.kind == Key::Kind::Expression) evaluated[key.child] = runToChoose(node.children[key.child], at);
	SmallList<PathKey> keys(node.keys.size());
	const std::span<PathKey> path = keys.items();
	for(std::size_t i = 0; i < node.keys.size(); ++i) {
		const Key& key = node.keys[i];
		path[i] = key.kind == Key::Kind::Name    ? PathKey{PathKey::Kind::Name, key.name, 0}
		          : key.kind == Key::Kind::Index ? PathKey{PathKey::Kind::Index, {}, key.index}
		                                         : keyOf(evaluated[key.child]);
	}
	if(!node.fromValue) return walk(node.root, node.text, path, place, node.staticRead ? &node.readPlace : nullptr);
	return follow(run(node.children.back(), at), path);
}

Value Machine::walk(Root root, std::string_view name, std::span<const PathKey> keys, const Place& place,
                    const std::string* readPlace) const {
	if(context_.reads) {
		if(readPlace) noteStaticRead(*readPlace);
		else noteRead(root, name, keys);
	}
	if(context_.marked) noteMarked(root, name, keys);
	if(std::optional<Value> start = variable(root, name, place)) return follow(std::move(*start), keys);
	// computed.<name>: evaluated now; nodes.<id>: a built panel's geometry
	if(keys.empty() || keys.front().kind != PathKey::Kind::Name)
		fail(place, "expected " + std::string(name) + ".<name>");
	if(root == Root::Computed && context_.computedValues) // in place: no copy of the whole value
		if(const json* value = (*context_.computedValues)(keys.front().name))
			return follow(Value::fromJson(*value), keys.subspan(1));
	const NodeLookup& read = *(root == Root::Computed ? context_.computed : context_.nodes);
	return follow(Value::ownJson(read(keys.front().name)), keys.subspan(1));
}

void Machine::noteRead(Root root, std::string_view name, std::span<const PathKey> keys) const {
	if(root == Root::Nodes) { // a panel's geometry: no state change announces it
		context_.reads->addAlways(AlwaysReason::Geometry);
		return;
	}
	std::string pointer;
	if(root == Root::Named) { // a repeat's item lying in the state reads it there, a tracked layer's variable its place
		std::optional<std::string> place = namedReadPlace(name);
		if(!place) return;
		pointer = std::move(*place);
	} else if(root != Root::State) {
		return;
	}
	for(const PathKey& key : keys) { // up to the first key that leads nowhere: what is read lies inside
		if(key.kind == PathKey::Kind::Name) appendKey(pointer, key.name);
		else if(key.kind == PathKey::Kind::Index) appendKey(pointer, std::to_string(key.index));
		else break;
	}
	context_.reads->addPath(pointer);
}

void Machine::noteMarked(Root root, std::string_view name, std::span<const PathKey> keys) const {
	std::string place;
	std::string around;
	for(const PathKey& key : keys) { // up to the first key that leads nowhere, as noteRead()
		if(key.kind == PathKey::Kind::Missing) break;
		around = place;
		appendKey(place, key.kind == PathKey::Kind::Name ? std::string(key.name) : std::to_string(key.index));
	}
	MarkedParts parts = markedAt(root, name, place);
	// A list's or a text's length follows from all there is in it
	const bool length = !keys.empty() && keys.back().kind == PathKey::Kind::Name && keys.back().name == "length";
	if(length && parts.empty() && !markedAt(root, name, around).empty()) parts.emplace_back();
	context_.marked->note(std::move(parts));
}

MarkedParts Machine::markedAt(Root root, std::string_view name, const std::string& place) const {
	const DeviceMarks& marks = *context_.marked->marks;
	switch(root) {
	case Root::State:
		return marks.parts(place);
	case Root::Event:
		for(const Scope* scope = &context_.locals; scope; scope = scope->parent)
			if(const MarkedParts* event = scope->marks ? scope->marks->ofEvent() : nullptr)
				return partsWithin(*event, place);
		return {};
	case Root::Computed: {
		std::string_view key = std::string_view(place).substr(place.empty() ? 0 : 1);
		key = key.substr(0, key.find('/'));
		return marks.marksComputed(key) ? MarkedParts{std::string()} : MarkedParts{};
	}
	case Root::Nodes: // a panel's geometry, unless a variable is called that
		if(!context_.locals.find(name)) return {};
		break;
	case Root::Window:
	case Root::Revision:
	case Root::Named:
		break;
	}
	return namedMarkedAt(name, place);
}

MarkedParts Machine::namedMarkedAt(std::string_view name, const std::string& place) const {
	// A list function's own item: the list was read, and what is worked out from it counts whole
	if((item_ && (name == "it" || name == "index")) || (name == "acc" && accumulator())) return {};
	const DeviceMarks& marks = *context_.marked->marks;
	for(const Scope* scope = &context_.locals; scope; scope = scope->parent) {
		if(!scope->vars.contains(name)) continue;
		MarkedParts parts;
		if(scope->fromState == name) parts = marks.partsShown(scope->origin() + place);
		if(scope->marks) {
			std::string own;
			appendKey(own, name);
			addParts(parts, partsWithin(scope->marks->vars, own + place));
		}
		return parts;
	}
	return marks.variable(name, place);
}

namespace {

/// Whether the read memo is on (setReadMemo); only tests turn it off.
/// @return The switch.
bool& readMemoOn() noexcept {
	static bool on = true;
	return on;
}

} // namespace

void setReadMemo(bool on) noexcept { readMemoOn() = on; }

void Machine::noteStaticRead(const std::string& place) const {
	if(!readMemoOn()) {
		context_.reads->addPath(place);
		return;
	}
	if(readMemoFor_ != context_.reads) { // never while one machine runs; but if so, what was recorded is another's
		readMemoFor_ = context_.reads;
		readMemoSize_ = 0;
	}
	if(!readMemo_) readMemo_.emplace();
	const std::span<const std::string> recorded = std::span(*readMemo_).first(readMemoSize_);
	if(std::ranges::find(recorded, place) != recorded.end()) return; // the same text: already covered
	context_.reads->addPath(place);
	if(readMemoSize_ < readMemo_->size()) (*readMemo_)[readMemoSize_++] = place; // when full: recorded each time
}

std::optional<std::string> Machine::namedReadPlace(std::string_view name) const {
	if((item_ && (name == "it" || name == "index")) || (name == "acc" && accumulator())) return std::nullopt;
	std::optional<std::string> place = namedPlace(name);
	if(!place && name == "data" && !context_.locals.find(name)) place = places::data; // the records (DataLayer)
	return place;
}

// A row's number is read under its list ("/items/~i"), which the children lists mark when rows are numbered again
std::optional<std::string> Machine::namedPlace(std::string_view name) const {
	for(const Scope* scope = &context_.locals; scope; scope = scope->parent) {
		if(!scope->vars.contains(name)) continue;
		if(scope->tracking && scope->tracking->tracks(name)) { // a layer's variable (ScopeLayers)
			std::string place = layerPlace(scope->layer);
			appendKey(place, name);
			return place;
		}
		if(scope->fromState == name) return scope->origin();
		if(scope->place.index == name && scope->place.row != ItemPlace::noRow) {
			std::string list = scope->listPlace();
			list += '/';
			list += indexKey; // raw: no key escapes to it
			return list;
		}
		return std::nullopt;
	}
	return std::nullopt;
}

Value Machine::global(std::string_view name, const json& given) const {
	if(context_.variables)
		if(const json* built = (*context_.variables)(name)) return Value::fromJson(*built);
	return Value::fromJson(given);
}

std::optional<Value> Machine::variable(Root root, std::string_view name, const Place& place) const {
	switch(root) {
	case Root::State:
		return Value::fromJson(context_.state);
	case Root::Window:
		return global("window", context_.window);
	case Root::Revision:
		return global("revision", context_.revision);
	case Root::Event:
		return Value::fromJson(context_.event);
	case Root::Computed:
		if(context_.computed) return std::nullopt;
		break;
	case Root::Nodes:
	case Root::Named:
		break;
	}
	if(std::optional<Value> named = namedVariable(name)) return named;
	if(root == Root::Nodes && context_.nodes) return std::nullopt;
	fail(place,
	     "unknown variable '" + std::string(name) +
	         "' (state, event, window, revision, proposals, history, preview, mode, computed, theme, locale, screen, "
	         "nodes, context, commands, keybindings, services, or a name given by repeat, forEach, let, with or a "
	         "component's params)");
}

std::optional<Value> Machine::namedVariable(std::string_view name) const {
	if(item_) { // a list function's `it` and `index` hide any other variable with their names
		if(name == "it") return item_->value;
		if(name == "index") return Value::fromInteger(static_cast<std::int64_t>(item_->index));
		if(name == "acc")
			if(const Value* accumulated = accumulator()) return *accumulated;
	}
	for(const Scope* scope = &context_.locals; scope; scope = scope->parent) {
		const auto local = scope->vars.find(name);
		if(local == scope->vars.end()) continue;
		// While an update records reads, a repeat's item is read where it lies now: an update that changes only
		// inside it keeps the scope, and its copy, built before
		if(context_.reads && scope->fromState == name) {
			if(context_.models && scope->origin().starts_with(modelPlaces)) // a data model's row
				if(json row = (*context_.models)(scope->origin()); !row.is_null())
					return Value::ownJson(std::move(row));
			if(const json* live = lying(context_.state, scope->origin())) return Value::fromJson(*live);
		}
		return Value::fromJson(*local);
	}
	if(const auto global = context_.globals.find(name); global != context_.globals.end())
		return Value::fromJson(*global);
	if(context_.variables)
		if(const json* built = (*context_.variables)(name)) return Value::fromJson(*built);
	return std::nullopt;
}

/* Templates and paths written as text */

std::shared_ptr<Template> splitTemplate(std::string_view text, const Place& place) {
	auto shape = std::make_shared<Template>();
	try {
		// Exactly one placeholder and nothing else: the value keeps its own type
		const std::string_view whole = trim(text);
		if(whole.starts_with("{{") && closing(whole, 2) == whole.size() - 2) {
			shape->pieces.push_back({{}, compiled(whole.substr(2, whole.size() - 4), place)});
			shape->whole = true;
			return shape;
		}
		std::size_t position = 0;
		for(std::size_t start; (start = text.find("{{", position)) != std::string_view::npos;) {
			const std::size_t end = closing(text, start + 2);
			if(end == std::string_view::npos) Machine::fail(place, "unclosed '{{' in \"" + std::string(text) + "\"");
			shape->pieces.push_back({std::string(text.substr(position, start - position)),
			                         compiled(text.substr(start + 2, end - start - 2), place)});
			position = end + 2;
		}
		shape->pieces.push_back({std::string(text.substr(position)), nullptr});
	} catch(const DocumentError&) {
		shape->whole = false; // its expression is invalid: run() reports it
		shape->failure = std::current_exception();
	}
	return shape;
}

Value Machine::runTemplate(std::string_view text, const Place& place) {
	if(!text.contains("{{")) return Value::fromText(text);
	return runTemplate(*templateOf(text, place), place);
}

Value Machine::runTemplate(const Template& shape, const Place& place) {
	if(shape.whole) return run(shape.pieces.front().expression->program, place);

	std::string result;
	for(const Template::Piece& piece : shape.pieces) {
		appendText(result, piece.text, place);
		if(piece.expression) appendText(result, run(piece.expression->program, place).toText(), place);
	}
	if(shape.failure) std::rethrow_exception(shape.failure); // after the placeholders before it, as they come
	Value text = Value::fromText(std::move(result));
	charge(text, place);
	return text;
}

std::vector<Value> Machine::segments(std::string_view path, const Place& place) {
	std::vector<Value> result;
	std::size_t i = 0;
	result.push_back(identifierAt(path, i, place));
	while(i < path.size()) {
		if(path[i] == '.') result.push_back(identifierAt(path, ++i, place));
		else if(path[i] == '[') result.push_back(bracketAt(path, ++i, place));
		else fail(place, "invalid path '" + std::string(path) + "'");
	}
	return result;
}

Value Machine::identifierAt(std::string_view path, std::size_t& i, const Place& place) {
	const std::size_t start = i;
	while(i < path.size() && (std::isalnum(static_cast<unsigned char>(path[i])) || path[i] == '_' || path[i] == '-'))
		++i;
	if(i == start) fail(place, "invalid path '" + std::string(path) + "'");
	return Value::fromText(path.substr(start, i - start));
}

// [3] or [state.current] or [c + 1]: the inner part can be any expression, with brackets of its own
Value Machine::bracketAt(std::string_view path, std::size_t& i, const Place& place) {
	int depth = 1;
	const std::size_t start = i;
	for(; i < path.size() && depth > 0; ++i) {
		if(path[i] == '[') ++depth;
		if(path[i] == ']') --depth;
	}
	if(depth != 0) fail(place, "unclosed '[' in path '" + std::string(path) + "'");

	const std::string_view inner = path.substr(start, i - start - 1);
	const bool number = !inner.empty() &&
	                    std::ranges::all_of(inner, [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
	const std::optional<std::int64_t> index = number ? wholeNumber(inner) : std::nullopt;
	if(number && !index) fail(place, "index '" + std::string(inner) + "' is too large");
	Value key = index ? Value::fromInteger(*index) : runToChoose(compiled(inner, place)->program, place);
	if(!key.isInteger() && !key.isText())
		fail(place, "index '" + std::string(inner) + "' is neither a number nor a key");
	return key;
}

Value Machine::lookup(std::string_view path, const Place& place) {
	const std::vector<Value> parts = segments(path, place);
	std::vector<PathKey> keys;
	keys.reserve(parts.size() - 1);
	for(std::size_t i = 1; i < parts.size(); ++i) keys.push_back(keyOf(parts[i]));
	const std::string_view root = parts.front().text();
	return walk(rootOf(root), root, keys, place);
}

} // namespace affresco::format::detail
