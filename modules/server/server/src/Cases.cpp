/// @file
/// Cases of a server's rules (Cases.hpp): read from their Lisp files, and played on a store in memory.

#include "affresco/server/Cases.hpp"

#include "affresco/server/Zones.hpp"
#include "affresco/server/Server.hpp"

#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <charconv>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <string_view>
#include <utility>

namespace affresco::server {

namespace {

constexpr std::uintmax_t maxCaseBytes = std::uintmax_t{1024} * 1024; ///< Of a file of cases.

/// Reads two digits. @param text The text. @param at Where they are. @param most The most they may be. @return Them.
std::optional<int> digits(std::string_view text, std::size_t at, int most) {
	int value = 0;
	const char* const from = text.data() + at;
	const auto [end, error] = std::from_chars(from, from + 2, value);
	if(error != std::errc() || end != from + 2 || value > most || value < 0) return std::nullopt;
	return value;
}

/// Reads a moment. @param text `2027-01-15T19:30:00Z`. @return Milliseconds since 1970, or std::nullopt.
std::optional<std::int64_t> momentOf(std::string_view text) {
	if(text.size() != 20 || text[10] != 'T' || text[13] != ':' || text[16] != ':' || text[19] != 'Z')
		return std::nullopt;
	const std::optional<std::int64_t> day = dayStart(text.substr(0, 10));
	const std::optional<int> hour = digits(text, 11, 23);
	const std::optional<int> minute = digits(text, 14, 59);
	const std::optional<int> second = digits(text, 17, 59);
	if(!day || !hour || !minute || !second) return std::nullopt;
	return *day + ((*hour * 60LL + *minute) * 60LL + *second) * 1000LL;
}

/// Reads the cases of one file.
class CaseReader {
public:
	/// Starts one. @param file The file's name.
	explicit CaseReader(std::string file) : file_(std::move(file)) {}

	/// Reads them. @param written What the file says. @return The cases.
	std::vector<Case> all(const json& written) {
		if(!written.is_object() || !written.contains("cases") || !written["cases"].is_array())
			fail("a file of cases is a map with :cases, a list");
		Case shared;
		shared.file = file_;
		start(shared, written);
		std::vector<Case> cases;
		for(const json& one : written["cases"]) {
			name_ = one.is_object() ? one.value("name", "") : "";
			if(name_.empty()) fail("a case has a :name, a sentence");
			cases.push_back(read(shared, one));
		}
		return cases;
	}

private:
	/// Fails. @param message What is wrong.
	[[noreturn]] void fail(const std::string& message) const {
		throw ProgramError({{true, message, file_, 0, 0, name_}});
	}

	/// Reads what a case starts from. @param into Gets it. @param written The map with `:given` and `:at`.
	void start(Case& into, const json& written) const {
		if(const auto at = written.find("at"); at != written.end()) {
			const std::optional<std::int64_t> moment =
			    at->is_string() ? momentOf(at->get<std::string>()) : std::nullopt;
			if(!moment) fail(":at is a moment, \"2027-01-15T19:30:00Z\"");
			into.at = *moment;
		}
		const auto given = written.find("given");
		if(given == written.end()) return;
		if(!given->is_object()) fail(":given is a map of models to lists of records");
		for(const auto& [model, records] : given->items()) {
			if(!records.is_array()) fail(":given " + model + " is a list of records");
			for(const json& record : records) {
				if(!record.is_object() || !record.contains("id")) fail("a record of :given " + model + " has an :id");
				json& all = into.given[model];
				if(all.is_null()) all = json::array();
				const auto same =
				    std::ranges::find_if(all, [&](const json& other) { return other["id"] == record["id"]; });
				if(same == all.end()) all.push_back(record);
				else same->update(record);
			}
		}
	}

	/// Reads who calls. @param written `{:role guest :table 7}`. @return Them.
	Viewer viewer(const json& written) const {
		Viewer made;
		if(written.is_null()) return made; // nobody signed in
		if(!written.is_object()) fail(":viewer is a map, {:role guest :table 7}");
		made.way = "case";
		made.id = written.value("role", "someone");
		if(written.contains("role")) made.roles = {made.id};
		for(const auto& [name, value] : written.items()) {
			if(name == "role") continue;
			if(name == "id") made.id = value.is_string() ? value.get<std::string>() : value.dump();
			else made.names[name] = value;
			if(name != "id") made.id += "-" + value.dump();
		}
		return made;
	}

