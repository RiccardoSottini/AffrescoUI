/// @file
/// An app changed while it is served (Serving.hpp): modules/server/change, joined to the server's home and its
/// bindings.

#include "Parts.hpp"

#include <affresco/change/Changes.hpp>
#include <affresco/core/JsonDigest.hpp>
#include <affresco/evidence/App.hpp>
#include <affresco/evidence/Evidence.hpp>
#include <affresco/evidence/Recorder.hpp>
#include <affresco/server/DeepThread.hpp>
#include <affresco/server/Works.hpp>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace affresco::serving {

namespace {

/// Does one slow thing after another, beside the server.
class Aside {
public:
	Aside() : thread_([this] { live(); }) {}
	~Aside() {
		{
			const std::scoped_lock lock(mutex_);
			over_ = true;
			jobs_.clear();
		}
		woken_.notify_all();
		thread_.join();
	}
	Aside(const Aside&) = delete;
	Aside& operator=(const Aside&) = delete;
	Aside(Aside&&) = delete;
	Aside& operator=(Aside&&) = delete;

	/// Leaves something to do. @param job It. @return false if too much waits.
	bool post(std::function<void()> job) {
		{
			const std::scoped_lock lock(mutex_);
			if(jobs_.size() >= 16) return false;
			jobs_.push_back(std::move(job));
		}
		woken_.notify_all();
		return true;
	}

private:
	/// The thread.
	void live() {
		std::unique_lock lock(mutex_);
		while(true) {
			woken_.wait(lock, [this] { return over_ || !jobs_.empty(); });
			if(over_) return;
			const std::function<void()> job = std::move(jobs_.front());
			jobs_.pop_front();
			lock.unlock();
			job();
			lock.lock();
		}
	}

	std::mutex mutex_;                       ///< Guards the next three.
	std::condition_variable woken_;          ///< Something in them changed.
	std::deque<std::function<void()>> jobs_; ///< What waits.
	bool over_ = false;                      ///< Nothing more is done.
	server::DeepThread thread_;              ///< See live(): programs are run on it.
};

/// Reads a small file of JSON. @param file It. @return Its value, or null if it isn't there or can't be read.
json readJson(const std::filesystem::path& file) {
	const std::ifstream in(file, std::ios::binary);
	if(!in) return nullptr;
	std::ostringstream text;
	text << in.rdbuf();
	const json value = json::parse(text.str(), nullptr, false);
	return value.is_discarded() ? json() : value;
}

/// Writes one, whole or not at all, in a folder that only its owner opens: it may hold what people proposed, and whose
/// keys count. @param file It. @param value What.
void writeJson(const std::filesystem::path& file, const json& value) {
	std::filesystem::create_directories(file.parent_path());
	std::error_code ignored; // where the disk keeps no such thing
	std::filesystem::permissions(file.parent_path(), std::filesystem::perms::owner_all,
	                             std::filesystem::perm_options::replace, ignored);
	const std::filesystem::path next = file.string() + ".next";
	{
		std::ofstream out(next, std::ios::binary | std::ios::trunc);
		out << value.dump(1, '\t', false, json::error_handler_t::replace);
		if(!out.flush()) throw std::runtime_error("can't write " + next.string());
	}
	std::filesystem::rename(next, file);
}

/// Where an app's history is, and what is kept with it. @param infrastructure Where it runs. @return The folder, or
/// empty where several processes share the records: nothing is changed there, so nothing is kept of it.
std::filesystem::path folderOf(const Infrastructure& infrastructure) {
	return infrastructure.store.isShared() ? "" : infrastructure.store.file.string() + ".changes";
}

/// The file of the people's keys. @param infrastructure Where the app runs. @return It.
/// @throws std::runtime_error If nobody decides anything there.
std::filesystem::path keysFile(const Infrastructure& infrastructure) {
	if(infrastructure.store.isShared())
		throw std::runtime_error("nobody needs a key here: the records are in " + infrastructure.store.text() +
		                         ", which several processes share, so the app isn't changed while it runs");
	return folderOf(infrastructure) / "change.keys.json";
}

/// Gathers the evidence for a change (modules/server/evidence), one change after another. What it found out about a
/// version is kept, so that the change after it tries again only what it touches.
class Gathering {
public:
	/// Reads the cases beside an app. @param app Its folder. @param calls The file of its recorded calls, or empty.
	/// @throws std::exception If the cases aren't right.
	Gathering(const std::filesystem::path& app, std::filesystem::path calls)
	    : app_(evidence::readApp(app)), calls_(std::move(calls)) {}

