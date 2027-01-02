/// @file
/// The machine (Machine.hpp): one function per instruction, and calls on its own stack.

#include "machine/Machine.hpp"
#include "machine/Marks.hpp"
#include "natives/Sets.hpp"

#include <affresco/notation/Lexer.hpp>

#include <algorithm>
#include <array>
#include <ranges>
#include <set>
#include <string>
#include <utility>

namespace affresco::lisp {

namespace {

/// Most values the stack holds: its share of the memory, whatever the call depth.
constexpr std::size_t maxStack = std::size_t{1} << 22U;
/// The stack a run leaves behind it, in values or frames: past this one is given back when its event ends.
constexpr std::size_t keptStack = std::size_t{1} << 14U;
/// Most runs inside runs (a host's primitive calling back, macro expansion): each uses the native stack.
constexpr std::size_t maxNestedRuns = 64;

/// Counts a nested run, for as long as it lasts.
class RunGuard {
public:
	/// Enters a run.
	/// @param nesting The counter.
	explicit RunGuard(std::size_t& nesting) noexcept : nesting_(nesting) { ++nesting_; }
	~RunGuard() { --nesting_; }
	RunGuard(const RunGuard&) = delete;
	RunGuard& operator=(const RunGuard&) = delete;

private:
	std::size_t& nesting_; ///< See the constructor.
};

/// A copy of a call's arguments, which code that the call runs may not move by growing the stack: in the
/// caller's frame when there are few of them, as most calls have, and on the heap otherwise.
class CopiedArguments {
public:
	/// Copies arguments. @param arguments They.
	explicit CopiedArguments(std::span<const Value> arguments) {
		if(arguments.size() <= few) {
			std::ranges::copy(arguments, few_.begin());
			copied_ = std::span<const Value>(few_.data(), arguments.size());
		} else {
			many_.assign(arguments.begin(), arguments.end());
			copied_ = many_;
		}
	}
	~CopiedArguments() = default;
	CopiedArguments(const CopiedArguments&) = delete;
	CopiedArguments& operator=(const CopiedArguments&) = delete;
	CopiedArguments(CopiedArguments&&) = delete;
	CopiedArguments& operator=(CopiedArguments&&) = delete;

