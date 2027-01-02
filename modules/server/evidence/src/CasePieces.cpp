/// @file
/// The evidence of written cases: whether they hold, whether they test the rules, and whether the work they start can
/// be done twice (Pieces.hpp).

#include "Pieces.hpp"

#include <affresco/core/Sha256.hpp>
#include <affresco/server/WorkCases.hpp>

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>

namespace affresco::evidence {

namespace {

using server::Case;
using server::CaseOutcome;
using server::Program;

/// What names a case in a line that runs it again. @param one The case. @return It.
json nameJson(const Case& one) { return {{"name", one.name}, {"file", one.file}}; }

/// Finds the case a line names. @param all The cases. @param what nameJson(). @return It.
/// @throws DocumentError If it isn't there.
const Case* named(const std::vector<const Case*>& all, const json& what) {
	const auto name = what.at("name").get<std::string>();
	const auto file = what.at("file").get<std::string>();
	const Case* best = nullptr;
	for(const Case* one : all)
		if(one->name == name && (!best || one->file == file)) best = one; // a file has another path elsewhere
	if(!best) throw DocumentError("there is no case \"" + name + "\" here");
	return best;
}

/// Pointers to cases. @param all The cases. @return They.
std::vector<const Case*> pointers(const std::vector<Case>& all) {
	std::vector<const Case*> some;
	some.reserve(all.size());
	for(const Case& one : all) some.push_back(&one);
	return some;
}

/// Judges a list of cases one by one, carrying over those the change can't alter, and says how it went.
/// @param asked What is asked. @param piece Gets the parts, the counts, the verdict and the line that runs again.
/// @param all The cases. @param read What a case reads. @param judge Judges one: its verdict and its line.
void judgeEach(const Asked& asked, Piece& piece, const std::vector<const Case*>& all,
               const std::function<std::set<std::string>(const Case&)>& read,
               const std::function<std::pair<Verdict, std::string>(const Case&)>& judge) {
	Left left(asked.question().budget);
	const std::string name = piece.name;
	std::size_t unjudged = 0;
	for(const Case* one : all) {
		std::set<std::string> reads = read(*one);
		const std::string key = caseKey(*one);
		Part part{one->name, key, Verdict::Unknown, "", std::move(reads)};
		if(const Part* const before = asked.carried(name, one->name, key, part.read)) {
			part.verdict = before->verdict;
			part.line = before->line;
			++piece.carried;
		} else if(left.take()) {
			std::tie(part.verdict, part.line) = judge(*one);
			++piece.tried;
		} else {
			part.line = "there was no time left for it";
		}
		if(part.verdict == Verdict::Broken && piece.verdict != Verdict::Broken) {
			piece.verdict = Verdict::Broken;
			piece.line = "\"" + one->name + "\": " + part.line;
			piece.again = againLine(name, nameJson(*one));
		}
		if(part.verdict == Verdict::Unknown) ++unjudged;
		piece.parts.push_back(std::move(part));
	}
	if(piece.verdict == Verdict::Broken) return;
	if(unjudged < all.size()) piece.verdict = Verdict::Sampled;
	piece.details["unjudged"] = unjudged;
}

/// A program without one rule. @param program The program. @param rule The rule. @return It.
/// @throws server::ProgramError If something else needs the rule.
std::shared_ptr<const Program> without(const Program& program, const server::Rule& rule) {
	const json& built = program.document();
	json source = {{"format", built["format"]}, {"version", built["version"]}, {"program", built["program"]}};
	constexpr std::string_view prefix = "/server/program";
	const json::json_pointer at(rule.address.substr(prefix.size()));
	source["program"].at(at.parent_pointer()).erase(at.back());
	return std::make_shared<const Program>(source);
}

/// The names of the program's work. @param program The program. @return Its workers, jobs and workflows.
std::vector<std::string> workOf(const Program& program) {
	std::vector<std::string> names;
	for(const char* word : {"defworker", "defjob", "defworkflow"})
		for(const server::Definition* work : program.all(word)) names.push_back(work->name);
	return names;
}

/// The cases that start work: those of the work, and the runs of the rules' cases that are let through.
/// @param question The question. @return They.
std::vector<const Case*> startingWork(const Question& question) {
	std::vector<const Case*> all = pointers(question.workCases);
	for(const Case& one : question.cases)
		if(one.request.verb == server::Verb::Run && one.expect == "allowed") all.push_back(&one);
	return all;
}

/// Takes rules out of the program, one at a time, and plays the cases without each.
class Watching {
public:
	/// Starts. @param asked What is asked; outlives this.
	explicit Watching(const Asked& asked) : asked_(asked), all_(asked.question().cases), now_(all_.size()) {
		for(const Case& one : all_) {
			keys_ += caseKey(one);
			reads_.push_back(asked.readBy(one.request));
		}
		keys_ = sha256::hex(keys_).substr(0, 16);
	}