	/// Gathers it. @param asked The change. @return `{name: {"verdict", "says", ...}}`.
	json of(const change::Question& asked) {
		evidence::Question question = evidence::questionOf(app_);
		question.before = asked.before;
		question.after = asked.after;
		question.seed = asked.seed;
		question.budget = {.ms = 1500, .calls = 20'000}; // somebody waits for it
		const std::string was = jsonDigest(asked.before->document());
		for(const auto& [version, pieces] : known_)
			if(version == was) question.earlier = pieces;
		const std::unique_ptr<const evidence::Runs> runs = recorded();
		question.runs = runs.get();
		std::vector<evidence::Piece> pieces = evidence::gather(question);
		json found = json::object();
		for(const evidence::Piece& piece : pieces) {
			json says = piece.toJson();
			says["says"] = piece.name == "replay" ? countsOf(piece) : piece.line;
			if(piece.name == "replay") says.erase("details");
			for(const char* key : {"name", "line", "parts"}) says.erase(key);
			found[piece.name] = std::move(says);
		}
		constexpr std::size_t versions = 8;
		known_.emplace_back(jsonDigest(asked.after->document()), std::move(pieces));
		if(known_.size() > versions) known_.pop_front();
		return found;
	}

private:
	/// Opens the recorded calls, which the server goes on writing. @return They, or nullptr: none can be read.
	[[nodiscard]] std::unique_ptr<const evidence::Runs> recorded() const {
		if(calls_.empty()) return nullptr;
		try {
			return std::make_unique<const evidence::Runs>(calls_);
		} catch(const std::exception&) {
			return nullptr; // the piece says that none was recorded
		}
	}
	/// What the recorded calls say of a change, in numbers only. The piece itself quotes a call, which holds what
	/// somebody asked and was answered: whoever proposes or reviews a change needn't be allowed to read that.
	/// @param piece The piece. @return It, in a sentence.
	static std::string countsOf(const evidence::Piece& piece) {
		const std::size_t other = piece.details.value("other", std::size_t{0});
		const std::size_t same =
		    piece.details.value("same", std::size_t{0}) + piece.details.value("more", std::size_t{0});
		if(piece.tried + piece.carried == 0) return "No call was recorded";
		return "Recorded calls asked again: " + std::to_string(piece.tried) +
		       ". Answered as before: " + std::to_string(same) + ", otherwise: " + std::to_string(other) +
		       ", not judged: " + std::to_string(piece.tried - same - other) +
		       ". Those that read nothing it touches: " + std::to_string(piece.carried) + ".";
	}

	evidence::App app_;           ///< The app's cases.
	std::filesystem::path calls_; ///< Its recorded calls, or empty.
	std::deque<std::pair<std::string, std::vector<evidence::Piece>>>
	    known_; ///< What was found, by the version's digest.
};

/// The app's changes, on the server's thread. What waits there holds it, so it outlives its part if need be.
class Changing : public std::enable_shared_from_this<Changing> {
public:
	/// Goes on from an app's history. @param app The app. @param infrastructure Where it runs.
	Changing(const ServerApp& app, const Infrastructure& infrastructure)
	    : folder_(folderOf(infrastructure)), changes_(change::appOf(app.program->document(), app.clients),
		                                              host(!infrastructure.mayChange(), app.audiences)),
	      unchanged_(!infrastructure.frozen && infrastructure.store.isShared()) {
		if(!infrastructure.mayChange()) return; // its files say what runs
		if(!app.folder.empty())
			gathering_ = std::make_shared<Gathering>(app.folder, infrastructure.recordCalls
			                                                         ? callsFile(infrastructure.store.file)
			                                                         : std::filesystem::path());
		const vcs::Repository::OpenedHistory opened = changes_.openHistory(folder_ / "history");
		if(!opened.memoryOnly.empty())
			throw std::runtime_error("the app's history can't be kept: " + opened.memoryOnly);
		setAside_ = opened.setAside;
	}
	/// The program of its newest version. @return It.
	[[nodiscard]] const std::shared_ptr<const server::Program>& program() const { return changes_.program(); }

