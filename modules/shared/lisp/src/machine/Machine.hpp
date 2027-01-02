#pragma once

/// @file
/// The machine: globals, definitions, the stack and the instructions (README.md, "How it runs"). Calls and
/// returns use its own stack, never the native one, so recursion ends at a limit with an error, however deep.

#include "machine/Namespaces.hpp"
#include "machine/Objects.hpp"

#include <affresco/lisp/DefForms.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <set>
#include <tuple>
#include <vector>

namespace affresco::lisp {

/// How deep a value is walked (compared, printed): deeper values are an error, not a native stack overflow.
inline constexpr int maxValueDepth = 1024;
/// How deep a form is compiled, macro output included.
inline constexpr int maxCompileDepth = 512;

/// A definition of the running program.
struct Definition {
	std::string kind;                   ///< `defn`, `defscreen`...
	const DefForm* form = nullptr;      ///< Its kind, as the table of def-forms has it.
	std::string name;                   ///< Its address (Entry::name).
	std::string doc;                    ///< Its docstring, or "".
	std::string author;                 ///< Its author, or "".
	const AuthorSet* authors = nullptr; ///< Its author and those of the macros it came through.
	Place place;                        ///< Where it is.
	Global* global = nullptr;           ///< The global it defines, if any.
	const Code* data = nullptr;         ///< Builds what it adds to the tree, if anything.
	std::function<void()> pending;      ///< Compiles data.
	std::vector<std::string> targets;   ///< What an `add-hook` or an `advice` names.
};

/// Who code being compiled belongs to.
struct CompileContext {
	std::string definition;             ///< The definition, or "".
	std::string author;                 ///< Its author, or "".
	const AuthorSet* authors = nullptr; ///< Its author and those of the macros it came through.
	bool library = false; ///< The language's own: a global already defined is taken as a constant, so that
	                      ///< a program redefining `count` doesn't change what `reduce` does.
	bool view = false;    ///< Code that builds a view: each backquote in it is a template whose `~form` that needs
	                      ///< the running app becomes a binding (`defview`, `defcomponent`).
	const AliasMap* aliases = nullptr; ///< The file's own aliases for namespaces, or nullptr (Namespaces.hpp).
};

/// A use of a global a definition's code makes.
struct GlobalUse {
	const Global* global = nullptr; ///< The global.
	Place place;                    ///< Where it is used.
	std::string definition;         ///< The definition it is in.
};

/// A function of the language's own that is made the first time its name is looked up
/// (Machine::defineLazyNatives()).
struct LazyNative {
	std::string_view name;             ///< Its name, its global's.
	NativeFunction function = nullptr; ///< It.
};

/// Cells by their names (Machine::global(), Machine::languageGlobal()): open addressing over the cells' own
/// names, so that adding a cell allocates only when the table grows.
class CellIndex {
public:
	/// A cell. @param name Its name. @return It, or nullptr if none has that name.
	[[nodiscard]] Global* find(std::string_view name) const;
	/// Adds a cell. @param cell It: of a name no cell here has, at an address that stays.
	void add(Global& cell);
	/// The cells, in no order. @return The slots: an empty one is nullptr.
	[[nodiscard]] std::span<Global* const> slots() const noexcept { return slots_; }
	/// How many cells. @return The number.
	[[nodiscard]] std::size_t size() const noexcept { return size_; }

private:
	/// Puts a cell in the first free slot from its name's. @param cell The cell.
	void place(Global& cell) noexcept;

	std::vector<Global*> slots_; ///< A power of two of them, at most three quarters used; empty before the first cell.
	std::size_t size_ = 0;       ///< The cells.
};

/// A node a recording build made with an id written out (Machine::nodeNotes): its id, the place of its form and
/// the place of its id's text, which a call may have handed in from elsewhere.
struct NodeNote {
	std::string id; ///< The id.
	Place form;     ///< Where the node's form starts.
	Place written;  ///< Where the id's text is written; line 0 if it was computed.
};

/// The machine behind an Interpreter.
class Machine {
public:
	/// Makes one, with the language's own functions.
	/// @param owner The interpreter it serves.
	/// @param limits Its limits.
	Machine(Interpreter& owner, const Limits& limits);

	Heap heap; ///< What values point at.
	/// The list that gets, as a tree is made, each node with an id written out (Program::recordOrigins()):
	/// nullptr, as in every ordinary build, records nothing. It points at the recording build's own list, which
	/// outlives the build.
	std::vector<NodeNote>* nodeNotes = nullptr;