	/// Whether a case notices that a rule is gone. @param rule The rule. @param left What may still be spent.
	/// @param piece Counts it. @return The part: its line is the case's name, or "" if none does.
	Part of(const server::Rule& rule, Left& left, Piece& piece) {
		constexpr std::string_view prefix = "/server/program/";
		Part part{rule.name, keys_, Verdict::Unknown, "", asked_.readBy({rule.name})};
		const std::set<std::string> address = {rule.address.substr(prefix.size())};
		std::vector<std::size_t> those; // the cases that read the rule: no other can notice
		for(std::size_t i = 0; i < reads_.size(); ++i)
			if(meet(reads_[i], address)) those.push_back(i);
		for(const std::size_t i : those) part.read.insert(reads_[i].begin(), reads_[i].end());
		if(const Part* const before = asked_.carried("watching", rule.name, keys_, part.read)) {
			part.verdict = before->verdict;
			part.line = before->line;
			++piece.carried;
			return part;
		}
		if(!left.take()) return part;
		++piece.tried;
		try {
			part.line = noticing(without(*asked_.question().after, rule), those);
			part.verdict = Verdict::Sampled;
		} catch(const server::ProgramError&) {
			part.line = "the program can't do without it";
		}
		return part;
	}

private:
	/// The first case with another answer on a program with a rule less. @param fewer It. @param those The cases that
	/// can have one. @return Its name, or "".
	std::string noticing(const std::shared_ptr<const Program>& fewer, const std::vector<std::size_t>& those) {
		for(const std::size_t i : those) {
			std::optional<CaseOutcome>& now = now_[i];
			if(!now) now.emplace(server::play(asked_.question().after, all_[i]));
			const CaseOutcome other = server::play(fewer, all_[i]);
			if(other.got != now->got || other.why != now->why) return all_[i].name;
		}
		return "";
	}

