/// @file
/// Cases of work, played on nothing real (WorkCases.hpp).

#include "affresco/server/WorkCases.hpp"

#include "affresco/server/Exchanges.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <utility>
#include <variant>

namespace affresco::server {

namespace {

constexpr std::int64_t longestWait = 24 * 3600000LL; ///< How far a case's clock moves on for tries that wait.
constexpr int mostTurns = 1000;                      ///< Of one case.

/// Keeps the lines a server's program writes, and why something failed.
class Lines final : public Observer {
public:
	void ended(const Span& span) override {
		if(!span.failure.empty()) failure = span.name + ": " + span.failure;
	}
	void logged(const std::string& level, const std::string& message, const json& fields,
	            const std::string& /*trace*/) override {
		lines.push_back({{"level", level}, {"message", message}, {"fields", fields}});
	}

	json lines = json::array(); ///< The lines.
	std::string failure;        ///< The last failure, or "".
};

/// Whether a value holds at least what is expected of it. @param got The value. @param expected It. @return true if so.
bool holdsAtLeast(const json& got, const json& expected) {
	if(!expected.is_object()) return got == expected;
	if(!got.is_object()) return false;
	return std::ranges::all_of(expected.items(), [&](const auto& member) {
		return got.contains(member.key()) && holdsAtLeast(got[member.key()], member.value());
	});
}

/// A server on nothing real, and its work.
class Stage {
public:
	/// Sets it. @param program The server. @param played The case. @param ground What it runs on.
	Stage(std::shared_ptr<const Program> program, const Case& played, const WorkGround& ground)
	    : clock_(std::make_shared<std::int64_t>(played.at)), server_(std::move(program), environment()),
	      works_(server_, options(ground.faults)) {
		for(const std::string& file : ground.answers) answers_->read(file);
	}

	/// Plays a case. @param played It. @return Why it doesn't hold, or "".
	std::string play(const Case& played) {
		if(const std::string why = give(server_.program(), records_, played.given); !why.empty())
			return "its :given can't be stored: " + why;
		(void)works_.turn(0); // the jobs start from here
		const Answer answer = server_.call(played.viewer, played.request);
		if(const auto* refusal = std::get_if<Refusal>(&answer))
			return "it was refused: " + refusal->toJson().dump() +
			       (lines_->failure.empty() ? "" : " (" + lines_->failure + ")");
		if(!settle()) return "its work never ends";
		return missing(played.expects);
	}
	/// The records as they ended, without what differs from run to run: the ids given to new ones, and times.
	/// @return They, by model.
	json ended() {
		json all = json::object();
		std::map<std::string, std::string> names;
		for(const auto& [name, model] : server_.program().models()) {
			json& records = all[name] = json::array();
			for(const data::Record& record : records_.query({.from = name})) {
				names.emplace(record.id, name + "#" + std::to_string(records.size()));
				json fields = record.fields;
				for(const auto& [field, type] : model.fields.fields)
					if(type.type == data::FieldType::DateTime) fields.erase(field);
				records.push_back(std::move(fields));
			}
		}
		rename(all, names);
		return all;
	}
	/// How often each operation of a connection did something elsewhere. @return Answers::effects().
	[[nodiscard]] std::map<std::string, std::size_t> effects() const { return answers_->effects(); }
	/// What ran. @return The names.
	[[nodiscard]] const std::set<std::string>& ran() const { return works_.ran(); }

private:
	/// What the server is handed. @return It.
	Environment environment() {
		Environment made = fixedEnvironment(clock_, 7);
		made.stores.emplace("main", openRecords(records_));
		made.observer = lines_;
		return made;
	}
	/// What the work is handed. @param faults What goes wrong. @return It.
	WorksOptions options(const Faults& faults) {
		const Environment made = fixedEnvironment(clock_, 11);
		WorksOptions options;
		options.store = &records_;
		options.clock = made.clock;
		options.ids = made.ids;
		ConnectionOptions connections;
		connections.secret = [](const std::string& name) { return "secret-" + name; };
		connections.anyHost = true; // nothing leaves the process
		options.connections = std::make_shared<const Connections>(
		    std::move(connections), [answers = answers_](const OutgoingCall& call) { return answers->answer(call); });
		options.faults = faults;
		return options;
	}
	/// Lets everything that waits be done. @return false if it never ends.
	bool settle() {
		const std::int64_t until = *clock_ + longestWait;
		for(int turns = 0; turns < mostTurns; ++turns) {
			if(works_.turn() > 0) continue;
			const std::optional<std::int64_t> next = works_.nextMessage();
			if(!next || *next > until) return !next;
			*clock_ = std::max(*clock_, *next);
		}
		return false;
	}
	/// What a case expects and didn't get. @param expects It. @return The first, in a sentence, or "".
	[[nodiscard]] std::string missing(const json& expects) {
		const json calls = expects.value("calls", json::object());
		for(const auto& [name, times] : calls.items()) {
			const auto found = answers_->counts().find(name);
			const std::size_t got = found == answers_->counts().end() ? 0 : found->second;
			if(json(got) != times)
				return "it expects " + times.dump() + " of " + name + ", and there were " + std::to_string(got);
		}
		const json models = expects.value("records", json::object());
		for(const auto& [model, records] : models.items())
			for(const json& record : records) {
				const std::optional<data::Record> got = records_.get(model, record.value("id", ""));
				if(!got || !holdsAtLeast(got->toJson(), record))
					return "it expects " + record.dump() + " of " + model + ", and got " +
					       (got ? got->toJson().dump() : "none");
			}
		const json logs = expects.value("logs", json::array());
		for(const json& line : logs)
			if(std::ranges::none_of(lines_->lines, [&](const json& got) { return holdsAtLeast(got, line); }))
				return "it expects the line " + line.dump() + ", and got " + lines_->lines.dump();
		return "";
	}
	/// Puts names in the place of records' ids. @param value Where. @param names They, by id.
	static void rename(json& value, const std::map<std::string, std::string>& names) {
		if(value.is_structured())
			for(json& member : value) rename(member, names);
		if(!value.is_string()) return;
		const auto name = names.find(value.get_ref<const std::string&>());
		if(name != names.end()) value = name->second;
	}

