#pragma once

/// @file
/// The typed form of expressions and operators, and the machine that evaluates it on Values.
///
/// compile() parses an expression into an operator tree (JSON, which the Checker reads) and lowers that tree once into
/// Nodes: names resolved to functions, paths split into keys, literals made Values. The machine walks the Nodes. Places
/// for errors are built on the stack as it descends and written out only when an error is reported, so a binding that
/// succeeds allocates only what its result needs.

#include "Expression.hpp"
#include "ExpressionFunctions.hpp"
#include "MarkedParts.hpp"
#include "Value.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <array>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format::detail {

/// Where a value is in the document, for errors: "kanban.root.children[2].text.$add[1]".
struct Place {
	/// No index.
	static constexpr std::size_t noIndex = std::numeric_limits<std::size_t>::max();

	/// The outermost place.
	/// @param where What evaluate() was given; must outlive the place.
	explicit Place(const std::string& where) noexcept : root(&where) {}
	/// A place inside another: "<parent>.<key>".
	/// @param outer The enclosing place; must outlive this one.
	/// @param name The key; must outlive the place.
	Place(const Place& outer, std::string_view name) noexcept : parent(&outer), key(name) {}
	/// An item inside another place: "<parent>[<position>]".
	/// @param outer The enclosing place; must outlive this one.
	/// @param position The item's position.
	Place(const Place& outer, std::size_t position) noexcept : parent(&outer), index(position) {}

	const Place* parent = nullptr;     ///< The enclosing place; nullptr for the outermost.
	const std::string* root = nullptr; ///< The outermost place: what evaluate() was given.
	std::string_view key;              ///< ".key" after the parent's text, if not empty.
	std::size_t index = noIndex;       ///< "[index]" after that, if set.

	/// The place as text.
	[[nodiscard]] std::string text() const;
};

/// What a path starts from.
enum class Root : std::uint8_t {
	State,    ///< `state`.
	Window,   ///< `window`.
	Revision, ///< `revision`.
	Event,    ///< `event`.
	Computed, ///< `computed`: the next key names a computed value, evaluated when read.
	Nodes,    ///< `nodes`: the next key names a built panel, unless a variable is called that.
	Named,    ///< A local variable or a global.
};

/// One key of a path, after the variable.
struct Key {
	/// What the key is.
	enum class Kind : std::uint8_t {
		Name,       ///< An object's key (or `length`).
		Index,      ///< A list's position.
		Expression, ///< Evaluated: a name if it gives a text, a position if it gives an integer.
	};
	Kind kind = Kind::Name; ///< What it is.
	std::string name;       ///< Kind::Name.
	std::int64_t index = 0; ///< Kind::Index.
	std::size_t child = 0;  ///< Kind::Expression: the Node in Node::children.
};

/// A key of a path, ready to follow (ExpressionMachine.cpp).
struct PathKey;

/// An expression or operator, typed.
struct Node {
	/// What the node does.
	enum class Kind : std::uint8_t {
		Literal,  ///< Gives `value`.
		List,     ///< A list of `children`.
		Object,   ///< An object: `names` with `children`.
		Template, ///< A text with `{{ }}` placeholders: `text`.
		Get,      ///< A path: a variable (`root`, `text`) or `children.back()`, then `keys`.
		Path,     ///< A path written as text, read when evaluated (`$path`): `text`.
		Call,     ///< A function (`function`) of `children`; with no function, an unknown operator (`label`).
		Fail,     ///< An invalid operator: fails with `text` when it is evaluated (an unused branch never fails).
	};
	Kind kind = Kind::Literal;          ///< What it does.
	Value value;                        ///< Kind::Literal.
	std::string text;                   ///< The template, the path, the variable's name, or the problem.
	std::string label;                  ///< The operator it stands for ("$add"): errors name "<place>.$add".
	Root root = Root::Named;            ///< Kind::Get with a variable.
	bool fromValue = false;             ///< Kind::Get: starts from the value of `children.back()` instead.
	std::vector<Key> keys;              ///< Kind::Get.
	std::vector<std::string> names;     ///< Kind::Object: the key of each child.
	std::vector<Node> children;         ///< Operands, items, fields.
	const Function* function = nullptr; ///< Kind::Call.
	bool indexed = false;               ///< Kind::Call: arguments are placed "$name[i]" (evaluated ones), else "$name".
	/// Kind::Get of `state` and names and positions only: the place it reads, known before it runs
	/// (`readPlace`).
	bool staticRead = false;
	std::string readPlace; ///< Kind::Get with staticRead: the JSON Pointer noteRead() would build from its keys.
};

