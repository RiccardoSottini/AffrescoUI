/// @file
/// What people ask about spaces themselves: which there are, what one says, and its changes (Parts.hpp).

#include "Parts.hpp"

#include <affresco/core/Sha256.hpp>
#include <affresco/server/Program.hpp>

#include <algorithm>
#include <exception>
#include <optional>
#include <utility>

namespace affresco::spaces {

using server::Answer;
using server::Refusal;
using server::RefusalKind;
using server::Result;

namespace {

constexpr std::size_t aboutBytes = 500; ///< The longest sentence about a change.

/// What was asked isn't of the right shape. @param message Why. @param at Where. @return The refusal.
Refusal shape(std::string message, std::string at) {
	return {.kind = RefusalKind::Shape, .message = std::move(message), .at = std::move(at)};
}

/// A text of what was asked. @param asked It. @param key The key. @return Its text; "" if it has none.
std::string textAt(const json& asked, const char* key) {
	const auto found = asked.find(key);
	return found != asked.end() && found->is_string() ? found->get<std::string>() : "";
}

/// Why a program can't run, for whoever wrote it. @param error What was found. @return The refusal: their own files'
/// names, lines and words, and nothing of the server's but the names it offers them.
Refusal unfit(const std::exception& error) { return shape(error.what(), "files"); }

/// A refusal by the rules of spaces. @param message Why. @param rule What it is called. @return It.
Refusal mayNot(std::string message, std::string rule) {
	return {.kind = RefusalKind::Rule, .message = std::move(message), .rule = std::move(rule)};
}

/// More changes of a space's program than an hour has: each is built, which takes the server's time. @return It.
Refusal tooOften() {
	return {.kind = RefusalKind::Limit, .message = "This space was changed often enough for an hour."};
}

} // namespace

Spaces::Impl::Standing Spaces::Impl::standing(const server::Viewer& viewer) const {
	Standing who{.now = shared.asNow(viewer)};
	if(who.now.id.empty() || who.now.roles.empty()) return who;
	who.whole = who.reads = true;
	if(!viewer.grant.empty()) {
		const auto chain = options.grants ? options.grants->standing(viewer.grant, options.clock()) : nullptr;
		who.reads = chain && chain->allows("read");
		who.whole = chain && std::ranges::none_of(chain->links, [](const server::Link& link) {
			            return link.may.has_value() || link.when.has_value();
		            });
	}
	who.whole = who.whole && who.now.agent.empty();
	const json& permissions = shared.program().server().options.value("permissions", json::object());
	const json reviewers = permissions.is_object() ? permissions.value("reviewers", json::array()) : json::array();
	const auto names = [&](const json& one) {
		return one.is_string() && std::ranges::contains(who.now.roles, one.get<std::string>());
	};
	who.owner = reviewers.is_array() ? std::ranges::any_of(reviewers, names) : names(reviewers);
	return who;
}

Answer Spaces::ask(const server::Viewer& viewer, const json& asked) {
	if(!asked.is_object()) return shape(R"(What is asked is an object: {"do": "list"}.)", "");
	try {
		return impl_->answer(viewer, asked);
	} catch(const std::exception&) { // the disk: what it says isn't for whoever asked
		return Refusal{.kind = RefusalKind::Failed, .message = "The space couldn't be kept: nothing has changed."};
	}
}

Answer Spaces::Impl::answer(const server::Viewer& viewer, const json& asked) {
	const Standing who = standing(viewer);
	if(!who.reads && !who.whole && who.now.roles.empty())
		return Refusal{.kind = RefusalKind::SignIn, .message = "Sign in first."};
	const std::string verb = textAt(asked, "do");
	if(verb == "list") return list(who);
	if(verb == "change") return change(viewer, who, asked);
	const auto found = spaces.find(keyOf(viewer, textAt(asked, "space")));
	const bool theirs = found != spaces.end() && isOf(who.now, found->second->whose());
	if(found == spaces.end() || !who.reads || (!theirs && !who.owner)) return noSuchSpace();
	if(verb == "show") return show(*found->second);
	return decided(*found->second, who, theirs, asked);
}

Answer Spaces::Impl::decided(Space& space, const Standing& who, bool theirs, const json& asked) const {
	const std::string verb = textAt(asked, "do");
	if(!who.whole) return mayNot("Only a person decides about a space, with all their own rights.", "person");
	if(verb == "switch" || verb == "adopt") {
		if(!who.owner) return mayNot("Only whoever reviews the server's changes switches or adopts a space.", "owner");
		return verb == "adopt" ? adopt(space, asked) : switched(space, asked);
	}
	if(!theirs) return mayNot("Only its people change what a space says.", "people");
	if(verb == "accept" || verb == "reject" || verb == "restore") return decide(space, who, asked);
	return shape("A space is asked to list, show, change, accept, reject, restore, switch or adopt.", "do");
}

Answer Spaces::Impl::switched(Space& space, const json& asked) {
	const auto on = asked.find("on");
	if(on == asked.end() || !on->is_boolean()) return shape("Say whether it is on: true or false.", "on");
	space.setOn(on->get<bool>());
	return Result{.value = shortly(space)};
}

json Spaces::Impl::shortly(Space& space) {
	const Whose& whose = space.whose();
	json said = {{"space", whose.key}, {"people", whose.alone() ? whose.person : whose.role}};
	const Kept* kept = space.kept();
	said["on"] = kept && kept->on();
	said["running"] = !space.stopped();
	if(!space.why().empty()) said["why"] = space.why();
	said["version"] = kept && kept->head() ? kept->head()->number : 0;
	if(kept && !kept->proposed().is_null()) said["proposed"] = true;
	return said;
}

Answer Spaces::Impl::list(const Standing& who) {
	json all = json::array();
	for(const auto& [key, space] : spaces) {
		if(!who.reads || (!who.owner && !isOf(who.now, space->whose()))) continue;
		json one = shortly(*space);
		if(who.owner) one["cost"] = space->cost();
		all.push_back(std::move(one));
	}
	return Result{.value = std::move(all)};
}

Answer Spaces::Impl::show(Space& space) {
	json said = shortly(space);
	said["cost"] = space.cost();
	const Kept* kept = space.kept();
	const Version* head = kept && kept->head() ? &*kept->head() : nullptr;
	if(!head) return Result{.value = std::move(said)};
	said["files"] = asJson(head->files);
	said["hash"] = head->hash();
	json versions = json::array();
	for(std::int64_t number = head->number; number >= kept->oldest() && number > 0; --number) {
		const std::optional<Version> version = kept->at(number);
		if(!version) continue;
		versions.push_back({{"version", number}, {"by", version->by}, {"at", version->at}, {"about", version->about}});
	}
	said["versions"] = std::move(versions);
	if(const json proposed = kept->proposed(); !proposed.is_null()) {
		said["proposed"] = proposed;
		said["proposed"]["hash"] = sha256::hex(proposed.dump());
	}
	return Result{.value = std::move(said)};
}

Answer Spaces::Impl::adopt(Space& space, const json& asked) const {
	const Kept* kept = space.kept();
	const std::optional<Version> head = kept ? kept->head() : std::nullopt;
	if(!head) return noSuchSpace();
	const Files& files = head->files;
	const Making making = makingOf(space.whose(), shared, options, "");
	try {
		const auto own = build(files, making, options.limits);
		return Result{.value = adopted(files, textAt(asked, "area"), making, *own)};
	} catch(const server::ProgramError& error) {
		Refusal refusal = unfit(error);
		refusal.at = "area";
		return refusal;
	}
}

Answer Spaces::Impl::land(Space& space, Version version) {
	try {
		space.change(std::move(version));
	} catch(const server::ProgramError& error) {
		return unfit(error);
	} catch(const data::DataError& error) {
		if(error.code() == "io") throw;
		return unfit(error); // its own records don't fit its own models
	}
	return Result{.value = shortly(space)};
}

std::variant<Space*, Refusal> Spaces::Impl::toChange(const server::Viewer& viewer, const Standing& who,
                                                     const std::string& name) {
	const bool agent = !who.now.agent.empty();
	if(!who.whole && (!agent || !who.reads))
		return mayNot("What you hold is a part of somebody's rights: it changes no space.", "grant");
	if(const auto found = spaces.find(keyOf(viewer, name)); found != spaces.end()) {
		if(isOf(who.now, found->second->whose())) return found->second.get();
		return noSuchSpace();
	}
	const bool may = name == aloneName && who.now.hasOneOf({options.alone.begin(), options.alone.end()});
	if(!may || agent) return noSuchSpace();
	return nullptr;
}

bool Spaces::Impl::mayBegin(const std::string& person) {
	constexpr std::size_t people = 10'000;
	const std::int64_t now = options.clock() / 3'600'000;
	if(std::exchange(beginning.hour, now) != now) beginning.tries.clear();
	if(beginning.tries.size() >= people && !beginning.tries.contains(person)) return false;
	return beginning.tries[person]++ < options.limits.changesPerHour;
}

std::variant<Space*, Refusal> Spaces::Impl::begun(const Whose& whose, const Files& files) {
	if(!mayBegin(whose.person)) return tooOften();
	try { // before anything is made for it
		(void)build(files, makingOf(whose, shared, options, ""), options.limits);
	} catch(const server::ProgramError& error) {
		return unfit(error);
	}
	Space* space = open(whose);
	if(!space) return Refusal{.kind = RefusalKind::Limit, .message = "The server has all its spaces."};
	if(!options.kept.empty()) space->keepWhose({{"person", whose.person}, {"way", whose.way}, {"names", whose.names}});
	return space;
}

std::optional<Refusal> Spaces::Impl::unready(Space& space, const json& asked) {
	if(!space.kept()) return mayNot("What this space kept can't be read, so it can't be changed.", "kept");
	if(!space.kept()->on()) return space.stopped();
	if(!space.mayChange()) return tooOften();
	const std::optional<Version>& head = space.kept()->head();
	const auto base = asked.find("base");
	if(base != asked.end() && base->is_number_integer() && *base == (head ? head->number : 0)) return std::nullopt;
	return Refusal{.kind = RefusalKind::Behind,
	               .message = "The space has changed since: look at it again, and say which version you change.",
	               .at = "base"};
}

Answer Spaces::Impl::change(const server::Viewer& viewer, const Standing& who, const json& asked) {
	const std::string name = textAt(asked, "space");
	const std::string about = textAt(asked, "about");
	if(about.empty() || about.size() > aboutBytes) return shape("Say what changes, in a sentence.", "about");
	std::variant<Space*, Refusal> found = toChange(viewer, who, name);
	if(const auto* refusal = std::get_if<Refusal>(&found)) return *refusal;
	Files files;
	try {
		files = filesIn(asked.value("files", json()), options.limits);
	} catch(const server::ProgramError& error) {
		return unfit(error);
	}
	if(!std::get<Space*>(found)) {
		found = begun({.key = keyOf(viewer, name),
		               .name = name,
		               .role = aloneRole,
		               .person = viewer.id,
		               .way = viewer.way,
		               .names = viewer.names},
		              files);
		if(const auto* refusal = std::get_if<Refusal>(&found)) return *refusal;
	}
	Space& space = *std::get<Space*>(found);
	if(const std::optional<Refusal> refusal = unready(space, asked)) return *refusal;
	Version version{.by = viewer.id, .at = options.clock(), .about = about, .files = std::move(files)};
	if(who.now.agent.empty()) return land(space, std::move(version));
	version.by += " through " + who.now.agent;
	return proposed(space, std::move(version));
}

Answer Spaces::Impl::proposed(Space& space, Version version) const {
	try { // so that its people are asked about something that runs
		(void)build(version.files, makingOf(space.whose(), shared, options, ""), options.limits);
	} catch(const server::ProgramError& error) {
		return unfit(error);
	}
	const json proposal = space.kept()->numbered(std::move(version)).toJson();
	space.kept()->propose(proposal);
	return Result{.value = {{"space", space.whose().key}, {"waiting", true}, {"hash", sha256::hex(proposal.dump())}}};
}

Answer Spaces::Impl::restore(Space& space, const Standing& who, const json& asked) const {
	const auto number = asked.find("version");
	if(number == asked.end() || !number->is_number_integer()) return shape("Say which version.", "version");
	const std::optional<Version> version = space.kept()->at(number->get<std::int64_t>());
	if(!version) return shape("That version isn't kept.", "version");
	if(!space.mayChange()) return tooOften();
	return land(space, {.by = who.now.id,
	                    .at = options.clock(),
	                    .about = "Version " + std::to_string(version->number) + " again.",
	                    .files = version->files});
}

Answer Spaces::Impl::decide(Space& space, const Standing& who, const json& asked) const {
	if(const std::optional<Refusal> off = space.stopped(); off && off->rule == "switch") return *off;
	if(!space.kept()) return noSuchSpace();
	if(textAt(asked, "do") == "restore") return restore(space, who, asked);
	const json proposal = space.kept()->proposed();
	if(proposal.is_null() || textAt(asked, "hash") != sha256::hex(proposal.dump()))
		return Refusal{.kind = RefusalKind::Behind, .message = "Something else is proposed now: look at it again."};
	if(textAt(asked, "do") == "reject") {
		space.kept()->propose(nullptr);
		return Result{.value = shortly(space)};
	}
	if(proposal.value("parent", "") != space.kept()->numbered({}).parent)
		return Refusal{.kind = RefusalKind::Behind,
		               .message = "The space has changed since that was proposed: ask for it again."};
	if(!space.mayChange()) return tooOften();
	Files files;
	for(const auto& [name, text] : proposal.at("files").items()) files.emplace(name, text.get<std::string>());
	Answer answer = land(space, {.by = proposal.value("by", "") + ", accepted by " + who.now.id,
	                             .at = options.clock(),
	                             .about = proposal.value("about", ""),
	                             .files = std::move(files)});
	if(!std::holds_alternative<Result>(answer)) return answer;
	space.kept()->propose(nullptr);
	return Result{.value = shortly(space)};
}

} // namespace affresco::spaces
