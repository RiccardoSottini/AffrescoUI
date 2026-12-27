/// @file
/// player::Joining: a link's way to an app that shows, and each thing that can stop it.

#include "Joining.hpp"

#include "HostWords.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/net/DeviceLink.hpp>

#include <cstddef>
#include <utility>

namespace player {

namespace {

using affresco::json;

/// The app's name to show for a computer whose app said none.
constexpr const char* anyApp = "AffrescoUI";
/// The most bytes of a text of the computer's.
constexpr std::size_t mostBytes = 160U;

/// A member of an object that is a text.
/// @param object The object.
/// @param name The member.
/// @return It, or empty.
std::string textOf(const json& object, const char* name) {
	const auto member = object.find(name);
	return member != object.end() && member->is_string() ? member->get<std::string>() : std::string();
}

} // namespace

const char* nameOf(JoinStage stage) noexcept {
	switch(stage) {
	case JoinStage::Connecting:
		return "connecting";
	case JoinStage::Expired:
	case JoinStage::Ended:
		return "expired";
	case JoinStage::NotFound:
		return "notFound";
	case JoinStage::Failed:
		return "failed";
	case JoinStage::NotALink:
		return "notALink";
	case JoinStage::CameraOff:
		return "cameraOff";
	case JoinStage::Lost:
		return "lost";
	case JoinStage::Idle:
	case JoinStage::Open:
		break;
	}
	return "idle";
}

std::string KnownComputer::text() const {
	return json{{"address", address}, {"ticket", ticket}, {"app", app}}.dump(-1, ' ', false,
	                                                                         json::error_handler_t::replace);
}

KnownComputer KnownComputer::read(const std::string& text) {
	const json kept = json::parse(text, nullptr, false);
	if(!kept.is_object()) return {};
	return {textOf(kept, "address"), textOf(kept, "ticket"), textOf(kept, "app")};
}

Joining::Joining(host::MirrorPage network, SecretStore store, std::filesystem::path shared)
    : network_(std::move(network)), store_(std::move(store)), shared_(std::move(shared)),
      known_(KnownComputer::read(store_.read())), attempt_(std::make_shared<int>(0)) {}

Joining::~Joining() = default;

bool Joining::isLink(const std::string& text) {
	return affresco::net::readDeviceLink(text).problem == affresco::net::LinkProblem::None;
}

void Joining::start(const std::string& text) {
	const affresco::net::DeviceLinkText link = affresco::net::readDeviceLink(text);
	if(link.problem != affresco::net::LinkProblem::None) return end(JoinStage::NotALink);
	connect(link.url, {});
}

void Joining::again() {
	if(!known_) return end(JoinStage::Expired);
	connect(known_.address, known_.ticket);
}

void Joining::connect(const std::string& url, const std::string& ticket) {
	stop();
	address_ = url.substr(0, url.find('#'));
	host::MirrorPage page = network_;
	page.url = url;
	page.ticket = ticket;
	page.keepTicket = [this](const std::string& given) {
		if(known_.address != address_) known_.app.clear(); // another computer's
		known_ = {address_, given, std::exchange(known_.app, {})};
		store_.keep(known_.text());
	};
	page.forgetTicket = [this] {
		known_ = {};
		store_.forget();
	};
	page.show = [this](host::MirrorState state) { linked(state); };
	host::MirroredAppEvents events;
	events.arrived = [this](affresco::Screen& screen) { onArrived(screen); };
	events.failed = [this](const std::string& why) {
		later([this, why] { end(JoinStage::Failed, why); }); // outside the app's own callback
	};
	events.notice = [this](const std::string& what) { onNotice(what); };
	events.part = [this] { onPart(); };
	app_ = std::make_unique<host::MirroredApp>(std::move(page), std::move(events), shared_);
	app_->connect();
}

void Joining::forget() {
	stop();
	known_ = {};
	store_.forget();
}

void Joining::stop() {
	++*attempt_;
	shown_ = false;
	app_.reset();
	become(JoinStage::Idle);
}

void Joining::cameraOff() { end(JoinStage::CameraOff); }

void Joining::end(JoinStage stage, const std::string& detail) {
	stop();
	become(stage, detail);
}

void Joining::opened() {
	shown_ = true;
	if(known_ && known_.address == address_) {
		known_.app = host::plainText(app_->mirror()->appName(), mostBytes);
		store_.keep(known_.text());
	}
	app_->opened();
}

void Joining::woken() {
	if(app_) app_->woken();
}

std::string Joining::knownApp() const {
	if(!known_) return {};
	return known_.app.empty() ? anyApp : known_.app;
}

void Joining::linked(host::MirrorState state) {
	switch(state) {
	case host::MirrorState::Connecting:
		return become(JoinStage::Connecting);
	case host::MirrorState::Open:
		return become(JoinStage::Open);
	case host::MirrorState::Lost:
		if(shown_) return become(JoinStage::Lost);
		// Nothing shows yet: the person tries again, rather than have an app open by itself minutes later
		return later([this] { end(JoinStage::NotFound); });
	case host::MirrorState::Expired:
		if(shown_) return become(JoinStage::Ended);
		return later([this] { end(JoinStage::Expired); });
	}
}

void Joining::become(JoinStage stage, const std::string& detail) {
	if(stage == stage_ && detail == detail_) return;
	stage_ = stage;
	detail_ = host::plainText(detail, mostBytes);
	if(onChanged) onChanged();
}

void Joining::later(std::function<void()> task) {
	network_.after(0.0, [weak = std::weak_ptr<int>(attempt_), when = *attempt_, task = std::move(task)] {
		const std::shared_ptr<int> attempt = weak.lock();
		if(attempt && *attempt == when) task();
	});
}

} // namespace player
