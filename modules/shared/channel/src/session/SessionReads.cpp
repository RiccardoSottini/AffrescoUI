/// @file
/// channel::Session's reads: getDocument, getCatalog, getHistory, diff, exportChanges, render, getEvidence and
/// blame, which change nothing, and the commit details and source a message that carries the document adds.

#include "affresco/channel/Session.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::channel {

namespace {

/// The longest form name (SCREEN_FORMAT.md, "Forms").
constexpr std::size_t maxFormName = 64;

/// Whether a picture may ask for this form: "auto", "full" or a name of at most 64 bytes (a letter or `_`, then
/// letters, digits, `_` and `-`); whether the screen has it is the host's to say.
/// @param name What the peer wrote.
/// @return true if so.
bool isFormName(std::string_view name) {
	const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
	const auto digit = [](char c) { return c >= '0' && c <= '9'; };
	return !name.empty() && name.size() <= maxFormName && letter(name.front()) &&
	       std::ranges::all_of(name, [&](char c) { return letter(c) || digit(c) || c == '-'; });
}

/// An optional integer of a "render" message, checked to be between bounds.
/// @param message The message.
/// @param key Its name.
/// @param low The least it may be.
/// @param high The most it may be.
/// @param fallback Its value when left out or null.
/// @return It.
/// @throws DocumentError If it isn't an integer between them.
int renderOption(const json& message, const char* key, int low, int high, int fallback) {
	const auto found = message.find(key);
	if(found == message.end() || found->is_null()) return fallback;
	const std::string where = std::string("render.") + key;
	const int value = expect::integer(*found, where);
	if(value < low || value > high)
		expect::fail(where, "expected " + std::to_string(low) + " to " + std::to_string(high));
	return value;
}

/// The most bytes of the pick id a "render" message's "sketch" names.
constexpr std::size_t maxSketchId = 64;

/// What a "render" message asks for, checked.
/// @param message The message.
/// @return The request.
/// @throws DocumentError If an option is of the wrong kind or out of bounds.
ImageRequest imageRequest(const json& message) {
	ImageRequest request;
	if(message.contains("proposal") && !message["proposal"].is_null())
		request.proposal = expect::integer(message["proposal"], "render.proposal");
	request.scale = renderOption(message, "scale", 1, ScreenImages::maxScale, 1);
	request.width = renderOption(message, "width", ScreenImages::minWidth, ScreenImages::maxWidth, 0);
	if(message.contains("form") && !message["form"].is_null()) {
		request.form = expect::string(message["form"], "render.form");
		if(!isFormName(request.form)) expect::fail("render.form", R"(expected "auto", "full" or a form's name)");
	}
	if(message.contains("sketch") && !message["sketch"].is_null()) {
		request.sketch = expect::string(message["sketch"], "render.sketch");
		if(request.sketch.empty() || request.sketch.size() > maxSketchId)
			expect::fail("render.sketch",
			             "expected a drawing's pick id, 1 to " + std::to_string(maxSketchId) + " bytes");
	}
	return request;
}

/// Encodes bytes in base64 (RFC 4648, with padding), so binary data fits in a JSON string.
/// @param bytes The bytes.
/// @return The text.
std::string toBase64(std::string_view bytes) {
	static constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string text;
	text.reserve((bytes.size() + 2) / 3 * 4);
	for(std::size_t i = 0; i < bytes.size(); i += 3) {
		const std::size_t left = bytes.size() - i;
		std::uint32_t group = std::uint32_t{static_cast<std::uint8_t>(bytes[i])} << 16;
		if(left > 1) group |= std::uint32_t{static_cast<std::uint8_t>(bytes[i + 1])} << 8;
		if(left > 2) group |= static_cast<std::uint8_t>(bytes[i + 2]);
		text += alphabet[(group >> 18) & 63];
		text += alphabet[(group >> 12) & 63];
		text += left > 1 ? alphabet[(group >> 6) & 63] : '=';
		text += left > 2 ? alphabet[group & 63] : '=';
	}
	return text;
}

/// What a "diff" asks for: a proposal against main's head, or any two commits (default: the previous one
/// against HEAD).
/// @param versions The document's version control.
/// @param message The message.
/// @return The patch.
/// @throws DocumentError If it names neither a proposal nor commits there are.
json diffOf(const VersionControl& versions, const json& message) {
	return message.contains("proposal")
	           ? versions.proposalDiff(expect::integer(message["proposal"], "diff.proposal"))
			   : versions.diff(message.value("from", json("HEAD~1")), message.value("to", json("HEAD")));
}

/// The impact of what a "diff" asks for (VersionControl::impact()): a proposal's, or between two commits.
/// @param versions The document's version control.
/// @param message The message.
/// @return The impact, or null.
json impactOf(const VersionControl& versions, const json& message) {
	if(!message.contains("proposal"))
		return versions.impact(message.value("from", json("HEAD~1")), message.value("to", json("HEAD")));
	for(const ProposalInfo& p : versions.proposals())
		if(json(p.id) == message["proposal"]) return p.impact;
	return nullptr;
}

} // namespace

