/// @file
/// An app changed while it runs: who decides, and what follows (affresco/change/Changes.hpp).

#include "Answers.hpp"
#include "Places.hpp"
#include "affresco/change/Changes.hpp"

#include <affresco/contract/Compare.hpp>
#include <affresco/contract/Contract.hpp>
#include <affresco/core/JsonDigest.hpp>

#include <utility>

namespace affresco::change {

using server::RefusalKind;

// In this order: whoever may not decide learns nothing of what there is to decide
json Changes::decide(const server::Viewer& viewer, const json& message) {
	const json id = message.value("id", json());
	if(!viewer.agent.empty())
		return refused(id, RefusalKind::Rule, "An agent never decides on a change: a person does.");
	const std::optional<std::string> author = authorOf(viewer, app());
	if(!author || !repository_.mayReview(*author))
		return refused(id, RefusalKind::Rule, "Your roles don't decide on a change of this app.");
	const std::optional<ProposalInfo> proposal = named(message.value("proposal", json()));
	if(!proposal) return refused(id, RefusalKind::Missing, "There is no such open proposal.");
	const std::string name = "p_" + std::to_string(proposal->id);

	if(const auto why = misshapen(message)) return refused(id, RefusalKind::Shape, *why);

	const json* review = seen(keyOf(*proposal));
	const json saw = message.value("saw", json());
	if(!review || !saw.is_string() || json(hashOf(shownTo(viewer, *review))) != saw)
		return refused(id, RefusalKind::Behind, "This isn't what the proposal would do now: look at it again.",
		               lookAgain(name));
	const Signed decision{.server = program_->server().name,
	                      .proposal = name,
	                      .decision = message["decision"],
	                      .saw = saw,
	                      .words = message.value("words", ""),
	                      .by = viewer.id};
	const json signature = message.value("signature", json());
	if(!signature.is_string() || !keys_.signedBy(decision, signature.get<std::string>()))
		return refused(id, RefusalKind::SignIn, "A decision is signed with a key of whoever takes it.");
	return settle(decision, signature, message, viewer, *author);
}

std::optional<std::string> Changes::misshapen(const json& message) {
	const json what = message.value("decision", json()), words = message.value("words", json(""));
	if(what != "accept" && what != "reject" && what != "sendBack") return "A decision is accept, reject or sendBack.";
	if(!words.is_string() || words.get_ref<const std::string&>().size() > mostWords)
		return "What is said with a decision is a text of at most 4000 bytes.";
	if(what == "sendBack" && words.get_ref<const std::string&>().empty()) return "Say what should be done differently.";
	return std::nullopt;
}

json Changes::settle(const Signed& decision, const std::string& signature, const json& message,
                     const server::Viewer& viewer, const std::string& author) {
	const json id = message.value("id", json());
	const std::optional<ProposalInfo> proposal = named(decision.proposal);
	if(!proposal) return refused(id, RefusalKind::Missing, "There is no such open proposal.");
	const json review = shownTo(viewer, *seen(keyOf(*proposal)));
	if(decision.decision == "reject") {
		repository_.reject(proposal->id, decision.words);
		record(decision, signature, review, "");
		return {{"type", "rejected"}, {"id", id}, {"proposal", decision.proposal}};
	}
	if(decision.decision == "sendBack") {
		record(decision, signature, review, "");
		if(host_.tell)
			host_.tell({{"type", "sentBack"},
			            {"proposal", decision.proposal},
			            {"to", proposal->author},
			            {"words", decision.words}});
		return {{"type", "sentBack"}, {"id", id}, {"proposal", decision.proposal}};
	}
	if(!review.value("fits", true))
		return refused(id, RefusalKind::Rule,
		               "Some records don't fit the new models: its author says what becomes of them first.");

	const json before = app();
	const std::shared_ptr<const server::Program> old = program_;
	const Approval approval{.reviewer = author, .head = proposal->head};
	if(const auto why = repository_.accept(proposal->id, approval)) return refusedAs(id, *why);
	const bool landed = program_->commit() != old->commit();
	record(decision, signature, review, landed ? program_->commit() : "");
	if(!landed) return {{"type", "approved"}, {"id", id}, {"proposal", decision.proposal}}; // others are still to
	tell(before, *old, proposal->message);
	return committed(id, decision.proposal);
}

json Changes::committed(const json& id, const std::string& proposal) const {
	json answer = {{"type", "committed"}, {"id", id}, {"commit", program_->commit()}};
	if(!proposal.empty()) answer["proposal"] = proposal;
	if(host_.version) answer["version"] = host_.version();
	return answer;
}

void Changes::record(const Signed& decision, const std::string& signature, const json& review,
                     const std::string& commit) {
	json kept = {{"proposal", decision.proposal},
	             {"decision", decision.decision},
	             {"saw", decision.saw},
	             {"words", decision.words},
	             {"by", decision.by},
	             {"signature", signature},
	             {"time", host_.now ? host_.now() : 0},
	             {"review", review}};
	if(!commit.empty()) kept["commit"] = commit;
	decisions_.push_back(std::move(kept));
	if(decisions_.size() > mostReviews) decisions_[decisions_.size() - mostReviews - 1].erase("review");
	if(host_.keep) host_.keep("change.decisions", decisions_);
}

void Changes::tell(const json& before, const server::Program& old, const std::string& message) const {
	if(!host_.tell) return;
	const std::vector<contract::Bridge> bridges = contract::bridgesOf(old, *program_);
	for(const auto& [role, definition] : program_->roles()) {
		contract::Contract was;
		if(old.roles().contains(role)) was = contract::contractOf(old, role);
		const contract::Comparison comparison = contract::compare(was, contract::contractOf(*program_, role), bridges);
		if(!comparison.differences.empty())
			host_.tell({{"type", "contract"},
			            {"role", role},
			            {"commit", program_->commit()},
			            {"kind", contract::nameOf(comparison.change)}});
	}
	const json &now = app(), none = json::object();
	const json was = before.value("clients", none), is = now.value("clients", none);
	for(const auto& [client, document] : is.items()) {
		json set = json::object();
		eachPlace(was.value(client, none), document, "",
		          [&](const std::string& at, const json*, const json* value) { set[at] = value ? *value : json(); });
		if(!set.empty())
			host_.tell({{"type", "revision"},
			            {"client", client},
			            {"commit", program_->commit()},
			            {"message", message},
			            {"set", set}});
	}
}

} // namespace affresco::change
