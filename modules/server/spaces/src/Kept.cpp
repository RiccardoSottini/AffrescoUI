/// @file
/// A space's versions and its counted records (Kept.hpp).

#include "Kept.hpp"

#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

namespace affresco::spaces {

namespace {

constexpr const char* headName = "space/head";         ///< Which versions there are, and whether it is on.
constexpr const char* proposedName = "space/proposed"; ///< What an agent proposed.
constexpr const char* seedName = "space/seed";         ///< See Kept::seed().

/// Where a version is kept. @param number Its number. @return The name.
std::string nameOf(std::int64_t number) { return "space/version/" + std::to_string(number); }

/// Reads a version. @param kept As toJson() gave it. @return It.
Version versionFrom(const json& kept) {
	Version version;
	version.number = kept.value("number", std::int64_t{0});
	version.parent = kept.value("parent", "");
	version.by = kept.value("by", "");
	version.at = kept.value("at", std::int64_t{0});
	version.about = kept.value("about", "");
	const json files = kept.value("files", json::object());
	for(const auto& [name, text] : files.items()) version.files.emplace(name, text.get<std::string>());
	return version;
}

/// See countedRecords().
class Counted final : public server::Records {
public:
	/// Wraps a store. @param store The store. @param limits The limits.
	Counted(data::Store& store, const Limits& limits)
	    : store_(store), limits_(limits), records_(server::openRecords(store)) {}

	void follow(const json& models) override { records_->follow(models); }
	std::vector<json> get(const std::string& model, const std::vector<std::string>& ids) override {
		return records_->get(model, ids);
	}
	std::vector<json> query(const json& query) override { return records_->query(query); }
	std::uint64_t version() override { return records_->version(); }

	void begin() override {
		if(bytesOf(store_) > limits_.fileBytes) throw data::DataError("limit", "the space's database is full");
		records_->begin();
	}
	json insert(const std::string& model, const json& fields, const std::string& author) override {
		if(recordsOf(store_) >= limits_.records) throw data::DataError("limit", "the space has all its records");
		return bounded(records_->insert(model, fields, author));
	}
	json update(const std::string& model, const std::string& id, const json& fields,
	            const std::string& author) override {
		return bounded(records_->update(model, id, fields, author));
	}
	void remove(const std::string& model, const std::string& id, const std::string& author) override {
		records_->remove(model, id, author);
	}
	std::uint64_t commit(const data::RunNote& run, const std::vector<data::Message>& messages) override {
		return records_->commit(run, messages);
	}
	void rollback() override { records_->rollback(); }

	std::optional<data::RunNote> ran(const std::string& viewer, const std::string& key) override {
		return records_->ran(viewer, key);
	}
	std::optional<data::RunNote> runOf(const std::string& token) override { return records_->runOf(token); }
	std::vector<std::pair<std::string, std::string>> takeBack(const data::RunNote& run,
	                                                          const std::string& author) override {
		return records_->takeBack(run, author);
	}

private:
	/// A record written, which the unit takes back if it is too large. @param record It. @return It.
	[[nodiscard]] json bounded(json record) const {
		if(record.dump().size() > limits_.recordBytes) throw data::DataError("limit", "a space's records are smaller");
		return record;
	}

	data::Store& store_;                       ///< The store.
	Limits limits_;                            ///< The limits.
	std::unique_ptr<server::Records> records_; ///< They.
};

} // namespace

json Version::toJson() const {
	return {{"number", number}, {"parent", parent}, {"by", by}, {"at", at}, {"about", about}, {"files", asJson(files)}};
}

std::string Version::hash() const { return sha256::hex(toJson().dump()); }

Kept::Kept(data::Store& store, std::size_t versions)
    : store_(store), versions_(std::max<std::int64_t>(static_cast<std::int64_t>(versions), 1)) {
	const json head = store_.kept(headName);
	if(!head.is_object()) return;
	on_ = head.value("on", true);
	oldest_ = head.value("oldest", std::int64_t{0});
	hashes_ = head.value("hashes", json::object());
	if(hashes_.empty()) return;
	std::int64_t newest = 0;
	for(const auto& [number, hash] : hashes_.items()) newest = std::max<std::int64_t>(newest, std::stoll(number));
	head_ = read(newest, hashes_.at(std::to_string(newest)).get<std::string>());
}

Version Kept::read(std::int64_t number, const std::string& hash) const {
	const json kept = store_.kept(nameOf(number));
	if(!kept.is_object() || sha256::hex(kept.dump()) != hash)
		throw std::runtime_error("version " + std::to_string(number) + " isn't what was kept");
	return versionFrom(kept);
}

std::optional<Version> Kept::at(std::int64_t number) const {
	const auto hash = hashes_.find(std::to_string(number));
	if(hash == hashes_.end()) return std::nullopt;
	return read(number, hash->get<std::string>());
}

Version Kept::numbered(Version version) const {
	version.number = head_ ? head_->number + 1 : 1;
	version.parent = head_ ? head_->hash() : "";
	return version;
}

void Kept::add(Version version) {
	store_.keep(nameOf(version.number), version.toJson());
	hashes_[std::to_string(version.number)] = version.hash();
	if(oldest_ == 0) oldest_ = version.number;
	const std::int64_t first = oldest_;
	while(version.number - oldest_ >= versions_) hashes_.erase(std::to_string(oldest_++));
	head_ = std::move(version);
	keepHead(); // from here on it is the newest: what goes, goes after
	for(std::int64_t gone = first; gone < oldest_; ++gone) store_.keep(nameOf(gone), nullptr);
}

void Kept::setOn(bool on) {
	on_ = on;
	keepHead();
}

void Kept::keepHead() { store_.keep(headName, {{"on", on_}, {"oldest", oldest_}, {"hashes", hashes_}}); }

json Kept::proposed() const { return store_.kept(proposedName); }
void Kept::propose(const json& proposal) { store_.keep(proposedName, proposal); }

std::string Kept::seed() const {
	const json kept = store_.kept(seedName);
	return kept.is_string() ? kept.get<std::string>() : "";
}
void Kept::setSeed(const std::string& hash) { store_.keep(seedName, hash); }

std::shared_ptr<server::Records> countedRecords(data::Store& store, const Limits& limits) {
	return std::make_shared<Counted>(store, limits);
}

std::size_t recordsOf(const data::Store& store) {
	std::size_t records = 0;
	for(const auto& [name, model] : store.models()) records += store.size(name);
	return records;
}

std::uintmax_t bytesOf(const data::Store& store) {
	if(store.file().empty()) return 0;
	std::uintmax_t bytes = 0;
	for(const char* part : {"", "-wal"}) {
		std::filesystem::path file = store.file();
		file += part;
		std::error_code error;
		const std::uintmax_t size = std::filesystem::file_size(file, error);
		if(!error) bytes += size;
	}
	return bytes;
}

} // namespace affresco::spaces