/// Lowers an operator tree, or any value holding operators and templates, into its typed form.
/// @param tree A tree compile() parsed, or a value written in a document.
/// @return The node. Never throws for a malformed operator: that becomes a Kind::Fail node.
[[nodiscard]] Node lower(const json& tree);

/// A compiled expression: its operator tree and its typed form. Shared, so that an expression still running
/// stays alive when the compile cache is cleared under it.
struct Compiled {
	json tree;    ///< What compile() returns.
	Node program; ///< What the machine runs.
};

/// Compiles the inside of a `{{ }}`, or finds it in the cache.
/// @param text The expression.
/// @param place Its place, written into a syntax error.
/// @return It.
/// @throws DocumentError If it isn't a valid expression.
[[nodiscard]] std::shared_ptr<const Compiled> compiled(std::string_view text, const Place& place);

/// A text with `{{ }}` placeholders, split once: the texts between them and their compiled expressions.
struct Template {
	/// A text, and the placeholder after it.
	struct Piece {
		std::string text;                           ///< Inserted as it is.
		std::shared_ptr<const Compiled> expression; ///< The placeholder's expression; null after the last text.
	};
	bool whole = false;         ///< One placeholder and nothing else: the value keeps its own type.
	std::vector<Piece> pieces;  ///< In order.
	std::exception_ptr failure; ///< What stops it after its pieces: an unclosed `{{` or an invalid expression. A
	                            ///< template that fails is never cached, since the error names the place it was used.
};

/// Splits a text with placeholders, compiling their expressions.
/// @param text The text; it has a `{{`.
/// @param place Its place, written into errors.
/// @return It (with a failure, if it is invalid).
[[nodiscard]] std::shared_ptr<Template> splitTemplate(std::string_view text, const Place& place);

/// Splits a text with placeholders, or finds it in the cache.
/// @param text The text; it has a `{{`.
/// @param place Its place, written into errors.
/// @return It (with a failure, if it is invalid).
[[nodiscard]] std::shared_ptr<const Template> templateOf(std::string_view text, const Place& place);

/// Evaluates typed expressions for one call of evaluate(), lookup() or statePointer().
///
/// Holds the context, and the `it` and `index` of the list functions running. Lives on the stack for the call; runs on
/// the thread that called it (the main thread, which owns the compile cache).
class Machine {
public:
	/// Prepares to evaluate.
	/// @param context What paths can see; must outlive the machine.
	explicit Machine(const Context& context) noexcept : context_(context) {}

	/// What paths can see.
	[[nodiscard]] const Context& context() const noexcept { return context_; }

