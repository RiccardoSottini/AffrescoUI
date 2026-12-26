#pragma once

/// @file
/// The registry of expression functions: each one's name, arguments, one line of documentation and
/// implementation. Every function is also an operator: `clamp(v, 0, 9)` is `{"$clamp": [v, 0, 9]}`.
///
/// A new function is a new row in the table of its group's file (ExpressionFunctions<Group>.cpp); a new group is a
/// new file whose table functions() lists. The catalog's operators, the format guide's function list
/// (SCREEN_FORMAT.md, which a unit test checks against functionGuide()) and the parser all read this registry.

#include "Value.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {
class Strings;
} // namespace affresco::format

namespace affresco::format::detail {

class Machine;
struct Node;
struct Place;

/// One call of a function: its arguments, and what the function may ask of the machine that runs it.
///
/// Functions that take their arguments evaluated (Function::apply) read them with operator[] and number(). The others
/// (Function::decide: `if`, `and`, `filter`, ...) evaluate the ones they need, when they need them. Lives for the
/// call only.
class Call {
public:
	/// Describes a call.
	/// @param machine The machine running it.
	/// @param node The call in the typed tree.
	/// @param at The function's place, for errors ("<where>.$clamp").
	/// @param values The evaluated arguments (empty for a function that evaluates its own).
	Call(Machine& machine, const Node& node, const Place& at, std::span<const Value> values) noexcept
	    : machine_(machine), node_(node), at_(at), values_(values) {}

