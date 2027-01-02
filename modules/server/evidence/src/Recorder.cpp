/// @file
/// Recording a server's calls as they happen (Recorder.hpp).

#include "affresco/evidence/Recorder.hpp"

#include "Between.hpp"
#include "Hidden.hpp"

#include <algorithm>
#include <deque>
#include <exception>
#include <functional>
#include <map>
#include <optional>
#include <utility>

namespace affresco::evidence {

const std::set<std::string>& privateOf(const server::Program& program, const std::string& model) {
	static const std::set<std::string> none;
	const auto found = program.models().find(model);
	return found == program.models().end() ? none : found->second.privateFields;
}

void hide(json& value, const std::set<std::string>& names) {
	if(names.empty() || !value.is_structured()) return;
	if(value.is_object())
		for(const std::string& name : names) value.erase(name);
	for(json& member : value) hide(member, names);
}

json answerJson(const server::Answer& answer, const std::set<std::string>& names) {
	if(const auto* refusal = std::get_if<server::Refusal>(&answer))
		return {{"kind", server::nameOf(refusal->kind)}, {"rule", refusal->rule}, {"at", refusal->at}};
	json value = std::get<server::Result>(answer).value;
	hide(value, names);
	return {{"value", std::move(value)}};
}

/// What a recorder holds.
struct Recorder::Impl {
	/// The server's records, seen as they pass.
	class Seen;

	/// Starts. @param to Where runs are kept. @param one One call in this many is recorded.
	Impl(Runs& to, std::size_t one) : runs(to), every(std::max<std::size_t>(one, 1)) {}

	Runs& runs;                                     ///< Where runs are kept.
	std::size_t every;                              ///< One call in this many is recorded.
	std::size_t calls = 0;                          ///< The calls so far.
	std::size_t withheld = 0;                       ///< See Recorder::withheld().
	std::size_t failed = 0;                         ///< See Recorder::failed().
	std::optional<Recorded> now;                    ///< The call being recorded, or none.
	std::set<std::string> hidden;                   ///< The private names of the models it read.
	Writes writes;                                  ///< What it wrote.
	std::size_t read = 0;                           ///< How many records it read.
	std::shared_ptr<const server::Program> program; ///< The program `reads` is of.
	std::optional<Reads> reads;                     ///< What its definitions read.
	std::map<std::string, bool> open;               ///< Whether a call may be recorded, by its name.

	/// Whether calls of a name may be recorded: they can't hold what is private. @param server The server.
	/// @param name The name. @return true if so.
	bool may(const server::Server& server, const std::string& name) {
		if(!reads || program != server.running()) {
			program = server.running();
			reads.emplace(*program);
			open.clear();
		}
		const auto [found, first] = open.try_emplace(name, false);
		if(first) found->second = !reads->namesPrivate(name);
		return found->second;
	}
	/// Answers a call, and records it. @param server The server. @param viewer Who asks. @param request What.
	/// @param answer What answers it. @return Its answer.
	server::Answer record(const server::Server& server, const server::Viewer& viewer, const server::Request& request,
	                      const std::function<server::Answer()>& answer);
};

/// A server's records, noted as they pass.
class Recorder::Impl::Seen final : public Between {
public:
	/// Starts one. @param to The recorder. @param inner The records.
	Seen(Impl& to, std::shared_ptr<server::Records> inner) : Between(std::move(inner)), to_(to) {}

