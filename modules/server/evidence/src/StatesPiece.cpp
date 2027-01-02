/// @file
/// Whether any calls can break a rule that must hold (Pieces.hpp).

#include "Pieces.hpp"
#include "Values.hpp"
#include "Viewers.hpp"
#include "Walk.hpp"

#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <array>
#include <utility>

namespace affresco::evidence {

namespace {

using server::Condition;
using server::Operand;
using server::Program;
using server::Rule;

constexpr std::int64_t plainMoment = 1800041400000; ///< When a program with no case is tried: 2027-01-15T19:30:00Z.
constexpr std::size_t mostStarts = 8;               ///< The records to start from, one for each case that differs.

/// What a rule that must hold needs to be judged.
enum class Judged : std::uint8_t {
	Write, ///< Its own record, or the write itself: the server judges it on every record it writes.
	State, ///< Other records too: it can stop holding of a record nobody writes.
	Viewer ///< Who asks, too: a state alone doesn't say.
};

/// Whether an operand is the record, or a field of it. @param operand It. @param model The model. @return true if so.
bool own(const Operand& operand, const server::Model& model) {
	if(operand.from == Operand::From::Value || operand.path.empty()) return true;
	return operand.path.size() == 1 &&
	       (model.fields.fields.contains(operand.path.front()) || data::isSystemField(operand.path.front()));
}

/// Whether a condition's code looks at nothing but fields of its record. @param reads The program's definitions.
/// @param rule The rule. @param model The record's model. @return true if so.
bool ownCode(const Reads& reads, const Rule& rule, const server::Model& model) {
	static constexpr std::array<std::string_view, 9> further = {"record", "data", "now", "today",  "hour",
	                                                            "query",  "log",  "run", "request"};
	const std::set<std::string> words = reads.words(rule.name);
	return std::ranges::none_of(words, [&](const std::string& word) {
		if(std::ranges::contains(further, std::string_view(word))) return true;
		if(word.starts_with("it.")) {
			const std::string field = word.substr(3, word.find('.', 3) - 3);
			return !model.fields.fields.contains(field) && !data::isSystemField(field);
		}
		const bool about = word == rule.name || word == model.name || std::ranges::contains(rule.models, word);
		return !about && !model.fields.fields.contains(word) && reads.has(word);
	});
}

/// Whether a condition looks at nothing but its record. @param condition It. @param model The record's model.
/// @param code Whether its code does. @return true if so.
bool ownOnly(const Condition& condition, const server::Model& model, bool code) {
	if(condition.op == Condition::Op::Code) return code;
	return own(condition.left, model) && own(condition.right, model) &&
	       std::ranges::all_of(condition.parts, [&](const Condition& part) { return ownOnly(part, model, code); });
}

/// Whether a condition's small form looks at something. @param condition It. @param what Whether an operand, or a part
/// by its op, is that. @return true if so.
template <typename What> bool looksAt(const Condition& condition, const What& what) {
	return what(condition) ||
	       std::ranges::any_of(condition.parts, [&](const Condition& part) { return looksAt(part, what); });
}

/// What a rule needs to be judged. @param program The program. @param reads Its definitions. @param rule The rule.
/// @return It.
Judged judgedBy(const Program& program, const Reads& reads, const Rule& rule) {
	if(!rule.holds) return Judged::Write; // it says who may, and holds nothing
	const Condition& holds = *rule.holds;
	const auto from = [](Operand::From where) {
		return [where](const Condition& part) { return part.left.from == where || part.right.from == where; };
	};
	const bool write = looksAt(holds, from(Operand::From::Was)) ||
	                   looksAt(holds, [](const Condition& part) { return part.op == Condition::Op::Deleted; }) ||
	                   reads.uses(rule.name, "was") || reads.uses(rule.name, "deleted?");
	if(write) return Judged::Write;
	if(looksAt(holds, from(Operand::From::Viewer)) || reads.uses(rule.name, "viewer")) return Judged::Viewer;
	const bool alone = std::ranges::all_of(program.models(), [&](const auto& model) {
		if(!rule.models.empty() && !std::ranges::contains(rule.models, model.first)) return true;
		return ownOnly(holds, model.second, ownCode(reads, rule, model.second));
	});
	return alone ? Judged::Write : Judged::State;
}

/// The records to start from: those of the cases, each once, or one of each model.
/// @param question The question. @return They, and when.
std::vector<std::pair<json, std::int64_t>> startsOf(const Question& question) {
	std::vector<std::pair<json, std::int64_t>> starts;
	for(const auto* some : {&question.cases, &question.workCases})
		for(const server::Case& one : *some) {
			std::pair<json, std::int64_t> start(one.given, one.at);
			if(starts.size() < mostStarts && std::ranges::find(starts, start) == starts.end())
				starts.push_back(std::move(start));
		}
	const std::int64_t at = starts.empty() ? plainMoment : starts.front().second;
	if(starts.empty()) starts.emplace_back(plainRecords(*question.after, at), at);
	return starts;
}

/// What a walk of a question needs. @param question The question. @param rules The rules to judge.
/// @return It.
WalkOptions optionsFor(const Question& question, std::set<std::string> rules) {
	std::vector<server::Viewer> viewers;
	for(const auto* some : {&question.cases, &question.workCases})
		for(const server::Case& one : *some) viewers.push_back(one.viewer);
	return {.program = question.after,
	        .starts = startsOf(question),
	        .viewers = viewersFor(*question.after, viewers),
	        .rules = std::move(rules),
	        .seed = question.seed,
	        .budget = question.budget};
}

/// A path in words. @param path It. @return `guest-7 runs placeOrder {...}, then ...`.
std::string wordsOf(const Path& path) {
	std::string all;
	for(const Step& step : path.steps) all += (all.empty() ? "" : ", then ") + step.text();
	return all;
}

/// How far a walk went, in words. @param walked The walk. @return It.
std::string reachOf(const Walked& walked) {
	return walked.whole ? "every sequence of commands" : "every sequence of up to " + counted(walked.depth, "command");
}

/// What both walks of a program found.
struct Both {
	Walked wide;  ///< With several values for each argument.
	Walked plain; ///< With the plainest, and so further.
};

/// Walks twice: a third of the budget with the plainest values, which goes far, the rest with more of them, which finds
/// what lies at the edges. @param options What it needs. @return What was found, the shortest way to break each rule
/// and every life in `wide`.
Both walkBoth(WalkOptions options) {
	const Budget all = options.budget;
	options.breadth = Breadth::Plain;
	options.budget = {.ms = all.ms / 3, .calls = all.calls / 3};
	Both both;
	both.plain = walk(options);
	options.breadth = Breadth::Wide;
	options.budget = {.ms = all.ms - all.ms / 3, .calls = all.calls - all.calls / 3};
	both.wide = walk(options);
	for(auto& [rule, path] : both.plain.broken) {
		const auto [found, first] = both.wide.broken.try_emplace(rule, path);
		if(!first && path.steps.size() < found->second.steps.size()) found->second = path;
	}
	for(const Life& life : both.plain.lives) {
		const auto same = std::ranges::find_if(
		    both.wide.lives, [&](const Life& other) { return other.model == life.model && other.field == life.field; });
		if(same == both.wide.lives.end()) both.wide.lives.push_back(life);
		else same->add(life);
	}
	if(both.wide.failure.empty()) both.wide.failure = both.plain.failure;
	return both;
}

/// How far two walks went, in words, with their size. @param both They. @return It.
std::string reachOf(const Both& both) {
	std::string all = reachOf(both.wide) + " with a few small values each";
	if(both.plain.whole || (!both.wide.whole && both.plain.depth > both.wide.depth))
		all += ", and " + reachOf(both.plain) + " with the plainest";
	if(both.wide.cut || both.plain.cut)
		all += ", with at most " + std::to_string(both.wide.records) + " new records of a model";
	return all + " (" + counted(both.wide.calls + both.plain.calls, "call") + ", " +
	       counted(std::max(both.wide.states, both.plain.states), "state") + ", from " +
	       counted(both.wide.starts, "start") + ")";
}

/// Everything a walk reads: whatever anyone may run, and every rule. @param asked What is asked. @return Addresses.
std::set<std::string> readByWalk(const Asked& asked) {
	std::vector<std::string> names;
	for(const auto& program : {asked.question().after, asked.question().before}) {
		if(!program) continue;
		for(const auto& [name, command] : program->commands()) names.push_back(name);
		for(const Rule& rule : program->rules()) names.push_back(rule.name);
		for(const server::Middleware& middleware : program->middleware()) names.push_back(middleware.name);
	}
	return asked.readBy(names);
}

/// The rules that must hold, by what judges them.
using Sorted = std::map<Judged, std::vector<std::string>>;

/// Adds a part for each rule that other records can break, and the line of the first broken. @param asked What is
/// asked.
/// @param piece The piece. @param rules The rules. @param both The walks. @param read What they read.
/// @return The rules that held.
std::vector<std::string> tellStates(const Asked& asked, Piece& piece, const std::vector<std::string>& rules,
                                    const Both& both, const std::set<std::string>& read) {
	const Walked& walked = both.wide;
	const Verdict held = walked.depth > 0 && walked.unjudged.empty() ? Verdict::Bounded : Verdict::Unknown;
	std::vector<std::string> kept;
	for(const std::string& rule : rules) {
		const auto broken = walked.broken.find(rule);
		if(broken == walked.broken.end()) {
			kept.push_back(rule);
			piece.parts.push_back({rule, "", held, reachOf(both), read});
			continue;
		}
		const Path path = shortened(asked.question().after, broken->second);
		const std::string line = wordsOf(path) + ": then " + path.broken + " breaks " + rule;
		const std::string again = againLine("states", path.toJson());
		piece.details["broken"].push_back({{"rule", rule}, {"line", line}, {"again", again}});
		piece.parts.push_back({rule, "", Verdict::Broken, line, read});
		if(piece.verdict == Verdict::Broken) continue;
		piece.verdict = Verdict::Broken;
		piece.line = line;
		piece.again = again;
	}
	return kept;
}

/// What to say of the rules no call can break. @param rules They, one at least. @return It.
std::string aloneWords(const std::vector<std::string>& rules) {
	const bool one = rules.size() == 1;
	return listed(rules, "and") + (one ? " is" : " are") + " judged on every record written, and read" +
	       (one ? "s" : "") + " no other: no command breaks " + (one ? "it" : "them");
}

/// Puts a walk's findings in the piece. @param asked What is asked. @param piece The piece. @param sorted The rules.
/// @param both The walks. @param read What they read.
void tell(const Asked& asked, Piece& piece, const Sorted& sorted, const Both& both, const std::set<std::string>& read) {
	const auto rules = [&](Judged how) {
		const auto found = sorted.find(how);
		return found == sorted.end() ? std::vector<std::string>() : found->second;
	};
	const std::vector<std::string> kept = tellStates(asked, piece, rules(Judged::State), both, read);
	const std::vector<std::string> alone = rules(Judged::Write);
	for(const std::string& rule : alone)
		piece.parts.push_back(
		    {rule, "", Verdict::Proven, "judged on every record the server writes, and it reads no other", read});
	piece.missed = rules(Judged::Viewer);
	for(const std::string& rule : piece.missed)
		piece.parts.push_back({rule, "", Verdict::Unknown, "it depends on who asks, which a state doesn't say", read});

	const auto say = [&](const std::string& words) { piece.line += (piece.line.empty() ? "" : "; ") + words; };
	if(!kept.empty()) say(listed(kept, "and") + (kept.size() == 1 ? " holds" : " hold") + " after " + reachOf(both));
	if(!alone.empty()) say(aloneWords(alone));
	if(!piece.missed.empty()) say("not judged, as they depend on who asks: " + listed(piece.missed, "and"));
	if(!both.wide.unjudged.empty()) say("the rules can't be judged: " + both.wide.unjudged);
	if(!both.wide.failure.empty()) say("a call fails: " + both.wide.failure);

	if(piece.verdict == Verdict::Broken) return;
	const bool unknown = std::ranges::contains(piece.parts, Verdict::Unknown, &Part::verdict);
	piece.verdict = unknown ? Verdict::Unknown : kept.empty() ? Verdict::Proven : Verdict::Bounded;
}

} // namespace

Piece statesPiece(const Asked& asked) {
	const Question& question = asked.question();
	const Program& program = *question.after;
	Piece piece;
	piece.seed = question.seed;
	Sorted sorted;
	for(const Rule& rule : program.rules())
		if(rule.says != Rule::Kind::May) sorted[judgedBy(program, asked.after(), rule)].push_back(rule.name);
	const std::vector<std::string>& states = sorted[Judged::State];
	const WalkOptions options = optionsFor(question, std::set<std::string>(states.begin(), states.end()));
	json on = {question.seed, options.starts};
	for(const server::Viewer& viewer : options.viewers) on.push_back(viewerJson(viewer));
	const std::string key = sha256::hex(on.dump()).substr(0, 16);
	const std::set<std::string> read = readByWalk(asked);
	const Piece* const before = asked.earlier("states");
	if(before && before->details.value("on", "") == key && !asked.alters(read)) {
		piece = *before;
		piece.carried = std::max<std::size_t>(before->tried, before->carried);
		piece.tried = 0;
		return piece;
	}
	const Both both = walkBoth(options);
	piece.tried = both.wide.calls + both.plain.calls;
	piece.details = {{"on", key},
	                 {"starts", both.wide.starts},
	                 {"states", both.wide.states},
	                 {"depth", both.wide.depth},
	                 {"plainStates", both.plain.states},
	                 {"plainDepth", both.plain.depth}};
	json lives = json::array();
	for(const Life& life : both.wide.lives)
		lives.push_back({{"model", life.model}, {"field", life.field}, {"mermaid", life.mermaid()}});
	piece.details["lives"] = std::move(lives);
	tell(asked, piece, sorted, both, read);
	if(piece.parts.empty()) {
		piece.verdict = Verdict::Unknown;
		piece.line = "No rule says what must hold, so no state can break one";
	}
	return piece;
}

Piece statesAgain(const Question& question, const json& what) {
	Path path = Path::fromJson(what);
	Piece piece;
	piece.seed = path.seed;
	piece.tried = 1;
	const auto rule = std::ranges::find(question.after->rules(), path.rule, &Rule::name);
	if(rule == question.after->rules().end() || rule->says == Rule::Kind::May) {
		piece.line = "The program has no rule \"" + path.rule + "\" that must hold";
		return piece;
	}
	const bool broken = breaks(question.after, path);
	piece.verdict = broken ? Verdict::Broken : Verdict::Sampled;
	piece.line = wordsOf(path) + ": " +
	             (broken ? "then " + path.broken + " breaks " + path.rule : path.rule + " isn't broken this way");
	return piece;
}

} // namespace affresco::evidence
