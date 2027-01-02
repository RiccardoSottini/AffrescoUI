#pragma once

/// @file
/// A rule's condition: read from its source into the small form, worked out in C++ without the interpreter, and turned
/// into conditions a store understands.

#include "affresco/server/Forms.hpp"

#include "affresco/server/Definition.hpp"

#include <functional>
#include <optional>
#include <string>

namespace affresco::server {

/// Keeps a piece of code of a definition, and gives the function that will run it.
using KeepCode = std::function<Expression(const Form& code)>;

/// Reads a condition. @param form Its source. @param keep Gets what isn't in the small form. @return It.
[[nodiscard]] Condition conditionOf(const Form& form, const KeepCode& keep);

/// What a condition is worked out on.
struct Facts {
	const json* it = nullptr;     ///< The record.
	const json* was = nullptr;    ///< It before the command, or nullptr if it wasn't there.
	const json* viewer = nullptr; ///< Viewer::toJson().
	bool deleted = false;         ///< The command took it out.
	std::string model{};          ///< The record's model.
	/// Reads the record a field refers to, or nullptr. Given the model that has the field, which becomes that of the
	/// record read, the field and the id it holds.
	std::function<const json*(std::string& model, const std::string& field, const std::string& id)> refer{};
	/// Runs a part that isn't in the small form.
	std::function<bool(const Expression& code)> run{};
	/// Gives an operand's value in place of the records above; none: they do.
	std::function<const json&(const Operand& operand)> given{};
};

/// Works a condition out. @param condition It. @param facts On what.
/// @return Whether it holds, or std::nullopt when it can't be said (`<` with nothing on one side).
[[nodiscard]] std::optional<bool> holds(const Condition& condition, const Facts& facts);

/// A condition on the records of a model as a query's `where` (data::Reach::References), the viewer's values in place.
/// @param condition It.
/// @param viewer Viewer::toJson().
/// @param fits Set to false if part of it can't be said there; that part is then left out, so the records found must
/// still be checked with holds().
/// @return The filter; `{}` when every record matches, or std::nullopt when none does.
[[nodiscard]] std::optional<json> whereOf(const Condition& condition, const json& viewer, bool& fits);

/// The value at a path of an object. @param value The object. @param path The names. @return It, or null.
[[nodiscard]] const json& valueAt(const json& value, const std::vector<std::string>& path);

} // namespace affresco::server
