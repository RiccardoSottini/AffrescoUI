/// @file
/// host::Join: a link's way from the person's words to an app that shows, and each thing that can stop it.

#include "Join.hpp"

#include <affresco/net/DeviceLink.hpp>

#include <stdexcept>
#include <utility>

namespace host {

namespace {

using affresco::json;
using affresco::net::LinkProblem;

/// The state a link that isn't one leads to.
/// @param problem What is wrong with it, not None.
/// @return It.
JoinState stateOf(LinkProblem problem) {
	switch(problem) {
	case LinkProblem::Empty:
		return JoinState::Empty;
	case LinkProblem::NotPrivate:
		return JoinState::NotPrivate;
	case LinkProblem::NoCode:
		return JoinState::NoCode;
	case LinkProblem::None:
	case LinkProblem::NotALink:
		break;
	}
	return JoinState::NotALink;
}

/// What the window's screen calls a state.
/// @param state The state.
/// @return Its name.
const char* nameOf(JoinState state) {
	switch(state) {
	case JoinState::Idle:
		return "idle";
	case JoinState::Empty:
		return "empty";
	case JoinState::NotALink:
		return "notALink";
	case JoinState::NotPrivate:
		return "notPrivate";
	case JoinState::NoCode:
		return "noCode";
	case JoinState::Connecting:
		return "connecting";
	case JoinState::Away:
		return "away";
	case JoinState::Expired:
		return "expired";
	case JoinState::Failed:
		return "failed";
	case JoinState::Open:
		return "open";
	case JoinState::Lost:
		return "lost";
	case JoinState::Ended:
		return "ended";
	}
	return "idle";
}

} // namespace

Join::Join(MirrorPage page, std::function<void(affresco::Screen& screen)> arrived, std::filesystem::path shared)
    : app_(telling(std::move(page)), events(std::move(arrived)), std::move(shared)) {}

MirrorPage Join::telling(MirrorPage page) {
	page.keepTicket = [](const std::string&) {}; // the link holds it: another start needs a new code
	page.forgetTicket = [] {};
	page.show = [this](MirrorState state) { linked(state); };
	return page;
}

MirroredAppEvents Join::events(std::function<void(affresco::Screen& screen)> arrived) {
	MirroredAppEvents events;
	events.arrived = std::move(arrived);
	events.failed = [this](const std::string& why) {
		shown_ = false; // its window has nothing to show any more
		become(JoinState::Failed, why);
	};
	events.notice = [this](const std::string& what) { onNotice(what); };
	events.part = [this] { onPart(); };
	return events;
}

void Join::start(std::string_view link) {
	const affresco::net::DeviceLinkText read = affresco::net::readDeviceLink(link);
	if(read.problem != LinkProblem::None) return become(stateOf(read.problem));
	become(JoinState::Connecting); // said here: an app that shows already isn't told of a first connection
	app_.join(read.url);
}

void Join::opened() {
	shown_ = true;
	app_.opened();
}

void Join::linked(MirrorState state) {
	switch(state) {
	case MirrorState::Connecting:
		return become(JoinState::Connecting);
	case MirrorState::Open:
		return become(JoinState::Open);
	case MirrorState::Lost:
		return become(shown_ ? JoinState::Lost : JoinState::Away);
	case MirrorState::Expired:
		return become(shown_ && state_ != JoinState::Connecting ? JoinState::Ended : JoinState::Expired);
	}
}

void Join::become(JoinState state, std::string why) {
	if(state == state_ && why == why_) return;
	state_ = state;
	why_ = std::move(why);
	onChanged();
}

json Join::status() const { return {{"state", nameOf(state_)}, {"why", why_}}; }

void giveJoinCalls(affresco::Screen& panel, Join& join, std::function<void()> close) {
	const auto answer = [&join] { return join.status().dump(-1, ' ', false, json::error_handler_t::replace); };
	panel.onCall("join.status", [answer](const std::string&) { return answer(); });
	panel.onCall("join.start", [&panel, &join, answer](const std::string& text) {
		if(!panel.personPressing()) throw std::runtime_error("only the person's own click or key joins an app");
		const json arguments = json::parse(text, nullptr, false);
		const json link = arguments.is_object() ? arguments.value("link", json()) : json();
		join.start(link.is_string() ? link.get<std::string>() : std::string());
		return answer();
	});
	panel.onCall("join.close", [close = std::move(close)](const std::string&) {
		close();
		return std::string("null");
	});
}

} // namespace host