#pragma once

/// @file
/// The contract: what a server offers one role, as data (README.md, RFC 0009 section 4). It is derived from the built
/// program, named by its commit, and written as `<role>.contract.lisp`.
///
/// A type is kept as the document writes it, `{"type": "integer", "minimum": 0}`, with its nested types in place.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::server {
class Program;
}

namespace affresco::contract {

/// The format of a contract's document.
inline constexpr std::string_view contractFormat = "affrescoui-contract";
/// Its version.
inline constexpr int contractVersion = 1;

/// The bounds of a contract that is read.
struct Limits {
	static constexpr std::size_t bytes = std::size_t{4} << 20U; ///< Its text.
	static constexpr std::size_t names = 16384; ///< Models, fields, queries, commands, topics, arguments and rules.
	static constexpr int depth = 8;             ///< Types inside types, and levels of a pull.
};

/// A field of a model or of a topic.
struct Field {
	std::string name; ///< Its name.
	json type;        ///< Its type; `required` if it is always given, `private` if an agent is never given it.
	/// Whether both are the same. @param other The other. @return true if so.
	bool operator==(const Field& other) const = default;
};

/// The records that refer to a record.
struct Relation {
	std::string name;  ///< What a pull calls them.
	std::string model; ///< Their model, by its name: `lines`.
	bool many = true;  ///< A list; else the one record.
	/// Whether both are the same. @param other The other. @return true if so.
	bool operator==(const Relation& other) const = default;
};

/// A kind of record, as far as the role may see it. Every record has an `id` besides.
struct Model {
	std::string name;          ///< Its name: `dishes`.
	std::string one;           ///< The word for one of them: `dish`.
	std::string about;         ///< Its sentence.
	std::vector<Field> fields; ///< The fields the role may see.
	std::vector<Relation> has; ///< The other ends of references to it.
	/// Whether both are the same. @param other The other. @return true if so.
	bool operator==(const Model& other) const = default;
};

/// An argument of a query or a command.
struct Argument {
	std::string name;  ///< Its name.
	json type;         ///< Its type; `required` if it must be given.
	std::string about; ///< What it is for.
	/// Whether both are the same. @param other The other. @return true if so.
	bool operator==(const Argument& other) const = default;
};

/// Something to ask.
struct Query {
	std::string name;                 ///< Its name.
	std::string about;                ///< Its sentence.
	std::vector<Argument> arguments;  ///< What it may be given.
	std::string returns;              ///< The model of its records, or "" if its answer isn't made of them.
	bool one = false;                 ///< One record or nothing; else a list.
	json pull = nullptr;              ///< What it gives of each record, and all a caller may ask for; null: its fields.
	std::vector<std::string> refuses; ///< The middleware that can refuse it, by name.
	/// Whether both are the same. @param other The other. @return true if so.
	bool operator==(const Query& other) const = default;
};

/// Something to do, with what is said of it before it is done. The hints are derived from its code.
struct Command {
	std::string name;                 ///< Its name.
	std::string about;                ///< Its sentence.
	std::vector<Argument> arguments;  ///< What it is given.
	std::string returns;              ///< The model of the record it answers with, or "".
	bool reads = false;               ///< It changes nothing and tells nobody.
	std::optional<std::string> undo;  ///< It can be taken back: until when, in words, or "" for always.
	std::vector<std::string> refuses; ///< The rules and the middleware that can refuse it, by name.
	std::vector<std::string> outside; ///< What it reaches outside the server, as sentences.
	/// Whether both are the same. @param other The other. @return true if so.
	bool operator==(const Command& other) const = default;
};

/// Something to hear of.
struct Topic {
	std::string name;          ///< Its name.
	std::string about;         ///< Its sentence.
	std::vector<Field> fields; ///< What each event says.
	/// Whether both are the same. @param other The other. @return true if so.
	bool operator==(const Topic& other) const = default;
};

/// What a server offers one role. Its models, queries, commands and topics are in the order of their names.
struct Contract {
	std::string server;            ///< The server's name.
	std::string role;              ///< The role.
	std::string commit;            ///< The commit it came from, or "".
	std::vector<Model> models;     ///< What it may read.
	std::vector<Query> queries;    ///< What it may ask.
	std::vector<Command> commands; ///< What it may do.
	std::vector<Topic> topics;     ///< What it may hear.
	/// The rules that apply to it, and the middleware that can refuse it: name and sentence, in the program's order.
	std::vector<std::pair<std::string, std::string>> rules;
	bool ask = false; ///< Whether it may ask in words.

	/// Whether both are the same. @param other The other. @return true if so.
	bool operator==(const Contract& other) const = default;
	/// A model. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const Model* model(std::string_view name) const;
	/// A query. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const Query* query(std::string_view name) const;
	/// A command. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const Command* command(std::string_view name) const;
	/// A topic. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const Topic* topic(std::string_view name) const;
};

/// Derives a role's contract from a server. It names nothing the role may not see: a type that would name a hidden
/// model is the text it is on the wire.
/// @param program The server.
/// @param role The role.
/// @param agent Whether it is for an agent, which is offered neither a private field nor a query that goes by one.
/// @return It.
/// @throws DocumentError If the server has no such role.
[[nodiscard]] Contract contractOf(const server::Program& program, const std::string& role, bool agent = false);

/// A contract as its document. @param contract The contract.
/// @return `{"format": "affrescoui-contract", "version": 1, "server", "role", "commit", "models", ...}`.
[[nodiscard]] json toJson(const Contract& contract);
/// Reads a contract's document. It is untrusted: every part is checked and counted, and a key this version doesn't know
/// is left out.
/// @param document The document.
/// @return It.
/// @throws DocumentError If it isn't one, naming the place.
[[nodiscard]] Contract contractFrom(const json& document);

/// A contract as the text of its file: the same contract gives the same text. @param contract The contract.
/// @return It.
[[nodiscard]] std::string write(const Contract& contract);
/// Reads a contract's file. Nothing in it is run.
/// @param text The text.
/// @return It.
/// @throws DocumentError If it is too long, isn't in the notation or isn't a contract.
[[nodiscard]] Contract read(std::string_view text);

} // namespace affresco::contract
