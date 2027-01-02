#pragma once

/// @file
/// The store as a server uses it: what an infrastructure gives for a `defresource ... :is store`. openRecords() makes
/// one of a data::Store; another database implements the same few calls.

#include <affresco/core/Json.hpp>
#include <affresco/data/Store.hpp>
#include <affresco/data/Unit.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::server {

/// Records, and the runs that wrote them. A failed call throws data::DataError. Not thread-safe.
///
/// A record is `{"id", "created", "updated", ...fields}`.
class Records {
public:
	Records() = default;
	virtual ~Records() = default;
	Records(const Records&) = delete;
	Records& operator=(const Records&) = delete;
	Records(Records&&) = delete;
	Records& operator=(Records&&) = delete;

	/// Brings the records to a program's models: collections made, seeded and migrated, or nothing.
	/// @param models Program::storeModels().
	virtual void follow(const json& models) = 0;
	/// Reads records by their ids, in one question. @param model The model. @param ids The ids.
	/// @return Those there are, in any order.
	[[nodiscard]] virtual std::vector<json> get(const std::string& model, const std::vector<std::string>& ids) = 0;
	/// Reads records.
	/// @param query A query as data::parseQuery() reads it, where a condition's field may follow references
	/// (`order.table`, data::Reach::References).
	/// @return Them.
	[[nodiscard]] virtual std::vector<json> query(const json& query) = 0;
	/// The version: it grows with each unit committed, and is kept with the records. @return It.
	[[nodiscard]] virtual std::uint64_t version() = 0;

	/// Starts a unit: what follows is written whole or not at all. Only one is open at a time.
	virtual void begin() = 0;
	/// Stores a record. @param model The model. @param fields Its fields, `id` among them. @param author Who.
	/// @return It.
	virtual json insert(const std::string& model, const json& fields, const std::string& author) = 0;
	/// Changes a record. @param model The model. @param id The record. @param fields The fields; null takes one out.
	/// @param author Who. @return It.
	virtual json update(const std::string& model, const std::string& id, const json& fields,
	                    const std::string& author) = 0;
	/// Deletes a record. @param model The model. @param id The record. @param author Who.
	virtual void remove(const std::string& model, const std::string& id, const std::string& author) = 0;
	/// Ends the unit, keeping it, its journal entry and its messages.
	/// @param run What ran.
	/// @param messages What it published, enqueued and started: delivered after, at least once.
	/// @return The version now.
	virtual std::uint64_t commit(const data::RunNote& run, const std::vector<data::Message>& messages) = 0;
	/// Ends the unit, and nothing in it was written.
	virtual void rollback() = 0;

	/// The run a viewer's key named, for the same key again. @param viewer The viewer. @param key The key.
	/// @return It, or std::nullopt.
	[[nodiscard]] virtual std::optional<data::RunNote> ran(const std::string& viewer, const std::string& key) = 0;
	/// A run by its undo token. @param token The token. @return It, or std::nullopt.
	[[nodiscard]] virtual std::optional<data::RunNote> runOf(const std::string& token) = 0;
	/// Takes back what a run wrote, inside the open unit. @param run The run. @param author Who.
	/// @return The records written, as model and id.
	/// @throws data::DataError "changed" if one of them was written since.
	virtual std::vector<std::pair<std::string, std::string>> takeBack(const data::RunNote& run,
	                                                                  const std::string& author) = 0;
};

/// A server's records in a data::Store.
/// @param store The store; outlives it. Nothing else writes it meanwhile.
/// @return They.
[[nodiscard]] std::unique_ptr<Records> openRecords(data::Store& store);

} // namespace affresco::server