	/// The kind of document its program is (Program::document()): which def-forms it may hold.
	DocumentKind document = DocumentKind::Screen;

	/// The interpreter it serves. @return It.
	[[nodiscard]] Interpreter& owner() noexcept { return owner_; }
	/// Its limits. @return Them.
	[[nodiscard]] const Limits& limits() const noexcept { return limits_; }

	// Globals and definitions (Definitions.cpp)
	/// A global's cell, made if it is new: its address stays the same for the machine's life.
	/// @param name Its name.
	/// @return The cell.
	Global& global(std::string_view name);
	/// A global's cell, if it exists: a lazy native (defineLazyNatives()) of that name is made now.
	/// @param name Its name.
	/// @return The cell, or nullptr.
	[[nodiscard]] Global* findGlobal(std::string_view name);
	/// A global's cell, if it exists, a lazy native only once something has looked it up: for what looks for a
	/// program's definitions or macros, which a lazy native never is.
	/// @param name Its name.
	/// @return The cell, or nullptr.
	[[nodiscard]] Global* findGlobal(std::string_view name) const;
	/// Registers a function of the language's own.
	/// @param name Its name.
	/// @param function It.
	/// @param spread `apply`: see NativeObject::spread.
	void defineNative(std::string_view name, NativeFunction function, bool spread = false);
	/// Registers a value of the language's own under a name, as defineNative() does: a function another name
	/// has too (`clojure.string/join` is `join`).
	/// @param name Its name.
	/// @param value The value.
	void defineLanguageValue(std::string_view name, const Value& value);
	/// Registers functions of the language's own that are made the first time something looks their names up,
	/// as defineNative() would make them: a program can't tell, and starting a machine doesn't pay for them.
	/// @param natives Sorted by name; a constant, which outlives the machine.
	/// @throws std::logic_error If the language has more tables than the machine has room for.
	void defineLazyNatives(std::span<const LazyNative> natives);
	/// The names of every global code can read now, a lazy native's whether or not it was made yet: the
	/// language's own, the host's primitives and the program's. @return Them, unsorted, possibly repeated.
	[[nodiscard]] std::vector<std::string> globalNames() const;
	/// The language's own cell of a name, made if it is new: what its library code sees, whatever a program or
	/// a host defines with that name (Library.hpp).
	/// @param name Its name.
	/// @return The cell.
	Global& languageGlobal(std::string_view name);
	/// The language's own cell of a name, if it has one: a lazy native of that name is made now.
	/// @param name Its name.
	/// @return The cell, or nullptr.
	[[nodiscard]] Global* findLanguageGlobal(std::string_view name);
	/// The language's own cell of a name, if it has one, a lazy native only once something has looked it up:
	/// for what compares a value with one of the language's functions (one never made can't be the value).
	/// @param name Its name.
	/// @return The cell, or nullptr.
	[[nodiscard]] Global* findLanguageGlobal(std::string_view name) const;
	/// Registers a host's primitive.
	/// @param name Its name.
	/// @param primitive It.
	void definePrimitive(const std::string& name, Primitive primitive);
	/// The global a qualified word names (Namespaces.cpp): `str/join` is `clojure.string/join`, and
	/// `clojure.core/inc` is `inc`.
	/// @param word The word.
	/// @param aliases The file's own aliases, or nullptr.
	/// @return The global's name, or nothing if the word isn't qualified (isQualified()).
	/// @throws Problem If no namespace has its prefix.
	std::optional<std::string_view> resolveQualified(std::string_view word, const AliasMap* aliases = nullptr);
	/// The namespaces, for a host to add to (Interpreter::addNamespace()). @return Them.
	[[nodiscard]] Namespaces& namespaces() noexcept { return namespaces_; }
	/// See Interpreter::addAppVariable(). @param name The word.
	void addAppVariable(const std::string& name) { appVariables_.insert(name); }
	/// Whether a word names a variable of the running app (Interpreter::addAppVariable()). @param name The word.
	/// @return true if it does.
	[[nodiscard]] bool isAppVariable(std::string_view name) const { return appVariables_.contains(name); }
	/// Runs a top-level form that is a definition.
	/// @param form The form.
	/// @param author Its author.
	/// @param authors Its author and those of the macros it came through; nullptr for just the author.
	/// @param strict Whether a name taken is an error, as in a program; else it replaces, as `eval` does.
	/// @return The definition.
	/// @throws LispError If the form is wrong.
	Definition& define(const Value& form, const std::string& author, const AuthorSet* authors, bool strict);
	/// Tells whether a list is a top-level definition form.
	/// @param form The form.
	/// @return true if it is.
	[[nodiscard]] static bool isDefinitionForm(const Value& form);
	/// Compiles every definition not compiled yet.
	/// @param functionsOnly Only functions and macros that run: views (`defview`) and what definitions build wait
	/// until called, or for compilePending(false).
	void compilePending(bool functionsOnly = false);
	/// Compiles a global, if it is waiting to be.
	/// @param cell The global.
	static void ensureCompiled(Global& cell);
	/// A definition by name.
	/// @param name Its name.
	/// @return It, or nullptr.
	[[nodiscard]] const Definition* definition(std::string_view name) const;
	/// Every definition, in order. @return Them.
	[[nodiscard]] const std::vector<std::unique_ptr<Definition>>& definitions() const noexcept { return definitions_; }
	/// Takes a definition away, its global undefined again (Program::redefine()): one of the program's, which
	/// no language name.
	/// @param name Its name.
	void forgetDefinition(std::string_view name);
	/// Puts the definitions in an order, as a load of the program gives them (Program::redefine()).
	/// @param names Their names, in that order; those not named follow, as they were.
	void orderDefinitions(const std::vector<std::string>& names);
	/// Notes a use of a global, for undefined names.
	/// @param use The use.
	void noteUse(GlobalUse use) { uses_.push_back(std::move(use)); }
	/// Notes a test of a path of the running app with the language's truth (Program::truthTests()).
	/// @param path The path.
	/// @param place Where.
	/// @param definition The definition it is in.
	void noteTruthTest(std::string path, Place place, std::string definition) {
		truthTests_.emplace_back(std::move(path), place, std::move(definition));
	}
	/// Every test noted. @return Them: the path, its place and its definition.
	[[nodiscard]] const std::vector<std::tuple<std::string, Place, std::string>>& truthTests() const noexcept {
		return truthTests_;
	}
	/// Every use of a global noted. @return Them.
	[[nodiscard]] const std::vector<GlobalUse>& uses() const noexcept { return uses_; }
	/// Expands a macro call.
	/// @param macro The macro.
	/// @param arguments The forms it is given.
	/// @param place The call.
	/// @return The form it gives.
	Value expand(Global& macro, std::span<const Value> arguments, Place place);
	/// How deep compiling is now, for its limit. @return A reference to the counter.
	[[nodiscard]] int& compileDepth() noexcept { return compileDepth_; }
	/// A symbol's number for `gensym`, reset for each definition so that one doesn't move another's.
	/// @return A reference to the counter.
	[[nodiscard]] std::uint64_t& gensymCounter() noexcept { return gensym_; }

