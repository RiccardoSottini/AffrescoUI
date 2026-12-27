/// @file
/// host::PageChannel, over `Module.mirrorPage.channel` (web/live.js).

#include "PageChannel.hpp"

#include <emscripten.h>

#include <functional>
#include <utility>

// clang-format off

/// Whether the page has a connection to speak through.
/// @return 1 if so.
EM_JS(int, affresco_page_channel_offered, (), {
	return typeof Module["mirrorPage"]["channel"] === "function" ? 1 : 0;
});

/// Asks for it. The page answers with a function that sends a text; affresco_page_channel_told() hears the rest.
/// @param number The channel's number.
EM_JS(void, affresco_page_channel_open, (int number), {
	const tell = (message) => {
		if (message === null) return _affresco_page_channel_told(number, 0);
		const text = stringToNewUTF8(message); // on the heap: a home's first message is larger than the stack
		_affresco_page_channel_told(number, text);
		_free(text);
	};
	Module["affrescoPageSend"] = Module["mirrorPage"]["channel"](tell);
});

/// Sends a message, or with nullptr lets the connection go.
/// @param message The message.
EM_JS(void, affresco_page_channel_send, (const char* message), {
	Module["affrescoPageSend"](message ? UTF8ToString(message) : null);
});

/// The runtime functions the code above calls, which the linker must keep.
EM_JS_DEPS(affresco_page_channel, "$UTF8ToString,$stringToNewUTF8,free");

// clang-format on

namespace host {

namespace {

/// The channel the page talks to, and how many there were.
struct Current {
	PageChannel* channel = nullptr; ///< It, or nullptr.
	int number = 0;                 ///< Its number.
};

/// The page's channel.
/// @return It.
Current& current() {
	static Current now;
	return now;
}

} // namespace

bool PageChannel::offered() { return affresco_page_channel_offered() != 0; }

PageChannel::PageChannel(affresco::Executor& executor)
    : executor_(executor), here_(std::make_shared<Here>(Here{.channel = this, .closed = false})),
      number_(++current().number) {
	current().channel = this;
	affresco_page_channel_open(number_);
}

PageChannel::~PageChannel() {
	here_->channel = nullptr;
	if(current().channel != this) return;
	current().channel = nullptr;
	affresco_page_channel_send(nullptr);
}

void PageChannel::send(std::string_view message) {
	if(current().channel == this && !here_->closed) affresco_page_channel_send(std::string(message).c_str());
}

void PageChannel::told(int number, const char* message) {
	PageChannel* const channel = current().channel;
	if(channel == nullptr || channel->number_ != number) return;
	const std::weak_ptr<Here> weak = channel->here_;
	if(message == nullptr) {
		channel->here_->closed = true;
		return channel->executor_.post([weak] {
			if(const auto here = weak.lock(); here && here->channel != nullptr) here->channel->onClosed();
		});
	}
	channel->executor_.post([weak, text = std::string(message)] {
		if(const auto here = weak.lock(); here && here->channel != nullptr) here->channel->onMessage(text);
	});
}

} // namespace host

/// Hears from the page's connection (affresco_page_channel_open()).
/// @param number The channel's number.
/// @param message A message; nullptr when the connection closed.
extern "C" EMSCRIPTEN_KEEPALIVE void affresco_page_channel_told(int number, const char* message) {
	host::PageChannel::told(number, message);
}
