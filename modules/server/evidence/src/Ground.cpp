/// @file
/// A server whose records can be put in any state (Ground.hpp).

#include "Ground.hpp"

#include <affresco/server/Cases.hpp>

#include <algorithm>
#include <exception>
#include <set>
#include <utility>
#include <variant>

namespace affresco::evidence {

namespace {

constexpr const char* author = "evidence"; ///< Who writes the records.

/// When a record was made. @param record It. @return Its `created`, or 0.
std::int64_t madeAt(const json& record) { return record.value("created", std::int64_t{0}); }

/// Finds a record. @param world Where. @param model Its model. @param id It. @return It, or nullptr.
const json* recordIn(const World& world, const std::string& model, const std::string& id) {
	const auto records = world.find(model);
	if(records == world.end()) return nullptr;
	const auto found = records->second.find(id);
	return found == records->second.end() ? nullptr : &found->second;
}

} // namespace

/// Hears how a call ended.
class Ground::Last final : public server::Observer {
public:
	void ended(const server::Span& span) override {
		if(!span.failure.empty()) failure = span.failure;
	}

	std::string failure; ///< See Ground::failure().
};

Ground::Ground(std::shared_ptr<const server::Program> program,
               const std::function<std::shared_ptr<server::Records>(std::shared_ptr<server::Records>)>& between)
    : last_(std::make_shared<Last>()) {
	store_.setClock([this] { return stamped_ ? stamp_ : *now_; });
	server::Environment environment;
	environment.clock = [now = now_] { return *now; };
	environment.ids = [this] {
		if(ids_.empty()) return more_ + "x" + std::to_string(++given_);
		std::string id = std::move(ids_.back());
		ids_.pop_back();
		return id;
	};
	environment.observer = last_;
	environment.paced = false; // the time stands still
	std::shared_ptr<server::Records> records = server::openRecords(store_);
	const std::string name = program->models().empty() ? "main" : program->models().begin()->second.store;
	environment.stores.emplace(name, between ? between(std::move(records)) : std::move(records));
	server_ = std::make_unique<server::Server>(std::move(program), std::move(environment));
	(void)read(); // the seeds, which the first set() takes out
	for(const auto& [model, definition] : store_.models())
		for(const auto& [field, type] : definition.fields) nullifies_ = nullifies_ || type.onDelete == "nullify";
}

const std::string& Ground::failure() const noexcept { return last_->failure; }

void Ground::ids(std::vector<std::string> ids, std::string more) {
	ids_ = std::move(ids);
	std::ranges::reverse(ids_);
	more_ = std::move(more);
	given_ = 0;
}

server::Answer Ground::call(const server::Viewer& viewer, const server::Request& request) {
	last_->failure.clear();
	server::Answer answer = server_->call(viewer, request);
	stale_ = stale_ || (request.verb == server::Verb::Run && std::holds_alternative<server::Result>(answer));
	return answer;
}

const World& Ground::read() {
	world_.clear();
	stale_ = false;
	for(const auto& [name, model] : store_.models()) {
		std::map<std::string, json>& records = world_[name];
		for(const data::Record& record : store_.query({.from = name})) records.emplace(record.id, record.toJson());
	}
	return world_;
}

std::string Ground::insert(const std::string& model, const json& record) {
	json fields = record;
	fields.erase("created");
	fields.erase("updated");
	stamp_ = record.value("created", *now_);
	const std::int64_t updated = record.value("updated", stamp_);
	try {
		(void)store_.insert(model, fields, author);
		if(updated == stamp_) return "";
		stamp_ = updated;
		(void)store_.update(model, record.at("id").get<std::string>(), json::object(), author);
	} catch(const std::exception& error) {
		return error.what();
	}
	return "";
}

std::string Ground::update(const std::string& model, const json& was, const json& record) {
	json changes = json::object();
	for(const auto& [name, value] : was.items())
		if(!record.contains(name)) changes[name] = nullptr;
	for(const auto& [name, value] : record.items())
		if(!data::isSystemField(name)) changes[name] = value;
	stamp_ = record.value("updated", *now_);
	try {
		(void)store_.update(model, record.at("id").get<std::string>(), changes, author);
	} catch(const std::exception& error) {
		return error.what();
	}
	return "";
}

std::string Ground::write(const Difference& one) {
	if(one.was && one.it) return update(one.model, *one.was, *one.it);
	if(one.it) return insert(one.model, *one.it);
	try {
		store_.remove(one.model, one.id, author);
	} catch(const std::exception& error) {
		return error.what();
	}
	return "";
}

std::string Ground::setInOrder(const World& world, const std::map<std::string, std::size_t>& found) {
	const std::string why = set({}); // what stays keeps its place, so nothing may
	return why.empty() ? set(world, &found) : why;
}

std::string Ground::set(const World& world, const std::map<std::string, std::size_t>* found) {
	if(stale_) (void)read();
	const World now = world_;
	std::vector<Difference> left;
	compare(now, world, left);
	if(found) {
		const auto place = [&](const Difference& one) {
			const auto rank = found->find(one.id);
			return std::pair(one.it ? madeAt(*one.it) : 0, rank == found->end() ? found->size() : rank->second);
		};
		std::ranges::stable_sort(left, {}, place);
	}
	const std::string why = write(std::move(left), found != nullptr);
	if(why.empty() && !nullifies_) world_ = world;
	else (void)read();
	return why;
}

void Ground::compare(const World& now, const World& world, std::vector<Difference>& left) {
	// one made at another time isn't the same one, whatever its id
	for(const auto& [model, records] : now)
		for(const auto& [id, record] : records)
			if(const json* const other = recordIn(world, model, id); !other || madeAt(*other) != madeAt(record))
				left.push_back({model, id, &record, nullptr});
	for(const auto& [model, records] : world)
		for(const auto& [id, record] : records) {
			const json* const was = recordIn(now, model, id);
			if(was && *was == record) continue;
			left.push_back({model, id, was && madeAt(*was) == madeAt(record) ? was : nullptr, &record});
		}
}

std::string Ground::write(std::vector<Difference> left, bool inOrder) {
	stamped_ = true;
	std::string why;
	while(!left.empty()) { // a record comes after those it refers to, and goes before them
		const std::size_t before = left.size();
		std::set<std::string> waits; // the models of those that couldn't be written yet
		why.clear();
		std::erase_if(left, [&](const Difference& one) {
			if(inOrder && waits.contains(one.model)) return false;
			const std::string refused = write(one);
			if(refused.empty()) return true;
			why = refused;
			waits.insert(one.model);
			return false;
		});
		if(left.size() == before && !std::exchange(inOrder, false)) break;
	}
	stamped_ = false;
	return why;
}

World worldOf(const std::shared_ptr<const server::Program>& program, const json& given, std::int64_t at,
              std::string& why) {
	Ground ground(program);
	ground.at(at);
	(void)ground.set({}); // no seeds: a case says what there is
	why = server::give(*program, ground.store(), given);
	return ground.read();
}

} // namespace affresco::evidence
