/// @file
/// Recorded runs, and where they are kept (Recorder.hpp).

#include "affresco/evidence/Recorder.hpp"

#include "Viewers.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string_view>

namespace affresco::evidence {

namespace {

using data::sql::Statement;

/// The table: a run's number is never given again, and its size stands before its text, to be added up without reading
/// it.
constexpr const char* table = R"sql(
PRAGMA journal_mode = WAL;
PRAGMA synchronous = NORMAL;
CREATE TABLE IF NOT EXISTS recordedRuns (number INTEGER PRIMARY KEY AUTOINCREMENT, at INTEGER NOT NULL,
	bytes INTEGER NOT NULL, run TEXT NOT NULL);
CREATE INDEX IF NOT EXISTS recordedByTime ON recordedRuns (at);
)sql";

/// Reads a run of a row. @param number Its number. @param text Its text. @return It.
/// @throws DocumentError If it is damaged.
Recorded runOf(std::int64_t number, std::string_view text) {
	Recorded run = Recorded::fromJson(parseUntrusted(text));
	run.id = std::to_string(number);
	return run;
}

} // namespace

json Recorded::toJson() const {
	return {{"at", at},
	        {"viewer", viewerJson(viewer)},
	        {"request",
	         {{"verb", server::nameOf(request.verb)},
	          {"name", request.name},
	          {"node", request.node},
	          {"with", request.with},
	          {"pull", request.pull},
	          {"trace", request.trace}}},
	        {"ids", ids},
	        {"records", records},
	        {"asked", asked},
	        {"answer", answer},
	        {"wrote", wrote}};
}

Recorded Recorded::fromJson(const json& kept) {
	try {
		Recorded run;
		run.at = kept.at("at").get<std::int64_t>();
		run.viewer = viewerOf(kept.at("viewer"));
		const json& request = kept.at("request");
		run.request.verb = request.at("verb") == "run" ? server::Verb::Run : server::Verb::Read;
		run.request.name = request.at("name").get<std::string>();
		run.request.node = request.at("node").get<std::string>();
		run.request.with = request.at("with");
		run.request.pull = request.at("pull");
		run.request.trace = request.at("trace").get<std::string>();
		run.ids = kept.at("ids").get<std::vector<std::string>>();
		run.records = kept.at("records");
		run.asked = kept.at("asked");
		run.answer = kept.at("answer");
		run.wrote = kept.at("wrote");
		return run;
	} catch(const json::exception& error) {
		throw DocumentError(std::string("evidence: this isn't a recorded run: ") + error.what());
	}
}

Runs::Runs(const std::filesystem::path& file, Keep keep) : database_(file), keep_(keep) {
	Statement find(database_, "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'recordedRuns'");
	made_ = find.step();
	held_ = count();
}

Runs::Held Runs::count() const {
	if(!made_) return {};
	Statement sum(database_, "SELECT COUNT(*), COALESCE(SUM(bytes), 0) FROM recordedRuns");
	if(!sum.step()) return {};
	return {.runs = static_cast<std::size_t>(sum.integer(0)), .bytes = static_cast<std::size_t>(sum.integer(1))};
}

Runs::Held Runs::forget(std::int64_t now, Held held) {
	const auto gone = [&](Statement& statement) {
		bool any = false;
		while(statement.step()) {
			const auto bytes = static_cast<std::size_t>(statement.integer(0));
			held.runs -= std::min<std::size_t>(held.runs, 1);
			held.bytes -= std::min(held.bytes, bytes);
			any = true;
		}
		statement.reset();
		return any;
	};
	Statement old(database_, "DELETE FROM recordedRuns WHERE at < ? RETURNING bytes");
	(void)gone(old.bind(1, now - keep_.ms));
	Statement oldest(database_, "DELETE FROM recordedRuns WHERE number = (SELECT MIN(number) FROM recordedRuns) "
	                            "RETURNING bytes");
	while((held.runs > keep_.most || held.bytes > keep_.bytes) && gone(oldest)) {
	}
	return held;
}

void Runs::add(const Recorded& run) {
	const std::string text = run.toJson().dump(-1, ' ', false, json::error_handler_t::replace);
	if(text.size() > mostBytes) return;
	if(!made_) {
		database_.run(table);
		made_ = true;
	}
	data::sql::Transaction whole(database_);
	Statement put(database_, "INSERT INTO recordedRuns (at, bytes, run) VALUES (?, ?, ?)");
	put.bind(1, run.at).bind(2, static_cast<std::int64_t>(text.size())).bind(3, text).run();
	const Held left = forget(run.at, {.runs = held_.runs + 1, .bytes = held_.bytes + text.size()});
	whole.commit();
	held_ = left;
}

void Runs::tidy(std::int64_t now) {
	if(!made_) return;
	data::sql::Transaction whole(database_);
	const Held left = forget(now, count());
	whole.commit();
	held_ = left;
}

std::vector<Recorded> Runs::newest(std::size_t most) const {
	std::vector<Recorded> runs;
	if(!made_) return runs;
	Statement find(database_, "SELECT number, run FROM recordedRuns ORDER BY number DESC LIMIT ?");
	find.bind(1, static_cast<std::int64_t>(std::min(most, std::size_t{INT32_MAX})));
	while(find.step()) runs.push_back(runOf(find.integer(0), find.textView(1)));
	return runs;
}

Recorded Runs::one(const std::string& id) const {
	std::int64_t number = 0;
	const auto [end, error] = std::from_chars(id.data(), id.data() + id.size(), number);
	if(made_ && error == std::errc() && end == id.data() + id.size()) {
		Statement find(database_, "SELECT run FROM recordedRuns WHERE number = ?");
		if(find.bind(1, number).step()) return runOf(number, find.textView(0));
	}
	throw DocumentError("the recorded run " + id + " isn't kept any more");
}

std::size_t Runs::size() const { return count().runs; }

} // namespace affresco::evidence