	/// Evaluates a value written in a document: templates, operators, and objects and lists holding them.
	/// @param value The value.
	/// @param place Its place.
	/// @return The result.
	/// @throws DocumentError If something in it is invalid.
	[[nodiscard]] json evaluateDocument(const json& value, const Place& place);
	/// As evaluateDocument(), telling which parts of the result came from another device: each text and operator
	/// written in the value is told apart from those around it. The context's `marked` is set; it ends as what the
	/// whole value read.
	/// @param value The value.
	/// @param place Its place.
	/// @param inside Where the value lies in the whole, as a JSON Pointer.
	/// @param parts Gets the parts, as places in the whole.
	/// @return The result.
	/// @throws DocumentError If something in it is invalid.
	[[nodiscard]] json evaluateMarked(const json& value, const Place& place, const std::string& inside,
	                                  MarkedParts& parts);
	/// Evaluates a node.
	/// @param node The node.
	/// @param place Its place.
	/// @return Its value.
	/// @throws DocumentError If it is invalid.
	[[nodiscard]] Value run(const Node& node, const Place& place);
	/// Runs what only chooses which value is given, a condition or a key: where it came from isn't noted (MarkedReads).
	/// @param node The node.
	/// @param place Its place, for errors.
	/// @return Its value.
	/// @throws DocumentError As run().
	[[nodiscard]] Value runToChoose(const Node& node, const Place& place);
	/// As long as it lives, what is read only chooses: it forgets where that came from, unless given() was called.
	class ChoiceScope {
	public:
		/// Begins.
		/// @param machine The machine; outlives the scope.
		explicit ChoiceScope(Machine& machine);
		~ChoiceScope();
		ChoiceScope(const ChoiceScope&) = delete;
		ChoiceScope& operator=(const ChoiceScope&) = delete;
		ChoiceScope(ChoiceScope&&) = delete;
		ChoiceScope& operator=(ChoiceScope&&) = delete;
		/// What was read is the value given: it counts.
		void given() const noexcept { marked_ = nullptr; }

	private:
		mutable MarkedReads* marked_; ///< What is told of the reads; nullptr when nothing is.
		MarkedReads before_{};        ///< What it was told before.
	};
	/// Spends operations from the work budget, if there is one.
	/// @param operations How many.
	/// @param place Its place, for the error.
	/// @throws DocumentError If the budget has fewer left.
	void spend(std::size_t operations, const Place& place);
	/// Spends for a value a function or a template has built: one operation per item or field, or per 64 bytes
	/// of text.
	/// @param value It.
	/// @param place Its place, for the error.
	/// @throws DocumentError If the budget has fewer left.
	void charge(const Value& value, const Place& place);
	/// Evaluates a node with an item of a list in scope as `it`, and its position as `index`.
	/// @param node The node.
	/// @param place Its place.
	/// @param item The item.
	/// @param position Its position.
	/// @param accumulator A fold's value so far, in scope as `acc`, or nullptr (outlives the call).
	/// @return Its value.
	/// @throws DocumentError If it is invalid.
	[[nodiscard]] Value runFor(const Node& node, const Place& place, const Value& item, std::size_t position,
	                           const Value* accumulator = nullptr);
	/// Evaluates a text with `{{ }}` placeholders: a lone placeholder keeps its value's type.
	/// @param text The text.
	/// @param place Its place.
	/// @return The value, or the text with the values inserted.
	/// @throws DocumentError If a placeholder is unclosed or invalid.
	[[nodiscard]] Value runTemplate(std::string_view text, const Place& place);
	/// Evaluates a text already split into its placeholders (a compiled binding's).
	/// @param shape The split text.
	/// @param place Its place.
	/// @return The value, or the text with the values inserted.
	/// @throws DocumentError If a placeholder is invalid.
	[[nodiscard]] Value runTemplate(const Template& shape, const Place& place);
	/// Splits a path written as text into its variable and keys; `[expr]` keys are evaluated.
	/// @param path E.g. "state.items[state.current]".
	/// @param place Its place.
	/// @return The variable's name (a text), then the keys (texts and integers).
	/// @throws DocumentError If the path is malformed.
	[[nodiscard]] std::vector<Value> segments(std::string_view path, const Place& place);
	/// Reads the value at a path written as text.
	/// @param path The path.
	/// @param place Its place.
	/// @return The value, or null.
	/// @throws DocumentError If the path is malformed or its variable unknown.
	[[nodiscard]] Value lookup(std::string_view path, const Place& place);

