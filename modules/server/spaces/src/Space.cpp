/// @file
/// One space, running (Space.hpp).

#include "Space.hpp"

#include <affresco/core/Sha256.hpp>
#include <affresco/data/Delivery.hpp>
#include <affresco/data/Unit.hpp>

#include <algorithm>
#include <exception>
#include <limits>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::spaces {

using server::Answer;
using server::Refusal;
using server::RefusalKind;

namespace {

constexpr std::int64_t hourMs = 3'600'000; ///< An hour.
constexpr unsigned slotBits = 40;          ///< Where a space's number starts in those of its watches.

} // namespace

Making makingOf(const Whose& whose, const server::Server& shared, const Options& options, std::string commit) {
	Making making{.name = whose.name,
	              .role = whose.role,
	              .with = &shared.program(),
	              .as = {whose.role},
	              .commit = std::move(commit)};
	if(whose.alone()) making.as.assign(options.alone.begin(), options.alone.end());
	return making;
}

/// Hears what a space's server says of itself.
class Space::Ear final : public server::Observer {
public:
	/// Starts one. @param wake Asks for a turn.
	explicit Ear(std::function<void()> wake) : wake_(std::move(wake)) {}
	void ended(const server::Span& span) override {
		if(span.failedAt.is_null()) return;
		++failures;
		last = span.failedAt;
	}
	void queued() override {
		if(wake_) wake_();
	}

	std::size_t failures = 0; ///< How many calls failed since it began, by the fault of its program.
	json last = nullptr;      ///< Where the last one did: Span::failedAt, which quotes nothing.

private:
	std::function<void()> wake_; ///< Asks for a turn.
};

/// The server's grants as a space's program sees them: `kitchen/addPrep` is its `addPrep`.
class Space::Lent final : public server::Grants {
public:
	/// Starts one. @param grants The server's. @param whose Whose the space is.
	Lent(std::shared_ptr<server::Grants> grants, const Whose& whose)
	    : grants_(std::move(grants)), name_(whose.name + "/"), alone_(whose.alone()) {}

	std::shared_ptr<const server::Standing> standing(const std::string& grant, std::int64_t now) override {
		const std::shared_ptr<const server::Standing> outer = grants_->standing(grant, now);
		if(!outer) return nullptr;
		auto made = std::make_shared<server::Standing>(*outer);
		for(server::Link& link : made->links) {
			if(link.when) return nullptr; // it is about some records of the server: none of a space's are among them
			if(alone_ && !link.roles.empty()) link.roles.emplace_back(aloneRole); // who it is of was looked at
			if(!link.may) continue;
			std::set<std::string> own;
			for(const std::string& action : *link.may) {
				if(action == "read") own.insert(action);
				else if(action.starts_with(name_)) own.insert(action.substr(name_.size()));
			}
			link.may = std::move(own);
		}
		return made;
	}
	bool spend(const std::string& grant) override { return grants_->spend(grant); }
	void giveBack(const std::string& grant) override { grants_->giveBack(grant); }
	std::int64_t endings() override { return grants_->endings(); }

private:
	std::shared_ptr<server::Grants> grants_; ///< The server's.
	std::string name_;                       ///< `kitchen/`.
	bool alone_;                             ///< Whether the space is one person's.
};

/// Who watches.
struct Space::Told {
	std::string connection;                          ///< Their connection.
	std::function<void(const server::Change&)> tell; ///< Tells them.
	bool ended = false;                              ///< Whether they were told that it ended.
};

Space::Space(server::Server& shared, const Options& options, Whose whose, const std::filesystem::path& file,
             std::uint64_t slot)
    : shared_(shared), options_(options), whose_(std::move(whose)), slot_(slot),
      store_(std::make_unique<data::Store>(file)), ear_(std::make_shared<Ear>(options.wake)), with_(shared.running()) {
	store_->setClock(options_.clock);
	try {
		kept_ = std::make_unique<Kept>(*store_, options_.limits.versions);
		if(kept_->on() && kept_->head()) run(kept_->head()->files, kept_->head()->hash());
	} catch(const std::exception& error) {
		why_ = error.what();
	}
}