	// Authors
	/// A set of one author. @param author The author, or "" for the empty set. @return The set.
	const AuthorSet* authorSet(const std::string& author);
	/// Two sets together. @param first One. @param second The other. @return The set.
	const AuthorSet* unite(const AuthorSet* first, const AuthorSet* second);
	/// The empty set. @return It.
	[[nodiscard]] const AuthorSet* noAuthors() const noexcept { return noAuthors_; }
	/// Who has run since the outermost call began, as a set. @return It.
	[[nodiscard]] const AuthorSet* ranSet() const noexcept { return ran_; }
	/// Sets who has run: only ever back to what it was around a run that gives nothing back, or wider.
	/// @param ran The set.
	void setRanSet(const AuthorSet* ran) noexcept { ran_ = ran; }
	/// The names in a set.
	/// @param authors The set; nullptr for none.
	/// @return The names, sorted.
	[[nodiscard]] std::vector<std::string> authorNames(const AuthorSet* authors) const;
	/// Whether a build's purity is on. @return It.
	[[nodiscard]] bool pure() const noexcept { return pure_; }
	/// Every author on the stack. @return Their names, sorted, kept with their set for the machine's life.
	[[nodiscard]] const std::vector<std::string>& authorsOnStack() const;
	/// Every author whose code has run since the outermost call began. @return Their names, sorted, kept with
	/// their set for the machine's life.
	[[nodiscard]] const std::vector<std::string>& authorsThatRan() const;