	/// Reports a problem.
	/// @param place Where.
	/// @param message What is wrong.
	/// @throws DocumentError Always.
	[[noreturn]] static void fail(const Place& place, const std::string& message);
	/// Adds a piece to a text being built, which stays within textLimit.
	/// @param text The text.
	/// @param piece What it gets.
	/// @param place Its place, for the error.
	/// @throws DocumentError If the text would be longer.
	static void appendText(std::string& text, std::string_view piece, const Place& place);

private:
	/// An item of a list function, in scope as `it` and `index`.
	struct Item {
		const Item* parent;                 ///< The enclosing list function's, or nullptr.
		const Value& value;                 ///< `it`.
		std::size_t index;                  ///< `index`.
		const Value* accumulator = nullptr; ///< A fold's `acc`, or nullptr.
	};

	/// The innermost fold's value so far, the variable `acc`.
	/// @return It, or nullptr outside a fold.
	[[nodiscard]] const Value* accumulator() const noexcept;

	/// Puts the enclosing list function's item back when it goes, also when an evaluation throws.
	class ItemScope {
	public:
		/// Puts an item in scope.
		/// @param current The machine's innermost item, changed until this goes.
		/// @param item The item; outlives this.
		ItemScope(const Item*& current, const Item& item) noexcept
		    : current_(current), outer_(std::exchange(current, &item)) {}
		/// Puts the enclosing one back.
		~ItemScope() { current_ = outer_; }
		ItemScope(const ItemScope&) = delete;
		ItemScope& operator=(const ItemScope&) = delete;
		ItemScope(ItemScope&&) = delete;
		ItemScope& operator=(ItemScope&&) = delete;

	private:
		const Item*& current_; ///< The machine's innermost item.
		const Item* outer_;    ///< The one before.
	};

	/// Calls a function whose one argument is a list, with its items as the arguments (`max(list)`).
	/// @param function The function.
	/// @param node The call.
	/// @param at Its place.
	/// @param list The list.
	/// @return Its value.
	/// @throws DocumentError If the function refuses them.
	[[nodiscard]] Value spread(const Function& function, const Node& node, const Place& at, const Value& list);
	/// Reads a name of a path written as text.
	/// @param path The path.
	/// @param i Where the name starts; moved past it.
	/// @param place The path's place, for errors.
	/// @return The name, as a text.
	/// @throws DocumentError If there is none.
	[[nodiscard]] static Value identifierAt(std::string_view path, std::size_t& i, const Place& place);
	/// Reads a `[...]` key of a path written as text, evaluating an expression inside it.
	/// @param path The path.
	/// @param i Just after the '['; moved past the ']'.
	/// @param place The path's place, for errors.
	/// @return The key: an integer or a text.
	/// @throws DocumentError If it is unclosed, too large, or neither a number nor a key.
	[[nodiscard]] Value bracketAt(std::string_view path, std::size_t& i, const Place& place);
	/// Finds a variable that isn't one of the screen's own: a list function's item, a local, a global.
	/// @param name Its name.
	/// @return Its value, or std::nullopt.
	[[nodiscard]] std::optional<Value> namedVariable(std::string_view name) const;

