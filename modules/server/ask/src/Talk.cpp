/// @file
/// One asking (Talk.hpp).

#include "Talk.hpp"

#include "affresco/ask/Definitions.hpp"

#include <affresco/contract/Contract.hpp>

#include <algorithm>
#include <optional>
#include <utility>

namespace affresco::ask {

namespace {

using server::Refusal;
using server::RefusalKind;

constexpr int mostFaults = 3;                            ///< Answers of a model that can't be used.
constexpr std::size_t mostData = std::size_t{16} << 10U; ///< The longest thing a look gives, in bytes.
constexpr std::uint64_t leastAnswer = 64;                ///< Tokens below which no answer is worth asking for.

/// Something the engine tells the model. @param text It. @return It, said.
Said told(std::string text) { return {.by = Said::By::Server, .text = std::move(text)}; }

/// What a look found, unless it is too much. @param value It. @return It, said.
Said found(const json& value) {
	std::string text = asData(value);
	if(text.size() > mostData)
		return told("That is too much to give you: look at less of it, with \"pull\" or an argument.");
	return {.by = Said::By::Data, .text = std::move(text)};
}

} // namespace

void Talk::open(const Question& question) {
	const server::Definition& server = program_.server();
	std::string first = howToAnswer(server.name, server.about, options_.looks, keeps(program_, viewer_));
	for(const std::string& role : viewer_.roles)
		if(program_.roles().contains(role))
			first += "\nThe contract of the role " + role + ", all that this person may ask and do:\n" +
			         contract::write(contract::contractOf(program_, role, !viewer_.agent.empty()));
	prompt_.said.push_back(told(std::move(first)));
	if(!question.picks.empty())
		prompt_.said.push_back(
		    found({{"picks", question.picks}, {"about", "The parts of the screen the person pointed at."}}));
	prompt_.said.push_back({.by = Said::By::Asker, .text = question.words});
}

std::variant<std::string, Refusal> Talk::spoken(Asked& asked) {
	const auto later = [](std::string message) {
		Refusal refusal{.kind = RefusalKind::Limit, .message = std::move(message)};
		refusal.later = true;
		return refusal;
	};
	if(stopping_) return later("The server is stopping: ask again in a moment.");
	const Used used = options_.ledger->used(asked.viewer, options_.clock());
	const std::uint64_t needs = used.tokens + prompt_.tokens() + leastAnswer;
	if(needs > terms_.bounds.tokensPerDay) return later("You have asked as much as you may in a day.");
	if(terms_.bounds.costPerDay > 0 && options_.price && used.cost >= terms_.bounds.costPerDay)
		return later("The assistant has answered as much as it may in a day.");
	prompt_.answerTokens = std::min<std::uint64_t>(4096, terms_.bounds.tokensPerDay - needs + leastAnswer);
	Spoken said = options_.model->answer(prompt_);
	if(said.text.size() > Model::mostBytes) throw ModelFailed("The model's answer is too long.");
	const std::uint64_t read = said.tokensIn > 0 ? said.tokensIn : prompt_.tokens();
	const std::uint64_t wrote = said.tokensOut > 0 ? said.tokensOut : said.text.size() / 4;
	asked.tokens += read + wrote;
	if(options_.price)
		asked.cost += static_cast<std::uint64_t>((static_cast<double>(read) * options_.price->in) +
		                                         (static_cast<double>(wrote) * options_.price->out));
	asked.said.push_back(said.text);
	options_.ledger->write(asked);
	return std::move(said.text);
}

Answered Talk::through(const Question& question, Asked& asked) {
	open(question);
	int looks = options_.looks;
	for(int faults = 0; faults < mostFaults;) {
		std::variant<std::string, Refusal> said = spoken(asked);
		if(auto* refusal = std::get_if<Refusal>(&said)) return std::move(*refusal);
		auto& text = std::get<std::string>(said);
		const Step step = readStep(text);
		prompt_.said.push_back({.by = Said::By::Model, .text = std::move(text)});
		if(const auto* look = std::get_if<Look>(&step)) {
			if(looks-- > 0) {
				prompt_.said.push_back(looked(*look));
				continue;
			}
			prompt_.said.push_back(told("No look is left: end now."));
		} else if(const auto* ending = std::get_if<Ending>(&step)) {
			std::variant<json, std::string> end = ended(*ending, asked);
			if(auto* answer = std::get_if<json>(&end)) return std::move(*answer);
			prompt_.said.push_back(told(std::get<std::string>(std::move(end))));
		} else {
			prompt_.said.push_back(told(std::get<std::string>(step)));
		}
		++faults;
	}
	if(drafted_) return wished("The app can't do that yet.", asked);
	throw ModelFailed("The model gave no answer that can be used.");
}

Said Talk::records(const Look& look) {
	server::Request request;
	request.name = look.name;
	request.with = look.with;
	request.pull = look.pull;
	const server::Answer answer =
	    options_.server([&](server::Server& server) { return server.call(viewer_, request); });
	if(const auto* refusal = std::get_if<Refusal>(&answer)) return found({{"refused", refusal->toJson()}});
	const auto& result = std::get<server::Result>(answer);
	return found({{"version", result.version}, {"value", result.value}});
}

Said Talk::looked(const Look& look) {
	const bool reads = keeps(program_, viewer_);
	switch(look.at) {
	case Look::At::Read:
		return records(look);
	case Look::At::Find: {
		json list = json::array();
		for(const Named& one : Definitions(program_, viewer_).find(look.name)) list.push_back(one.toJson());
		return found(list);
	}
	case Look::At::Definition: {
		std::optional<json> one = Definitions(program_, viewer_).one(look.name);
		return one ? found(*one) : told("There is no such definition for this person.");
	}
	case Look::At::Changed: {
		const std::optional<json> before = reads && options_.programAt ? options_.programAt(look.name) : std::nullopt;
		if(!before) return told("There is no such version for this person.");
		return found(changedBetween(*before, program_.document().value("program", json::object())));
	}
	case Look::At::Trace: {
		const std::optional<std::string> sentences = reads && options_.trace ? options_.trace(look.name) : std::nullopt;
		return sentences ? found(*sentences) : told("There is no such trace for this person.");
	}
	}
	return told("There is no such look.");
}

std::variant<json, std::string> Talk::confirmed(const Ending& ending) const {
	const auto command = program_.commands().find(ending.command);
	if(command == program_.commands().end() || !program_.offers(command->second, viewer_.roles))
		return "This person has no command \"" + shown(ending.command) + "\".";
	json with = ending.with;
	if(const auto wrong = server::Server::checkShape(command->second.arguments, with, "with"))
		return "The command can't be given that: " + wrong->message + (wrong->at.empty() ? "" : " (" + wrong->at + ")");
	json answer = {
	    {"kind", "command"}, {"message", ending.message}, {"command", ending.command}, {"with", std::move(with)}};
	for(const std::string& role : viewer_.roles) {
		if(!program_.offers(command->second, {role})) continue;
		const contract::Contract contract = contract::contractOf(program_, role);
		const contract::Command* said = contract.command(ending.command);
		if(!said) continue; // what the person is told of it is derived: the model's words can't flatter it
		answer["about"] = said->about;
		if(said->reads) answer["reads"] = true;
		if(said->undo) answer["undo"] = said->undo->empty() ? json(true) : json(*said->undo);
		if(!said->outside.empty()) answer["outside"] = said->outside;
		break;
	}
	return answer;
}

json Talk::wished(std::string message, Asked& asked) const {
	asked.wanted = true;
	return {{"kind", "words"}, {"message", std::move(message)}, {"kept", terms_.keepMs > 0}};
}

std::variant<json, std::string> Talk::proposed(const Ending& ending, Asked& asked) {
	drafted_ = true;
	if(!options_.propose || ending.set.empty()) return wished("The app can't do that yet.", asked);
	constexpr std::size_t mostQuoted = 500; // of a message of 2,000 bytes at most
	const std::string message =
	    shown(ending.message.substr(0, 1000)) + "\n\nAsked for: " + shown(asked.words.substr(0, mostQuoted));
	const json said = options_.propose(viewer_, {{"message", message}, {"set", ending.set}});
	const std::string type = said.is_object() ? said.value("type", "") : "";
	if(type == "refused") {
		const std::string why = "The change can't be made so.";
		return keeps(program_, viewer_) ? why + " " + said.value("message", "") : why; // it may quote the program
	}
	if(!said.contains("proposal") || !said["proposal"].is_string()) return wished("The app can't do that yet.", asked);
	asked.wanted = true;
	asked.proposal = said["proposal"];
	return json{{"kind", "proposal"},
	            {"proposal", asked.proposal},
	            {"message", "Not yet. I have sent the owner a change that would add it, for them to review."}};
}

std::variant<json, std::string> Talk::ended(const Ending& ending, Asked& asked) {
	switch(ending.kind) {
	case Ending::Kind::Words:
		return json{{"kind", "words"}, {"message", ending.message}};
	case Ending::Kind::Command:
		return confirmed(ending);
	case Ending::Kind::Proposal:
		return proposed(ending, asked);
	case Ending::Kind::Wish:
		return wished(ending.message, asked);
	}
	return std::string("There is no such end.");
}

} // namespace affresco::ask