	const Asked& asked_;                          ///< What is asked.
	const std::vector<Case>& all_;                ///< The cases.
	std::string keys_;                            ///< What they are.
	std::vector<std::set<std::string>> reads_;    ///< What each reads.
	std::vector<std::optional<CaseOutcome>> now_; ///< How each comes out with every rule, once it was played.
};

} // namespace

Piece casesPiece(const Asked& asked) {
	const Question& question = asked.question();
	Piece piece;
	piece.name = "cases";
	std::vector<const Case*> all = pointers(question.cases);
	const std::size_t rules = all.size();
	for(const Case& one : question.workCases) all.push_back(&one);
	if(all.empty()) {
		piece.line = "Nobody wrote a case";
		return piece;
	}
	judgeEach(
	    asked, piece, all,
	    [&](const Case& one) {
		    std::set<std::string> read = asked.readBy(one.request);
		    if(!one.expects.empty()) read.merge(asked.readBy(workOf(*question.after)));
		    return read;
	    },
	    [&](const Case& one) -> std::pair<Verdict, std::string> {
		    const bool work =
		        std::ranges::any_of(question.workCases, [&](const Case& other) { return &other == &one; });
		    const CaseOutcome outcome = work ? server::playWork(question.after, one, {.answers = question.answers})
			                                 : server::play(question.after, one);
		    return {outcome.holds ? Verdict::Sampled : Verdict::Broken, outcome.why};
	    });
	piece.details["rules"] = rules;
	if(piece.verdict == Verdict::Broken) return piece;
	const std::size_t held = piece.tried + piece.carried;
	piece.line = counted(held, "written case") + " got the answer " + (held == 1 ? "it expects" : "they expect") +
	             carriedWords(piece.carried) + leftOutWords(all.size() - held, "case");
	return piece;
}

Piece caseAgain(const Question& question, const json& what) {
	std::vector<const Case*> work = pointers(question.workCases);
	std::vector<const Case*> all = pointers(question.cases);
	all.insert(all.end(), work.begin(), work.end());
	const Case* const found = named(all, what);
	const Case& one = *found;
	const CaseOutcome outcome = std::ranges::contains(work, &one)
	                                ? server::playWork(question.after, one, {.answers = question.answers})
	                                : server::play(question.after, one);
	Piece piece;
	piece.tried = 1;
	piece.verdict = outcome.holds ? Verdict::Sampled : Verdict::Broken;
	piece.line = "\"" + one.name + "\": " + (outcome.holds ? "it gets the answer it expects" : outcome.why);
	return piece;
}

Piece watchingPiece(const Asked& asked) {
	const Question& question = asked.question();
	Piece piece;
	if(question.cases.empty()) {
		piece.line = "Nobody wrote a case, so no rule is watched by one";
		return piece;
	}
	Left left(question.budget);
	Watching watching(asked);
	std::vector<std::string> unjudged;
	for(const server::Rule& rule : question.after->rules()) {
		piece.parts.push_back(watching.of(rule, left, piece));
		const Part& part = piece.parts.back();
		if(part.verdict == Verdict::Unknown) unjudged.push_back(rule.name);
		else if(part.line.empty()) piece.missed.push_back(rule.name);
	}
	if(piece.parts.empty() || unjudged.size() == piece.parts.size()) {
		piece.line = piece.parts.empty() ? "The server has no rule" : "No rule could be taken out";
		return piece;
	}
	piece.verdict = Verdict::Sampled;
	piece.line = piece.missed.empty() ? "Without any one of its rules, a case gets another answer"
	                                  : "No case watches " + listed(piece.missed, "or");
	if(!unjudged.empty()) piece.line += "; not judged: " + listed(unjudged, "and");
	piece.line += carriedWords(piece.carried, "rule");
	return piece;
}

Piece twicePiece(const Asked& asked) {
	const Question& question = asked.question();
	Piece piece;
	piece.name = "twice";
	const std::vector<std::string> work = workOf(*question.after);
	if(work.empty()) {
		piece.line = "The server has no work that waits";
		return piece;
	}
	const std::vector<const Case*> all = startingWork(question);
	std::map<std::string, std::vector<std::string>> reached;
	const Piece* const before = asked.earlier("twice");
	judgeEach(
	    asked, piece, all,
	    [&](const Case& one) {
		    std::set<std::string> read = asked.readBy(one.request);
		    read.merge(asked.readBy(work));
		    return read;
	    },
	    [&](const Case& one) -> std::pair<Verdict, std::string> {
		    const server::Evidence found = server::twiceAndStopped(question.after, {one}, question.answers);
		    reached[one.name] = found.reached;
		    if(found.verdict == "broken") return {Verdict::Broken, found.line};
		    if(found.tried == 0) return {Verdict::Unknown, found.line};
		    return {found.reached.empty() ? Verdict::Unknown : Verdict::Sampled,
			        found.reached.empty() ? "it starts no work" : ""};
	    });
	std::set<std::string> ran;
	piece.details["reached"] = json::object();
	for(const Part& part : piece.parts) {
		if(!reached.contains(part.name) && before && before->details.contains("reached"))
			reached[part.name] = before->details["reached"].value(part.name, std::vector<std::string>());
		ran.insert(reached[part.name].begin(), reached[part.name].end());
		piece.details["reached"][part.name] = reached[part.name];
	}
	for(const std::string& name : work)
		if(!ran.contains(name)) piece.missed.push_back(name);
	const std::string missed = piece.missed.empty() ? "" : "; no case reaches " + listed(piece.missed, "or");
	if(piece.verdict == Verdict::Broken)
		piece.line = std::ranges::find(piece.parts, Verdict::Broken, &Part::verdict)->line + missed;
	else if(ran.empty()) piece.line = "No case starts work" + missed;
	else
		piece.line =
		    "The work of " +
		    counted(static_cast<std::size_t>(std::ranges::count(piece.parts, Verdict::Sampled, &Part::verdict)),
			        "case") +
		    " ends the same when every message is handed over twice and every workflow is stopped after each step" +
		    carriedWords(piece.carried) + leftOutWords(all.size() - piece.tried - piece.carried, "case") + missed;
	return piece;
}

Piece twiceAgain(const Question& question, const json& what) {
	const Case* const which = named(startingWork(question), what);
	const Case& one = *which;
	const server::Evidence found = server::twiceAndStopped(question.after, {one}, question.answers);
	Piece piece;
	piece.tried = 1;
	piece.verdict = found.verdict == "broken"    ? Verdict::Broken
	                : found.verdict == "sampled" ? Verdict::Sampled
	                                             : Verdict::Unknown;
	piece.line = found.line;
	return piece;
}

} // namespace affresco::evidence
