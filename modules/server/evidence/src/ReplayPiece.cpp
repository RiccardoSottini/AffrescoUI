/// @file
/// Recorded calls asked of another program (Pieces.hpp).

#include "Between.hpp"
#include "Ground.hpp"
#include "Hidden.hpp"
#include "Pieces.hpp"
#include "Values.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <utility>

namespace affresco::evidence {

namespace {

using server::Program;

/// The conditions of a query that must all hold. @param where They. @param into Gets each, `{field: condition}`.
void conditionsOf(const json& where, std::set<json>& into) {
	if(!where.is_object()) return;
	for(const auto& [name, value] : where.items()) {
		if(name == "all" && value.is_array())
			for(const json& part : value) conditionsOf(part, into);
		else into.insert(json{{name, value}});
	}
}

/// Whether all that a query finds was read by one that was recorded. @param recorded What was asked: Recorded::asked.
/// @param query The query. @return true if so.
bool covers(const json& recorded, const json& query) {
	if(!recorded.contains("query") || recorded["from"] != query["from"]) return false;
	if(recorded["query"] == query) return true;
	if(!recorded.value("whole", false) || recorded["query"].contains("offset")) return false;
	std::set<json> had;
	std::set<json> wanted;
	conditionsOf(recorded["query"].value("where", json::object()), had);
	conditionsOf(query.value("where", json::object()), wanted);
	return std::ranges::includes(wanted, had); // it asked for less, or for the same
}

/// Records of a recorded call, which tell when more is asked of them than was recorded.
class Checked final : public Between {
public:
	/// Starts one. @param inner The records.
	explicit Checked(std::shared_ptr<server::Records> inner) : Between(std::move(inner)) {}

	/// Begins a call. @param run What was recorded, or nullptr: nothing is checked.
	void begins(const Recorded* run) {
		run_ = run;
		more_ = false;
		writes_.clear();
	}
	/// Whether something was asked for that wasn't recorded. @return true if so.
	[[nodiscard]] bool more() const noexcept { return more_; }
	/// What it wrote. @return It.
	[[nodiscard]] const json& wrote() const noexcept { return writes_.kept(); }

	std::vector<json> get(const std::string& model, const std::vector<std::string>& ids) override {
		if(run_)
			for(const std::string& id : ids) more_ = more_ || !known(model, id);
		return inner().get(model, ids);
	}
	std::vector<json> query(const json& query) override {
		if(run_)
			more_ = more_ || std::ranges::none_of(run_->asked, [&](const json& asked) { return covers(asked, query); });
		return inner().query(query);
	}
	json insert(const std::string& model, const json& fields, const std::string& author) override {
		json made = inner().insert(model, fields, author);
		writes_.wrote(model, made["id"].get<std::string>(), made);
		return made;
	}
	json update(const std::string& model, const std::string& id, const json& fields,
	            const std::string& author) override {
		json made = inner().update(model, id, fields, author);
		writes_.wrote(model, id, made);
		return made;
	}
	void remove(const std::string& model, const std::string& id, const std::string& author) override {
		inner().remove(model, id, author);
		writes_.wrote(model, id, nullptr);
	}
	std::uint64_t commit(const data::RunNote& run, const std::vector<data::Message>& messages) override {
		const std::uint64_t version = inner().commit(run, messages);
		writes_.commit(messages);
		return version;
	}
	void rollback() override {
		inner().rollback();
		writes_.rollback();
	}

private:
	/// Whether it was recorded that a record was there, or that it wasn't. @param model Its model. @param id It.
	/// @return true if so.
	[[nodiscard]] bool known(const std::string& model, const std::string& id) const {
		if(writes_.has(model, id)) return true;
		if(run_->records.contains(model) && run_->records[model].contains(id)) return true;
		return std::ranges::any_of(run_->asked, [&](const json& asked) {
			return asked["from"] == model && asked.contains("ids") && std::ranges::contains(asked["ids"], json(id));
		});
	}

	const Recorded* run_ = nullptr; ///< What was recorded.
	bool more_ = false;             ///< See more().
	Writes writes_;                 ///< What it wrote.
};

/// The records of a call, with something in the place of each required field that was private. @param program The
/// program they are of. @param run The call. @param found Gets the order they were found in, by id. @return They.
World worldBefore(const Program& program, const Recorded& run, std::map<std::string, std::size_t>& found) {
	World world;
	std::size_t nth = 0;
	for(const auto& [name, records] : run.records.items()) {
		const auto model = program.models().find(name);
		for(const auto& [id, record] : records.items()) {
			json whole = record;
			found.emplace(id, ++nth);
			for(const std::string& field : privateOf(program, name)) {
				const data::Field& type = model->second.fields.fields.at(field);
				if(!type.required || whole.contains(field)) continue;
				const std::vector<json> values = valuesOf(type, world, run.at);
				if(!values.empty()) whole[field] = values.front();
				if(type.unique && type.type == data::FieldType::String)
					whole[field] = values.front().get<std::string>() + std::to_string(nth);
			}
			world[name].emplace(id, std::move(whole));
		}
	}
	return world;
}

/// What a program answers to a recorded call.
struct Heard {
	json answer;       ///< As Recorded::answer.
	json wrote;        ///< As Recorded::wrote.
	std::string why{}; ///< Why it can't be judged, or "".
};

/// Asks programs what others were asked.
class Player {
public:
	/// Starts one. @param from The program the calls were recorded on, or nullptr. @param to The program to ask.
	Player(std::shared_ptr<const Program> from, std::shared_ptr<const Program> to)
	    : from_(std::move(from)), to_(std::move(to)), moves_(from_ && from_->storeModels() != to_->storeModels()) {}

