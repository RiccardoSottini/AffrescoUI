/// @file
/// format::Asks: the requests a screen's own person sends its agents, and their replies.

#include "Asks.hpp"
#include "Engine.hpp"
#include "draw/Sketches.hpp"

#include <algorithm>
#include <chrono>
#include <ranges>
#include <vector>

namespace affresco::format {

namespace {

/// Now, for the ledger.
/// @return Milliseconds since 1970 (UTC), as `$now()` reads them.
std::int64_t millisecondsNow() {
	using namespace std::chrono;
	return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

/// Reads a text a peer sent, cut to a size at a character boundary.
/// @param value The value: anything but a string reads as "".
/// @param most The most bytes.
/// @return The text.
std::string bounded(const json& value, std::size_t most) {
	if(!value.is_string()) return {};
	std::string text = value.get<std::string>();
	if(text.size() <= most) return text;
	std::size_t end = most;
	while(end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) --end; // not inside a character
	text.resize(end);
	return text;
}

/// The request a reply answers.
/// @param reply The reply.
/// @return Its "request", or nullptr if it names none.
const std::string* requestOf(const json& reply) {
	if(!reply.is_object()) return nullptr;
	const auto request = reply.find("request");
	return request == reply.end() || !request->is_string() ? nullptr : &request->get_ref<const std::string&>();
}

/// Whether a reply is the last one: unless it says "done": false.
/// @param reply The reply.
/// @return true if it is.
bool replyDone(const json& reply) {
	const auto done = reply.find("done");
	return done == reply.end() || !done->is_boolean() || done->get<bool>();
}

/// Checks a request's text and options before it is sent.
/// @param text The request in words.
/// @param where The step's place, for errors.
/// @param options The options for the agents, or null.
/// @throws DocumentError If the text is empty or too long, or the options aren't a small object.
void checkRequest(const std::string& text, const std::string& where, const json& options) {
	if(text.find_first_not_of(" \t\r\n") == std::string::npos) fail(where + ".ask", "a request needs some text");
	if(text.size() > Asks::maxAsk)
		fail(where + ".ask",
		     "a request is at most " + std::to_string(Asks::maxAsk) + " bytes, not " + std::to_string(text.size()));
	if(!options.is_null() && !options.is_object()) fail(where + ".options", "expected an object");
	if(!options.is_null() && options.dump().size() > Asks::maxOptions)
		fail(where + ".options", "a request's options are at most " + std::to_string(Asks::maxOptions) + " bytes");
}

/// The picks a request sends, each without its ink, and the one drawing among them.
/// @param picks The records the step named, or null.
/// @param where The step's place, for errors.
/// @param drawn Set to the drawing, with its ink, if one is among them.
/// @return The records to send.
/// @throws DocumentError If more than one is a drawing.
json picksToSend(const json& picks, const std::string& where, json& drawn) {
	json sent = json::array();
	for(const json& pick : picks.is_array() ? picks : json::array()) {
		if(isSketch(pick) && !drawn.is_null()) fail(where + ".picks", "a request carries at most one drawing");
		if(isSketch(pick)) drawn = pick;
		sent.push_back(withoutInk(pick)); // the ink never leaves the engine
	}
	return sent;
}

/// Adds the ids a reply brought that a list doesn't hold yet.
/// @param into The list.
/// @param ids The ids.
void addNew(json& into, const json& ids) {
	for(const json& id : ids)
		if(std::ranges::find(into, id) == into.end()) into.push_back(id);
}

/// Sets a flag for as long as it lives.
class Raised {
public:
	/// Sets the flag.
	/// @param flag The flag; outlives this object.
	explicit Raised(bool& flag) noexcept : flag_(flag) { flag_ = true; }
	Raised(const Raised&) = delete;
	Raised& operator=(const Raised&) = delete;
	Raised(Raised&&) = delete;
	Raised& operator=(Raised&&) = delete;
	/// Clears the flag.
	~Raised() { flag_ = false; }

private:
	bool& flag_; ///< The flag.
};

} // namespace

std::string Asks::send(const std::string& text, const std::string& where, const json& options, const json& attachments,
                       const json& picks) {
	checkRequest(text, where, options);
	json drawn;
	json sent = picksToSend(picks, where, drawn);
	makeRoom();
	Request request;
	request.time = millisecondsNow();
	request.id = "ask-" + std::to_string(request.time) + "-" + std::to_string(++sent_);
	request.text = text;
	for(const ProposalInfo& proposal : engine_.versions.proposals()) request.heads[proposal.id] = proposal.head;
	request.sketch = std::move(drawn);
	requests_.push_back(std::move(request));
	forgetOldSketches();
	engine_.document.markVariableChanged("requests");

	json message = {
	    {"type", "request"}, {"id", requests_.back().id}, {"text", text}, {"from", "user"}, {"source", "screen"}};
	if(options.is_object() && !options.empty()) message["options"] = options; // for the agents, passed on as is
	if(attachments.is_array() && !attachments.empty()) message["attachments"] = attachments;
	if(!sent.empty()) message["picks"] = std::move(sent);
	const std::string id = requests_.back().id;
	relay(std::move(message));
	return id;
}

bool Asks::cancel(const std::string& id) {
	const auto request = std::ranges::find(requests_, id, &Request::id);
	if(request == requests_.end() || (request->state != "sent" && request->state != "working")) return false;
	request->state = "cancelled";
	engine_.document.markVariableChanged("requests");
	relay({{"type", "cancel"}, {"request", id}, {"from", "user"}, {"source", "screen"}});
	return true;
}

void Asks::relay(json message) {
	if(!engine_.window) {
		engine_.owner.onAsk(message);
	} else {
		engine_.scheduler.defer([&engine = engine_, message = std::move(message)] { engine.owner.onAsk(message); });
	}
}

bool Asks::receive(const json& reply) {
	const std::string* named = requestOf(reply);
	if(!named) return false;
	const auto request = std::ranges::find(requests_, *named, &Request::id);
	if(request == requests_.end()) return false;
	if(request->state == "cancelled") return true; // the person stopped it: what comes after is dropped

	const std::string from = bounded(reply.value("from", json()), maxFrom);
	const bool done = replyDone(reply);
	const std::string error = bounded(reply.value("error", json()), maxText);
	const std::string text = bounded(reply.value("text", json()), maxText);
	if(!done && error.empty() && text.empty()) { // "working on it", with nothing to say yet
		request->state = "working";
		engine_.document.markVariableChanged("requests");
		return true;
	}
	json entry = {{"from", from}, {"text", text}, {"time", millisecondsNow()}, {"done", done}};
	if(!error.empty()) entry["error"] = error;
	if(request->replies.size() >= maxReplies) request->replies.erase(request->replies.begin());
	request->replies.push_back(entry);
	request->state = !error.empty() ? "failed" : done ? "answered" : "working";

	json event = entry;
	event["request"] = request->id;
	event["error"] = error;
	event["proposals"] = newProposals(*request, from);
	if(isSketch(request->sketch)) event["drawn"] = drawnFor(*request, event["proposals"]);
	addNew(request->proposals, event["proposals"]);
	engine_.document.markVariableChanged("requests");
	engine_.reconciler.requestStateUpdate();

	if(engine_.window && engine_.owner.hasAction(action)) {
		const Raised replying(replying_);
		const Mirror::CauseScope cause(engine_.mirror, true); // it answers what the person asked
		engine_.owner.runAction(action, engine_.window->root(), event);
	}
	return true;
}

json Asks::list() const {
	json list = json::array();
	for(const Request& request : requests_)
		list.push_back({{"id", request.id},
		                {"text", request.text},
		                {"time", request.time},
		                {"state", request.state},
		                {"replies", request.replies},
		                {"proposals", request.proposals}});
	return list;
}

json Asks::newProposals(Request& request, std::string_view from) const {
	const std::string_view channel = from.substr(0, from.find('/'));
	json found = json::array();
	for(const ProposalInfo& proposal : engine_.versions.proposals()) {
		const std::string_view author = std::string_view(proposal.author).substr(0, proposal.author.find('/'));
		if(channel.empty() || author != channel) continue;
		if(const auto before = request.heads.find(proposal.id);
		   before != request.heads.end() && before->second == proposal.head)
			continue; // as it was when the person asked
		std::string& reported = request.reported[proposal.id];
		if(reported == proposal.head) continue;
		reported = proposal.head;
		found.push_back(proposal.id);
	}
	return found;
}

json Asks::drawnFor(const Request& request, const json& proposals) const {
	json drawn = json::object();
	const std::vector<ProposalInfo> open = engine_.versions.proposals();
	const BuiltTree tree = builtTree(engine_);
	for(const json& id : proposals) {
		const auto proposal = std::ranges::find(open, id.get<int>(), &ProposalInfo::id);
		if(proposal != open.end())
			drawn[std::to_string(proposal->id)] = landed(request.sketch, proposal->touches, tree);
	}
	return drawn;
}

void Asks::forgetOldSketches() {
	std::size_t kept = 0;
	for(Request& request : requests_ | std::views::reverse)
		if(!request.sketch.is_null() && ++kept > maxSketches) request.sketch = nullptr;
}

std::optional<json> Asks::sketchFor(int proposal) const {
	for(const Request& request : requests_ | std::views::reverse)
		if(!request.sketch.is_null() && std::ranges::find(request.proposals, json(proposal)) != request.proposals.end())
			return request.sketch;
	return std::nullopt;
}

std::optional<json> Asks::sketch(std::string_view id) const {
	for(const Request& request : requests_ | std::views::reverse)
		if(!request.sketch.is_null() && request.sketch.value("id", std::string()) == id) return request.sketch;
	return std::nullopt;
}

void Asks::makeRoom() {
	if(requests_.size() < maxRequests) return;
	const auto finished = std::ranges::find_if(requests_, [](const Request& request) {
		return request.state == "answered" || request.state == "failed" || request.state == "cancelled";
	});
	requests_.erase(finished != requests_.end() ? finished : requests_.begin());
}

} // namespace affresco::format
