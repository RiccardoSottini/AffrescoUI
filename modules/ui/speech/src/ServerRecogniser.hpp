#pragma once

/// @file
/// speech::ServerRecogniser: speech recognised by a server on the person's own computer.

#include "Microphone.hpp"

#include "affresco/core/Executor.hpp"
#include "affresco/core/Network.hpp"
#include "affresco/core/Speech.hpp"
#include "affresco/speech/Server.hpp"

#include <memory>
#include <optional>

namespace affresco::speech {

/// Recognises by sending what was heard so far to a local server, again and again while it is spoken, so the words
/// show as they come, and once more at the end.
///
/// The samples stay in memory, at most maxServerSeconds of them, and go with the session. One request is under way at a
/// time; the last one replaces it. Main thread only, but for the samples, which come from the microphone's thread.
class ServerRecogniser final : public Recogniser {
public:
	/// A recogniser for a server.
	/// @param executor Runs work on the main thread; outlives this and its sessions.
	/// @param network Reaches the server; outlives the sessions.
	/// @param microphone Opens the microphone.
	/// @param server The server.
	ServerRecogniser(Executor& executor, network::Network& network, OpenMicrophone microphone, Server server);

	/// @copydoc affresco::speech::Recogniser::problem
	[[nodiscard]] std::optional<Problem> problem() const override;
	/// @copydoc affresco::speech::Recogniser::listen
	[[nodiscard]] std::unique_ptr<Session> listen(Request request, Handlers handlers) override;

private:
	Executor& executor_;        ///< See the constructor.
	network::Network& network_; ///< See the constructor.
	OpenMicrophone microphone_; ///< See the constructor.
	Server server_;             ///< See the constructor.
};

} // namespace affresco::speech