json Session::commitFor(const CommitInfo& commit, bool limited) {
	json details = toJson(commit);
	if(limited) {
		details.erase("run");
		details.erase("undo");
	}
	return details;
}

json Session::historyOf(const json& message) const {
	const std::vector<CommitInfo> log = versions_.log();
	// Read as a double: a peer's 1e20 converted to an int would be undefined behaviour
	const double limit = message.value("limit", 0.0);
	const std::size_t skip =
	    limit >= 1 && limit < static_cast<double>(log.size()) ? log.size() - static_cast<std::size_t>(limit) : 0;
	const bool limited = versions_.readable(author_).has_value();
	json entries = json::array();
	for(std::size_t i = skip; i < log.size(); ++i) entries.push_back(commitFor(log[i], limited));
	return entries;
}

void Session::addSource(json& message, bool limited) const {
	if(limited) return;
	const json& source = versions_.sourceDocument();
	if(&source != &versions_.document()) message["source"] = source;
}

// getDocument, getCatalog, getHistory, diff, exportChanges, render: reads, which change nothing
bool Session::handleQuery(const Incoming& in) {
	const json& m = in.message;

	if(in.type == "getDocument") {
		sendDocument(in);
	} else if(in.type == "getCatalog") {
		send({{"type", "catalog"}, {"catalog", catalog_ ? catalog_() : json::object()}, {"id", in.id}});
	} else if(in.type == "getHistory") {
		const json entries = historyOf(m);
		send({{"type", "history"}, {"entries", entries}, {"revision", versions_.head().number}, {"id", in.id}});
	} else if(in.type == "diff") {
		const json patch = diffOf(versions_, m);
		json reply = {{"type", "diff"}, {"patch", patch}, {"revision", versions_.head().number}, {"id", in.id}};
		// The layers it touches: a peer whose reads are limited never gets here (readsTooMuch() refused its diff)
		reply["impact"] = impactOf(versions_, m);
		send(reply);
	} else if(in.type == "fileChanges") {
		if(!fileChanges_) expect::fail("fileChanges", "this host can't tell a change's files");
		send({{"type", "fileChanges"}, {"changes", fileChanges_(m)}, {"id", in.id}});
	} else if(in.type == "exportChanges") {
		send({{"type", "changes"},
		      {"changes", versions_.exportChanges(m.value("from", json(0)), m.value("name", "changes"))},
		      {"id", in.id}});
	} else if(in.type == "render") {
		sendImage(in);
	} else if(in.type == "getEvidence") {
		sendEvidence(in);
	} else {
		return false;
	}
	return true;
}

// A read, like the queries: who last changed a node or a value, and when
bool Session::handleBlame(const Incoming& in) {
	if(in.type != "blame") return false;
	const std::string target = expect::string(in.message.value("target", json()), "blame.target");
	send({{"type", "blame"},
	      {"target", target},
	      {"commit", toJson(versions_.blame(target))},
	      {"revision", versions_.head().number},
	      {"id", in.id}});
	return true;
}

