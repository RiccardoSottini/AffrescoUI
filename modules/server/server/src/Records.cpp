/// @file
/// A server's records in a data::Store (Records.hpp).

#include "affresco/server/Records.hpp"

#include "Older.hpp"

namespace affresco::server {

namespace {

/// See openRecords().
class StoreRecords final : public Records {
public:
	/// Wraps a store. @param store The store.
	explicit StoreRecords(data::Store& store) : store_(store) { store_.setEvaluator(migrationCode()); }

	void follow(const json& models) override {
		if(!store_.differs(models)) return;
		const data::FollowReport report = store_.follow(models, "server");
		if(!report.ok()) throw data::DataError("migration", report.text());
	}
	std::vector<json> get(const std::string& model, const std::vector<std::string>& ids) override {
		if(ids.empty()) return {};
		if(ids.size() == 1) {
			const std::optional<data::Record> record = store_.get(model, ids.front());
			return record ? std::vector<json>{record->toJson()} : std::vector<json>{};
		}
		std::vector<json> records;
		for(std::size_t from = 0; from < ids.size(); from += perQuestion) {
			const auto first = ids.begin() + static_cast<std::ptrdiff_t>(from);
			const std::vector<std::string> some(
			    first, first + static_cast<std::ptrdiff_t>(std::min(perQuestion, ids.size() - from)));
			for(json& record : query({{"from", model}, {"where", {{"id", {{"in", some}}}}}}))
				records.push_back(std::move(record));
		}
		return records;
	}
	std::vector<json> query(const json& query) override {
		std::vector<json> records;
		for(const data::Record& record :
		    store_.query(data::parseQuery(query, store_.models(), "query", data::Reach::References)))
			records.push_back(record.toJson());
		return records;
	}
	std::uint64_t version() override { return data::versionOf(store_); }

	void begin() override { unit_ = std::make_unique<data::Unit>(store_); }
	json insert(const std::string& model, const json& fields, const std::string& author) override {
		return store_.insert(model, fields, author).toJson();
	}
	json update(const std::string& model, const std::string& id, const json& fields,
	            const std::string& author) override {
		return store_.update(model, id, fields, author).toJson();
	}
	void remove(const std::string& model, const std::string& id, const std::string& author) override {
		store_.remove(model, id, author);
	}
	std::uint64_t commit(const data::RunNote& run, const std::vector<data::Message>& messages) override {
		const std::unique_ptr<data::Unit> unit = std::move(unit_);
		return unit->commit(run, messages);
	}
	void rollback() override { unit_.reset(); }

	std::optional<data::RunNote> ran(const std::string& viewer, const std::string& key) override {
		return data::runWithKey(store_, viewer, key);
	}
	std::optional<data::RunNote> runOf(const std::string& token) override { return data::runWithUndo(store_, token); }
	std::vector<std::pair<std::string, std::string>> takeBack(const data::RunNote& run,
	                                                          const std::string& author) override {
		return unit_->takeBack(run, author);
	}

private:
	static constexpr std::size_t perQuestion = 1000; ///< Ids one question names at most (`in`).
	data::Store& store_;                             ///< The store.
	std::unique_ptr<data::Unit> unit_;               ///< The open unit, or none.
};

} // namespace

std::unique_ptr<Records> openRecords(data::Store& store) { return std::make_unique<StoreRecords>(store); }

} // namespace affresco::server