	std::vector<json> get(const std::string& model, const std::vector<std::string>& ids) override {
		std::vector<json> found = inner().get(model, ids);
		if(to_.now) {
			to_.now->asked.push_back({{"from", model}, {"ids", ids}});
			see(model, found);
		}
		return found;
	}
	std::vector<json> query(const json& query) override {
		std::vector<json> found = inner().query(query);
		if(to_.now) {
			const std::size_t limit = query.value("limit", data::Limits::queryResults);
			to_.now->asked.push_back({{"from", query["from"]}, {"query", query}, {"whole", found.size() < limit}});
			see(query["from"].get<std::string>(), found);
		}
		return found;
	}
	json insert(const std::string& model, const json& fields, const std::string& author) override {
		json made = inner().insert(model, fields, author);
		note(model, made["id"].get<std::string>(), made);
		return made;
	}
	json update(const std::string& model, const std::string& id, const json& fields,
	            const std::string& author) override {
		json made = inner().update(model, id, fields, author);
		note(model, id, made);
		return made;
	}
	void remove(const std::string& model, const std::string& id, const std::string& author) override {
		inner().remove(model, id, author);
		note(model, id, nullptr);
	}
	std::uint64_t commit(const data::RunNote& run, const std::vector<data::Message>& messages) override {
		const std::uint64_t version = inner().commit(run, messages);
		if(to_.now) to_.writes.commit(messages);
		return version;
	}
	void rollback() override {
		inner().rollback();
		to_.writes.rollback();
	}

private:
	/// Notes a write. @param model The model. @param id The record. @param it It now, or null.
	void note(const std::string& model, const std::string& id, json it) {
		if(!to_.now) return;
		const std::set<std::string>& names = privateOf(*to_.program, model);
		to_.hidden.insert(names.begin(), names.end());
		hide(it, names);
		to_.writes.wrote(model, id, it);
	}
	/// Keeps records as they were before the call, in the order they are found, and those they refer to, which a store
	/// wants beside them.
	/// @param model Their model. @param records They.
	void see(const std::string& model, const std::vector<json>& records) {
		if(!to_.now) return;
		json& all = to_.now->records;
		std::deque<std::pair<std::string, json>> left;
		for(const json& record : records) left.emplace_back(model, record);
		while(!left.empty() && to_.read <= mostRecords) {
			auto [of, record] = std::move(left.front());
			left.pop_front();
			const auto id = record["id"].get<std::string>();
			json& kept = all[of];
			if((kept.is_object() && kept.contains(id)) || to_.writes.has(of, id)) continue;
			++to_.read;
			const std::set<std::string>& names = privateOf(*to_.program, of);
			to_.hidden.insert(names.begin(), names.end());
			for(const std::string& name : names) record.erase(name);
			std::map<std::string, std::vector<std::string>> referred;
			for(const auto& [field, type] : to_.program->models().at(of).fields.fields)
				if(record.contains(field)) references(type, record[field], referred);
			kept[id] = std::move(record);
			for(const auto& [other, ids] : referred)
				for(json& one : inner().get(other, ids)) left.emplace_back(other, std::move(one));
		}
	}
	/// Finds what a value refers to. @param type Its type. @param value It. @param found Gets the ids, by model.
	static void references(const data::Field& type, const json& value,
	                       std::map<std::string, std::vector<std::string>>& found) {
		if(type.type == data::FieldType::Reference && value.is_string())
			found[type.to].push_back(value.get<std::string>());
		if(type.of && value.is_structured())
			for(const json& item : value) references(*type.of, item, found);
		if(type.type == data::FieldType::Object && value.is_object())
			for(const auto& [name, field] : type.fields)
				if(value.contains(name)) references(field, value[name], found);
	}

	Impl& to_; ///< The recorder.
};

server::Answer Recorder::Impl::record(const server::Server& server, const server::Viewer& viewer,
                                      const server::Request& request, const std::function<server::Answer()>& answer) {
	if(calls++ % every != 0) return answer();
	if(!may(server, request.name)) {
		++withheld;
		return answer();
	}
	now.emplace();
	now->viewer = viewer;
	now->request = request;
	hidden.clear();
	writes.clear();
	read = 0;
	server::Answer given;
	try {
		given = answer();
	} catch(...) { // nothing of it is kept, and the next call begins anew
		now.reset();
		throw;
	}
	Recorded run = std::move(*now);
	now.reset();
	const auto* refusal = std::get_if<server::Refusal>(&given);
	const auto* result = std::get_if<server::Result>(&given);
	if((refusal && refusal->kind == server::RefusalKind::Limit) || (result && result->again) || read > mostRecords)
		return given;
	run.answer = answerJson(given, hidden);
	run.wrote = writes.kept();
	for(json& one : run.wrote) hide(one, hidden);
	try {
		runs.add(run);
	} catch(const std::exception&) { // what is asked matters more than what is noted of it
		++failed;
	}
	return given;
}

Recorder::Recorder(Runs& runs, std::size_t every) : impl_(std::make_unique<Impl>(runs, every)) {}
Recorder::~Recorder() = default;

std::size_t Recorder::withheld() const noexcept { return impl_->withheld; }

std::size_t Recorder::failed() const noexcept { return impl_->failed; }

server::Environment Recorder::around(server::Environment environment) {
	for(auto& [name, records] : environment.stores) records = std::make_shared<Impl::Seen>(*impl_, records);
	environment.ids = [impl = impl_.get(), ids = std::move(environment.ids)] {
		std::string id = ids();
		if(impl->now) impl->now->ids.push_back(id);
		return id;
	};
	environment.clock = [impl = impl_.get(), clock = std::move(environment.clock)] {
		const std::int64_t now = clock();
		if(impl->now && impl->now->at == 0) impl->now->at = now;
		return now;
	};
	const auto outer = std::move(environment.around);
	environment.around = [impl = impl_.get(), outer](const server::Server& server, const server::Viewer& viewer,
	                                                 const server::Request& request,
	                                                 const std::function<server::Answer()>& answer) {
		if(!outer) return impl->record(server, viewer, request, answer);
		return impl->record(server, viewer, request, [&] { return outer(server, viewer, request, answer); });
	};
	return environment;
}

} // namespace affresco::evidence