	/// Reads a case. @param shared What the file gives every case. @param written The case. @return It.
	Case read(const Case& shared, const json& written) const {
		Case made = shared;
		made.name = name_;
		start(made, written);
		made.expect =
		    written.contains("expect") && written["expect"].is_string() ? written["expect"].get<std::string>() : "";
		made.reason = written.value("reason", "");
		if(written.contains("expect") && written["expect"].is_object()) {
			made.expect = "allowed";
			made.expects = written["expect"];
		}
		if(made.expect.empty()) fail(":expect is allowed, refused, or a kind of refusal, or a map of what it leads to");
		const bool runs = written.contains("run");
		if(runs == written.contains("read")) fail("a case has a :read or a :run");
		const json& call = written[runs ? "run" : "read"];
		if(!call.is_object()) fail("a call is a map: {:viewer {:role guest} :query menu}");
		made.viewer = viewer(call.value("viewer", json()));
		made.request.verb = runs ? Verb::Run : Verb::Read;
		made.request.name = call.value(runs ? "command" : "query", "");
		made.request.node = call.value("node", "");
		made.request.with = call.value("with", json::object());
		made.request.pull = call.value("pull", json());
		if(made.request.name.empty() && made.request.node.empty()) fail("a call names a :query, a :command or a :node");
		return made;
	}

	std::string file_; ///< The file.
	std::string name_; ///< The case being read, for errors.
};

/// Keeps the last thing a server said of itself.
class LastSpan final : public Observer {
public:
	void ended(const Span& span) override { last = span; }

	Span last; ///< It.
};

/// Turns the moments a case writes as text into the store's. @param program The server. @param model The model.
/// @param record A record. @return It.
json withMoments(const Program& program, const std::string& model, json record) {
	const auto kind = program.models().find(model);
	if(kind == program.models().end()) return record; // the store says so
	for(auto& [name, value] : record.items()) {
		const auto field = kind->second.fields.fields.find(name);
		if(field == kind->second.fields.fields.end() || field->second.type != data::FieldType::DateTime) continue;
		const std::optional<std::int64_t> moment =
		    value.is_string() ? momentOf(value.get<std::string>()) : std::nullopt;
		if(moment) value = *moment;
	}
	return record;
}

/// Whether an answer's reason is the one a case names. @param reason It. @param refusal The refusal, or nullptr.
/// @param span What the server said of the call. @return Whether it is.
bool gives(const std::string& reason, const Refusal* refusal, const Span& span) {
	if(reason.empty()) return true;
	if(refusal && refusal->rule == reason) return true;
	const auto asked = span.attributes.find("rules");
	return asked != span.attributes.end() && std::ranges::contains(*asked, json(reason));
}

} // namespace

std::string give(const Program& program, data::Store& store, const json& given) {
	std::vector<std::pair<std::string, json>> left;
	for(const auto& [model, records] : given.items())
		for(const json& record : records) left.emplace_back(model, withMoments(program, model, record));
	while(!left.empty()) {
		std::vector<std::pair<std::string, json>> again;
		std::string why;
		for(const auto& [model, record] : left) {
			try {
				store.insert(model, record, "case");
			} catch(const std::exception& error) {
				why = error.what();
				again.emplace_back(model, record);
			}
		}
		if(again.size() == left.size()) return why;
		left = std::move(again);
	}
	return "";
}

std::vector<Case> readCases(const std::string& file) {
	std::error_code error;
	const std::uintmax_t size = std::filesystem::file_size(file, error);
	if(error || size > maxCaseBytes)
		throw ProgramError({{true, "it can't be read, or holds more than 1 MiB", file, 0, 0, ""}});
	const std::ifstream in(file, std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	json written;
	try {
		written = notation::read(text.str(), notation::Notation::Lisp);
	} catch(const std::exception& wrong) {
		throw ProgramError({{true, wrong.what(), file, 0, 0, ""}});
	}
	return CaseReader(file).all(written);
}

CaseOutcome play(const std::shared_ptr<const Program>& program, const Case& played) {
	data::Store records{{}};
	const auto last = std::make_shared<LastSpan>();
	Environment environment = fixedEnvironment(std::make_shared<std::int64_t>(played.at), 1);
	environment.stores.emplace("main", openRecords(records));
	environment.observer = last;
	Server server(program, std::move(environment));
	if(const std::string why = give(*program, records, played.given); !why.empty())
		return {.holds = false, .got = "", .why = "its :given can't be stored: " + why};
	const Answer answer = server.call(played.viewer, played.request);
	const auto* refusal = std::get_if<Refusal>(&answer);
	CaseOutcome out;
	out.got = refusal ? std::string(nameOf(refusal->kind)) : "allowed";
	const bool expected =
	    out.got == played.expect || (played.expect == "refused" && refusal && refusal->kind != RefusalKind::Failed);
	if(!expected)
		out.why = "it expects " + played.expect + ", and got " + (refusal ? refusal->toJson().dump() : out.got) +
		          (last->last.failure.empty() ? "" : " (" + last->last.failure + ")");
	else if(!gives(played.reason, refusal, last->last))
		out.why = "\"" + played.reason + "\" isn't what gives the answer" +
		          (refusal && !refusal->rule.empty() ? ": \"" + refusal->rule + "\" is" : "");
	out.holds = out.why.empty();
	return out;
}

} // namespace affresco::server
