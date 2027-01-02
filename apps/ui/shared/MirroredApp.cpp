/// @file
/// host::MirroredApp: the connection's events given to the app, and the app's to whoever shows it.

#include "MirroredApp.hpp"

#include "MirrorLimits.hpp"

#include <utility>

namespace host {

MirroredApp::MirroredApp(MirrorPage page, MirroredAppEvents events, std::filesystem::path shared)
    : page_(std::move(page)), events_(std::move(events)), shared_(std::move(shared)),
      alive_(std::make_shared<bool>(true)) {
	page_.use = [this](std::unique_ptr<affresco::Channel> channel) { use(std::move(channel)); };
	link_ = std::make_unique<MirrorLink>(page_);
	page_.url.clear(); // the link keeps the secrets, and only until they are used
	page_.ticket.clear();
}

MirroredApp::~MirroredApp() = default;

void MirroredApp::connect() { link_->connect(); }

void MirroredApp::join(const std::string& url) {
	MirrorPage page = page_;
	page.url = url;
	link_ = std::make_unique<MirrorLink>(std::move(page));
	if(shown_) link_->showing();
	link_->connect();
}

void MirroredApp::opened() {
	shown_ = true;
	link_->opened();
}

void MirroredApp::woken() { link_->woken(); }

void MirroredApp::use(std::unique_ptr<affresco::Channel> channel) {
	if(mirror_) return mirror_->reconnect(std::move(channel));
	mirror_ = std::make_unique<affresco::DeviceMirror>(
	    std::move(channel),
	    [this](affresco::Screen& screen) {
		    limitMirrored(screen);
		    if(!page_.silent) static_cast<void>(screen.audio()); // what plays here is the home's to say
		    events_.arrived(screen);
	    },
	    shared_);
	// Outside the connection's own callback, which the next one replaces
	mirror_->onClosed.connect([this] {
		page_.after(0.0, [this, alive = std::weak_ptr<bool>(alive_)] {
			if(!alive.expired()) link_->closed();
		});
	});
	mirror_->onFailed.connect([this](const std::string& why) {
		shown_ = false;
		events_.failed(why);
	});
	mirror_->onNotice.connect([this](const std::string& what) { events_.notice(what); });
	mirror_->onPart.connect([this] {
		if(events_.part) events_.part();
	});
}

} // namespace host