	/// Joins what is running. @param running It. @param aside Where evidence is gathered.
	void join(Running& running, const std::shared_ptr<Aside>& aside) {
		home_ = &running.home;
		change_ = running.change;
		links_ = &running.links;
		clock_ = running.clock;
		store_ = &running.store;
		aside_ = aside;
		if(!setAside_.empty())
			running.telemetry.say(telemetry::Level::warn, "The app's files changed: its history starts again.",
			                      {{"setAside", setAside_.string()}}, program()->commit());
		if(unchanged_)
			running.telemetry.say(telemetry::Level::warn,
			                      "The app isn't changed while it runs, though :changes is live: several processes "
			                      "share its records, and a change is one process's. It arrives as a new version.",
			                      json::object(), program()->commit());
		const std::shared_ptr<Changing> held = shared_from_this();
		for(const char* verb : {"propose", "review", "decide"})
			running.links.verbs[verb] = [held](server::Server& server, const server::Viewer& viewer,
			                                   const live::Other& asked,
			                                   const live::Reply& reply) { held->take(server, viewer, asked, reply); };
		running.links.knowsUses = [held](const server::Viewer& viewer, const std::string& client,
		                                 const std::string& hash) { return held->knowsUses(viewer, client, hash); };
		running.links.takesUses = [held](const server::Viewer& viewer, const std::string& client,
		                                 const std::string& hash,
		                                 const json& uses) { return held->takesUses(viewer, client, hash, uses); };
		addOwn(running.links, held);
		running.links.versions = [held](const std::string& commit) { return held->changes_.versionsAt(commit); };
		running.links.used = [held](const server::Viewer& viewer, const std::string& item) {
			if(!held->offers(item)) return;
			for(const std::string& role : viewer.roles)
				held->changes_.uses().called(viewer.id, "over HTTP", role, item, held->clock_());
		};
		running.links.programAt = [held](const std::string& commit) -> std::optional<json> {
			const std::optional<json> app = held->changes_.history().sourceAt(commit);
			if(!app || !app->contains("program")) return std::nullopt;
			return app->at("program");
		};
		running.home.everyMoment([held](server::Server& /*server*/) { // a minute of it is no loss
			if(++held->moments_ % 60 == 0) held->changes_.keepUses();
		});
	}

private:
	/// Gives whoever keeps the app what waits, what was decided and who uses what. @param links Gets them.
	/// @param held This.
	static void addOwn(Links& links, const std::shared_ptr<Changing>& held) {
		links.own["proposals"] = [held](const server::Program& /*program*/, const json& /*arguments*/,
		                                const server::Viewer& viewer) { return held->changes_.waiting(viewer); };
		links.own["decisions"] = [held](const server::Program& /*program*/, const json& arguments,
		                                const server::Viewer& /*viewer*/) {
			const std::vector<json>& all = held->changes_.decisions();
			json rows = json::array();
			for(std::size_t i = all.size(); i > 0 && rows.size() < arguments.value("limit", std::size_t{50}); --i) {
				json row = all[i - 1];
				row["id"] = std::to_string(i);
				for(const char* key : {"review", "signature"}) row.erase(key);
				rows.push_back(std::move(row));
			}
			return rows;
		};
		links.own["clients"] = [held](const server::Program& /*program*/, const json& /*arguments*/,
		                              const server::Viewer& /*viewer*/) { return held->changes_.uses().seen(); };
	}
	/// Lends the server to what a message does, and takes it back.
	class Lent {
	public:
		/// Lends it. @param changing Whom to. @param server It.
		Lent(Changing& changing, server::Server& server) : changing_(changing) { changing_.server_ = &server; }
		~Lent() { changing_.server_ = nullptr; }
		Lent(const Lent&) = delete;
		Lent& operator=(const Lent&) = delete;
		Lent(Lent&&) = delete;
		Lent& operator=(Lent&&) = delete;

	private:
		Changing& changing_; ///< Whom to.
	};

