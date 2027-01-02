#pragma once

/// @file
/// Stands between a server and its records, and tells what passes.

#include <affresco/server/Records.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::evidence {

/// Records that pass everything on. What a class of its own needs to see, it overrides.
class Between : public server::Records {
public:
	/// Starts one. @param inner Where everything goes.
	explicit Between(std::shared_ptr<server::Records> inner) : inner_(std::move(inner)) {}

	void follow(const json& models) override { inner_->follow(models); }
	std::vector<json> get(const std::string& model, const std::vector<std::string>& ids) override {
		return inner_->get(model, ids);
	}
	std::vector<json> query(const json& query) override { return inner_->query(query); }
	std::uint64_t version() override { return inner_->version(); }
	void begin() override { inner_->begin(); }
	json insert(const std::string& model, const json& fields, const std::string& author) override {
		return inner_->insert(model, fields, author);
	}
	json update(const std::string& model, const std::string& id, const json& fields,
	            const std::string& author) override {
		return inner_->update(model, id, fields, author);
	}
	void remove(const std::string& model, const std::string& id, const std::string& author) override {
		inner_->remove(model, id, author);
	}
	std::uint64_t commit(const data::RunNote& run, const std::vector<data::Message>& messages) override {
		return inner_->commit(run, messages);
	}
	void rollback() override { inner_->rollback(); }
	std::optional<data::RunNote> ran(const std::string& viewer, const std::string& key) override {
		return inner_->ran(viewer, key);
	}
	std::optional<data::RunNote> runOf(const std::string& token) override { return inner_->runOf(token); }
	std::vector<std::pair<std::string, std::string>> takeBack(const data::RunNote& run,
	                                                          const std::string& author) override {
		return inner_->takeBack(run, author);
	}

protected:
	/// Where everything goes. @return It.
	[[nodiscard]] server::Records& inner() const { return *inner_; }

private:
	std::shared_ptr<server::Records> inner_; ///< See inner().
};

/// Keeps what a call writes, and what it leaves for others, once it is kept.
class Writes {
public:
	/// Forgets everything. Between two calls.
	void clear() { pending_ = kept_ = json::array(); }
	/// A record was written. @param model Its model. @param id It. @param it It now, or null.
	void wrote(const std::string& model, const std::string& id, const json& it) {
		json fields = it;
		if(fields.is_object()) {
			fields.erase("created");
			fields.erase("updated");
		}
		for(json& one : pending_)
			if(one["model"] == model && one["id"] == id) {
				one["it"] = std::move(fields);
				return;
			}
		pending_.push_back({{"model", model}, {"id", id}, {"it", std::move(fields)}});
	}
	/// The unit was kept. @param messages What it left.
	void commit(const std::vector<data::Message>& messages) {
		for(json& one : pending_) kept_.push_back(std::move(one));
		for(const data::Message& message : messages)
			kept_.push_back({{"kind", message.kind}, {"name", message.name}, {"body", message.body}});
		pending_ = json::array();
	}
	/// The unit was given up.
	void rollback() { pending_ = json::array(); }
	/// Whether a record was written, kept or not yet. @param model Its model. @param id It. @return true if so.
	[[nodiscard]] bool has(const std::string& model, const std::string& id) const {
		for(const auto* some : {&pending_, &kept_})
			for(const json& one : *some)
				if(one.contains("model") && one["model"] == model && one["id"] == id) return true;
		return false;
	}
	/// What was kept. @return It.
	[[nodiscard]] const json& kept() const noexcept { return kept_; }

private:
	json pending_ = json::array(); ///< What the open unit wrote.
	json kept_ = json::array();    ///< See kept().
};

} // namespace affresco::evidence