	// Running (Machine.cpp)
	/// Calls a function.
	/// @param function The function.
	/// @param arguments Its arguments.
	/// @return What it returns.
	/// @throws LispError If it fails and nothing catches it.
	Value call(const Value& function, std::span<const Value> arguments);
	/// Runs code that takes nothing.
	/// @param code The code.
	/// @return What it gives.
	/// @throws LispError If it fails and nothing catches it.
	Value runThunk(const Code* code);
	/// A global's value, working it out if it hasn't been.
	/// @param global The global.
	/// @return The value.
	/// @throws LispError If it is undefined or working it out fails.
	Value force(Global& global);
	/// Enters a region (Interpreter::Transient): the outermost starts it, and what it runs starts a new record
	/// of who ran.
	void enterRegion() {
		if(regions_++ != 0) return;
		region_ = heap.mark();
		if(frames_.empty() && nesting_ == 0) ran_ = noAuthors_;
	}
	/// Leaves a region: the outermost ends it, and gives back the stack a deep run grew.
	void leaveRegion();
	/// Works out every global defined by a `def` and not yet.
	void workOutDefinitions();
	/// Sets the choke point. @param gate The gate.
	void setGate(Gate gate) { gate_ = std::move(gate); }
	/// Sets whether primitives that aren't pure are refused. @param pure Whether they are.
	void setPure(bool pure) noexcept { pure_ = pure; }
	/// What running may still spend. @return A reference to it.
	[[nodiscard]] Budget& budget() noexcept { return budget_; }
	/// What running may still spend. @return It.
	[[nodiscard]] const Budget& budget() const noexcept { return budget_; }
	/// What macro expansion may still spend, in operations, outside an expansion. @return It.
	[[nodiscard]] std::size_t macroOperationsLeft() const noexcept { return macroOperations_; }
	/// Spends operations. @param count How many.
	/// @throws Problem If the budget runs out.
	void spend(std::size_t count) {
		if(budget_.operations < count)
			exhausted(expanding_ ? "the budget for macro expansion ran out" : "the budget for work ran out");
		budget_.operations -= count;
	}
	/// Sets a test of real time. @param past Whether the run took too long, or none. (Interpreter::setDeadline())
	void setDeadline(std::function<bool()> past) {
		past_ = std::move(past);
		untilLook_ = betweenLooks;
	}
	/// Asks whether the run took too long. @throws Problem If so.
	void lookAtTime() {
		untilLook_ = betweenLooks;
		if(past_ && past_()) exhausted("the time for this run ran out");
	}
	/// Spends what going through a text costs: what is done per byte, as an operation is about as long as going
	/// through this many.
	/// @param bytes Its size.
	/// @throws Problem If the budget runs out.
	void spendText(std::size_t bytes) { spend(bytes / 64); }
	/// Spends what finding a key in a map costs, beyond an operation: comparing a long key, and going through
	/// the members of a map viewed from JSON, which has no index.
	/// @param map The map.
	/// @param key The key.
	/// @throws Problem If the budget runs out.
	void spendLookup(const Value& map, std::string_view key) {
		spend(key.size() / 64 + (map.isView() ? map.count() / 16 : 0));
	}
	/// A Problem saying a limit ran out.
	/// @param what Which.
	/// @throws Problem Always.
	[[noreturn]] static void exhausted(const std::string& what) { throw Problem(what, true); }

	/// The current place, for an error from outside the instructions.
	/// @return The place of the first frame that isn't the language's own.
	[[nodiscard]] std::pair<Place, std::string> currentPlace() const;

private:
	/// Makes the cells of a lazy native (defineLazyNatives()), if one has that name: what loading it costs is
	/// the language's, not the program's that looks it up.
	/// @param name The name.
	/// @return true if it made them.
	bool makeLazyNative(std::string_view name);

