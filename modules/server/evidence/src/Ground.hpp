#pragma once

/// @file
/// A server on nothing real whose records can be put in any state, over and over: what walks and replays run on.

#include <affresco/data/Store.hpp>
#include <affresco/server/Server.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace affresco::evidence {

/// The records of a server, by model and id. Each has its fields, `id`, `created` and `updated`.
using World = std::map<std::string, std::map<std::string, json>>;

/// A server in memory.
class Ground {
public:
	/// Opens it. @param program The program.
	/// @param between Stands between the server and its records, or nullptr: given them, it gives what the server has.
	explicit Ground(
	    std::shared_ptr<const server::Program> program,
	    const std::function<std::shared_ptr<server::Records>(std::shared_ptr<server::Records>)>& between = {});

	/// Puts the records in a state. @param world It. @return Why a record can't be stored, or "".
	std::string set(const World& world) { return set(world, nullptr); }
	/// Puts the records in a state, stored one after another as they once were: a query gives those that its `:sort`
	/// doesn't tell apart in that order. @param world It. @param found The order they were found in, by id: of those
	/// made at one time it is their order. @return Why a record can't be stored, or "".
	std::string setInOrder(const World& world, const std::map<std::string, std::size_t>& found);
	/// The records now, read from the store. @return They.
	const World& read();
	/// Sets the time. @param now It, in ms since 1970.
	void at(std::int64_t now) { *now_ = now; }
	/// Gives the ids the server asks for next. @param ids They, in order; after them come others made of `more`.
	/// @param more Letters and digits.
	void ids(std::vector<std::string> ids, std::string more);
	/// Calls the server. @param viewer Who. @param request What. @return The answer.
	server::Answer call(const server::Viewer& viewer, const server::Request& request);
	/// The server. @return It.
	[[nodiscard]] server::Server& server() { return *server_; }
	/// The store. @return It.
	[[nodiscard]] data::Store& store() { return store_; }
	/// Why the last call failed, for whoever runs the server. @return It, or "".
	[[nodiscard]] const std::string& failure() const noexcept;

private:
	/// Keeps why a call failed.
	class Last;
	/// Writes a record as it was. @param model The model. @param record It. @return Why it can't be, or "".
	std::string insert(const std::string& model, const json& record);
	/// Writes a record over another. @param model The model. @param was The other. @param record It.
	/// @return Why it can't be, or "".
	std::string update(const std::string& model, const json& was, const json& record);
	/// A record to write.
	struct Difference {
		std::string model;         ///< Its model.
		std::string id;            ///< It.
		const json* was = nullptr; ///< What there is, or nullptr.
		const json* it = nullptr;  ///< What there should be, or nullptr.
	};
	/// Puts the records in a state. @param world It. @param found As setInOrder()'s, or nullptr. @return As set().
	std::string set(const World& world, const std::map<std::string, std::size_t>* found);
	/// Finds what differs between two states. @param now What there is. @param world What there should be.
	/// @param left Gets it, what must go first.
	static void compare(const World& now, const World& world, std::vector<Difference>& left);
	/// Writes one. @param one It. @return Why it can't be, or "".
	std::string write(const Difference& one);
	/// Writes several, each once those it needs are there. @param left They. @param inOrder Whether those of a model
	/// keep their order. @return Why one can't be, or "".
	std::string write(std::vector<Difference> left, bool inOrder);

	std::shared_ptr<std::int64_t> now_ = std::make_shared<std::int64_t>(0); ///< The time.
	std::int64_t stamp_ = 0;                                                ///< The time the store writes.
	bool stamped_ = false;                                                  ///< Whether stamp_ is it, not now_.
	std::vector<std::string> ids_;                                          ///< The ids to give, last first.
	std::string more_ = "n";                                                ///< What the others are made of.
	std::size_t given_ = 0;                                                 ///< How many of those were given.
	data::Store store_{{}};                                                 ///< The records.
	World world_;                                                           ///< They, as read or set last.
	bool stale_ = false;                                                    ///< Whether a call wrote since.
	bool nullifies_ = false;                                                ///< Whether a deletion changes others.
	std::shared_ptr<Last> last_;                                            ///< See failure().
	std::unique_ptr<server::Server> server_;                                ///< The server.
};

/// The world a case's `:given` makes. @param program The program. @param given It. @param at The time of the records.
/// @param why Gets why it can't be stored, or "". @return It.
[[nodiscard]] World worldOf(const std::shared_ptr<const server::Program>& program, const json& given, std::int64_t at,
                            std::string& why);

} // namespace affresco::evidence