Space::~Space() = default;

std::optional<Refusal> Space::stopped() const {
	Refusal refusal{.kind = RefusalKind::Rule, .message = "The owner has switched this space off.", .rule = "switch"};
	if(kept_ && !kept_->on()) return refusal;
	if(server_) return std::nullopt;
	refusal.kind = RefusalKind::Behind;
	refusal.rule.clear();
	refusal.message = "This space doesn't run: what it says no longer fits the server, and its people can change it.";
	return refusal;
}

Hour& Space::hour() {
	const std::int64_t now = options_.clock() / hourMs;
	if(hour_.number != now) hour_ = {.number = now};
	return hour_;
}

bool Space::spent() {
	const Hour& used = hour();
	return used.runs >= options_.limits.runsPerHour || used.microseconds >= options_.limits.msPerHour * 1000;
}

bool Space::mayChange() {
	Hour& used = hour();
	if(used.changes >= options_.limits.changesPerHour) return false;
	++used.changes;
	return true;
}

void Space::keepWhose(const json& whose) { store_->keep(whoseName, whose); }

json Space::cost() {
	const Hour& used = hour();
	const std::size_t waiting =
	    data::waiting(*store_, std::numeric_limits<std::int64_t>::max(), options_.limits.waiting).size();
	return {{"records", recordsOf(*store_)},
	        {"bytes", bytesOf(*store_)},
	        {"runs", used.runs},
	        {"ms", used.microseconds / 1000},
	        {"failures", ear_->failures},
	        {"failedAt", ear_->last},
	        {"waiting", waiting}};
}

server::Viewer Space::inside(const server::Viewer& viewer) const {
	server::Viewer made = viewer;
	if(whose_.alone()) made.roles.emplace_back(aloneRole);
	return made;
}

server::Viewer Space::acting() const {
	server::Viewer made;
	made.way = "space";
	if(!whose_.alone()) {
		made.id = "space/" + whose_.key;
		made.roles = {whose_.role};
		return made;
	}
	made.id = whose_.person;
	made.names = whose_.names;
	made.roles = shared_.rolesOf({.id = whose_.person, .roles = {}, .way = whose_.way, .names = whose_.names});
	// A role that only a code gives ends with the code, which isn't here to be looked at: work never has it
	std::erase_if(made.roles, [&](const std::string& role) {
		const auto known = shared_.program().roles().find(role);
		return known == shared_.program().roles().end() || known->second.from == "code";
	});
	return asItsPeople(std::move(made));
}

server::Viewer Space::asItsPeople(server::Viewer viewer) const {
	std::erase_if(viewer.roles, [this](const std::string& role) {
		return whose_.alone() ? !options_.alone.contains(role) : role != whose_.role;
	});
	return viewer;
}

void Space::begin(std::shared_ptr<const server::Program> program) {
	server::Environment environment;
	environment.stores.emplace("main", countedRecords(*store_, options_.limits));
	environment.clock = options_.clock;
	environment.ids = options_.ids;
	environment.stopwatch = options_.stopwatch;
	environment.observer = ear_;
	if(options_.grants) environment.grants = std::make_shared<Lent>(options_.grants, whose_);
	environment.outside = [this](const server::Viewer& viewer, const server::Request& request) -> Answer {
		if(server::Beside::names(request.name))
			return Refusal{.kind = RefusalKind::Missing, .message = "A space doesn't reach another."};
		return shared_.call(asItsPeople(viewer), request);
	};
	environment.roles = [this](const server::Viewer& viewer) {
		std::vector<std::string> roles = shared_.rolesOf(viewer);
		if(whose_.alone() && viewer.id == whose_.person) roles.emplace_back(aloneRole);
		return roles;
	};
	auto made = std::make_unique<server::Server>(std::move(program), std::move(environment));
	server::WorksOptions work;
	work.store = store_.get();
	work.clock = options_.clock;
	work.ids = options_.ids;
	work.acting = [this](const server::Definition&) { return inside(acting()); };
	auto works = std::make_unique<server::Works>(*made, std::move(work));
	server_ = std::move(made);
	works_ = std::move(works);
}

