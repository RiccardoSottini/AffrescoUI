#pragma once

/// @file
/// format::DataLayer: the runtime's side of the data layer: the store the screen's records live in, kept in
/// step with the document's "models" as versions land, the `data` variable (each collection's records and each
/// declared query's results), and who the write steps write as.

#include "Reads.hpp"
#include "Servers.hpp"
#include "Tracker.hpp"

#include "affresco/core/Json.hpp"
#include "affresco/core/Signal.hpp"
#include "affresco/data/Store.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

struct Engine;

/// Where the records lie among the places values read (places::data, Reads.hpp). `data.<collection>` and `data.<query>`
/// read "/~d/<name>" (collections and queries share data's keys), so a change of one collection's records marks its
/// place, and a query's place is marked only when its results differ.
inline constexpr std::string_view dataPlaces = places::data;

/// The place a name under `data` reads: "/~d/<name>".
/// @param name A collection or a query.
/// @return The place.
[[nodiscard]] std::string dataPlace(std::string_view name);

/// The runtime's data layer.
///
/// The store is the host's (setStore(), a file per app) or, until it gives one, an in-memory store of the layer's
/// own, so every screen has one. While a proposal is previewed, the screen reads and writes a copy of the store that
/// follows the proposal's models, dropped when the preview ends: the store itself only follows main.
/// Each collection's records are read again only when the store says it changed, and each query, a reader of the
/// state (Tracker), runs again only when its collection changed or its evaluated declaration differs.
/// Invariants: main thread only; the `data` value stays valid until the next state or store change.
class DataLayer {
public:
	/// An in-memory store following the document's models.
	/// @param engine The runtime; outlives the layer.
	/// @throws DocumentError If the document's models or seeds are invalid.
	explicit DataLayer(Engine& engine);
	~DataLayer();
	DataLayer(const DataLayer&) = delete;
	DataLayer& operator=(const DataLayer&) = delete;
	DataLayer(DataLayer&&) = delete;
	DataLayer& operator=(DataLayer&&) = delete;

	/// Uses the host's store from now on (it then follows the document's models), or an own in-memory one.
	/// @param store The store, which outlives the runtime or is replaced first; nullptr: an own in-memory store.
	/// @param oldState A state an earlier version of the app kept on disk, for the models' importFrom (or nullptr).
	/// @throws DocumentError If the store can't follow the models.
	void setStore(data::Store* store, const json* oldState = nullptr);

	/// The store screens read and write now: the preview's copy while one is shown.
	/// @return It.
	[[nodiscard]] data::Store& store() noexcept;

	/// The store of main (never the preview's copy).
	/// @return It.
	[[nodiscard]] data::Store& mainStore() noexcept { return *store_; }

	/// A version landed: the store follows its models (main), or a copy does (a preview).
	/// @throws DocumentError To refuse the version: the records don't fit its models.
	void documentChanged();

	/// The `data` variable: `{collection: [records], query: [records] or count}`.
	/// @return It, built if the state or the store changed since.
	[[nodiscard]] const json* variable();

	/// A collection's records as variable() last read them, when they are still the store's: none of them changed
	/// since, nor the models. Nothing is read or built.
	/// @param collection The collection.
	/// @return Its records, in stored order (at most data::Limits::queryResults of them); nullptr if they weren't read
	///         or may have changed since. Valid until the next variable().
	[[nodiscard]] const json* currentRecords(std::string_view collection) const;

	/// What agents see: each collection's version, fields and count, and the declared queries.
	/// @return `{"collections": {...}, "queries": [...]}`.
	[[nodiscard]] json outline() const;

	/// A server's query answers something else (Servers): what `data` shows under its name is replaced.
	/// @param name The query.
	void remoteChanged(const std::string& name);
	/// The connections to servers were opened or closed: their queries are asked again.
	void serversChanged();

	/// Who the write steps write as: while code by an author who isn't the person leads to them (a program's
	/// function, a peer's run, or what either scheduled), the first such author of the step authority; else what
	/// setAuthor() set, "app" (the person using the app) unless the host says otherwise.
	/// @return The author; valid while the steps that asked run.
	[[nodiscard]] const std::string& author() const noexcept;

	/// Sets who the write steps write as when no other author's code leads to them (author()), for example an agent's
	/// name while the host runs its reviewed steps or a peer's run; the screen's data rules then apply to its writes.
	/// @param author The author ("" for "app").
	void setAuthor(std::string author) { author_ = author.empty() ? "app" : std::move(author); }

	/// Lets importCsv read files in a folder besides the screen's own.
	/// @param directory The folder.
	void allowDirectory(const std::filesystem::path& directory);

	/// A file an importCsv step names, if it may be read: inside the screen's folder or an allowed one.
	/// @param file The path as written (relative).
	/// @param where Its place, for errors.
	/// @return The path to read.
	/// @throws DocumentError If it lies outside them.
	[[nodiscard]] std::filesystem::path allowedFile(const std::string& file, const std::string& where) const;

	/// Refuses a write the screen's data rules don't let the author make (`/data/<collection>`).
	/// @param collection The collection written.
	/// @param where Its place, for errors.
	/// @throws data::DataError "denied", with the rule.
	void checkWrite(const std::string& collection, const std::string& where) const;