	/// The copy. @return It, valid as long as this.
	[[nodiscard]] std::span<const Value> values() const noexcept { return copied_; }

private:
	static constexpr std::size_t few = 8; ///< The most arguments kept in the frame.
	std::array<Value, few> few_{};        ///< Few arguments.
	std::vector<Value> many_;             ///< More.
	std::span<const Value> copied_;       ///< Whichever holds them.
};

} // namespace

void Machine::leaveRegion() {
	if(--regions_ != 0) return;
	heap.release(region_);
	if(stack_.capacity() > keptStack && frames_.empty()) std::vector<Value>().swap(stack_);
	if(frames_.capacity() > keptStack && frames_.empty()) std::vector<Frame>().swap(frames_);
}

Machine::Machine(Interpreter& owner, const Limits& limits)
    : owner_(owner), limits_(limits), budget_(limits.budget), macroOperations_(limits.macroOperations) {
	noAuthors_ = authorSet("");
	ran_ = noAuthors_;
	const Budget unlimited{static_cast<std::size_t>(-1), static_cast<std::size_t>(-1)};
	const Budget start = budget_;
	budget_ = unlimited; // what the language itself costs to load isn't a program's
	defineNumbers(*this);
	defineCollections(*this);
	defineText(*this);
	defineViews(*this);
	definePrelude(*this);
	defineForms(*this);
	defineFunctions(*this);
	defineSequences(*this);
	defineStrings(*this);
	defineSets(*this);
	budget_ = start;
	heap.setBudget(&budget_);
	stack_.reserve(1024);
}

const std::array<Machine::Handle, static_cast<std::size_t>(Op::Count)>& Machine::handles() noexcept {
	static const std::array<Handle, static_cast<std::size_t>(Op::Count)> table = {&Machine::opConst,
	                                                                              &Machine::opLocal,
	                                                                              &Machine::opSetLocal,
	                                                                              &Machine::opCapture,
	                                                                              &Machine::opSelf,
	                                                                              &Machine::opGlobal,
	                                                                              &Machine::opPop,
	                                                                              &Machine::opJump,
	                                                                              &Machine::opJumpIfFalse,
	                                                                              &Machine::opJumpIfFalseKeep,
	                                                                              &Machine::opJumpIfTrueKeep,
	                                                                              &Machine::opJumpIfNotNilKeep,
	                                                                              &Machine::opCall,
	                                                                              &Machine::opTailCall,
	                                                                              &Machine::opReturn,
	                                                                              &Machine::opClosure,
	                                                                              &Machine::opBuildList,
	                                                                              &Machine::opBuildVector,
	                                                                              &Machine::opBuildMap,
	                                                                              &Machine::opSplice,
	                                                                              &Machine::opRecur,
	                                                                              &Machine::opThrow,
	                                                                              &Machine::opTryBegin,
	                                                                              &Machine::opTryEnd};
	return table;
}

Value Machine::call(const Value& function, std::span<const Value> arguments) {
	const CopiedArguments copy(arguments); // they may stand on the stack
	const std::span<const Value> copied = copy.values();
	startRecord();
	const std::size_t floor = frames_.size();
	const std::size_t height = stack_.size();
	const std::size_t handlers = handlers_.size();
	const RunGuard guard(nesting_);
	if(nesting_ > maxNestedRuns) {
		const auto [place, definition] = currentPlace();
		throw LispError(place.file ? *place.file : "", place.line, place.column, definition,
		                "calls through macros or primitives nested too deeply", true);
	}
	stack_.push_back(function);
	stack_.insert(stack_.end(), copied.begin(), copied.end());
	try {
		invoke(static_cast<std::uint32_t>(copied.size()), false);
		run(floor);
	} catch(const Problem& problem) { // raised by the call itself, before a frame took it
		unwind(floor);
		stack_.resize(height);
		handlers_.resize(handlers);
		const auto [place, definition] = currentPlace();
		throw LispError(place.file ? *place.file : "", place.line, place.column, definition, problem.message,
		                problem.exhausted);
	} catch(...) {
		unwind(floor);
		stack_.resize(height);
		handlers_.resize(handlers);
		throw;
	}
	return pop();
}

Value Machine::runThunk(const Code* code) {
	startRecord();
	const std::size_t floor = frames_.size();
	const std::size_t height = stack_.size();
	const std::size_t handlers = handlers_.size();
	const RunGuard guard(nesting_);
	pushThunk(code, nullptr);
	try {
		run(floor);
	} catch(...) {
		unwind(floor);
		stack_.resize(height);
		handlers_.resize(handlers);
		throw;
	}
	return pop();
}

Value Machine::force(Global& global) {
	ensureCompiled(global);
	if(global.state == Global::State::Lazy) {
		startRecord();
		const std::size_t floor = frames_.size();
		const std::size_t height = stack_.size();
		const RunGuard guard(nesting_);
		global.state = Global::State::Running;
		pushThunk(global.thunk, &global);
		try {
			run(floor);
		} catch(...) {
			unwind(floor);
			stack_.resize(height);
			throw;
		}
	}
	if(global.state != Global::State::Ready) throw LispError("", 0, 0, "", notDefinedMessage(global.name));
	return global.value;
}

void Machine::pushThunk(const Code* code, Global* storeTo) {
	stack_.emplace_back(); // where a function would stand
	Frame frame;
	frame.code = code;
	frame.base = stack_.size();
	frame.authors = authorsFor(code);
	frame.storeTo = storeTo;
	noteRan(code);
	stack_.resize(stack_.size() + code->slots);
	frames_.push_back(frame);
}

const AuthorSet* Machine::authorsFor(const Code* code) {
	return frames_.empty() ? code->authors : unite(frames_.back().authors, code->authors);
}

void Machine::run(std::size_t floor) {
	for(;;) {
		try {
			while(frames_.size() > floor) step();
			return;
		} catch(const Problem& problem) {
			raise(problem, floor);
		}
	}
}

void Machine::step() {
	Frame& frame = frames_.back();
	const Instruction& instruction = frame.code->ops[frame.ip++];
	spend(1);
	if(--untilLook_ == 0) lookAtTime();
	(this->*handles()[static_cast<std::size_t>(instruction.op)])(instruction);
}

std::pair<Place, std::string> Machine::currentPlace() const {
	for(const Frame& frame : std::views::reverse(frames_)) {
		const Code* code = frame.code->library ? frame.origin : frame.code;
		if(!code) continue;
		const std::uint32_t at = frame.code->library ? frame.originIp : frame.ip;
		const std::uint32_t ip = at > 0 ? at - 1 : 0;
		return {ip < code->places.size() ? code->places[ip] : Place{}, code->definition};
	}
	return {};
}

void Machine::raise(const Problem& problem, std::size_t floor) {
	const std::size_t lowest = [&] {
		std::size_t index = handlers_.size();
		while(index > 0 && handlers_[index - 1].frames > floor) --index;
		return index;
	}();
	if(problem.exhausted || handlers_.size() == lowest) {
		const auto [place, definition] = currentPlace();
		handlers_.resize(lowest);
		unwind(floor);
		throw LispError(place.file ? *place.file : "", place.line, place.column, definition, problem.message,
		                problem.exhausted);
	}
	const Handler handler = handlers_.back();
	handlers_.pop_back();
	unwind(handler.frames);
	stack_.resize(handler.height);
	if(problem.hasValue) {
		stack_.push_back(problem.value);
	} else {
		std::vector<MapEntry> entries;
		const Value message = heap.string(problem.message); // it may quote any value
		entries.push_back({"message", heap.tracesMarks() ? message.withMark(true) : message});
		stack_.push_back(heap.map(std::move(entries)));
	}
	if(handler.whole) { // a finally runs, then raises it again as it was
		stack_.push_back(heap.string(problem.message));
		stack_.push_back(Value::boolean(problem.hasValue));
	}
	frames_.back().ip = handler.target;
}

void Machine::unwind(std::size_t count) noexcept {
	while(frames_.size() > count) {
		if(Global* global = frames_.back().storeTo) global->state = Global::State::Lazy;
		frames_.pop_back();
	}
}

namespace {

/// A set or a vector called as a function: `(#{1 2} 1)` is the member or nil, `([10 20] 1)` the item at an
/// index, which must be inside it, as Clojure's.
/// @param machine The machine.
/// @param callee The set or the vector.
/// @param arguments Its arguments.
/// @return The member or the item.
/// @throws Problem If there isn't one argument, or a vector's isn't an index inside it.
Value calledCollection(Machine& machine, const Value& callee, std::span<const Value> arguments) {
	if(arguments.size() != 1)
		throw Problem("a " + std::string(callee.kind() == Kind::Set ? "set" : "vector") +
		              " as a function takes one argument, and was given " + std::to_string(arguments.size()));
	const Value& argument = arguments.front();
	if(callee.kind() == Kind::Set) {
		const Value member = setMember(machine, callee, argument).value_or(Value());
		return argument.holdsMarks() || callee.holdsMarks() ? member.withMark(true) : member;
	}
	const std::optional<std::int64_t> index = wholeNumber(argument);
	if(!index)
		throw Problem("a vector as a function takes an index, and was given " + std::string(describeKind(argument)));
	if(*index < 0 || static_cast<std::size_t>(*index) >= callee.count())
		throw Problem("a vector as a function: the index " + std::to_string(*index) + " is outside it, of " +
		              std::to_string(callee.count()) + (callee.count() == 1 ? " item" : " items"));
	const Value item = callee.at(static_cast<std::size_t>(*index));
	return argument.marked() ? item.withMark(true) : item;
}

} // namespace

void Machine::invoke(std::uint32_t count, bool tail) {
	const Value callee = stack_[stack_.size() - count - 1];
	switch(callee.kind()) {
	case Kind::Function:
		enter(static_cast<const ClosureObject*>(callee.pointer()), count, tail);
		return;
	case Kind::Native:
		callNative(static_cast<const NativeObject*>(callee.pointer()), count, tail);
		return;
	case Kind::Keyword:
	case Kind::Map: // (:a m), (m :a), each with a default
		invokeLookup(callee, count);
		return;
	case Kind::Set:
	case Kind::Vector:
		finishCall(
		    calledCollection(*this, callee, std::span<const Value>(stack_.data() + stack_.size() - count, count)),
		    count);
		return;
	default:
		throw Problem("this isn't a function: it is " + std::string(describeKind(callee)));
	}
}

void Machine::invokeLookup(const Value& callee, std::uint32_t count) {
	if(count < 1 || count > 2) throw Problem("a keyword or a map as a function takes one or two arguments");
	const std::span<const Value> arguments(stack_.data() + stack_.size() - count, count);
	const Value map = callee.kind() == Kind::Map ? callee : arguments[0];
	if(map.kind() != Kind::Map && !map.isNil())
		throw Problem("a keyword as a function takes a map, and was given " + std::string(describeKind(map)));
	const std::string_view key = callee.kind() == Kind::Map ? keyText(arguments[0]) : callee.text();
	spendLookup(map, key);
	bool found = false;
	const Value member = map.lookup(key, &found);
	const Value given = found || count == 1 ? member : arguments[1];
	const bool named = callee.marked() || (callee.kind() == Kind::Map && arguments[0].marked());
	finishCall(named ? given.withMark(true) : given, count);
}

void Machine::bindArguments(const Code* code, std::uint32_t count) {
	if(count < code->arity || (count > code->arity && !code->variadic)) {
		const std::string name =
		    code->name.empty() ? "this function" : "\"" + notation::Lexer::excerpt(code->name) + "\"";
		throw Problem(name + " takes " + (code->variadic ? "at least " : "") + std::to_string(code->arity) +
		              " arguments, and was given " + std::to_string(count));
	}
	if(!code->variadic) return;
	const std::size_t extra = count - code->arity;
	const auto first = stack_.end() - static_cast<std::ptrdiff_t>(extra);
	std::vector<Value> rest(first, stack_.end());
	stack_.erase(first, stack_.end());
	stack_.push_back(heap.sequence(Kind::Vector, std::move(rest)));
}

void Machine::enter(const ClosureObject* closure, std::uint32_t count, bool tail) {
	const Code* code = closure->code;
	bindArguments(code, count);
	noteRan(code);
	const std::uint32_t params = code->arity + (code->variadic ? 1 : 0);
	if(tail) {
		Frame& frame = frames_.back();
		const auto arguments = stack_.end() - static_cast<std::ptrdiff_t>(params);
		stack_[frame.base - 1] = Value::object(Kind::Function, closure);
		std::move(arguments, stack_.end(), stack_.begin() + static_cast<std::ptrdiff_t>(frame.base));
		stack_.resize(frame.base + code->slots);
		frame.authors = unite(frame.authors, code->authors); // whoever it replaces stays on the record
		if(!frame.code->library) { // an error in the language's own function names who called it
			frame.origin = frame.code;
			frame.originIp = frame.ip;
		}
		frame.code = code;
		frame.closure = closure;
		frame.ip = 0;
		return;
	}
	if(frames_.size() >= limits_.callDepth)
		exhausted("calls nested more than " + std::to_string(limits_.callDepth) + " deep");
	Frame frame;
	frame.code = code;
	frame.closure = closure;
	frame.base = stack_.size() - params;
	frame.authors = authorsFor(code);
	stack_.resize(frame.base + code->slots);
	if(stack_.size() > maxStack) exhausted("the stack holds more than " + std::to_string(maxStack) + " values");
	frames_.push_back(frame);
}

void Machine::callNative(const NativeObject* native, std::uint32_t count, bool tail) {
	if(native->spread) { // (apply f a b items): the items go on the stack, and f is called
		if(count < 2) throw Problem("apply takes a function and a list of arguments");
		const Value items = stack_.back();
		if(!items.isSequence() && !items.isNil())
			throw Problem("apply's last argument is a list or a vector, not " + std::string(describeKind(items)));
		stack_.pop_back();
		spend(items.count());
		if(stack_.size() + items.count() > maxStack)
			exhausted("the stack holds more than " + std::to_string(maxStack) + " values");
		for(std::size_t at = 0; at < items.count(); ++at) stack_.push_back(items.at(at));
		const auto spread = static_cast<std::uint32_t>(count - 2 + items.count());
		stack_.erase(stack_.end() - static_cast<std::ptrdiff_t>(spread) - 2); // apply itself
		invoke(spread, tail);
		return;
	}
	if(native->function) {
		const std::span<const Value> arguments(stack_.data() + stack_.size() - count, count);
		const Value result = native->function(*this, arguments);
		finishCall(heap.tracesMarks() ? carried(native->name, arguments, result) : result, count);
		return;
	}
	const CopiedArguments arguments(std::span<const Value>(stack_.data() + stack_.size() - count, count));
	const Value result = callHost(native, arguments.values());
	finishCall(heap.tracesMarks() ? carried(native->name, arguments.values(), result) : result,
	           count); // a copy: the host may run code that grows the stack
}

Value Machine::callHost(const NativeObject* native, std::span<const Value> arguments) {
	if(pure_ && !native->host.pure)
		throw Problem("\"" + notation::Lexer::excerpt(native->name) +
		              "\" reaches outside the program, and building can't");
	lookAtTime(); // a host's call may be long for one instruction
	try {
		if(gate_) {
			const std::vector<std::string>& authors = authorsOnStack();
			const std::vector<std::string>& ran = authorsThatRan();
			const auto [place, definition] = currentPlace();
			gate_({native->name, native->host.capability, authors, ran, place, namedBy(native, arguments)});
		}
		return native->host.call(owner_, arguments);
	} catch(const Refusal& refusal) {
		throw Problem(refusal.what());
	}
}

std::string_view Machine::namedBy(const NativeObject* native, std::span<const Value> arguments) const {
	if(frames_.empty() || arguments.empty()) return {};
	const Kind kind = arguments[0].kind();
	if(kind != Kind::String && kind != Kind::Keyword) return {};
	// The code calling it is the frame's: a native runs in its caller's frame, and `apply` or a function given a value
	// uses the step as a value, which no text written out covers
	const Code& code = *frames_.back().code;
	for(const NamedCall& call : code.named) {
		const Global& global = *code.globals[call.global];
		if(call.text == arguments[0].text() && global.value.kind() == Kind::Native && global.value.pointer() == native)
			return call.text;
	}
	return {};
}

void Machine::finishCall(Value result, std::uint32_t count) { // a copy: it may stand on the stack
	stack_.resize(stack_.size() - count - 1);
	stack_.push_back(result);
}

std::vector<Value> Machine::takeBuilt(std::uint32_t count) {
	const auto first = stack_.end() - static_cast<std::ptrdiff_t>(count);
	std::vector<Value> items;
	items.reserve(count);
	for(auto item = first; item != stack_.end(); ++item) {
		if(item->kind() != Kind::Splice) {
			items.push_back(*item);
			continue;
		}
		const Value spread = static_cast<const SpliceObject*>(item->pointer())->value;
		if(!spread.isSequence() && !spread.isNil())
			throw Problem("~@ spreads a list or a vector, not " + std::string(describeKind(spread)));
		spend(spread.count());
		for(std::size_t at = 0; at < spread.count(); ++at) items.push_back(spread.at(at));
	}
	stack_.erase(first, stack_.end());
	return items;
}

void Machine::opConst(const Instruction& instruction) {
	stack_.push_back(frames_.back().code->constants[instruction.a]);
}

void Machine::opLocal(const Instruction& instruction) { stack_.push_back(stack_[frames_.back().base + instruction.a]); }

void Machine::opSetLocal(const Instruction& instruction) {
	stack_[frames_.back().base + instruction.a] = stack_.back();
	stack_.pop_back();
}

void Machine::opCapture(const Instruction& instruction) {
	stack_.push_back(frames_.back().closure->captured[instruction.a]);
}

void Machine::opSelf(const Instruction& /*instruction*/) {
	stack_.push_back(Value::object(Kind::Function, frames_.back().closure));
}

void Machine::opGlobal(const Instruction& instruction) {
	Global& global = *frames_.back().code->globals[instruction.a];
	if(global.state == Global::State::Deferred) ensureCompiled(global);
	switch(global.state) {
	case Global::State::Ready:
		stack_.push_back(global.value);
		return;
	case Global::State::Lazy: // work it out, then run this instruction again
		--frames_.back().ip;
		global.state = Global::State::Running;
		pushThunk(global.thunk, &global);
		return;
	case Global::State::Running:
		throw Problem("the value of \"" + notation::Lexer::excerpt(global.name) + "\" depends on itself");
	default:
		throw Problem(notDefinedMessage(global.name));
	}
}

void Machine::opPop(const Instruction& /*instruction*/) { stack_.pop_back(); }

void Machine::opJump(const Instruction& instruction) { frames_.back().ip = instruction.a; }

void Machine::opJumpIfFalse(const Instruction& instruction) {
	if(!pop().truthy()) frames_.back().ip = instruction.a;
}

void Machine::opJumpIfFalseKeep(const Instruction& instruction) {
	if(!stack_.back().truthy()) frames_.back().ip = instruction.a;
	else stack_.pop_back();
}

void Machine::opJumpIfTrueKeep(const Instruction& instruction) {
	if(stack_.back().truthy()) frames_.back().ip = instruction.a;
	else stack_.pop_back();
}

void Machine::opJumpIfNotNilKeep(const Instruction& instruction) {
	if(!stack_.back().isNil()) frames_.back().ip = instruction.a;
	else stack_.pop_back();
}

void Machine::opCall(const Instruction& instruction) { invoke(instruction.a, false); }

void Machine::opTailCall(const Instruction& instruction) { invoke(instruction.a, true); }

void Machine::opReturn(const Instruction& /*instruction*/) {
	const Value result = pop();
	const Frame frame = frames_.back();
	frames_.pop_back();
	stack_.resize(frame.base - 1);
	if(frame.storeTo) {
		heap.pin(); // a global lasts, and what it holds with it
		frame.storeTo->value = result;
		frame.storeTo->state = Global::State::Ready;
		return; // the instruction that asked for it runs again
	}
	stack_.push_back(result);
}

void Machine::opClosure(const Instruction& instruction) {
	const Frame& frame = frames_.back();
	const Code* code = frame.code->functions[instruction.a];
	auto* closure = heap.make<ClosureObject>(code->captures.size() * sizeof(Value));
	closure->code = code;
	closure->captured.reserve(code->captures.size());
	for(const CaptureSource& source : code->captures) {
		if(source.index == selfCapture) closure->captured.push_back(Value::object(Kind::Function, frame.closure));
		else
			closure->captured.push_back(source.local ? stack_[frame.base + source.index]
			                                         : frame.closure->captured[source.index]);
	}
	stack_.push_back(Value::object(Kind::Function, closure));
}

void Machine::opBuildList(const Instruction& instruction) {
	const Place place = frames_.back().code->constants[instruction.b].place();
	std::vector<Value> items = takeBuilt(instruction.a);
	stack_.push_back(heap.sequence(Kind::List, std::move(items), place));
}

void Machine::opBuildVector(const Instruction& instruction) {
	const Place place = frames_.back().code->places[frames_.back().ip - 1];
	std::vector<Value> items = takeBuilt(instruction.a);
	stack_.push_back(heap.sequence(Kind::Vector, std::move(items), place));
}

void Machine::opBuildMap(const Instruction& instruction) {
	const auto first = stack_.end() - static_cast<std::ptrdiff_t>(instruction.a) * 2;
	std::vector<MapEntry> entries;
	entries.reserve(instruction.a);
	std::set<std::string_view> seen;
	bool named = false; // whether a key is marked: the map then tells it
	for(auto item = first; item != stack_.end(); item += 2) {
		const std::string_view key = keyText(*item);
		if(!seen.insert(key).second) throw Problem("a map with the same key twice");
		entries.push_back({key, *(item + 1)});
		named = named || item->marked();
	}
	const Place place = frames_.back().code->places[frames_.back().ip - 1];
	stack_.erase(first, stack_.end());
	const Value made = heap.map(std::move(entries), place);
	stack_.push_back(named ? made.withMark(true) : made);
}

void Machine::opSplice(const Instruction& /*instruction*/) {
	auto* splice = heap.make<SpliceObject>();
	splice->value = stack_.back();
	stack_.back() = Value::object(Kind::Splice, splice);
}

void Machine::opRecur(const Instruction& instruction) {
	const std::size_t base = frames_.back().base + instruction.b;
	const auto first = stack_.end() - static_cast<std::ptrdiff_t>(instruction.a);
	std::move(first, stack_.end(), stack_.begin() + static_cast<std::ptrdiff_t>(base));
	stack_.erase(first, stack_.end());
}

void Machine::opThrow(const Instruction& instruction) {
	if(instruction.b != 0) { // again, after a finally
		const bool thrown = pop().truthy();
		const std::string message(pop().text());
		const Value value = pop();
		if(thrown) throw Problem(message, value);
		throw Problem(message);
	}
	const Value value = pop();
	const Value written = frames_.back().code->constants[instruction.a];
	// A message from the form itself is shown; one computed from values never is
	throw Problem(written.kind() == Kind::String ? std::string(written.text())
	                                             : "a condition was thrown and nothing caught it",
	              value);
}

void Machine::opTryBegin(const Instruction& instruction) {
	handlers_.push_back({frames_.size(), stack_.size(), instruction.a, instruction.b != 0});
}

void Machine::opTryEnd(const Instruction& /*instruction*/) { handlers_.pop_back(); }

} // namespace affresco::lisp