void Space::run(const Files& files, const std::string& commit) {
	std::shared_ptr<const server::Program> program =
	    build(files, makingOf(whose_, shared_, options_, commit), options_.limits);
	if(server_) enter([&] { server_->use(std::move(program)); });
	else begin(std::move(program));
	with_ = shared_.running();
	why_.clear();
}

void Space::change(Version version) {
	if(!kept_) throw server::ProgramError({{true, "what this space kept can't be read: " + why_, "", 0, 0, ""}});
	const std::optional<Version> before = kept_->head();
	version = kept_->numbered(std::move(version));
	run(version.files, version.hash());
	try {
		kept_->add(std::move(version));
	} catch(...) { // nothing says what runs now: what was kept runs again
		if(before) run(before->files, before->hash());
		else end({.kind = RefusalKind::Behind, .message = "The space has changed: ask again."});
		throw;
	}
}

void Space::seed(const Files& files) {
	if(!kept_) return;
	const std::string hash = sha256::hex(asJson(files).dump());
	const bool theirs = kept_->head() && kept_->head()->by != "app";
	if(theirs || kept_->seed() == hash) return;
	const Version version{.by = "app", .at = options_.clock(), .about = "The app's own.", .files = files};
	try {
		if(kept_->on()) change(version);
		else kept_->add(kept_->numbered(version));
		kept_->setSeed(hash);
	} catch(const std::exception& error) {
		why_ = error.what();
	}
}

void Space::end(const Refusal& why) {
	works_.reset();
	server_.reset();
	server::Change change;
	change.number = slot_ << slotBits;
	change.ended = why;
	for(const auto& [id, told] : std::exchange(tolds_, {}))
		if(!std::exchange(told->ended, true)) told->tell(change);
}

void Space::setOn(bool on) {
	if(!kept_ || kept_->on() == on) return;
	kept_->setOn(on);
	if(!on) {
		if(const std::optional<Refusal> why = stopped()) end(*why);
		return;
	}
	const std::optional<Version>& head = kept_->head();
	if(!head) return;
	try {
		run(head->files, head->hash());
	} catch(const std::exception& error) {
		why_ = error.what();
	}
}

void Space::enter(const std::function<void()>& act) {
	const std::int64_t from = options_.stopwatch ? options_.stopwatch() : 0;
	++entered_;
	const auto leaving = [&] {
		--entered_;
		if(options_.stopwatch) hour().microseconds += options_.stopwatch() - from;
	};
	try {
		act();
	} catch(...) {
		leaving();
		throw;
	}
	leaving();
	catchUp();
}

Answer Space::within(const std::function<Answer(server::Server&)>& question, bool runs) {
	if(const std::optional<Refusal> refusal = stopped()) return *refusal;
	if(entered_ > 0) return Refusal{.kind = RefusalKind::Failed, .message = "This space is answering already."};
	if(spent()) {
		Refusal refusal{.kind = RefusalKind::Limit,
		                .message = "This space has had its share of the server for this hour."};
		refusal.later = true;
		return refusal;
	}
	if(runs) ++hour().runs;
	Answer answer;
	enter([&] { answer = question(*server_); });
	return answer;
}

Answer Space::watch(const server::Viewer& viewer, const server::Request& request, const std::string& connection,
                    std::function<void(const server::Change&)> told, std::uint64_t& id) {
	std::erase_if(tolds_, [](const auto& one) { return one.second->ended; });
	const auto kept = std::make_shared<Told>(Told{connection, std::move(told)});
	const auto tell = [kept, slot = slot_](const server::Change& change) {
		if(kept->ended) return;
		server::Change numbered = change; // no change of the server's, or of another space's, has this number
		numbered.number |= slot << slotBits;
		kept->ended = change.ended.has_value();
		kept->tell(numbered);
	};
	std::uint64_t own = 0;
	const Answer answer =
	    within([&](server::Server& server) { return server.watch(viewer, request, connection, tell, own); });
	if(!std::holds_alternative<server::Result>(answer)) return answer;
	tolds_[own] = kept;
	id = (slot_ << slotBits) | own;
	return answer;
}