	/// Evaluates a function call.
	/// @param node The call.
	/// @param place Its place.
	/// @return Its value.
	/// @throws DocumentError If it is invalid.
	[[nodiscard]] Value call(const Node& node, const Place& place);
	/// Evaluates a call of a function that evaluates its own arguments (`if`, `and`, the list functions).
	/// @param function The function.
	/// @param node The call.
	/// @param at Its place.
	/// @return Its value.
	/// @throws DocumentError If it is invalid.
	[[nodiscard]] Value decide(const Function& function, const Node& node, const Place& at);
	/// Evaluates a path node.
	/// @param node The node.
	/// @param place Its place.
	/// @return The value, or null.
	/// @throws DocumentError If its variable is unknown, or a key is invalid.
	[[nodiscard]] Value get(const Node& node, const Place& place);
	/// A global, `window` or `revision`: built when read, where the runtime builds them (VariableLookup).
	/// @param name Its name.
	/// @param given Its value in the context, if the runtime doesn't build it.
	/// @return Its value.
	[[nodiscard]] Value global(std::string_view name, const json& given) const;
	/// Finds a variable by name, as a path's start.
	/// @param root What kind of variable.
	/// @param name Its name.
	/// @param place The path's place, for errors.
	/// @return Its value, or std::nullopt for `computed` and `nodes`, which read the next key.
	/// @throws DocumentError If there is no such variable.
	[[nodiscard]] std::optional<Value> variable(Root root, std::string_view name, const Place& place) const;
	/// Follows keys from a variable.
	/// @param root What kind of variable.
	/// @param name Its name.
	/// @param keys The keys.
	/// @param place The path's place, for errors.
	/// @return The value, or null if it doesn't exist.
	/// @throws DocumentError If the variable is unknown.
	/// @param readPlace Where it reads, built ahead (Node::readPlace), or null to build it from the keys.
	[[nodiscard]] Value walk(Root root, std::string_view name, std::span<const PathKey> keys, const Place& place,
	                         const std::string* readPlace = nullptr) const;
	/// Records what a path reads, for fine-grained updates: its place in the state, or that it reads a panel.
	/// @param root The path's variable.
	/// @param name Its name (a repeat's item reads where it lies in the state).
	/// @param keys Its keys.
	void noteRead(Root root, std::string_view name, std::span<const PathKey> keys) const;
	/// Tells the context's `marked` which parts of what a path gives came from another device.
	/// @param root The path's variable.
	/// @param name Its name.
	/// @param keys Its keys.
	void noteMarked(Root root, std::string_view name, std::span<const PathKey> keys) const;
	/// Which parts of a value at a place inside a variable came from another device.
	/// @param root What kind of variable.
	/// @param name Its name.
	/// @param place The place inside it, as a JSON Pointer.
	/// @return They.
	[[nodiscard]] MarkedParts markedAt(Root root, std::string_view name, const std::string& place) const;
	/// As markedAt(), for a named variable.
	/// @param name Its name.
	/// @param place The place inside it.
	/// @return They.
	[[nodiscard]] MarkedParts namedMarkedAt(std::string_view name, const std::string& place) const;
	/// Records a place of the state built ahead, as noteRead() would, unless this machine recorded the same
	/// text already: the reads only ever cover more of the state while it runs, so recording it again changes nothing.
	/// @param place The place, as a JSON Pointer.
	void noteStaticRead(const std::string& place) const;
	/// Where a read of a named variable is recorded, as noteRead() records it: none for the item and the
	/// accumulator a list's own expressions are given, the records for "data" no scope names, else namedPlace().
	/// @param name The variable.
	/// @return The place, or std::nullopt when nothing is recorded.
	[[nodiscard]] std::optional<std::string> namedReadPlace(std::string_view name) const;
	/// Where a read of a variable is recorded: a repeat's item where it lies, a row's number under its list
	/// (indexKey), a tracked "with" or "let" under its layer ("/~s/<layer>/<name>", ScopeLayers).
	/// @param name The variable.
	/// @return The place, or std::nullopt for a variable that never changes while it is in scope.
	[[nodiscard]] std::optional<std::string> namedPlace(std::string_view name) const;

	const Context& context_;     ///< What paths can see.
	const Item* item_ = nullptr; ///< The innermost list function's item, if one is running.
	/// The read memo: the places noteStaticRead() recorded, the first eight; made when one is first recorded.
	mutable std::optional<std::array<std::string, 8>> readMemo_;
	mutable std::size_t readMemoSize_ = 0;         ///< How many of readMemo_ are recorded.
	mutable const ReadSet* readMemoFor_ = nullptr; ///< The read set they were recorded into.
};

/// What a variable's name stands for.
/// @param name The name.
/// @return Its kind.
[[nodiscard]] Root rootOf(std::string_view name) noexcept;

/// Finds the `}}` that closes a placeholder, skipping quoted text and object literals inside it.
/// @param text The string.
/// @param from Just after the `{{`.
/// @return Its position, or npos.
[[nodiscard]] std::size_t closing(std::string_view text, std::size_t from) noexcept;

/// Turns the read memo (Machine::noteStaticRead) on or off, for tests that compare the two; it is on.
/// @param on Whether it is on.
void setReadMemo(bool on) noexcept;

} // namespace affresco::format::detail
