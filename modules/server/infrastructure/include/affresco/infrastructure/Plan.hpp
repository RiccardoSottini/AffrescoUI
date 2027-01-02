#pragma once

/// @file
/// What a change of infrastructure would do, before anybody does it (RFC 0009 section 12.5): what its provider's tool
/// would make, change and take away, which rights are gained, and which promises are kept. It asks no provider: it
/// compares what two revisions of the document give.

#include <affresco/infrastructure/Infrastructure.hpp>
#include <affresco/infrastructure/Products.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::infrastructure {

/// What happens to a thing.
enum class Change : std::uint8_t {
	Create,  ///< It is made.
	Update,  ///< It is changed where it is.
	Replace, ///< It is taken away and made anew: something of it can't be changed.
	Aside,   ///< It is there no more, and it keeps records: it is set aside.
	Destroy  ///< It is taken away.
};
/// A change as a word. @param change It. @return `create`, `change`, `replace`, `set aside` or `destroy`.
[[nodiscard]] std::string_view nameOf(Change change) noexcept;

/// What happens to one thing.
struct Step {
	Change change = Change::Create;   ///< What.
	std::string address;              ///< The thing: `aws_sqs_queue.tickets`.
	std::string from;                 ///< The part of the document it is there for.
	bool keepsRecords = false;        ///< Whether it holds what people wrote.
	std::vector<std::string> differs; ///< What of it differs: `/visibility_timeout_seconds`.
};

/// Something a process may do, or no longer may.
struct Right {
	std::string process; ///< The process: `web`.
	std::string on;      ///< A resource, a secret or a connection's operation: `tickets`, `secret paymentsKey`.
	std::string what;    ///< `read`, `write`, `send`, `receive`, `ask`, `use`, `call`.

	/// Their order. @return It.
	friend auto operator<=>(const Right&, const Right&) = default;
};

/// A promise the server asks for, and what keeps it.
struct Promise {
	std::string resource; ///< The resource: `tickets`.
	std::string what;     ///< The promise: `:orderBy table`.
	std::string product;  ///< What keeps it: "a queue of SQS".
};

/// What a change would do.
struct Plan {
	std::vector<Step> steps;          ///< The things, in the order of the new document, then those that go.
	std::vector<Right> gained;        ///< The rights a process gains.
	std::vector<Right> lost;          ///< The rights it loses.
	std::vector<Promise> promises;    ///< The promises, all kept: an infrastructure that breaks one isn't built.
	std::vector<std::string> outputs; ///< The outputs whose value would differ, by name.
	std::string cost;                 ///< The cost a month, or "unknown" and why.

	/// How many things change some way. @param change It. @return The number.
	[[nodiscard]] std::size_t count(Change change) const noexcept;
	/// It as a person reads it. @return The lines.
	[[nodiscard]] std::string text() const;
	/// It as data, for a review. @return `{"steps", "rights", "promises", "outputs", "cost"}`.
	[[nodiscard]] json toJson() const;
};

/// An infrastructure with its server, at one revision.
struct Revision {
	const Infrastructure& infrastructure; ///< The infrastructure.
	const server::Program& program;       ///< The server it is of.
};

/// Compares two revisions. @param before The one before, or nullptr: nothing is there yet. @param after The one after.
/// @return What applying the second would do.
[[nodiscard]] Plan planOf(const Revision* before, const Revision& after);

/// The files the provider's tools apply. @param before As for planOf(): what it had and the new one hasn't is set
/// aside. @param after The revision. @return Their texts, by name; none if nothing is made for it.
[[nodiscard]] std::map<std::string, std::string> filesOf(const Revision* before, const Revision& after);

} // namespace affresco::infrastructure