	/// How many arguments were given.
	[[nodiscard]] std::size_t size() const noexcept;
	/// An evaluated argument.
	/// @param index Its position, below size().
	/// @return It.
	[[nodiscard]] const Value& operator[](std::size_t index) const noexcept { return values_[index]; }
	/// The evaluated arguments.
	[[nodiscard]] std::span<const Value> values() const noexcept { return values_; }
	/// An evaluated argument that must be a number.
	/// @param index Its position.
	/// @return The number.
	/// @throws DocumentError If it is not one: "expected a number, got ...".
	[[nodiscard]] double number(std::size_t index) const;
	/// Tells whether every evaluated argument is an integer: integers in, integers out.
	[[nodiscard]] bool allIntegers() const noexcept;
	/// Evaluates an argument (for functions that evaluate their own).
	/// @param index Its position, below size().
	/// @return Its value.
	/// @throws DocumentError If it is invalid.
	[[nodiscard]] Value evaluate(std::size_t index) const;
	/// Evaluates an argument that only chooses among others: where it came from says nothing of the value given
	/// (MarkedReads).
	/// @param index The argument.
	/// @return Its value.
	/// @throws DocumentError If it can't be evaluated.
	[[nodiscard]] Value evaluateToChoose(std::size_t index) const;
	/// Evaluates arguments in order until one is the value given: only that one's origin counts, as the others chose.
	/// @param gives Whether a value is given; the last one is, whatever it says.
	/// @param none The value given without arguments.
	/// @return The value.
	/// @throws DocumentError If one can't be evaluated.
	[[nodiscard]] Value firstThat(bool (*gives)(const Value& value), Value none) const;
	/// An argument written as a value rather than computed (`'status'`, `3`), for functions that read a written
	/// value differently from an expression of the item (`groupBy(list, 'status')` names a field).
	/// @param index Its position, below size().
	/// @return The value, valid for the call; nullptr if the argument is computed.
	[[nodiscard]] const Value* literal(std::size_t index) const noexcept;
	/// Evaluates an argument once per item of a list, which it sees as `it`, and its position as `index`.
	/// @param index The argument's position.
	/// @param item The item.
	/// @param position The item's position.
	/// @return Its value.
	/// @throws DocumentError If it is invalid.
	[[nodiscard]] Value evaluateFor(std::size_t index, const Value& item, std::size_t position) const;
	/// Evaluates an argument once per item of a fold, which sees the item as `it`, its position as `index` and
	/// the value so far as `acc`.
	/// @param index The argument's position.
	/// @param item The item.
	/// @param position The item's position.
	/// @param accumulator The value so far; outlives the call.
	/// @return Its value, the next value so far.
	/// @throws DocumentError If it is invalid.
	[[nodiscard]] Value evaluateFold(std::size_t index, const Value& item, std::size_t position,
	                                 const Value& accumulator) const;
	/// Reports a problem at the function's place.
	/// @param message What is wrong.
	/// @throws DocumentError Always.
	[[noreturn]] void fail(const std::string& message) const;
	/// Spends from the running event's budget what a function does beyond an operation.
	/// @param operations How many operations it comes to.
	/// @throws DocumentError If the budget runs out.
	void spend(std::size_t operations) const;
	/// Adds a piece to a text the function builds, which stays within textLimit.
	/// @param text The text.
	/// @param piece What it gets.
	/// @throws DocumentError If the text would be longer.
	void appendText(std::string& text, std::string_view piece) const;
	/// Calls a function of the document's program for a value being read.
	/// @param name The function.
	/// @param arguments Its arguments.
	/// @return What it gives.
	/// @throws DocumentError If there is no program, it fails, or it tries to do anything.
	[[nodiscard]] json callProgram(const std::string& name, std::vector<json> arguments) const;
	/// Gives a lens its items (LensLayer::items()).
	/// @param address The collection's address.
	/// @param part "" for the items, "group" for their grouping.
	/// @return They.
	/// @throws DocumentError If no lens is shown.
	[[nodiscard]] json callLens(std::string_view address, std::string_view part) const;
	/// The translations and locale of the document evaluated.
	/// @return They, or nullptr (a tool's evaluation: English, no keys).
	[[nodiscard]] const Strings* strings() const noexcept;

private:
	Machine& machine_;              ///< Runs the arguments.
	const Node& node_;              ///< The call.
	const Place& at_;               ///< Its place.
	std::span<const Value> values_; ///< The evaluated arguments.
};

/// How a function takes its arguments, as an operator.
enum class Takes : std::uint8_t {
	One,  ///< One value directly: `{"$length": x}`, `length(x)`.
	List, ///< An array of arguments: `{"$max": [a, b]}`, `max(a, b)`.
};

/// Where the format guide lists a function.
enum class Group : std::uint8_t {
	Syntax,    ///< Written as an operator (`+`, `&&`, `c ? a : b`); the guide lists the syntax instead.
	Functions, ///< "functions:".
	Items,     ///< "per item": an argument evaluated once per item of a list.
};

/// No limit on the number of arguments.
inline constexpr std::size_t unlimited = std::numeric_limits<std::size_t>::max();

/// One row of the registry.
struct Function {
	std::string_view name;                  ///< As written in expressions: "clamp". Its operator is "$clamp".
	std::string_view arguments;             ///< Its arguments, for the guide and the catalog: "value, low, high".
	std::string_view about;                 ///< One line: what it gives.
	Group group = Group::Functions;         ///< Where the guide lists it.
	Takes takes = Takes::List;              ///< One value, or a list of arguments.
	std::size_t fewest = 0;                 ///< Fewest arguments (checked once they are evaluated).
	std::size_t most = unlimited;           ///< Most arguments.
	Value (*apply)(const Call&) = nullptr;  ///< Its implementation, given evaluated arguments; or
	Value (*decide)(const Call&) = nullptr; ///< its implementation, evaluating the arguments it needs.
	std::string_view shape = {};  ///< For `decide`: the error when its arguments aren't a list of the right size.
	bool spreads = false;         ///< A single list argument stands for its items: `max(list)`.
	std::string_view remark = {}; ///< A note the guide adds: "(n up to 10000)".
	bool changes = false;         ///< Gives another value with nothing read changed (the clock): read on every update.
};

/// Every function: the rows of every group's table, in order.
/// @return The registry.
[[nodiscard]] std::span<const Function> functions();
/// Finds a function by the name expressions write.
/// @param name "clamp" or "length".
/// @return Its row, or nullptr.
[[nodiscard]] const Function* findFunction(std::string_view name);
/// Finds a function by its operator.
/// @param name "$clamp".
/// @return Its row, or nullptr.
[[nodiscard]] const Function* findOperator(std::string_view name);

/// The table of the logic functions: `if`, `and`, `coalesce`, ... (ExpressionFunctionsLogic.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> logicFunctions();
/// Functions on forms of Lisp in a text (ExpressionFunctionsForms.cpp). @return The table.
[[nodiscard]] std::span<const Function> formsFunctions();
/// The table of the number functions: `clamp`, `round`, `max`, ... (ExpressionFunctionsNumbers.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> numberFunctions();
/// The table of the maths functions: `sin`, `atan2`, `sqrt`, `pow`, ... (ExpressionFunctionsMaths.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> mathsFunctions();
/// The table of the text functions: `upper`, `split`, `plural`, ... (ExpressionFunctionsText.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> textFunctions();
/// The table of the list functions: `length`, `slice`, `merge`, ... (ExpressionFunctionsLists.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> listFunctions();
/// The table of the item functions: `filter`, `map`, `sort`, ... (ExpressionFunctionsItems.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> itemFunctions();
/// The table of the fold functions, `reduce` and `scan` (ExpressionFunctionsFold.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> foldFunctions();
/// The table of the clock functions, `now` and `time` (ExpressionFunctionsTime.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> timeFunctions();
/// The table of the fuzzy search functions, `fuzzy` and `fuzzySort` (ExpressionFunctionsFuzzy.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> fuzzyFunctions();
/// The table of the colour functions, `curve` and `gradientColor` (ExpressionFunctionsColor.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> colorFunctions();
/// The table of the keyframe function, `keyframeValue` (ExpressionFunctionsKeyframes.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> keyframeFunctions();
/// The mesh group: editable polygon meshes (meshExtrude, meshInset, meshSubdivide...). @return Its table.
[[nodiscard]] std::span<const Function> meshFunctions();
/// The table of the locale functions: `t`, `formatNumber`, `sortText`, ... (ExpressionFunctionsLocale.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> localeFunctions();
/// The table of the date functions: `today`, `addDays`, `weekday`, ... (ExpressionFunctionsDates.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> dateFunctions();
/// The table of the form functions, `passwordStrength` and `isEmail` (ExpressionFunctionsForm.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> formFunctions();
/// The table of the QR code function, `qrCode` (ExpressionFunctionsQr.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> qrFunctions();

/// The table of the path function, `pathTree` (ExpressionFunctionsPaths.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> pathFunctions();
/// The table of the key function, `keyLabel` (ExpressionFunctionsKeys.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> keyFunctions();
/// The table of the source control functions, `gitStatus` and `gitBranches` (ExpressionFunctionsGit.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> gitFunctions();

/// The table of the diff and JSON functions: `diffLines`, `atPointer`, `applyPatch` and `formatJson`
/// (ExpressionFunctionsDiff.cpp).
/// @return Its rows.
[[nodiscard]] std::span<const Function> diffFunctions();

/* Helpers the tables share */

/// 2^63: doubles from -2^63 up to, not including, this convert to a 64-bit integer. Casting any other is
/// undefined.
inline constexpr double integerLimit = 9223372036854775808.0;

/// Converts a number to a whole number for a count, an index or a width, saturating at the 64-bit range.
/// @param value The number.
/// @return It without its fraction, clamped to the 64-bit range; 0 for NaN.
[[nodiscard]] inline std::int64_t saturated(double value) noexcept {
	if(std::isnan(value)) return 0;
	if(value >= integerLimit) return std::numeric_limits<std::int64_t>::max();
	if(value < -integerLimit) return std::numeric_limits<std::int64_t>::min();
	return static_cast<std::int64_t>(value);
}

/// Makes a numeric result; integer in, integer out, so indices and counters stay integers.
/// @param value The result.
/// @param integral Whether every argument was an integer.
/// @return An integer when possible (whole, and within 64 bits), else a double.
[[nodiscard]] inline Value numeric(double value, bool integral) noexcept {
	if(integral && std::trunc(value) == value && value >= -integerLimit && value < integerLimit)
		return Value::fromInteger(static_cast<std::int64_t>(value));
	return Value::fromNumber(value);
}

/// How many bytes the UTF-8 character starting with a byte takes.
/// @param lead The first byte.
/// @return 1 to 4 (1 for a byte that can't start one).
[[nodiscard]] inline std::size_t utf8CharacterSize(unsigned char lead) noexcept {
	if((lead & 0xE0) == 0xC0) return 2;
	if((lead & 0xF0) == 0xE0) return 3;
	if((lead & 0xF8) == 0xF0) return 4;
	return 1;
}

/// Removes surrounding whitespace.
/// @param text The text.
/// @return A view without it.
[[nodiscard]] std::string_view trim(std::string_view text) noexcept;

} // namespace affresco::format::detail