	/// What the changes are handed. What isn't there before join() is reached through this. @param frozen Whether
	/// it refuses them. @param audiences Whom the app's clients are for. @return It.
	change::Host host(bool frozen, const change::Audiences& audiences) {
		change::Host made;
		made.audiences = audiences;
		made.now = [this] { return clock_ ? clock_() : 0; };
		made.use = [this](std::shared_ptr<const server::Program> program) { change_(*server_, std::move(program)); };
		made.keep = [this](const std::string& name, const json& value) {
			if(!folder_.empty()) writeJson(folder_ / (name + ".json"), value);
		};
		made.kept = [this](const std::string& name) {
			return folder_.empty() ? json() : readJson(folder_ / (name + ".json"));
		};
		made.version = [this] { return server_->version(); };
		made.tell = [this](const json& notice) { notices_.push_back(notice); };
		made.records = [this] { return store_; };
		made.inFlight = [this](const server::Program& program) {
			json runs = json::array();
			for(const server::Flight& run : server::inFlight(*store_, program))
				runs.push_back(
				    {{"id", run.id}, {"workflow", run.workflow}, {"finished", run.finished}, {"goesOn", run.goesOn}});
			return runs;
		};
		if(!frozen)
			made.evidence = [this](const change::Question& asked) {
				return gathering_ ? gathering_->of(asked) : json::object();
			};
		made.frozen = frozen;
		return made;
	}

	/// Takes `propose`, `review` or `decide`. @param server The server. @param viewer Who. @param asked What.
	/// @param reply Answers it.
	void take(server::Server& server, const server::Viewer& viewer, const live::Other& asked,
	          const live::Reply& reply) {
		json message = asked.message;
		message["type"] = asked.verb;
		message["id"] = asked.id;
		const server::Viewer now = server.asNow(viewer); // what they were given may have ended, or changed, since
		if(auto refusal = heldBack(now, asked.verb)) {
			(*refusal)["id"] = asked.id;
			return reply(*refusal);
		}
		changes_.readKeys(); // one may have been given beside the server
		change::Turn turn;
		{
			const Lent lent(*this, server);
			turn = changes_.begin(now, message);
		}
		if(!turn.gather) return answer(reply, turn.answer);
		const std::shared_ptr<Aside> aside = aside_.lock();
		const bool left =
		    aside && aside->post([held = shared_from_this(), reply, id = asked.id, turn = std::move(turn)] {
			    const json evidence = turn.gather();
			    const bool finished =
			        held->home_->post([held, reply, finish = turn.finish, evidence](server::Server& now) {
				        const Lent lent(*held, now);
				        held->answer(reply, finish(evidence));
			        });
			    if(!finished) reply(busy(id));
		    });
		if(!left) reply(busy(asked.id));
	}
	/// Whether the grant somebody came with stops them: one only narrows, so whoever holds a part of a person's rights
	/// decides nothing with it, and an agent looks at what it may read, and proposes unless its `:may` leaves `propose`
	/// out. @param now Who, as
	/// server::Server::asNow() says. @param verb What they ask for. @return The refusal, or std::nullopt.
	[[nodiscard]] static std::optional<json> heldBack(const server::Viewer& now, const std::string& verb) {
		if(now.grant.empty()) return std::nullopt;
		const auto refusal = [](const char* kind, const char* message) {
			return json{{"type", "refused"}, {"kind", kind}, {"message", message}};
		};
		if(now.roles.empty()) return refusal("signIn", "What let you in has ended.");
		const bool may = verb == "propose" ? now.proposes : verb == "review";
		if(now.whole || (may && !now.agent.empty() && !now.part)) return std::nullopt;
		return refusal("rule", "What you hold is a part of somebody's rights: it changes no server.");
	}
	/// Answers whoever asked, and then tells everyone else what it did. @param reply The answer's way. @param said It.
	void answer(const live::Reply& reply, const json& said) {
		reply(said);
		for(const json& notice : std::exchange(notices_, {})) tell(notice);
	}
	/// Says that it is too much at once. @param id The message's number. @return The answer.
	static json busy(std::uint64_t id) {
		return {{"type", "refused"},
		        {"id", id},
		        {"kind", "limit"},
		        {"message", "The server is busy: ask again in a moment."}};
	}