	/// One function being run.
	struct Frame {
		const Code* code = nullptr;             ///< What it runs.
		const ClosureObject* closure = nullptr; ///< Its closure; nullptr for a thunk.
		std::uint32_t ip = 0;                   ///< The next instruction.
		std::size_t base = 0;                   ///< Where its locals start on the stack.
		const AuthorSet* authors = nullptr;     ///< Everyone it runs under: its callers, and those tail calls replaced.
		Global* storeTo = nullptr;              ///< The `def` it works out, if it is one.
		const Code* origin = nullptr; ///< The program's code that tail-called into the language's own, if any.
		std::uint32_t originIp = 0;   ///< Where it was.
	};
	/// A `try` being run.
	struct Handler {
		std::size_t frames = 0;   ///< How many frames it leaves.
		std::size_t height = 0;   ///< How high the stack stands.
		std::uint32_t target = 0; ///< Where its `catch` is.
		bool whole = false;       ///< A `finally`'s: the condition is kept whole, for Throw to raise it again.
	};
	using Handle = void (Machine::*)(const Instruction&); ///< An instruction's function.
	/// The instructions' functions, by Op. @return The table.
	static const std::array<Handle, static_cast<std::size_t>(Op::Count)>& handles() noexcept;

	/// Runs until the frames are back to a count.
	/// @param floor The count.
	void run(std::size_t floor);
	/// Runs one instruction.
	void step();
	/// Adds a definition, or replaces one of the name.
	/// @param form The form.
	/// @param kind Its kind.
	/// @param name Its name.
	/// @param author Its author.
	/// @param strict Whether a name taken is an error.
	/// @return The definition.
	Definition& addDefinition(const Value& form, const std::string& kind, const std::string& name,
	                          const std::string& author, bool strict);
	/// Defines `defcommand`'s function. @param definition It. @param form Its form. @param context Its code's
	/// owner. @return What it builds, as a template.
	Value commandData(Definition& definition, const Value& form, const CompileContext& context);
	/// Defines `defcustom`'s global. @param definition It. @param form Its form. @param context Its code's
	/// owner.
	/// @return What it builds, as a template.
	Value customData(Definition& definition, const Value& form, const CompileContext& context);
	/// What `defscreen` builds. @param definition It. @param form Its form. @return A vector of its options and
	/// its node, as a template.
	Value screenData(const Definition& definition, const Value& form);
	/// What `defform` builds: the form's member of "forms", a map of its "when" (a `~form`, as written or made one),
	/// its "node" and its "note" (the docstring), as a template.
	/// @param definition It; gets the docstring. @param form Its form. @return The map.
	Value formData(Definition& definition, const Value& form);
	/// What a form that defines a member of a section builds (`defstate`, `defcomputed`, `defstyle`, `defmenu`,
	/// `deftokens`): its value as a template; `defstate`'s with its options, a vector; `defcomputed`'s as a `~form`.
	/// @param definition It. @param form Its form. @return What it builds.
	Value sectionData(Definition& definition, const Value& form);
	/// What `defcomponent` builds: code that binds each parameter to its own name, as a symbol, and gives
	/// `(%component doc params node)`.
	/// @param definition It. @param form Its form. @return The code.
	Value componentData(Definition& definition, const Value& form);
	/// What the forms that build a tree mean: `defcommand`, `defcustom`, `defscreen`, `defkey`, and the recorded
	/// `add-hook` and `advice`.
	/// @param definition The definition.
	/// @param form The form.
	/// @param context Who its code belongs to.
	void defineVocabulary(Definition& definition, const Value& form, const CompileContext& context);
	/// Handles a problem: the innermost `try` above the floor catches it, else it leaves as a LispError.
	/// @param problem The problem.
	/// @param floor The frames this run may not unwind.
	void raise(const Problem& problem, std::size_t floor);
	/// Unwinds the frames down to a count, giving back the `def`s being worked out.
	/// @param count The count.
	void unwind(std::size_t count) noexcept;
	/// Calls what stands under the top arguments.
	/// @param count How many arguments.
	/// @param tail Whether this frame's work is done: a closure replaces it.
	void invoke(std::uint32_t count, bool tail);
	/// Calls a keyword or a map as a function, `(:a m)` or `(m :a)`, each with a default: the member it looks up.
	/// @param callee The keyword or the map.
	/// @param count How many arguments stand on the stack.
	void invokeLookup(const Value& callee, std::uint32_t count);
	/// Enters a closure.
	/// @param closure The closure.
	/// @param count How many arguments stand on the stack.
	/// @param tail Whether it replaces the frame.
	void enter(const ClosureObject* closure, std::uint32_t count, bool tail);
	/// Checks a closure's arguments and gathers its rest parameter.
	/// @param code Its code.
	/// @param count How many arguments stand on the stack.
	void bindArguments(const Code* code, std::uint32_t count);
	/// Calls a native function or a host's primitive.
	/// @param native It.
	/// @param count How many arguments.
	/// @param tail Whether this frame's work is done.
	void callNative(const NativeObject* native, std::uint32_t count, bool tail);
	/// The choke point: everything a host's primitive goes through.
	/// @param native It.
	/// @param arguments Its arguments, a copy of them that the stack's growth leaves alone.
	/// @return What it returns.
	Value callHost(const NativeObject* native, std::span<const Value> arguments);
	/// The text a primitive's first argument is, when the code running names the primitive with it written out
	/// there (CallContext::named).
	/// @param native The primitive.
	/// @param arguments Its arguments.
	/// @return The text, or empty.
	[[nodiscard]] std::string_view namedBy(const NativeObject* native, std::span<const Value> arguments) const;
	/// Gives a call's result, in place of the function and its arguments.
	/// @param result The result.
	/// @param count How many arguments.
	void finishCall(Value result, std::uint32_t count);
	/// Pushes a frame for a thunk.
	/// @param code The thunk.
	/// @param storeTo The `def` it works out, if any.
	void pushThunk(const Code* code, Global* storeTo);
	/// The authors of a new frame on top of this one.
	/// @param code The code it runs.
	/// @return The set.
	const AuthorSet* authorsFor(const Code* code);
	/// Notes that code is about to run, for authorsThatRan(). @param code The code.
	void noteRan(const Code* code) {
		if(code->authors != ran_ && code->authors != noAuthors_) ran_ = unite(ran_, code->authors);
	}
	/// Starts a new record of who ran, for a run with nothing around it. Inside a region it is the region's
	/// start that does, so that who a host says led to a run (Interpreter::addAuthorsThatRan()) stays on the record,
	/// whatever the stack holds.
	void startRecord() noexcept {
		if(frames_.empty() && nesting_ == 0 && regions_ == 0) ran_ = noAuthors_;
	}
	/// Takes a Build's items off the stack, spreading what `~@` marked.
	/// @param count How many values.
	/// @return The items.
	std::vector<Value> takeBuilt(std::uint32_t count);
	/// Pops the top. @return It.
	Value pop() {
		const Value top = stack_.back();
		stack_.pop_back();
		return top;
	}

