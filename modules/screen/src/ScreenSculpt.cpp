/// @file
/// affresco::Screen's sculpt (Screen.hpp, "Sculpt"): a person's gesture on the running app, turned into one revision
/// by `user`, planned where each part is written (format's SculptEdits.hpp) and landed as the person's other revisions
/// are: committed, deny rules holding, or proposed in the Plan mode.

#include "ScreenImpl.hpp"

#include "SculptEdits.hpp"
#include "SculptStyle.hpp"
#include "affresco/format/Wires.hpp"

#include <algorithm>
#include <exception>
#include <optional>

namespace affresco {

namespace {

/// The person's name in the history: what they do in their own app is theirs.
constexpr std::string_view personAuthor = "user";

/// Whether the runtime offers "filter" for a wire from one node to another now (format::Runtime::wireAt()'s offers):
/// the ending part's collection by the address the gesture gives, the kinds as written.
/// @param runtime The runtime.
/// @param to The ending part's address, as the gesture gives it (Collection::address).
/// @return The check, for format::planFilterWire().
format::WireOffered filterOffered(format::Runtime& runtime, const std::string& to) {
	// NOLINTNEXTLINE(bugprone-exception-escape): its body catches everything, and copying `to` happens out here
	return [&runtime, to](const json& from, const json& list) {
		try {
			const std::optional<format::Shape> shape = runtime.shapeOf(to);
			const std::string fromKind = from.value("type", std::string());
			const std::string toKind = list.value("type", std::string());
			return std::ranges::any_of(runtime.wires().offers(nullptr, shape ? &*shape : nullptr, fromKind, toKind),
			                           [](const format::WireOffer& offer) { return offer.behaviour == "filter"; });
		} catch(...) { // no shape or no offer to tell: not offered
			return false;
		}
	};
}

/// What a gesture becomes in a document.
/// @param gesture The gesture.
/// @param documents The document, as built and as versioned.
/// @param runtime The runtime, whose wires say what a wire may do.
/// @return The plan.
format::SculptPlan planOf(const Gesture& gesture, const format::SculptDocuments& documents, format::Runtime& runtime) {
	switch(gesture.kind) {
	case GestureKind::Move:
		if(gesture.addresses.size() != 1) return {.step = format::SculptStep::Refuse, .text = "A move names one part."};
		return format::planMove(documents, gesture.addresses.front(), gesture.toIndex);
	case GestureKind::Tuck:
	case GestureKind::Untuck:
		return format::planTuck(documents, gesture.addresses, gesture.kind == GestureKind::Tuck);
	case GestureKind::Wire:
		if(gesture.wire.behaviour != "filter")
			return {.step = format::SculptStep::Refuse, .text = "A wire can only filter a list by a text for now."};
		return format::planFilterWire(documents, gesture.wire.from, gesture.wire.to,
		                              filterOffered(runtime, gesture.wire.to));
	case GestureKind::Style:
		return format::planStyle(documents, gesture.addresses,
		                         {.backdrop = gesture.style.backdrop,
		                          .elevation = gesture.style.elevation,
		                          .momentum = gesture.style.momentum});
	}
	return {.step = format::SculptStep::Refuse, .text = "Nothing does that gesture."};
}

/// A pick record of a part a request is about: its address and where it is written, when that can be told.
/// @param runtime The runtime.
/// @param address The part's address, as the gesture gave it.
/// @return `{"node", "source"?}`.
json pickOf(const format::Runtime& runtime, const std::string& address) {
	try {
		json source = runtime.source(address);
		source.erase("text"); // where it is written, not the text: the assistant reads it with getSource
		return {{"node", address}, {"source", std::move(source)}};
	} catch(const DocumentError&) { // built by the app and written nowhere: the address is all there is to tell
		return {{"node", address}};
	}
}

} // namespace

SculptResult Screen::sculpt(const Gesture& gesture) {
	vcs::Repository& repository = impl_->repository;
	if(repository.previewing() || repository.previewedCommit())
		return {.outcome = SculptOutcome::Refused, .reason = "Close the change you are looking at to sculpt the app."};
	format::SculptPlan plan = planOf(
	    gesture,
	    {.built = &repository.document(), .source = &repository.sourceDocument(), .liveState = &repository.state()},
	    impl_->runtime);
	if(plan.step == format::SculptStep::Refuse)
		return {.outcome = SculptOutcome::Refused, .reason = std::move(plan.text)};
	if(plan.step == format::SculptStep::Ask) {
		json picks = json::array();
		for(const std::string& part : plan.parts) picks.push_back(pickOf(impl_->runtime, part));
		return {.outcome = SculptOutcome::Ask, .request = std::move(plan.text), .picks = std::move(picks)};
	}
	const json revision = {{"author", personAuthor},
	                       {"message", (gesture.kind == GestureKind::Style ? "Style: " : "Sculpt: ") + plan.text},
	                       {"patch", std::move(plan.patch)}};
	if(repository.mode() == Mode::Plan) { // the person asked to look at every change before it lands
		RevisionResult result = repository.proposeGesture(revision);
		if(result.status == RevisionStatus::Rejected)
			return {.outcome = SculptOutcome::Refused, .reason = std::move(result.error)};
		return {.outcome = SculptOutcome::Landed, .revision = result.revision, .proposal = result.proposal};
	}
	// Not reviewed: the person reviews their own hand edits, as their undo and revert. The deny rules and what no
	// revision may change still hold, and refuse it with their reason. This is the only way a gesture reaches
	// commit(), and sculpt() is reached only from the person's own input (the host's Toolbox and its Wire menu,
	// apps/host/Wiring.cpp): no peer, agent or app action calls it. Marked as a gesture, it never makes the code of
	// the definitions it rewrites the person's: an agent's stays the agent's (Repository::programAuthors()).
	if(std::optional<std::string> error = repository.commitGesture(revision))
		return {.outcome = SculptOutcome::Refused, .reason = std::move(*error)};
	return {.outcome = SculptOutcome::Landed, .revision = repository.head().number};
}

} // namespace affresco