	/// Asks. @param run The call. @return What it is answered.
	Heard ask(const Recorded& run) {
		if(moves_ || !ground_) open();
		checked_->begins(nullptr);
		const Program& writer = from_ ? *from_ : *to_;
		std::map<std::string, std::size_t> found;
		const World world = worldBefore(writer, run, found);
		if(const std::string why = ground_->setInOrder(world, found); !why.empty())
			return {nullptr, nullptr, "its records can't be stored: " + why};
		ground_->at(run.at);
		if(moves_) ground_->server().use(to_); // the records follow, as they will
		ground_->ids(run.ids, "replayed");
		checked_->begins(&run);
		const server::Answer answer = ground_->call(run.viewer, run.request);
		std::set<std::string> hidden;
		for(const Program* program : {to_.get(), &writer})
			for(const auto& [model, records] : run.records.items()) {
				const std::set<std::string>& names = privateOf(*program, model);
				hidden.insert(names.begin(), names.end());
			}
		Heard heard{answerJson(answer, hidden), checked_->wrote()};
		for(json& one : heard.wrote) hide(one, hidden);
		if(checked_->more()) heard.why = "it reads what wasn't recorded";
		checked_->begins(nullptr);
		return heard;
	}

private:
	/// Opens a ground of the program the records are of.
	void open() {
		ground_ = std::make_unique<Ground>(moves_ ? from_ : to_, [&](std::shared_ptr<server::Records> records) {
			checked_ = std::make_shared<Checked>(std::move(records));
			return checked_;
		});
	}

	std::shared_ptr<const Program> from_; ///< Where the calls come from.
	std::shared_ptr<const Program> to_;   ///< Whom to ask.
	bool moves_;                          ///< Whether records must follow other models first.
	std::shared_ptr<Checked> checked_;    ///< What the ground's server reads.
	std::unique_ptr<Ground> ground_;      ///< Where it runs.
};

/// Whether a value holds all another does, and maybe more members. @param now The value. @param then The other.
/// @return true if so.
bool holdsAll(const json& now, const json& then) {
	if(then.is_object() && now.is_object())
		return std::ranges::all_of(then.items(), [&](const auto& member) {
			return now.contains(member.key()) && holdsAll(now[member.key()], member.value());
		});
	if(then.is_array() && now.is_array()) return then.size() == now.size() && std::ranges::equal(now, then, holdsAll);
	return now == then;
}

/// The first place two values differ, in words. @param was One. @param is The other. @param at The place so far.
/// @return `value[0].price: was 1400, is 1500`.
std::string differenceOf(const json& was, const json& is, const std::string& at) {
	const auto brief = [](const json& value) {
		const std::string text = value.dump(-1, ' ', true);
		return text.size() > 80 ? text.substr(0, 77) + "..." : text;
	};
	if(was.is_object() && is.is_object()) {
		for(const auto& [name, value] : was.items()) {
			std::string place = at;
			place += at.empty() ? "" : ".";
			place += name;
			if(!is.contains(name)) return place + ": was " + brief(value) + ", is gone";
			if(is[name] != value) return differenceOf(value, is[name], place);
		}
	}
	if(was.is_array() && is.is_array() && was.size() == is.size())
		for(std::size_t i = 0; i < was.size(); ++i)
			if(was[i] != is[i]) return differenceOf(was[i], is[i], at + "[" + std::to_string(i) + "]");
	return at + ": was " + brief(was) + ", is " + brief(is);
}

/// How a call came out.
enum class Outcome : std::uint8_t {
	Same,   ///< The same answer, the same writes.
	More,   ///< All of it, and more members.
	Other,  ///< Something else.
	Unknown ///< It can't be judged.
};

/// A call judged.
struct Judgement {
	Outcome outcome = Outcome::Unknown; ///< How it came out.
	std::string why;                    ///< What differs, or why it can't be judged.
};

/// Judges recorded calls.
class Judge {
public:
	/// Starts one. @param question The question.
	explicit Judge(const Question& question) : after_(question.before, question.after) {
		if(question.before) before_.emplace(question.before, question.before);
	}