	std::shared_ptr<std::int64_t> clock_;                            ///< The time.
	std::shared_ptr<Lines> lines_ = std::make_shared<Lines>();       ///< What the server says.
	std::shared_ptr<Answers> answers_ = std::make_shared<Answers>(); ///< What other systems answer.
	data::Store records_{{}};                                        ///< The records.
	Server server_;                                                  ///< The server.
	Works works_;                                                    ///< Its work.
};

/// What was done elsewhere more or less often than it should. @param calm How often it should be. @param rough How
/// often it was. @return The first, in a sentence, or "".
std::string moreOften(const std::map<std::string, std::size_t>& calm, const std::map<std::string, std::size_t>& rough) {
	const auto times = [](const std::map<std::string, std::size_t>& of, const std::string& name) {
		const auto found = of.find(name);
		return found == of.end() ? std::size_t{0} : found->second;
	};
	std::set<std::string> names;
	for(const auto* some : {&calm, &rough})
		for(const auto& [name, count] : *some) names.insert(name);
	for(const std::string& name : names)
		if(times(calm, name) != times(rough, name))
			return name + " is done " + std::to_string(times(rough, name)) + " times, not " +
			       std::to_string(times(calm, name)) + ": send (step-key) as its Idempotency-Key";
	return "";
}

} // namespace

CaseOutcome playWork(const std::shared_ptr<const Program>& program, const Case& played, const WorkGround& ground) {
	Stage stage(program, played, ground);
	CaseOutcome out;
	out.why = stage.play(played);
	out.holds = out.why.empty();
	out.got = out.holds ? "allowed" : "";
	return out;
}

Evidence twiceAndStopped(const std::shared_ptr<const Program>& program, const std::vector<Case>& cases,
                         const std::vector<std::string>& answers) {
	Evidence evidence{.verdict = "sampled", .tried = 0, .line = "", .reached = {}, .missed = {}};
	std::set<std::string> ran;
	for(Case played : cases) {
		played.expects = json::object(); // how often a system was called differs, and may
		Stage calm(program, played, {.answers = answers, .faults = {}});
		std::string why = calm.play(played);
		if(!why.empty()) {
			evidence.verdict = "unknown";
			evidence.line = "\"" + played.name + "\" can't be judged: " + why;
			return evidence;
		}
		Stage rough(program, played,
		            {.answers = answers,
		             .faults = {.deliverTwice = true, .stopBetweenSteps = true, .stopBeforeKeeping = true}});
		why = rough.play(played);
		++evidence.tried;
		ran.insert(calm.ran().begin(), calm.ran().end());
		if(why.empty()) why = moreOften(calm.effects(), rough.effects());
		if(why.empty() && calm.ended() == rough.ended()) continue;
		evidence.verdict = "broken";
		evidence.line = "\"" + played.name + "\" ends otherwise when its work is handed over twice and stopped" +
		                (why.empty() ? "" : ": " + why);
		return evidence;
	}
	for(const char* word : {"defworker", "defjob", "defworkflow"})
		for(const Definition* work : program->all(word))
			(ran.contains(work->name) ? evidence.reached : evidence.missed).push_back(work->name);
	if(evidence.reached.empty()) evidence.verdict = "unknown";
	evidence.line = std::to_string(evidence.tried) + " cases ended the same";
	for(const std::string& name : evidence.missed) evidence.line += ", no case reaches " + name;
	return evidence;
}

} // namespace affresco::server