	/// Whether the program has the query or the command that somebody asked for. @param item `queries.menu`.
	/// @return Whether it does.
	[[nodiscard]] bool offers(const std::string& item) const {
		const std::size_t dot = item.find('.');
		const std::string name = item.substr(dot + 1);
		return item.starts_with("queries.") ? program()->query(name) != nullptr : program()->command(name) != nullptr;
	}
	/// Notes which list a client says it uses. @param viewer Who it is for. @param client Its name. @param hash The
	/// list's hash. @return Whether the list is known, for each role they have.
	bool knowsUses(const server::Viewer& viewer, const std::string& client, const std::string& hash) {
		return std::ranges::count_if(viewer.roles, [&](const std::string& role) {
			       return changes_.uses().has(viewer.id, client, role, hash, clock_());
		       }) == std::ranges::ssize(viewer.roles);
	}
	/// Takes the list of what a client uses. @param viewer Who it is for. @param client Its name. @param hash The hash
	/// it says the list has. @param uses The list. @return Why it isn't kept, or nothing.
	std::optional<server::Refusal> takesUses(const server::Viewer& viewer, const std::string& client,
	                                         const std::string& hash, const json& uses) {
		for(const std::string& role : viewer.roles)
			if(auto why = changes_.uses().said(viewer.id, client, role, hash, uses, clock_()))
				return server::Refusal{.kind = server::RefusalKind::Shape, .message = std::move(*why), .at = "uses"};
		return std::nullopt;
	}

	/// Tells those it is for. @param notice See change::Host::tell.
	void tell(const json& notice) const {
		if(!links_ || !links_->tell) return;
		links_->tell([&notice](const server::Viewer& viewer, const std::string& client) -> std::optional<json> {
			const std::string type = notice["type"];
			const bool theirs = type == "contract"   ? viewer.hasOneOf({notice["role"].get<std::string>()})
			                    : type == "revision" ? notice["client"] == client
			                                         : !viewer.agent.empty() && notice["to"] == change::agentOf(viewer);
			return theirs ? std::optional(notice) : std::nullopt;
		});
	}

	std::filesystem::path folder_;         ///< The history, and what is kept with it.
	std::filesystem::path setAside_;       ///< Where a history of other files went.
	std::function<std::int64_t()> clock_;  ///< The time, once joined.
	server::Home* home_ = nullptr;         ///< The server's thread, once joined.
	server::Server* server_ = nullptr;     ///< The server, while a message is taken.
	data::Store* store_ = nullptr;         ///< The records, once joined.
	decltype(Running::change) change_;     ///< See Running::change.
	const Links* links_ = nullptr;         ///< See Running::links.
	std::shared_ptr<Gathering> gathering_; ///< The evidence: aside_'s thread only.
	std::weak_ptr<Aside> aside_;           ///< Where evidence is gathered.
	std::vector<json> notices_;            ///< What a message gave to tell.
	int moments_ = 0;                      ///< See join().
	change::Changes changes_;              ///< The changes.
	bool unchanged_ = false;               ///< The infrastructure allows changes, and the store doesn't.
};

/// See changing().
class ChangingPart final : public Part {
public:
	/// Goes on from an app's history. @param app The app; gets the program that runs. @param infrastructure Where it
	/// runs.
	ChangingPart(ServerApp& app, const Infrastructure& infrastructure)
	    : changing_(std::make_shared<Changing>(app, infrastructure)) {
		app.program = changing_->program();
	}
	void join(Running& running) override { changing_->join(running, aside_); }

private:
	std::shared_ptr<Changing> changing_;                       ///< The changes.
	std::shared_ptr<Aside> aside_ = std::make_shared<Aside>(); ///< Gathers evidence.
};

} // namespace

std::optional<std::string> giveKey(const Infrastructure& infrastructure, const std::string& person,
                                   const std::string& key) {
	change::Keys keys = change::Keys::fromJson(readJson(keysFile(infrastructure)));
	if(auto why = keys.add(person, key)) return why;
	writeJson(keysFile(infrastructure), keys.toJson());
	return std::nullopt;
}

bool takeKeyBack(const Infrastructure& infrastructure, const std::string& person, const std::string& key) {
	change::Keys keys = change::Keys::fromJson(readJson(keysFile(infrastructure)));
	if(!keys.remove(person, key)) return false;
	writeJson(keysFile(infrastructure), keys.toJson());
	return true;
}

json keysOf(const Infrastructure& infrastructure) {
	return change::Keys::fromJson(readJson(keysFile(infrastructure))).toJson();
}

std::unique_ptr<Part> changing(ServerApp& app, const Infrastructure& infrastructure) {
	return std::make_unique<ChangingPart>(app, infrastructure);
}

} // namespace affresco::serving