	/// Runs Op::Const: pushes constant a. @param instruction The instruction.
	void opConst(const Instruction& instruction);
	/// Runs Op::Local: pushes local a. @param instruction The instruction.
	void opLocal(const Instruction& instruction);
	/// Runs Op::SetLocal: pops into local a. @param instruction The instruction.
	void opSetLocal(const Instruction& instruction);
	/// Runs Op::Capture: pushes captured value a. @param instruction The instruction.
	void opCapture(const Instruction& instruction);
	/// Runs Op::Self: pushes the function being run. @param instruction The instruction.
	void opSelf(const Instruction& instruction);
	/// Runs Op::Global: pushes global a. @param instruction The instruction.
	void opGlobal(const Instruction& instruction);
	/// Runs Op::Pop: drops the top. @param instruction The instruction.
	void opPop(const Instruction& instruction);
	/// Runs Op::Jump: goes to a. @param instruction The instruction.
	void opJump(const Instruction& instruction);
	/// Runs Op::JumpIfFalse: pops, and goes to a if it is false. @param instruction The instruction.
	void opJumpIfFalse(const Instruction& instruction);
	/// Runs Op::JumpIfFalseKeep: goes to a if the top is false, else pops it.
	/// @param instruction The instruction.
	void opJumpIfFalseKeep(const Instruction& instruction);
	/// Runs Op::JumpIfTrueKeep: goes to a if the top is true, else pops it. @param instruction The instruction.
	void opJumpIfTrueKeep(const Instruction& instruction);
	/// Runs Op::JumpIfNotNilKeep: goes to a if the top isn't nil, else pops it.
	/// @param instruction The instruction.
	void opJumpIfNotNilKeep(const Instruction& instruction);
	/// Runs Op::Call: calls with a arguments. @param instruction The instruction.
	void opCall(const Instruction& instruction);
	/// Runs Op::TailCall: calls with a arguments, in place of the function being run.
	/// @param instruction The instruction.
	void opTailCall(const Instruction& instruction);
	/// Runs Op::Return: returns the top. @param instruction The instruction.
	void opReturn(const Instruction& instruction);
	/// Runs Op::Closure: pushes a closure of function a. @param instruction The instruction.
	void opClosure(const Instruction& instruction);
	/// Runs Op::BuildList: replaces the top a values by a list. @param instruction The instruction.
	void opBuildList(const Instruction& instruction);
	/// Runs Op::BuildVector: replaces the top a values by a vector. @param instruction The instruction.
	void opBuildVector(const Instruction& instruction);
	/// Runs Op::BuildMap: replaces the top 2a values by a map. @param instruction The instruction.
	void opBuildMap(const Instruction& instruction);
	/// Runs Op::Splice: marks the top to be spread by the build that takes it.
	/// @param instruction The instruction.
	void opSplice(const Instruction& instruction);
	/// Runs Op::Recur: pops a values into the locals from b. @param instruction The instruction.
	void opRecur(const Instruction& instruction);
	/// Runs Op::Throw: raises the top, or raises again a condition a `finally` kept.
	/// @param instruction The instruction.
	void opThrow(const Instruction& instruction);
	/// Runs Op::TryBegin: starts handling a condition at a. @param instruction The instruction.
	void opTryBegin(const Instruction& instruction);
	/// Runs Op::TryEnd: ends the last Op::TryBegin. @param instruction The instruction.
	void opTryEnd(const Instruction& instruction);

