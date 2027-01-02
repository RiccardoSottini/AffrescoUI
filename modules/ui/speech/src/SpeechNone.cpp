/// @file
/// The host's recogniser in a build without the audio module (the browser's, AFFRESCOUI_AUDIO=OFF): it says that there
/// is none.

#include "affresco/speech/Speech.hpp"

#include <utility>

namespace affresco::speech {

namespace {

/// No recogniser.
class NoRecogniser final : public Recogniser {
public:
	/// Makes it.
	/// @param executor Runs what a session says.
	explicit NoRecogniser(Executor& executor) : executor_(executor) {}

	/// @copydoc affresco::speech::Recogniser::problem
	[[nodiscard]] std::optional<Problem> problem() const override {
		return Problem{"none", "this build has no microphone"};
	}

	/// @copydoc affresco::speech::Recogniser::listen
	[[nodiscard]] std::unique_ptr<Session> listen([[maybe_unused]] Request request, Handlers handlers) override {
		auto session = std::make_unique<Refused>();
		executor_.post(
		    [alive = std::weak_ptr<bool>(session->alive), problem = *problem(), failed = std::move(handlers.failed)] {
			    if(!alive.expired() && failed) failed(problem);
		    });
		return session;
	}

private:
	/// A session that only fails.
	struct Refused final : Session {
		/// @copydoc affresco::speech::Session::stop
		void stop() override {}
		std::shared_ptr<bool> alive = std::make_shared<bool>(true); ///< What was posted does nothing once it is gone.
	};

	Executor& executor_; ///< See the constructor.
};

} // namespace

std::shared_ptr<Recogniser> createRecogniser(Executor& executor, RecogniserOptions /*options*/) {
	return std::make_shared<NoRecogniser>(executor);
}

std::optional<int> runHelper(int /*argc*/, char** /*argv*/) { return std::nullopt; }

} // namespace affresco::speech