void Session::sendDocument(const Incoming& in) {
	const std::optional<json> readable = versions_.readable(author_);
	const CommitInfo head = versions_.head();
	json state = reviewState(readable.has_value(), head.number);
	json reply = {{"type", "document"},
	              {"revision", head.number},
	              {"head", commitFor(head, readable.has_value())},
	              {"document", readable ? *readable : versions_.document()},
	              {"state", readable ? readable->value("state", json::object()) : versions_.state()},
	              {"proposals", std::move(state["proposals"])},
	              {"previewing", std::move(state["previewing"])},
	              {"mode", std::move(state["mode"])},
	              {"grants", std::move(state["grants"])},
	              {"you", author_},
	              {"canReview", versions_.mayReview(author_)},
	              {"id", in.id}};
	for(const char* key : {"runs", "runGrants"})
		if(const auto found = state.find(key); found != state.end()) reply[key] = std::move(*found);
	addSource(reply, readable.has_value());
	if(json collections = collections_ && !readable ? collections_() : json(); !collections.empty())
		reply["collections"] = std::move(collections); // names the data: not for limited reads; none, not said
	if(std::string form = form_ ? form_() : std::string(); !form.empty()) reply["form"] = std::move(form);
	send(reply);
}

void Session::sendImage(const Incoming& in) {
	const json& m = in.message;
	const ImageRequest request = imageRequest(m);
	if(!images_) expect::fail("render", "this host draws no pictures");
	// A picture takes the main thread for tens of milliseconds (a proposal's is built, then main's again): a read,
	// but one that costs as much as a change, so it has the same rate
	if(!pictureRate_.take(TokenBucket::Clock::now())) {
		const std::string what = "too many pictures: at most " + toText(limits_.revisionsPerMinute) + " a minute";
		overLimit(what);
		throw DocumentError(what);
	}

	Image image;
	if(const std::optional<std::string> error = images_->render(request, image)) throw DocumentError(*error);
	send({{"type", "image"},
	      {"format", "png"},
	      {"data", toBase64(image.png)},
	      {"width", image.width},
	      {"height", image.height},
	      {"scale", request.scale},
	      {"proposal", request.proposal ? json(*request.proposal) : json()},
	      {"revision", versions_.head().number},
	      {"id", in.id}});
}

void Session::sendEvidence(const Incoming& in) {
	const json& m = in.message;
	const int proposal = proposalOf(in);
	const int scale =
	    m.contains("scale") && !m["scale"].is_null() ? expect::integer(m["scale"], "getEvidence.scale") : 1;
	if(scale < 1 || scale > ScreenImages::maxScale)
		expect::fail("getEvidence.scale", "expected 1 to " + std::to_string(ScreenImages::maxScale));
	if(!images_) expect::fail("getEvidence", "this host draws no pictures");
	// Two pictures and the scenarios played: at the rate of pictures
	if(!pictureRate_.take(TokenBucket::Clock::now())) {
		const std::string what = "too many pictures: at most " + toText(limits_.revisionsPerMinute) + " a minute";
		overLimit(what);
		throw DocumentError(what);
	}

	Evidence evidence;
	if(const std::optional<std::string> error = images_->evidence(proposal, scale, evidence))
		throw DocumentError(*error);
	const auto picture = [](const Image& image) {
		return json{{"format", "png"}, {"data", toBase64(image.png)}, {"width", image.width}, {"height", image.height}};
	};
	send({{"type", "evidence"},
	      {"proposal", proposal},
	      {"evidence",
	       {{"before", picture(evidence.before)},
	        {"after", picture(evidence.after)},
	        {"region", evidence.region},
	        {"behaviour", evidence.behaviour},
	        {"scenarios", evidence.scenarios},
	        {"texts", evidence.texts}}},
	      {"scale", scale},
	      {"revision", versions_.head().number},
	      {"id", in.id}});
}

} // namespace affresco::channel
