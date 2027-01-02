/// @file
/// affresco::Screen's sculpt (Screen.hpp, "Sculpt"): a person's gesture on the running app, turned into one revision
/// by `user`, planned where each part is written (format's SculptEdits.hpp) and landed as the person's other revisions
/// are: committed, deny rules holding, or proposed in the Plan mode.

#include "ScreenImpl.hpp"

#include "SculptEdits.hpp"
#include "SculptStyle.hpp"

#include <cctype>
#include <exception>
#include <optional>

namespace affresco {

namespace {

/// The person's name in the history: what they do in their own app is theirs.
constexpr std::string_view personAuthor = "user";

/// What a gesture becomes in a document.
/// @param gesture The gesture.
/// @param documents The document, as built and as versioned.
/// @return The plan.
format::SculptPlan planOf(const Gesture& gesture, const format::SculptDocuments& documents) {
	switch(gesture.kind) {
	case GestureKind::Move:
		if(gesture.addresses.size() != 1) return {.step = format::SculptStep::Refuse, .text = "A move names one part."};
		return format::planMove(documents, gesture.addresses.front(), gesture.toIndex, gesture.into);
	case GestureKind::Remove:
		return format::planRemove(documents, gesture.addresses);
	case GestureKind::Place:
	case GestureKind::Resize: {
		if(gesture.addresses.size() != 1)
			return {.step = format::SculptStep::Refuse, .text = "A gesture places or resizes one part."};
		const GestureBox& box = gesture.box;
		const format::SculptBox inParent{.left = box.left,
		                                 .top = box.top,
		                                 .width = box.width,
		                                 .height = box.height,
		                                 .parentWidth = box.parentWidth,
		                                 .parentHeight = box.parentHeight};
		if(gesture.kind == GestureKind::Place) return format::planPlace(documents, gesture.addresses.front(), inParent);
		return format::planResize(documents, gesture.addresses.front(), inParent, box.changesWidth, box.changesHeight);
	}
	case GestureKind::Tuck:
	case GestureKind::Untuck:
		return format::planTuck(documents, gesture.addresses, gesture.kind == GestureKind::Tuck);
	case GestureKind::Style:
		return format::planStyle(documents, gesture.addresses,
		                         {.backdrop = gesture.style.backdrop,
		                          .elevation = gesture.style.elevation,
		                          .momentum = gesture.style.momentum,
		                          .keys = gesture.style.keys,
		                          .reset = gesture.style.reset});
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
	format::SculptPlan plan =
	    planOf(gesture, {.built = &repository.document(), .source = &repository.sourceDocument()});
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
	// revision may change still hold, and refuse it with their reason. This is the only way a gesture reaches commit(),
	// and sculpt() is reached only from the person's own input (the host's Toolbox): no peer, agent or app action calls
	// it. Marked as a gesture, it never makes the code of the definitions it rewrites the person's: an agent's stays
	// the agent's (Repository::programAuthors()).
	if(std::optional<std::string> error = repository.commitGesture(revision))
		return {.outcome = SculptOutcome::Refused, .reason = std::move(*error)};
	return {.outcome = SculptOutcome::Landed, .revision = repository.head().number};
}

std::optional<SculptResult> Screen::sculptRow(Panel& row, const Panel* before, const Panel* after, bool remove) {
	const vcs::Repository& repository = impl_->repository;
	if(repository.previewing() || repository.previewedCommit())
		return SculptResult{.outcome = SculptOutcome::Refused,
		                    .reason = "Close the change you are looking at to sculpt the app."};
	format::RowSculpt made = impl_->runtime.sculptRow(row, before, after, remove);
	if(!made.row) return std::nullopt;
	if(made.written) return SculptResult{.outcome = SculptOutcome::Landed, .request = "Sculpt: " + made.text};
	if(!made.ask) return SculptResult{.outcome = SculptOutcome::Refused, .reason = std::move(made.text)};
	if(!made.text.empty()) made.text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(made.text[0])));
	json picks = json::array();
	if(const json record = impl_->runtime.describePart(row); record.is_object()) picks.push_back(record);
	return SculptResult{.outcome = SculptOutcome::Ask, .request = std::move(made.text), .picks = std::move(picks)};
}

SculptReach Screen::sculptReach(std::string_view address) const {
	const format::SculptReach reach = format::sculptReach(impl_->repository.document(), address);
	return {.name = reach.name,
	        .kind = reach.kind,
	        .holds = reach.holds,
	        .width = reach.width,
	        .height = reach.height,
	        .placed = reach.placed};
}

} // namespace affresco
