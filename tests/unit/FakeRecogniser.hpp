#pragma once

/// @file
/// A recogniser for tests: it says what a test has it say, and opens no microphone.

#include <affresco/core/Speech.hpp>

#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace affresco::test {

/// A recogniser that hears what a test gives it, and remembers what it was asked.
class FakeRecogniser final : public speech::Recogniser {
public:
	/// What the test and the recogniser's session share.
	struct Heard {
		bool on = false;             ///< The microphone is on.
		bool slow = false;           ///< Once stopped, it doesn't go off: a session to be destroyed.
		bool stopping = false;       ///< A session was stopped, and hasn't said yet that the microphone is off.
		int stops = 0;               ///< How often a session was stopped.
		std::string language;        ///< The last language asked for.
		speech::Handlers handlers{}; ///< The last session's.

		/// Says that the microphone is off, if a session was stopped since: what an engine does a moment later.
		void tell() {
			if(!std::exchange(stopping, false) || slow) return;
			on = false;
			if(handlers.off) handlers.off();
		}
	};

	[[nodiscard]] std::optional<speech::Problem> problem() const override { return trouble; }
	[[nodiscard]] std::unique_ptr<speech::Session> listen(speech::Request request, speech::Handlers handlers) override {
		++sessions;
		heard->on = true;
		heard->language = std::move(request.language);
		heard->handlers = std::move(handlers);
		return std::make_unique<FakeSession>(heard);
	}

	std::optional<speech::Problem> trouble{};                 ///< What problem() says.
	int sessions = 0;                                         ///< How many were started.
	std::shared_ptr<Heard> heard = std::make_shared<Heard>(); ///< See Heard.

private:
	/// A session: on until it is stopped or destroyed.
	class FakeSession final : public speech::Session {
	public:
		/// Starts it.
		/// @param heard What it shares.
		explicit FakeSession(std::shared_ptr<Heard> heard) : heard_(std::move(heard)) {}
		~FakeSession() override { heard_->on = heard_->stopping = false; }
		FakeSession(const FakeSession&) = delete;
		FakeSession(FakeSession&&) = delete;
		FakeSession& operator=(const FakeSession&) = delete;
		FakeSession& operator=(FakeSession&&) = delete;
		void stop() override {
			heard_->stopping = true;
			++heard_->stops;
		}

	private:
		std::shared_ptr<Heard> heard_; ///< See the constructor.
	};
};

} // namespace affresco::test
