#pragma once

/// @file
/// A server's contract as a client reads it: which queries, commands and topics its role is offered, checked against
/// what the client writes. The contract is derived from the server's program (`affrescoui contract`); this is the side
/// that uses it, so it needs nothing of the server's.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::remote {

/// The `format` of a contract.
inline constexpr std::string_view contractFormat = "affrescoui-contract";

/// The largest contract read.
struct ContractLimits {
	static constexpr std::size_t names = 16384; ///< Models, fields, queries, commands, topics, arguments and rules.
	static constexpr int depth = 8;             ///< Types inside types, and levels of a pull.
};

/// What a server offers one role, read once and then asked by name.
///
/// It is data, from a file or a server: nothing in it is evaluated. Invariant: every query, command and topic is an
/// object whose name fits a step ("connection.command"), and each type nests at most ContractLimits::depth deep.
class Contract {
public:
	/// A contract that offers nothing.
	Contract() = default;
	/// Reads one.
	/// @param document The contract as data.
	/// @param at Its place, for errors.
	/// @throws DocumentError If it isn't a contract, or is larger than ContractLimits.
	Contract(json document, const std::string& at);

	/// The contract as it was read. @return It, or null for none.
	[[nodiscard]] const json& document() const noexcept { return document_; }
	/// Whether there is one. @return false for a default one.
	[[nodiscard]] bool given() const noexcept { return document_.is_object(); }
	/// The server's name. @return It, or "" if it says none, or one that is no name.
	[[nodiscard]] std::string server() const;
	/// The role it is for. @return It, or "".
	[[nodiscard]] std::string role() const { return text("role"); }
	/// The commit of the server's program it came from. @return It, or "".
	[[nodiscard]] std::string commit() const { return text("commit"); }

	/// A query. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const json* query(std::string_view name) const { return named("queries", name); }
	/// A command. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const json* command(std::string_view name) const { return named("commands", name); }
	/// A topic. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const json* topic(std::string_view name) const { return named("topics", name); }
	/// The names of a section. @param section "queries", "commands", "topics" or "rules". @return They, in its order.
	[[nodiscard]] std::vector<std::string> names(std::string_view section) const;
	/// The sentence of a query, a command or a topic. @param one What query(), command() or topic() gave.
	/// @return It, or "".
	[[nodiscard]] static std::string about(const json& one);

	/// Checks the arguments a client writes for a query or a command. A text that holds `{{` is worked out later, so
	/// only its place is checked.
	/// @param one The query or the command.
	/// @param with The arguments, or null for none.
	/// @param at Their place, for errors.
	/// @throws DocumentError If the contract has no such argument, one it needs is missing, or a value isn't of its
	/// type.
	static void checkArguments(const json& one, const json& with, const std::string& at);
	/// The arguments of a query or a command. @param one It. @return `{name: type}`, each type as mismatch() reads it.
	[[nodiscard]] static json argumentTypes(const json& one);
	/// The first argument a query or a command needs and isn't given. @param one It. @param with The arguments, or
	/// null.
	/// @return Its name, or "" if none is missing.
	[[nodiscard]] static std::string missing(const json& one, const json& with);
	/// Checks the part of an answer that a client asks for.
	/// @param query The query.
	/// @param pull The pull: names, and `{name: pull}` to go further; or null for all of it.
	/// @param at Its place, for errors.
	/// @throws DocumentError If the query doesn't give one of the names, naming it.
	void checkPull(const json& query, const json& pull, const std::string& at) const;
	/// What a query's answer looks like, for a checker: a type of typed state (JSON Schema's words).
	/// @param query The query.
	/// @param pull What the client asks for of it, or null for all of it.
	/// @return `{"type": "array", "items": {...}}`, an object, or `true` if the contract doesn't say.
	[[nodiscard]] json shapeOf(const json& query, const json& pull) const;
	/// The model of the records a query or a command answers with. @param one It.
	/// @return It, or nullptr if its answer isn't made of them.
	[[nodiscard]] const json* returned(const json& one) const;
	/// Where a name of a record leads. @param model The record's model. @param name A reference or a relation.
	/// @return The model there and whether it is a list; no model if the name leads nowhere.
	[[nodiscard]] std::pair<const json*, bool> beyond(const json& model, std::string_view name) const;

private:
	/// A member of a section. @param section The section. @param name The member. @return It, or nullptr.
	[[nodiscard]] const json* named(std::string_view section, std::string_view name) const;
	/// A text of the contract. @param key Its key. @return It, or "".
	[[nodiscard]] std::string text(const char* key) const;
	/// The model a word names: its name, or its word for one record. @param word The word. @return It, or nullptr.
	[[nodiscard]] const json* model(std::string_view word) const;
	/// Checks one level of a pull. @param given What the contract gives there: a pull, or null for the model's fields.
	/// @param model The model, or nullptr. @param pull What is asked. @param at Its place.
	void checkLevel(const json& given, const json* model, const json& pull, const std::string& at) const;
	/// A record's shape. @param model Its model, or nullptr. @param pull What is asked of it, or null for its fields.
	/// @param depth How deep it is. @return The shape.
	[[nodiscard]] json recordShape(const json* model, const json& pull, int depth) const;

	json document_; ///< The contract.
};

/// The first thing wrong with a value for a type of the contract.
/// @param type The type: `{"type": "integer", "minimum": 1}`.
/// @param value The value.
/// @param at Its place: `with.lines[0].count`.
/// @return A sentence that begins with the place, or std::nullopt. A type this client doesn't know is right.
[[nodiscard]] std::optional<std::string> mismatch(const json& type, const json& value, const std::string& at);

} // namespace affresco::remote
