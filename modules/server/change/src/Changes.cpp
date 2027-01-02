/// @file
/// An app changed while it runs: what is proposed, and what is shown of it (affresco/change/Changes.hpp).

#include "affresco/change/Changes.hpp"

#include "Answers.hpp"
#include "Places.hpp"

#include <affresco/core/JsonDigest.hpp>

#include <algorithm>
#include <exception>
#include <utility>

namespace affresco::change {

using server::RefusalKind;

/// Tells the changes of each version the repository makes the one that runs.
class Changes::Swapping final : public VersionObserver {
public:
	/// Of some changes. @param changes They.
	explicit Swapping(Changes& changes) : changes_(changes) {}
	void documentChanged() override { changes_.swap(); }
	void proposalsChanged() override {}

private:
	Changes& changes_; ///< Whose.
};

std::string hashOf(const json& message) {
	json shown = message;
	for(const char* key : {"type", "id", "saw"}) shown.erase(key);
	return jsonDigest(shown);
}

Changes::Changes(json app, Host host)
    : host_(std::move(host)), repository_(rules_, std::move(app)), swapping_(std::make_unique<Swapping>(*this)) {
	program_ = std::make_shared<const server::Program>(this->app(), repository_.head().id);
	repository_.setObserver(swapping_.get());
	if(!host_.kept) return;
	keys_ = Keys::fromJson(host_.kept("change.keys"));
	uses_ = Uses::fromJson(host_.kept("change.uses"));
	for(const json kept = host_.kept("change.decisions"); const json& decision : kept)
		if(decision.is_object()) decisions_.push_back(decision);
}

Changes::~Changes() { repository_.setObserver(nullptr); }

vcs::Repository::OpenedHistory Changes::openHistory(const std::filesystem::path& folder) {
	repository_.setObserver(nullptr); // nobody runs it yet
	vcs::Repository::OpenedHistory opened = repository_.openHistory(folder);
	program_ = std::make_shared<const server::Program>(app(), repository_.head().id);
	repository_.setObserver(swapping_.get());
	return opened;
}

std::shared_ptr<const std::map<std::string, int>> Changes::versionsAt(const std::string& commit) {
	constexpr std::size_t digits = 64;
	constexpr std::size_t mostKept = 32;
	if(commit == program_->commit()) return program_->versions();
	if(commit.size() != digits) return nullptr; // a short name or HEAD~1 is a person's
	if(const auto found = versions_.find(commit); found != versions_.end()) return found->second;
	std::shared_ptr<const std::map<std::string, int>> versions;
	try {
		if(const std::optional<json> then = repository_.sourceAt(commit))
			versions = server::Program(*then, commit).versions();
	} catch(const std::exception&) { // the app of then no longer builds: nothing says what its records were
		return nullptr;
	}
	if(!versions) return nullptr;
	if(versions_.size() >= mostKept) versions_.erase(versions_.begin());
	return versions_.emplace(commit, std::move(versions)).first->second;
}

void Changes::readKeys() {
	if(host_.kept) keys_ = Keys::fromJson(host_.kept("change.keys"));
}

std::optional<std::string> Changes::addKey(const std::string& person, std::string_view key) {
	if(auto why = keys_.add(person, key)) return why;
	if(host_.keep) host_.keep("change.keys", keys_.toJson());
	return std::nullopt;
}

void Changes::keepUses() const {
	if(host_.keep) host_.keep("change.uses", uses_.toJson());
}

void Changes::swap() {
	const std::string commit = repository_.head().id;
	if(program_->commit() == commit) return;
	auto program = std::make_shared<const server::Program>(app(), commit);
	try {
		if(host_.use) host_.use(program);
	} catch(const DocumentError&) {
		throw;
	} catch(const std::exception& error) {
		throw DocumentError(std::string("the records can't follow: ") + error.what());
	}
	program_ = std::move(program);
}

json Changes::take(const server::Viewer& viewer, const json& message) {
	const Turn turn = begin(viewer, message);
	return turn.gather ? turn.finish(turn.gather()) : turn.answer;
}

Turn Changes::begin(const server::Viewer& viewer, const json& message) {
	const json id = message.is_object() ? message.value("id", json()) : json();
	const std::string type = message.is_object() && message.value("type", json()).is_string() ? message["type"] : "";
	try {
		if(viewer.id.empty()) return {refused(id, RefusalKind::SignIn, "Sign in to change this app."), {}, {}};
		if(host_.frozen)
			return {refused(id, RefusalKind::Rule,
			                "This server doesn't change while it runs: a change arrives as a new version, through its "
			                "infrastructure."),
			        {},
			        {}};
		if(type == "propose") return propose(viewer, message);
		if(type == "review") return show(viewer, message);
		if(type == "decide") return {decide(viewer, message), {}, {}};
		return {refused(id, RefusalKind::Shape, "Expected propose, review or decide."), {}, {}};
	} catch(const DocumentError& error) {
		return {refusedAs(id, error.what()), {}, {}};
	} catch(const json::exception&) { // a value of another type than the message should hold
		return {refused(id, RefusalKind::Shape, "This isn't a message of a change."), {}, {}};
	}
}

json Changes::revisionOf(const std::string& author, const json& message) const {
	const json why = message.value("message", json());
	if(message.contains("revert")) {
		if(message.contains("revision")) throw DocumentError("revision: a message reverts or revises, not both");
		UndoOptions options;
		options.keep = message.value("keep", json::array());
		options.drop = message.value("drop", json::array());
		if(why.is_string()) options.message = why.get<std::string>().substr(0, RevisionLimits::message);
		return repository_.undoRevision(message["revert"], author, options);
	}
	if(!why.is_string() || why.get_ref<const std::string&>().empty() ||
	   why.get_ref<const std::string&>().size() > RevisionLimits::message)
		throw DocumentError("message: say in a sentence what the change is for");
	return {{"author", author}, {"message", why}, {"patch", patchOf(message.value("revision", json()), app())}};
}

Turn Changes::propose(const server::Viewer& viewer, const json& message) {
	const json id = message.value("id", json());
	const std::optional<std::string> author = authorOf(viewer, app());
	if(!author) return {refused(id, RefusalKind::Rule, "Nobody with your roles changes this app."), {}, {}};
	if(message.contains("onto")) return partOf(*author, message);
	const json revision = revisionOf(*author, message);
	const vcs::Repository::Judgement judgement = repository_.judge(revision);
	if(judgement.decision == "deny") return {refusedAs(id, judgement.reason), {}, {}};
	// what lands is a person's to say: an agent's change waits for one, whatever it is allowed
	const bool lands = judgement.decision == "allow" && viewer.agent.empty() && !message.value("wait", false);
	if(lands) return alone(viewer, revision, message);
	if(message.value("check", false)) {
		json after = app();
		after.patch_inplace(revision["patch"]);
		const std::string key = "check:" + jsonDigest(revision) + repository_.head().id;
		return shown(key, after, {{"author", *author}, {"message", revision["message"]}, {"reason", judgement.reason}},
		             id);
	}
	return opened(repository_.propose(revision), id);
}

Turn Changes::partOf(const std::string& author, const json& message) {
	const json id = message.value("id", json());
	const std::optional<ProposalInfo> target = named(message["onto"]);
	if(!target) return {refused(id, RefusalKind::Missing, "There is no such open proposal."), {}, {}};
	if(message.value("check", false))
		return {refused(id, RefusalKind::Shape, "A part of a proposal is added, not checked."), {}, {}};
	const json why = message.value("message", json());
	if(!why.is_string() || why.get_ref<const std::string&>().empty() || message.contains("revert"))
		throw DocumentError("message: say in a sentence what this part is for");
	// its places are looked for in the app as the proposal leaves it
	return opened(repository_.submit({{"author", author},
	                                  {"message", why.get<std::string>().substr(0, RevisionLimits::message)},
	                                  {"patch", patchOf(message.value("revision", json()), appAfter(target->id))},
	                                  {"proposal", target->id}}),
	              id);
}

Turn Changes::opened(const RevisionResult& result, const json& id) {
	if(result.status == RevisionStatus::Rejected) return {refusedAs(id, result.error), {}, {}};
	const std::optional<ProposalInfo> proposal = named("p_" + std::to_string(result.proposal));
	return proposal ? reviewOf(*proposal, id)
	                : Turn{refused(id, RefusalKind::Failed, "The proposal isn't there any more."), {}, {}};
}

Turn Changes::alone(const server::Viewer& viewer, const json& revision, const json& message) {
	const json id = message.value("id", json());
	const std::string key = "own:" + viewer.id + jsonDigest(revision["patch"]) + repository_.head().id;
	if(!message.contains("saw")) {
		json after = app();
		after.patch_inplace(revision["patch"]);
		return shown(key, after, {{"author", revision["author"]}, {"message", revision["message"]}}, id);
	}
	const json* review = seen(key);
	if(!review || !message["saw"].is_string() || json(hashOf(*review)) != message["saw"])
		return {refused(id, RefusalKind::Behind,
		                "This isn't what the change would do now. Send it without saw to be shown it."),
		        {},
		        {}};
	return {land(viewer, revision, json(*review), message), {}, {}};
}

json Changes::land(const server::Viewer& viewer, const json& revision, const json& review, const json& message) {
	const json id = message.value("id", json());
	const Signed decision{.server = program_->server().name,
	                      .proposal = "",
	                      .decision = "commit",
	                      .saw = message["saw"],
	                      .words = revision["message"],
	                      .by = viewer.id};
	const json signature = message.value("signature", json());
	if(!signature.is_string() || !keys_.signedBy(decision, signature.get<std::string>()))
		return refused(id, RefusalKind::SignIn, "A change lands when it is signed with a key of whoever makes it.");
	if(!review.value("fits", true))
		return refused(id, RefusalKind::Rule, "Some records don't fit the new models: say what becomes of them first.");
	const json before = app();
	const std::shared_ptr<const server::Program> old = program_;
	const RevisionResult result = repository_.submit(revision);
	if(result.status != RevisionStatus::Applied) return refusedAs(id, result.error);
	record(decision, signature, review, result.commit);
	tell(before, *old, decision.words);
	return committed(id, "");
}

Turn Changes::show(const server::Viewer& viewer, const json& message) {
	const json id = message.value("id", json());
	if(!authorOf(viewer, app()))
		return {refused(id, RefusalKind::Rule, "Nobody with your roles changes this app."), {}, {}};
	const std::optional<ProposalInfo> proposal = named(message.value("proposal", json()));
	if(!proposal) return {refused(id, RefusalKind::Missing, "There is no such open proposal."), {}, {}};
	return reviewOf(*proposal, id);
}

Turn Changes::reviewOf(const ProposalInfo& proposal, const json& id) {
	json about = {{"proposal", "p_" + std::to_string(proposal.id)},
	              {"author", proposal.author},
	              {"message", proposal.message},
	              {"reason", proposal.reason},
	              {"parts", proposal.parts},
	              {"head", proposal.head}};
	if(!proposal.conflicts.empty()) {
		about["conflicts"] = proposal.conflicts;
		about.update({{"type", "proposed"}, {"id", id}});
		return {std::move(about), {}, {}}; // nothing to accept: its author amends it first
	}
	return shown(keyOf(proposal), appAfter(proposal.id), std::move(about), id);
}

Turn Changes::shown(const std::string& key, const json& after, json about, const json& id) {
	const auto answer = [id](json review) {
		review["saw"] = hashOf(review);
		review["type"] = review.contains("proposal") ? "proposed" : "checked";
		review["id"] = id;
		return review;
	};
	if(const json* review = seen(key)) return {answer(*review), {}, {}};
	json review = compared(after, std::move(about));
	if(!host_.evidence) {
		review["evidence"]["others"] = {{"verdict", "unknown"}, {"says", "nothing else was gathered here"}};
		remember(key, review);
		return {answer(std::move(review)), {}, {}};
	}
	Question question{.before = program_, .after = rules_.program(after), .app = after, .addresses = {}, .seed = 0};
	eachPlaceOf(app(), after,
	            [&](const std::string& at, const json*, const json*) { question.addresses.push_back(at); });
	question.seed = review["evidence"]["access"]["seed"];
	Turn turn;
	turn.gather = [evidence = host_.evidence, question = std::move(question)] {
		try {
			return evidence(question);
		} catch(const std::exception& error) {
			return json{
			    {"others", {{"verdict", "unknown"}, {"says", std::string("gathering it failed: ") + error.what()}}}};
		}
	};
	turn.finish = [this, key, review = std::move(review), answer](const json& evidence) mutable {
		if(evidence.is_object())
			for(const auto& [name, piece] : evidence.items())
				if(name != "access") review["evidence"][name] = piece;
		remember(key, review);
		return answer(std::move(review));
	};
	return turn;
}

json Changes::compared(const json& after, json about) const {
	const std::shared_ptr<const server::Program> now = rules_.program(after);
	const json before = app();
	json changes = json::array();
	eachPlaceOf(before, after, [&](const std::string& at, const json* was, const json* is) {
		changes.push_back({{"at", at}, {"was", was ? *was : json()}, {"is", is ? *is : json()}});
	});
	// The same change makes the same cases, whoever asks and whenever
	const std::uint64_t seed = std::stoull(jsonDigest(changes).substr(7, 12), nullptr, 16);
	const Impact impact = impactOf({.before = before,
	                                .after = after,
	                                .old = *program_,
	                                .now = *now,
	                                .records = host_.records ? host_.records() : nullptr,
	                                .uses = uses_,
	                                .time = host_.now ? host_.now() : 0,
	                                .seed = seed});
	json review = std::move(about);
	review["base"] = repository_.head().id;
	review["changes"] = std::move(changes);
	review["impact"] = impact.layers;
	review["asks"] = impact.asks;
	if(!impact.fits) review["fits"] = false;
	review["evidence"] = {{"access",
	                       {{"verdict", impact.access.verdict},
	                        {"says", impact.access.says},
	                        {"tried", impact.access.tried},
	                        {"seed", impact.access.seed}}}};
	if(host_.inFlight)
		if(json runs = host_.inFlight(*now); !runs.empty()) review["inFlight"] = std::move(runs);
	return review;
}

std::string Changes::keyOf(const ProposalInfo& proposal) {
	return "p_" + std::to_string(proposal.id) + "@" + proposal.head + "@" + proposal.base;
}

json Changes::appAfter(int proposal) const {
	json after = app();
	after.patch_inplace(repository_.proposalDiff(proposal));
	return after;
}

std::optional<ProposalInfo> Changes::named(const json& name) const {
	if(!name.is_string()) return std::nullopt;
	for(ProposalInfo& proposal : repository_.proposals())
		if("p_" + std::to_string(proposal.id) == name.get_ref<const std::string&>()) return std::move(proposal);
	return std::nullopt;
}

json Changes::waiting() const {
	json rows = json::array();
	for(const ProposalInfo& proposal : repository_.proposals()) {
		const json* const review = seen(keyOf(proposal));
		rows.push_back({{"id", "p_" + std::to_string(proposal.id)},
		                {"author", proposal.author},
		                {"message", proposal.message},
		                {"reason", proposal.reason},
		                {"time", proposal.time},
		                {"changes", proposal.changes},
		                {"touches", proposal.touches},
		                {"review", review ? *review : json()}});
	}
	return rows;
}

const json* Changes::seen(const std::string& key) const {
	const auto found = std::ranges::find(reviews_, key, &std::pair<std::string, json>::first);
	return found == reviews_.end() ? nullptr : &found->second;
}

void Changes::remember(const std::string& key, json review) {
	std::erase_if(reviews_, [&](const auto& shown) { return shown.first == key; });
	reviews_.emplace_back(key, std::move(review));
	if(reviews_.size() > 64) reviews_.pop_front();
}

} // namespace affresco::change