	/// Groups the writes of the event running into one step of the store's undo, until the event has been
	/// delivered (a deferred task of the window ends the group). Without a window each write step is its own step.
	void groupEvent();
	/// Ends the event's group: what follows is a step of undo of its own (an all-or-nothing write, which may
	/// undo itself).
	void endGroup() noexcept { eventBatch_.reset(); }

private:
	/// The declared queries as a reader of the state (queriesOrder): what their declarations read.
	class Queries final : public Reader {
	public:
		/// The queries of a layer.
		/// @param layer The layer; outlives it.
		explicit Queries(DataLayer& layer) noexcept : layer_(layer) {}
		/// A place a declaration read changed, or records did: the queries are brought up to date.
		/// @param changes The update's changes.
		void update(const StateChanges& changes) override;
		/// After the computed values settle, before they are evaluated (queriesOrder).
		/// @return queriesOrder.
		[[nodiscard]] std::uint64_t order() const noexcept override;
		/// "queries".
		/// @return The name.
		[[nodiscard]] std::string name() const override { return "queries"; }

	private:
		DataLayer& layer_; ///< The layer.
	};

	/// The store says records changed: their collection's place is marked, and it is read again when next read.
	/// @param collection The collection ("": any of them).
	void recordsChanged(const std::string& collection);
	/// Reads again the collections the store changed since, and runs the queries whose collection changed or
	/// whose declaration evaluates differently; the places of results that differ are marked.
	/// @param rebuilt Every collection was read again: nothing is marked (the update is full).
	/// @param changed The collections read again.
	void runQueries(bool rebuilt, const std::set<std::string, std::less<>>& changed);
	/// Brings a collection's or a query's results in value_ up to date: record by record
	/// (data::Store::refresh()) when they were read before, else read whole; an error is reported and the results are
	/// empty.
	/// @param name Its name in value_.
	/// @param query The query.
	/// @param where Its place, for errors.
	/// @return Whether the results differ from what value_ held.
	bool bringUpToDate(const std::string& name, const json& query, const std::string& where);
	/// Runs one query if its collection changed or its declaration evaluates differently, and marks its results'
	/// place if they differ; an error is reported and the query is left as it was.
	/// @param name The query.
	/// @param declaration Its declaration.
	/// @param rebuilt Every collection was read again: nothing is marked.
	/// @param changed The collections read again.
	void runQuery(const std::string& name, const json& declaration, bool rebuilt,
	              const std::set<std::string, std::less<>>& changed);
	/// Shows what a server's query answers, asking for it if it asks something else than before.
	/// @param name The query.
	/// @param declaration Its evaluated declaration.
	/// @param rebuilt Every collection was read again: nothing is marked.
	void readRemote(const std::string& name, const json& declaration, bool rebuilt);
	/// Puts what a server's query answers under its name, if it is another. @param name The query. @param reading It.
	/// @param rebuilt See readRemote().
	void showRemote(const std::string& name, const Servers::Reading& reading, bool rebuilt);
	/// Marks the place of a collection's records or of a query's results, for what reads them.
	/// @param name The collection or query.
	void markChanged(std::string_view name);
	/// Refuses a write the screen's data rules don't let one author make (checkWrite()).
	/// @param writer The author.
	/// @param collection The collection written.
	/// @param where Its place, for errors.
	/// @throws data::DataError "denied", with the rule.
	void checkWriteAs(const std::string& writer, const std::string& collection, const std::string& where) const;
	/// Connects to a store's changes, which ask for an update.
	/// @param store The store.
	void watch(data::Store& store);
	/// Follows the document's models with the store of main, or with the preview's copy.
	void follow();

	Engine& engine_;                                          ///< The runtime.
	std::unique_ptr<data::Store> own_;                        ///< The in-memory store, until the host gives one.
	data::Store* store_ = nullptr;                            ///< The store of main.
	std::unique_ptr<data::Store> preview_;                    ///< The copy a preview reads and writes.
	Connection connection_ = 0;                               ///< To the current store's onChange.
	data::Store* watched_ = nullptr;                          ///< The store connection_ is on.
	std::string author_ = "app";                              ///< See author().
	std::vector<std::filesystem::path> allowed_;              ///< See allowDirectory().
	json value_ = json::object();                             ///< See variable().
	std::uint64_t storeVersion_ = 1;                          ///< Bumped by every change of the store read.
	std::uint64_t builtStore_ = 0;                            ///< The store version value_ was built at.
	std::uint64_t builtState_ = 0;                            ///< The state version value_ was built at.
	bool building_ = false;                                   ///< variable() is running.
	ReadSet queryReads_;                                      ///< The state the queries read, for the tracker.
	std::map<std::string, json, std::less<>> queryArguments_; ///< Each query's evaluated declaration, last built.
	std::map<std::string, std::uint64_t, std::less<>> asOf_;  ///< The store's changes() each result in value_ is as of.
	std::set<std::string, std::less<>> changed_;              ///< The collections changed since they were read.
	bool allChanged_ = false;                                 ///< Any collection may have changed since.
	Queries queries_{*this};                                  ///< See Queries.
	ReaderId queriesId_ = 0;                                  ///< queries_'s handle in the tracker.
	std::unique_ptr<data::Store::Batch> eventBatch_; ///< The running event's writes (groupEvent()); goes first.
};

} // namespace affresco::format
