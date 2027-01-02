/// @file
/// A server asked in words (Asking.hpp).

#include "affresco/ask/Asking.hpp"

#include "Talk.hpp"

#include <affresco/core/Log.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <exception>
#include <stdexcept>
#include <utility>

namespace affresco::ask {

namespace {

using server::Refusal;
using server::RefusalKind;

constexpr std::int64_t day = 86'400'000; ///< In ms.

/// Reads how long something is kept: `30d`, `12h`, `15m`. @param text The text. @return It in ms, at most 400 days.
/// @throws std::invalid_argument If it isn't one.
std::int64_t keepOf(const std::string& text) {
	std::int64_t count = 0;
	const char* const end = text.data() + text.size();
	const auto read = std::from_chars(text.data(), end, count);
	const char unit = read.ec == std::errc() && read.ptr + 1 == end ? *read.ptr : ' ';
	const std::int64_t one = unit == 'd' ? day : unit == 'h' ? day / 24 : unit == 'm' ? 60'000 : 0;
	if(one == 0 || count <= 0 || count > 400 * (day / one))
		throw std::invalid_argument(R"(:ask :keep is a time such as "30d", "12h" or "15m", at most 400 days)");
	return count * one;
}

/// Reads a bound of `:ask`. @param ask It. @param key The bound. @param otherwise What it is when nothing says.
/// @return It. @throws std::invalid_argument If it isn't a whole number from 1.
std::uint64_t boundOf(const json& ask, const char* key, std::uint64_t otherwise) {
	const auto found = ask.find(key);
	if(found == ask.end()) return otherwise;
	if(!found->is_number_unsigned() || *found == 0U)
		throw std::invalid_argument(":ask :" + std::string(key) + " is a whole number, from 1");
	return found->get<std::uint64_t>();
}

/// Reads a resource's budget. @param resource The resource. @param terms Gets it.
/// @throws std::invalid_argument If it isn't one.
void readBudget(const server::Definition& resource, Terms& terms) {
	const auto budget = resource.options.find("budget");
	if(budget == resource.options.end()) return;
	const json amount = budget->is_object() ? budget->value("day", json()) : json();
	if(!amount.is_number() || amount.get<double>() <= 0 || amount.get<double>() > 1e9)
		throw std::invalid_argument("the budget of " + resource.name + " is {:day 5 :currency EUR}");
	constexpr double millionths = 1e6;
	terms.bounds.costPerDay = static_cast<std::uint64_t>(std::llround(amount.get<double>() * millionths));
	const json currency = budget->value("currency", json(""));
	if(currency.is_string()) terms.currency = currency.get<std::string>();
}

/// A refusal's word in telemetry. @param kind The refusal's. @return It.
telemetry::Refusal counted(RefusalKind kind) {
	switch(kind) {
	case RefusalKind::Shape:
		return telemetry::Refusal::shape;
	case RefusalKind::SignIn:
		return telemetry::Refusal::signIn;
	case RefusalKind::Rule:
		return telemetry::Refusal::rule;
	case RefusalKind::Missing:
		return telemetry::Refusal::missing;
	case RefusalKind::Limit:
		return telemetry::Refusal::limit;
	default:
		return telemetry::Refusal::none;
	}
}

/// Hands an answer to whoever asked, who may be gone. @param reply Takes it. @param said The answer.
void handOver(const std::function<void(Answered)>& reply, Answered said) {
	try {
		reply(std::move(said));
	} catch(const std::exception&) {
		log(LogLevel::Warning, "ask: an answer couldn't be handed over");
	}
}

/// A refusal of the kind `limit` that ends by itself. @param message Its sentence. @return It.
Refusal later(std::string message) {
	Refusal refusal{.kind = RefusalKind::Limit, .message = std::move(message)};
	refusal.later = true;
	return refusal;
}

} // namespace

std::optional<Terms> termsOf(const server::Program& program) {
	const auto ask = program.server().options.find("ask");
	if(ask == program.server().options.end()) return std::nullopt;
	if(!ask->is_object()) throw std::invalid_argument(R"(:ask is {:answers assistant :for [guest] :keep "30d"})");
	Terms terms;
	terms.resource = ask->value("answers", json()).is_string() ? (*ask)["answers"].get<std::string>() : "";
	const server::Definition* resource = program.find("defresource", terms.resource);
	if(!resource || resource->options.value("is", json()) != "model")
		throw std::invalid_argument(":ask :answers names a resource whose :is is model");
	const json roles = ask->value("for", json::array());
	for(const json& role : roles.is_array() ? roles : json::array({roles})) {
		if(!role.is_string() || !program.roles().contains(role.get_ref<const std::string&>()))
			throw std::invalid_argument(":ask :for names the server's roles");
		terms.roles.push_back(role.get<std::string>());
	}
	if(ask->contains("keep")) {
		if(!(*ask)["keep"].is_string()) throw std::invalid_argument(R"(:ask :keep is a time such as "30d")");
		terms.keepMs = keepOf((*ask)["keep"].get_ref<const std::string&>());
	}
	terms.bounds.perMinute = static_cast<std::size_t>(boundOf(*ask, "perMinute", terms.bounds.perMinute));
	terms.bounds.tokensPerDay = boundOf(*ask, "tokensPerDay", terms.bounds.tokensPerDay);
	readBudget(*resource, terms);
	return terms;
}

Asking::Asking(std::shared_ptr<const server::Program> program, AskingOptions options) : options_(std::move(options)) {
	if(!options_.model || !options_.ledger || !options_.server || !options_.clock)
		throw std::invalid_argument("An asking needs a model, a ledger, a server and a clock.");
	use(std::move(program));
	if(!served_->terms) throw std::invalid_argument("The server isn't asked in words: it has no :ask.");
	for(std::size_t i = 0; i < std::max<std::size_t>(options_.threads, 1); ++i)
		threads_.emplace_back([this] { work(); });
}

Asking::~Asking() {
	try {
		stop();
	} catch(...) { // no memory to tell who waits: their connections end with the server
		const std::scoped_lock lock(mutex_);
		stopping_ = true;
		waiting_.clear();
	}
	left_.notify_all();
	for(std::thread& thread : threads_) thread.join();
}

void Asking::stop() {
	std::deque<Waiting> left;
	{
		const std::scoped_lock lock(mutex_);
		stopping_ = true;
		left.swap(waiting_);
		for(const Waiting& one : left) underWay_.erase(one.viewer.id);
	}
	left_.notify_all();
	for(const Waiting& one : left) handOver(one.reply, later("The server is stopping: ask again in a moment."));
}

void Asking::use(std::shared_ptr<const server::Program> program) {
	auto next = std::make_shared<Served>();
	next->terms = termsOf(*program);
	next->program = std::move(program);
	const std::scoped_lock lock(mutex_);
	served_ = std::move(next);
}

std::shared_ptr<const Asking::Served> Asking::served() const {
	const std::scoped_lock lock(mutex_);
	return served_;
}

std::optional<Refusal> Asking::refusal(const Served& served, const server::Viewer& viewer) {
	if(viewer.id.empty()) return Refusal{.kind = RefusalKind::SignIn, .message = "Sign in first."};
	if(!served.terms || !viewer.hasOneOf(served.terms->roles))
		return Refusal{
		    .kind = RefusalKind::Missing, .message = "This server isn't asked in words by you.", .at = "ask"};
	return std::nullopt;
}

void Asking::ask(const server::Viewer& viewer, const Question& question, const std::string& binding,
                 const std::function<void(Answered)>& reply) {
	std::optional<Refusal> no = refusal(*served(), viewer);
	if(!no) {
		const std::scoped_lock lock(mutex_);
		if(stopping_) no = later("The server is stopping: ask again in a moment.");
		else if(underWay_.contains(viewer.id)) no = later("You have asked something already: wait for its answer.");
		else if(waiting_.size() >= options_.waiting) no = later("Too many are asking now: try again in a moment.");
		else {
			underWay_.insert(viewer.id);
			waiting_.push_back({.viewer = viewer, .question = question, .binding = binding, .reply = reply});
		}
	}
	if(no) reply(std::move(*no));
	else left_.notify_one();
}

void Asking::work() {
	while(true) {
		Waiting one;
		{
			std::unique_lock lock(mutex_);
			left_.wait(lock, [this] { return stopping_ || !waiting_.empty(); });
			if(waiting_.empty()) return;
			one = std::move(waiting_.front());
			waiting_.pop_front();
		}
		Answered said = answer(one.viewer, one.question, one.binding);
		{
			const std::scoped_lock lock(mutex_);
			underWay_.erase(one.viewer.id);
		}
		handOver(one.reply, std::move(said));
	}
}

Answered Asking::answer(const server::Viewer& viewer, const Question& question, const std::string& binding) {
	const std::shared_ptr<const Served> served = this->served();
	const auto counts = options_.telemetry && options_.served ? options_.served() : nullptr;
	telemetry::CallStart start;
	start.kind = telemetry::Kind::ask;
	start.binding = telemetry::bindingOf(binding).value_or(telemetry::Binding::inside);
	start.caller = telemetry::parseTraceparent(question.trace);
	if(counts && !viewer.roles.empty()) start.role = counts->vocabulary().role(viewer.roles.front());
	telemetry::Call watched = counts ? options_.telemetry->begin(counts, start) : telemetry::Call();
	Answered reply = [&] -> Answered {
		if(std::optional<Refusal> no = refusal(*served, viewer)) return std::move(*no);
		try {
			return answered(*served, viewer, question, watched);
		} catch(const ModelFailed&) {
			return Refusal{.kind = RefusalKind::Failed,
			               .message = "The assistant can't answer now. Nothing was changed."};
		} catch(const std::exception&) { // what it says may quote a record
			return Refusal{.kind = RefusalKind::Failed, .message = "This couldn't be answered. Nothing was changed."};
		}
	}();
	auto* no = std::get_if<Refusal>(&reply);
	if(!no) {
		watched.finish(telemetry::Outcome::done);
		return reply;
	}
	const bool failed = no->kind == RefusalKind::Failed;
	if(failed) no->trace = watched.trace();
	else watched.refuse(counted(no->kind));
	watched.finish(failed ? telemetry::Outcome::failed : telemetry::Outcome::refused);
	return reply;
}

Answered Asking::answered(const Served& served, const server::Viewer& viewer, const Question& question,
                          telemetry::Call& call) {
	if(!served.terms) throw std::logic_error("refusal() lets nobody through without them");
	const Terms& terms = *served.terms;
	server::Viewer reader = viewer;
	std::erase_if(reader.roles, [&](const std::string& role) { return !std::ranges::contains(terms.roles, role); });
	if(reader.agent.empty()) reader.agent = terms.resource;
	Asked asked;
	asked.at = options_.clock();
	asked.viewer = viewer.id;
	asked.agent = viewer.agent;
	asked.role = reader.roles.front();
	asked.words = question.words;
	asked.picks = question.picks;
	asked.commit = served.program->commit();
	const server::Answer version = options_.server([](server::Server& server) -> server::Answer {
		server::Result result;
		result.version = server.version();
		return result;
	});
	if(const auto* busy = std::get_if<Refusal>(&version)) return *busy;
	asked.version = std::get<server::Result>(version).version;
	options_.ledger->forget(asked.at - terms.keepMs, asked.at);
	if(!options_.ledger->begin(asked, terms.bounds.perMinute)) return later("Too many in a minute: wait a little.");
	const auto end = [&](const std::string& kind, const std::string& message) {
		asked.kind = kind;
		asked.message = message;
		options_.ledger->write(asked);
		call.number(telemetry::Count::tokens, static_cast<std::int64_t>(asked.tokens));
		call.number(telemetry::Count::costMicros, static_cast<std::int64_t>(asked.cost));
	};
	try {
		Answered reply = Talk(*served.program, terms, options_, reader, stopping_).through(question, asked);
		if(const auto* answer = std::get_if<json>(&reply)) end(answer->value("kind", ""), answer->value("message", ""));
		else end("refused", std::get<Refusal>(reply).message);
		return reply;
	} catch(const std::exception&) {
		end("refused", "");
		throw;
	}
}

Answered playedAgain(const Asked& asked, const server::Viewer& viewer,
                     const std::shared_ptr<const server::Program>& program,
                     const std::function<server::Answer(std::function<server::Answer(server::Server&)>)>& server) {
	AskingOptions options;
	options.model = std::make_shared<Again>(asked.said);
	options.ledger = openLedger({}); // in memory: nothing of a replay is kept
	options.server = server;
	options.clock = [at = asked.at] { return at; };
	if(!asked.proposal.empty())
		options.propose = [&](const server::Viewer&, const json&) {
			return json{{"type", "proposed"}, {"proposal", asked.proposal}};
		};
	Asking again(program, std::move(options));
	Question question;
	question.words = asked.words;
	question.picks = asked.picks;
	return again.answer(viewer, question, "");
}

} // namespace affresco::ask