void Space::unwatch(std::uint64_t id) {
	if(id >> slotBits != slot_) return;
	const std::uint64_t own = id & ((std::uint64_t{1} << slotBits) - 1);
	tolds_.erase(own);
	if(server_) server_->unwatch(own);
}

void Space::leave(const std::string& connection) {
	std::erase_if(tolds_, [&](const auto& one) { return one.second->connection == connection; });
	if(server_) server_->leave(connection);
}

bool Space::offers(const server::Viewer& viewer, const std::string& command) {
	return server_ && kept_ && kept_->on() && server_->offers(viewer, command);
}

void Space::moved() {
	moved_ = true;
	catchUp();
}

void Space::catchUp() {
	if(entered_ > 0 || !std::exchange(moved_, false)) return;
	const Version* head = kept_ && kept_->on() && kept_->head() ? &*kept_->head() : nullptr;
	if(head && with_ != shared_.running()) { // what it may name is another's now
		try {
			run(head->files, head->hash());
		} catch(const std::exception& error) {
			why_ = error.what();
			with_ = shared_.running();
			end({.kind = RefusalKind::Behind, .message = "The server has changed: ask again."});
		}
	}
	if(!server_) return;
	++entered_; // who may still watch is looked at now; what they see is read again in the space's own turn
	server_->wrote({});
	--entered_;
	stale_ = !tolds_.empty();
	if(stale_ && options_.wake) options_.wake();
}

void Space::told(const std::string& topic, const json& event, const std::string& id) {
	if(!server_ || entered_ > 0) return;
	std::vector<std::string> listeners;
	for(const server::Definition* worker : server_->program().all("defworker"))
		if(worker->options.value("from", "") == topic) listeners.push_back(worker->name);
	if(listeners.empty()) return;
	const server::Viewer people = acting();
	if(people.roles.empty() || !shared_.hears(people, topic, event)) return;
	const std::string name = id.empty() ? options_.ids() : id;
	if(data::runWithKey(*store_, people.id, "heard/" + name)) return; // it was told twice
	if(data::waiting(*store_, std::numeric_limits<std::int64_t>::max(), options_.limits.waiting).size() +
	       listeners.size() >
	   options_.limits.waiting)
		return; // it hears no more until it has done what waits
	std::vector<data::Message> messages;
	messages.reserve(listeners.size());
	const std::string prefix = name + "/";
	for(const std::string& listener : listeners)
		messages.push_back({.kind = "heard",
		                    .name = listener,
		                    .id = prefix + listener,
		                    .body = event,
		                    .viewer = people.id,
		                    .time = options_.clock(),
		                    .due = options_.clock()});
	data::Unit unit(*store_);
	(void)unit.commit({.command = "hear " + topic, .viewer = people.id, .key = "heard/" + name}, messages);
	if(options_.wake) options_.wake();
}

bool Space::turn() {
	if(!server_ || entered_ > 0 || spent()) return false;
	if(std::exchange(stale_, false)) enter([&] { server_->wrote({"/"}); });
	if(acting().roles.empty()) return false; // nobody is left whom its work could run as
	std::size_t taken = 0;
	enter([&] { taken = works_->turn(options_.limits.turn); });
	hour().runs += taken;
	return taken == options_.limits.turn || stale_;
}

std::optional<std::int64_t> Space::next() {
	if(!server_) return std::nullopt;
	if(spent()) return (options_.clock() / hourMs + 1) * hourMs;
	if(stale_) return options_.clock();
	return acting().roles.empty() ? std::nullopt : works_->next();
}

} // namespace affresco::spaces
