#pragma once

/// @file
/// An operation, answered. Each field of `Query` is one read of the server, with what is taken of it as the read's own
/// `pull`: the server asks its store once for each level and puts every hop through the rules, so nothing here asks for
/// a record by itself. Each field of `Mutation` is one run. No socket: the server is handed in.

#include "affresco/graphql/Document.hpp"
#include "affresco/graphql/Error.hpp"
#include "affresco/graphql/Schema.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/server/Server.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace affresco::graphql {

/// A document that a schema can answer, checked once and answered any number of times. Immutable.
struct Prepared {
	std::shared_ptr<const Schema> schema; ///< The schema.
	Document document;                    ///< The document.
	std::set<std::string> parts;          ///< What it uses of the server's program (partsUsed()).

	/// Whether an operation asks only what the schema is, which a caller may always know.
	/// @param one It. @return true if so.
	[[nodiscard]] bool describes(const Operation& one) const;
	/// The operation to answer. @param name Its name, or "" for the only one. @return It, or nullptr.
	[[nodiscard]] const Operation* operation(std::string_view name) const noexcept;
};

/// Reads and checks a document.
/// @param text The document. @param schema The schema.
/// @return It, or what is wrong with it.
[[nodiscard]] std::variant<std::shared_ptr<const Prepared>, std::vector<Error>>
prepare(std::string_view text, std::shared_ptr<const Schema> schema);

/// What is answered.
struct Response {
	std::optional<json> data{};             ///< What was asked; nothing when none of it was tried.
	std::vector<Error> errors{};            ///< Why parts of it are missing.
	std::optional<std::uint64_t> version{}; ///< The version of the records it was read from, or that it wrote.

	/// It as it is sent. @return `{"errors", "data", "extensions": {"version": 4812}}`.
	[[nodiscard]] json toJson() const;
};

/// An operation that can't be tried: what it was given isn't what it takes.
class Untried : public std::runtime_error {
public:
	/// One. @param error What is wrong.
	explicit Untried(Error error) : std::runtime_error(error.message), error_(std::move(error)) {}
	/// What is wrong. @return It.
	[[nodiscard]] const Error& error() const noexcept { return error_; }

private:
	Error error_; ///< See error().
};

/// What comes with an operation.
struct Asked {
	std::string operation{};         ///< Its name, or "" for the only one.
	json variables = json::object(); ///< Its variables, as sent.
	std::string key{};               ///< Mutation: the caller's key. The same key gets the first answers again.
	std::string trace{};             ///< The trace it is part of, or "".
	/// The time all of it may take on the server's thread; what is left then is refused.
	std::chrono::milliseconds most{1000};
};

/// One operation on its way: made, asked, answered.
class Execution {
public:
	/// Works out what it asks of the server.
	/// @param prepared The document. @param asked What came with it.
	/// @throws Untried If there is no such operation, or its variables aren't what it takes.
	Execution(std::shared_ptr<const Prepared> prepared, const Asked& asked);
	~Execution();
	Execution(const Execution&) = delete;
	Execution& operator=(const Execution&) = delete;
	Execution(Execution&&) = delete;
	Execution& operator=(Execution&&) = delete;

	/// What kind of operation it is. @return The kind.
	[[nodiscard]] Operation::Kind kind() const noexcept;
	/// Whether it asks the server anything, and not only what the schema is. @return true if so.
	[[nodiscard]] bool asks() const noexcept;

	/// Query, Mutation: asks the server all of it, in order, where the server lives. Reads see the same records, as
	/// nothing else runs between them.
	/// @param server The server. @param viewer Who asks.
	void ask(server::Server& server, const server::Viewer& viewer);
	/// Query, Mutation: the answer, once ask() was called if asks(). @return It.
	[[nodiscard]] Response answer();

	/// Subscription: what to watch. @return The call.
	[[nodiscard]] const server::Request& watched() const;
	/// Subscription: the answer for a value that was watched. @param value It. @param version Its version.
	/// @return The answer.
	[[nodiscard]] Response told(const json& value, std::uint64_t version);
	/// Subscription: the answer that ends it. @param refusal Why. @return The answer, with no data.
	[[nodiscard]] Response ended(const server::Refusal& refusal) const;

private:
	struct Impl;                 ///< What it holds.
	std::unique_ptr<Impl> impl_; ///< It.
};

} // namespace affresco::graphql