	Interpreter& owner_;              ///< See owner().
	Limits limits_;                   ///< See limits().
	Budget budget_;                   ///< See budget().
	std::vector<Value> stack_;        ///< Locals and operands.
	std::vector<Frame> frames_;       ///< The functions being run.
	std::vector<Handler> handlers_;   ///< The `try`s being run.
	std::size_t nesting_ = 0;         ///< Runs inside runs: macro expansion, and a host's primitive calling back.
	bool expanding_ = false;          ///< On the macro budget.
	static constexpr std::uint32_t betweenLooks = 4096; ///< Instructions between two looks at the time.
	std::uint32_t untilLook_ = betweenLooks;            ///< Instructions to the next look.
	std::function<bool()> past_;                        ///< See setDeadline().
	std::size_t macroOperations_ = 0; ///< What macro expansion may still spend.
	Gate gate_;                       ///< See setGate().
	const AuthorSet* ran_ = nullptr;  ///< See authorsThatRan().
	Heap::Mark region_;               ///< Where the outermost region started.
	std::size_t regions_ = 0;         ///< Regions inside each other.
	bool pure_ = false;               ///< See setPure().
	std::deque<Global> globalCells_;  ///< The cells: their addresses stay.
	CellIndex globals_;               ///< The cells by name.
	/// The language's own cells (languageGlobal()): their addresses stay.
	std::deque<Global> languageCells_;
	CellIndex language_;                                       ///< languageCells_ by name.
	std::array<std::span<const LazyNative>, 8> lazyNatives_{}; ///< See defineLazyNatives(): an empty span is no table.
	/// The lazy natives made so far: outside the heap, so that one first called in an event's region goes on
	/// being there when the region goes, and costs no program's budget.
	std::deque<NativeObject> lazyMade_;
	Namespaces namespaces_;                                               ///< See namespaces().
	std::vector<std::unique_ptr<Definition>> definitions_;                ///< See definitions().
	std::map<std::string, std::size_t, std::less<>> definitionNames_;     ///< definitions_'s indexes by name.
	std::size_t compiled_ = 0;                                            ///< How many of definitions_ are compiled.
	std::vector<GlobalUse> uses_;                                         ///< See uses().
	std::set<std::string, std::less<>> appVariables_;                     ///< See addAppVariable().
	std::vector<std::tuple<std::string, Place, std::string>> truthTests_; ///< See truthTests().
	int compileDepth_ = 0;                                                ///< See compileDepth().
	std::uint64_t gensym_ = 0;                                            ///< See gensymCounter().
	std::vector<std::string> authorNames_;                                ///< Authors by number.
	std::deque<AuthorSet> authorSets_;                                    ///< The interned sets.
	std::map<std::vector<std::uint32_t>, const AuthorSet*> authorIndex_;  ///< The sets by content.
	std::map<std::pair<const AuthorSet*, const AuthorSet*>, const AuthorSet*> authorUnions_; ///< unite()'s answers.
	const AuthorSet* noAuthors_ = nullptr;                                                   ///< See noAuthors().
};

/// Registers the language's own functions on numbers and truth (CoreNumbers.cpp).
/// @param machine The machine.
void defineNumbers(Machine& machine);
/// Registers the language's own functions on lists, vectors and maps (CoreCollections.cpp).
/// @param machine The machine.
void defineCollections(Machine& machine);
/// Registers the language's own functions on text (CoreText.cpp).
/// @param machine The machine.
void defineText(Machine& machine);
/// Registers the language's own functions for building views (CoreViews.cpp).
/// @param machine The machine.
void defineViews(Machine& machine);
/// Registers the functions the language writes in itself (Prelude.cpp), as entries of the library
/// (Library.hpp).
/// @param machine The machine.
void definePrelude(Machine& machine);
/// Registers the language's everyday forms (PreludeForms.cpp), after definePrelude().
/// @param machine The machine.
void defineForms(Machine& machine);
/// Registers the language's further functions (PreludeFunctions.cpp), after definePrelude().
/// @param machine The machine.
void defineFunctions(Machine& machine);
/// Registers the language's sequence functions (CoreSequences.cpp), after definePrelude().
/// @param machine The machine.
void defineSequences(Machine& machine);
/// Registers the functions of `clojure.string` (CoreStrings.cpp), after definePrelude().
/// @param machine The machine.
void defineStrings(Machine& machine);
/// Registers the functions of `clojure.set` (CoreSets.cpp), after definePrelude().
/// @param machine The machine.
void defineSets(Machine& machine);

/// What to write instead of a name the language doesn't have, that another dialect knows (Hints.cpp).
/// @param name The name.
/// @return The hint, or "".
[[nodiscard]] std::string_view hintFor(std::string_view name);
/// The error for an undefined name: `"atom" is not defined`, and its hint (hintFor()) after a colon.
/// @param name The name.
/// @return The message.
[[nodiscard]] std::string notDefinedMessage(std::string_view name);

/// A text as an expression writes it, quoted (CompilerBindings.cpp).
/// @param text The text.
/// @return `'it\'s'`, with its escapes.
[[nodiscard]] std::string expressionText(std::string_view text);

/// A binding's text that would lose its spaces: one placeholder with spaces around it is read as that
/// placeholder's value alone (SCREEN_FORMAT.md, a whole placeholder), so the spaces are written as placeholders of
/// their own, `"  {{x}}"` as `"{{'  '}}{{x}}"`, which shows the same text (CompilerBindings.cpp).
/// @param text The text.
/// @return It, or the same text with its spaces kept.
[[nodiscard]] std::string keptSpaces(std::string text);

/// The text of a `str` a binding joins: keptSpaces(), and one placeholder alone, as when the texts around it are
/// empty, written `"{{''}}{{x}}"`, so it shows x's text rather than giving its value (CompilerBindings.cpp).
/// @param text The text.
/// @return It, as text.
[[nodiscard]] std::string joinedText(std::string text);

/// Writes a dotted word as an expression's path: `state.my-key.0` is `state['my-key'][0]`
/// (CompilerLowering.cpp).
/// @param word The word.
/// @return The path.
[[nodiscard]] std::string pathExpression(std::string_view word);

/// A value the build worked out as an expression writes it: a symbol is a name of the running app, its path;
/// anything else its JSON, as a literal (CoreText.cpp).
/// @param machine The machine, whose budget it spends.
/// @param value The value.
/// @return The text.
[[nodiscard]] std::string expressionOfValue(Machine& machine, const Value& value);

/// Writes a value as Lisp text (Tree.cpp).
/// @param machine The machine, whose budget it spends.
/// @param value The value.
/// @param out Gets the text.
/// @param readable Strings in quotes, as `print`; else as `str` shows them.
void printValue(Machine& machine, const Value& value, std::string& out, bool readable);
/// A value as the JSON tree it stands for (Interpreter::toTree()).
/// @param machine The machine, whose budget it spends.
/// @param value The value.
/// @param definition The definition it builds for, for errors, or "".
/// @return The tree.
/// @throws LispError As Interpreter::toTree() does.
[[nodiscard]] json valueToTree(Machine& machine, const Value& value, const std::string& definition);
/// Whether two values are equal: numbers by value, lists and vectors alike, maps whatever their order.
/// @param machine The machine, whose budget it spends.
/// @param first One.
/// @param second The other.
/// @return true if they are.
[[nodiscard]] bool valuesEqual(Machine& machine, const Value& first, const Value& second);

} // namespace affresco::lisp
