/// @file
/// pages::PageEngine: the connection of a page's engine, as a channel of its home.

#include "affresco/pages/PageEngine.hpp"

#include <affresco/core/Channel.hpp>

#include <memory>
#include <string_view>
#include <utility>

namespace affresco::pages {

namespace {

/// What the home calls the engine: it has one.
constexpr const char* deviceName = "page";

} // namespace

/// The home's end of the connection.
class PageEngine::Pipe final : public Channel {
public:
	/// Joins it to its owner.
	/// @param owner The owner; outlives this.
	explicit Pipe(PageEngine& owner) : owner_(owner) { owner_.pipe_ = this; }
	/// Tells the page, if it is the home that lets go.
	~Pipe() override {
		if(owner_.pipe_ != this) return;
		owner_.pipe_ = nullptr;
		owner_.tell_({letter, '-'});
	}
	Pipe(const Pipe&) = delete;            ///< Its owner knows it.
	Pipe& operator=(const Pipe&) = delete; ///< Its owner knows it.

	/// Sends a message to the engine.
	/// @param message The message.
	void send(std::string_view message) override {
		if(owner_.pipe_ != this) return;
		std::string text{letter, ':'};
		text += message;
		owner_.tell_(std::move(text));
	}

private:
	PageEngine& owner_; ///< See the constructor.
};

PageEngine::PageEngine(Screen& screen, Tell tell) : tell_(std::move(tell)), home_(screen) { home_.setUseOnly(true); }

PageEngine::~PageEngine() { close(); }

void PageEngine::close() {
	if(pipe_ == nullptr) return;
	pipe_ = nullptr; // nobody is there to be told
	home_.remove(deviceName);
}

bool PageEngine::hear(const std::string& text) {
	const std::string_view rest = std::string_view(text).substr(1);
	if(rest == "+") {
		close();
		home_.add(std::make_unique<Pipe>(*this), deviceName);
		return true;
	}
	if(rest == "-") {
		close();
		return true;
	}
	if(!rest.starts_with(':')) return false;
	if(pipe_ != nullptr) pipe_->onMessage(std::string(rest.substr(1))); // else of a connection that ended
	return true;
}

bool PageEngine::handOver() { return pipe_ != nullptr && home_.continueOn(deviceName) == DeviceAnswer::Sent; }

} // namespace affresco::pages
