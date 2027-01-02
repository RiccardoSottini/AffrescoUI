/// @file
/// The evidence of a change, put together from its pieces (Evidence.hpp).

#include "affresco/evidence/Evidence.hpp"

#include "Pieces.hpp"
#include "Viewers.hpp"

#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <utility>

namespace affresco::evidence {

namespace {

/// The verdicts' words, in the order of Verdict.
constexpr std::array<std::string_view, 5> verdictNames = {"proven", "bounded", "sampled", "broken", "unknown"};

/// Reads a verdict. @param name Its word. @return It. @throws DocumentError If there is no such verdict.
Verdict verdictOf(const std::string& name) {
	for(std::size_t i = 0; i < verdictNames.size(); ++i)
		if(verdictNames[i] == name) return static_cast<Verdict>(i);
	throw DocumentError("evidence: \"" + name + "\" is no verdict");
}

/// How a piece is made, and how one failure of it is run again.
struct Maker {
	const char* name;                                  ///< The piece.
	Piece (*make)(const Asked&);                       ///< Makes it.
	Piece (*again)(const Question&, const json& what); ///< Runs a failure again.
};

/// Every piece made here, in the order a review shows them.
constexpr std::array<Maker, 5> makers = {{{"cases", casesPiece, caseAgain},
                                          {"watching", watchingPiece, nullptr},
                                          {"states", statesPiece, statesAgain},
                                          {"replay", replayPiece, replayAgain},
                                          {"twice", twicePiece, twiceAgain}}};

/// The scenarios of the whole app, if there is somebody to play them. @param question The question. @return The piece.
Piece scenariosPiece(const Question& question) {
	if(question.scenarios) return question.scenarios(question);
	Piece piece;
	piece.line = "There are no clients here to play the app's scenarios with";
	return piece;
}

/// Makes a piece; one that throws is unknown. @param name Its name. @param make Makes it. @return It.
template <typename Make> Piece made(const std::string& name, const Make& make) {
	Piece piece;
	try {
		piece = make();
	} catch(const std::exception& error) {
		piece = Piece();
		piece.line = std::string("It couldn't be judged: ") + error.what();
	}
	piece.name = name;
	return piece;
}

} // namespace

std::string_view nameOf(Verdict verdict) noexcept { return verdictNames[static_cast<std::size_t>(verdict)]; }

json Piece::toJson() const {
	json all = json::array();
	for(const Part& part : parts)
		all.push_back({{"name", part.name},
		               {"of", part.of},
		               {"verdict", nameOf(part.verdict)},
		               {"line", part.line},
		               {"read", part.read}});
	return {{"name", name},      {"verdict", nameOf(verdict)}, {"line", line},
	        {"tried", tried},    {"carried", carried},         {"seed", seed},
	        {"again", again},    {"missed", missed},           {"parts", all},
	        {"details", details}};
}

Piece Piece::fromJson(const json& kept) {
	try {
		Piece piece;
		piece.name = kept.at("name").get<std::string>();
		piece.verdict = verdictOf(kept.at("verdict").get<std::string>());
		piece.line = kept.at("line").get<std::string>();
		piece.tried = kept.at("tried").get<std::size_t>();
		piece.carried = kept.at("carried").get<std::size_t>();
		piece.seed = kept.at("seed").get<std::uint64_t>();
		piece.again = kept.at("again").get<std::string>();
		piece.missed = kept.at("missed").get<std::vector<std::string>>();
		piece.details = kept.at("details");
		for(const json& part : kept.at("parts"))
			piece.parts.push_back({part.at("name").get<std::string>(), part.at("of").get<std::string>(),
			                       verdictOf(part.at("verdict").get<std::string>()), part.at("line").get<std::string>(),
			                       part.at("read").get<std::set<std::string>>()});
		return piece;
	} catch(const json::exception& error) {
		throw DocumentError(std::string("evidence: this isn't a piece: ") + error.what());
	}
}

/* What the pieces share */

Asked::Asked(const Question& question) : question_(question), after_(*question.after) {
	if(!question.before) return;
	before_.emplace(*question.before);
	touched_ = touched(*question.before, *question.after);
}

std::set<std::string> Asked::readBy(const std::vector<std::string>& names) const {
	std::set<std::string> read = after_.of(names);
	if(before_) read.merge(before_->of(names));
	return read;
}

std::set<std::string> Asked::readBy(const server::Request& request) const {
	if(!request.name.empty()) {
		std::set<std::string> read = after_.ofCall(request.name);
		if(before_) read.merge(before_->ofCall(request.name));
		return read;
	}
	std::vector<std::string> models; // one record by its id: it may be of any model
	for(const auto& [name, model] : question_.after->models()) models.push_back(name);
	if(question_.before)
		for(const auto& [name, model] : question_.before->models()) models.push_back(name);
	std::set<std::string> read = readBy(models);
	read.merge(after_.ofCall(""));
	return read;
}

bool Asked::alters(const std::set<std::string>& read) const { return !before_ || meet(touched_, read); }

const Piece* Asked::earlier(const std::string& name) const {
	const auto found = std::ranges::find(question_.earlier, name, &Piece::name);
	return found == question_.earlier.end() ? nullptr : &*found;
}

const Part* Asked::carried(const std::string& piece, const std::string& part, const std::string& of,
                           const std::set<std::string>& read) const {
	const Piece* const found = earlier(piece);
	if(!found || alters(read)) return nullptr;
	const auto same = std::ranges::find_if(
	    found->parts, [&](const Part& one) { return one.name == part && one.of == of && !alters(one.read); });
	return same == found->parts.end() ? nullptr : &*same;
}

std::string caseKey(const server::Case& one) {
	const json all = {one.given,
	                  one.at,
	                  viewerJson(one.viewer),
	                  server::nameOf(one.request.verb),
	                  one.request.name,
	                  one.request.node,
	                  one.request.with,
	                  one.request.pull,
	                  one.expect,
	                  one.expects,
	                  one.reason};
	return sha256::hex(all.dump()).substr(0, 16);
}

std::string againLine(const std::string& piece, const json& what) { return piece + " " + what.dump(-1, ' ', true); }

std::string counted(std::size_t count, const std::string& noun) {
	std::string digits = std::to_string(count);
	for(std::size_t at = digits.size(); at > 3; at -= 3) digits.insert(at - 3, ",");
	return digits + " " + noun + (count == 1 ? "" : "s");
}

std::string listed(const std::vector<std::string>& names, const std::string& last) {
	std::string all;
	for(std::size_t i = 0; i < names.size(); ++i)
		all += (i == 0 ? "" : i + 1 == names.size() ? " " + last + " " : ", ") + names[i];
	return all;
}

std::string carriedWords(std::size_t count, std::string_view noun) {
	return count == 0 ? ""
	                  : "; " + (noun.empty() ? std::to_string(count) + " of them" : counted(count, std::string(noun))) +
	                        " carried over: the change touches nothing they read";
}

std::string leftOutWords(std::size_t count, std::string_view noun) {
	return count == 0 ? "" : "; " + counted(count, std::string(noun)) + " left out: there was no time left";
}

json viewerJson(const server::Viewer& viewer) {
	json made = {{"id", viewer.id}, {"roles", viewer.roles}, {"way", viewer.way}, {"names", viewer.names}};
	if(!viewer.agent.empty()) made["agent"] = viewer.agent;
	return made;
}

server::Viewer viewerOf(const json& written) {
	server::Viewer viewer;
	viewer.id = written.at("id").get<std::string>();
	viewer.roles = written.at("roles").get<std::vector<std::string>>();
	viewer.way = written.at("way").get<std::string>();
	viewer.names = written.at("names");
	viewer.agent = written.value("agent", std::string());
	return viewer;
}

/* Everything */

std::vector<Piece> gather(const Question& question) {
	const Asked asked(question);
	const auto wanted = [&](const std::string& name) { return question.only.empty() || question.only.contains(name); };
	std::vector<Piece> pieces;
	for(const Maker& maker : makers)
		if(wanted(maker.name)) pieces.push_back(made(maker.name, [&] { return maker.make(asked); }));
	if(wanted("scenarios")) pieces.push_back(made("scenarios", [&] { return scenariosPiece(question); }));
	return pieces;
}

Piece again(const Question& question, const std::string& line) {
	const std::size_t space = std::min(line.find(' '), line.size());
	const std::string name = line.substr(0, space);
	Piece (*maker)(const Question&, const json&) = nullptr;
	for(const Maker& one : makers)
		if(name == one.name) maker = one.again;
	if(!maker || space == line.size())
		throw DocumentError("this isn't a line that runs a failure again: \"" + name + "\"");
	try {
		Piece piece = maker(question, parseUntrusted(line.substr(space + 1)));
		piece.name = name;
		return piece;
	} catch(const json::exception& error) {
		throw DocumentError(std::string("this isn't a line that runs a failure again: ") + error.what());
	}
}

} // namespace affresco::evidence
