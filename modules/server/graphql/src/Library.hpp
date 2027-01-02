#pragma once

/// @file
/// What one program answers in GraphQL: a schema for each role, and the operations that may be asked, read and checked
/// once each.

#include "affresco/graphql/Execution.hpp"
#include "affresco/graphql/Operations.hpp"
#include "affresco/graphql/Schema.hpp"

#include <affresco/server/Program.hpp>

#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::graphql {

/// For whom a schema is.
struct Reader {
	std::string role{}; ///< The role.
	bool agent = false; ///< Whether it is an agent, which reads no private field.
	/// Order, for a map. @param other The other. @return Which comes first.
	auto operator<=>(const Reader& other) const = default;
};

/// The schemas and the operations of a program. Thread-safe.
class Library {
public:
	/// One. @param program The program.
	explicit Library(std::shared_ptr<const server::Program> program) : program_(std::move(program)) {}

	/// The schema of a reader. Made once. @param reader Who; their role is one of the program's. @return It.
	[[nodiscard]] std::shared_ptr<const Schema> schema(const Reader& reader) const;
	/// An operation's document, read and checked: once, while it is kept. @param reader Who asks it.
	/// @param text The document. @param hash Its hash.
	/// @return It, or what is wrong with it.
	[[nodiscard]] std::variant<std::shared_ptr<const Prepared>, std::vector<Error>>
	document(const Reader& reader, const std::string& text, const std::string& hash) const;

private:
	/// The most text of the documents that are kept read, in bytes. A document read is some ten times its text.
	static constexpr std::size_t mostText = std::size_t{1} << 20U;

	std::shared_ptr<const server::Program> program_;                  ///< The program.
	mutable std::mutex mutex_;                                        ///< Guards the rest.
	mutable std::map<Reader, std::shared_ptr<const Schema>> schemas_; ///< Those made.
	/// The documents that were read, by reader and hash.
	mutable std::map<std::pair<Reader, std::string>, std::shared_ptr<const Prepared>> documents_;
	mutable std::size_t text_ = 0; ///< Their text, in bytes.
};

} // namespace affresco::graphql