	/// Judges one. @param run It. @return How it came out.
	Judgement of(const Recorded& run) {
		const Heard now = after_.ask(run);
		if(now.why.empty() && now.answer == run.answer && now.wrote == run.wrote) return {Outcome::Same, ""};
		if(before_) { // what the program before doesn't answer again now says nothing of the change
			const Heard then = before_->ask(run);
			if(!then.why.empty() || then.answer != run.answer || then.wrote != run.wrote)
				return {Outcome::Unknown, "the program before doesn't answer it again as it did"};
		}
		if(!now.why.empty()) return {Outcome::Unknown, now.why};
		if(holdsAll(now.answer, run.answer) && holdsAll(now.wrote, run.wrote)) return {Outcome::More, ""};
		const bool answer = !holdsAll(now.answer, run.answer);
		return {Outcome::Other, answer ? differenceOf(run.answer, now.answer, "")
		                               : differenceOf(run.wrote, now.wrote, "what it writes")};
	}

private:
	Player after_;                 ///< Asks the program proposed.
	std::optional<Player> before_; ///< Asks the program before.
};

/// A call in words. @param run It. @return `guest-7 reads menu {}`.
std::string wordsOf(const Recorded& run) {
	return run.viewer.id + (run.request.verb == server::Verb::Run ? " runs " : " reads ") +
	       (run.request.name.empty() ? run.request.node : run.request.name) + " " +
	       run.request.with.dump(-1, ' ', true);
}

/// The calls judged so far.
struct Tally {
	std::map<Outcome, std::size_t> count;       ///< How many, by how they came out.
	std::map<std::string, std::size_t> unknown; ///< Why some couldn't be judged.
	std::optional<Recorded> smallest;           ///< The smallest that answers something else.
	std::size_t size = 0;                       ///< How large it is.
	std::string why;                            ///< What differs there.
	std::size_t untried = 0;                    ///< Those there was no time for.

	/// Counts one. @param run The call. @param judged How it came out.
	void add(const Recorded& run, const Judgement& judged) {
		++count[judged.outcome];
		if(judged.outcome == Outcome::Unknown) ++unknown[judged.why];
		if(judged.outcome != Outcome::Other) return;
		const std::size_t large = run.toJson().dump().size();
		if(smallest && size <= large) return;
		smallest = run;
		size = large;
		why = judged.why;
	}
};

/// Puts what came out in the piece. @param piece It; it has the calls carried over. @param tally What came out.
void tell(Piece& piece, Tally& tally) {
	const std::size_t more = tally.count[Outcome::More];
	const std::size_t other = tally.count[Outcome::Other];
	const std::size_t same = tally.count[Outcome::Same] + more;
	piece.tried = same + other + tally.count[Outcome::Unknown];
	piece.details = {{"same", tally.count[Outcome::Same]},
	                 {"more", more},
	                 {"other", other},
	                 {"unknown", tally.unknown},
	                 {"untried", tally.untried}};
	piece.line =
	    counted(piece.tried, "recorded call") + " asked again: " + std::to_string(same) + " answered as before";
	if(more > 0) piece.line += ", " + std::to_string(more) + " of them with more fields";
	if(tally.smallest) {
		piece.verdict = Verdict::Broken;
		piece.line +=
		    ", " + std::to_string(other) + " otherwise. The smallest: " + wordsOf(*tally.smallest) + ": " + tally.why;
		piece.again = againLine("replay", {{"run", tally.smallest->id}});
	} else if(same + piece.carried > 0) {
		piece.verdict = Verdict::Sampled;
	}
	for(const auto& [why, count] : tally.unknown)
		piece.line += "; " + std::to_string(count) + " can't be judged: " + why;
	piece.line += carriedWords(piece.carried, "call") + leftOutWords(tally.untried, "call");
}

} // namespace

Piece replayPiece(const Asked& asked) {
	const Question& question = asked.question();
	Piece piece;
	if(!question.runs || question.runs->size() == 0) {
		piece.line = "No call was recorded";
		return piece;
	}
	Left left(question.budget);
	Judge judge(question);
	Tally tally;
	std::map<std::string, bool> altered; // by what is called
	for(const Recorded& run : question.runs->newest(question.budget.calls)) {
		const auto [known, first] = altered.try_emplace(run.request.name, true);
		if(first) known->second = asked.alters(asked.readBy(run.request));
		if(!known->second) ++piece.carried;
		else if(left.take()) tally.add(run, judge.of(run));
		else ++tally.untried;
	}
	tell(piece, tally);
	return piece;
}

Piece replayAgain(const Question& question, const json& what) {
	if(!question.runs) throw DocumentError("there are no recorded runs here");
	const Recorded run = question.runs->one(what.at("run").get<std::string>());
	Piece piece;
	piece.tried = 1;
	const Judgement judged = Judge(question).of(run);
	piece.verdict = judged.outcome == Outcome::Other     ? Verdict::Broken
	                : judged.outcome == Outcome::Unknown ? Verdict::Unknown
	                                                     : Verdict::Sampled;
	piece.line = wordsOf(run) + ": " + (judged.why.empty() ? "answered as before" : judged.why);
	return piece;
}

} // namespace affresco::evidence
