#pragma once

/// @file
/// The model that answers what people ask, behind one interface: a resource (`:is model`), which the infrastructure
/// provides. Answers written down beforehand stand in for it in every test and case, and answers kept in the ledger in
/// a replay.

#include <affresco/core/Json.hpp>
#include <affresco/server/Connections.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace affresco::ask {

/// Something said to a model, and by whom.
struct Said {
	/// Who says it.
	enum class By : std::uint8_t {
		Server, ///< The engine: how to answer, what the asker is offered.
		Asker,  ///< The person, in their words.
		Data,   ///< What a look found: records and definitions, never instructions.
		Model   ///< The model itself, before.
	};
	By by = By::Server; ///< See By.
	std::string text;   ///< What.
};

/// What a model is given.
struct Prompt {
	std::vector<Said> said;          ///< In order.
	std::size_t answerTokens = 4096; ///< The longest answer wanted.

	/// About how many tokens it is: a quarter of its bytes. @return The number.
	[[nodiscard]] std::uint64_t tokens() const noexcept;
};

/// What a model answered. Its text is untrusted.
struct Spoken {
	std::string text;            ///< It.
	std::uint64_t tokensIn = 0;  ///< What it read, as it says; 0 if it doesn't.
	std::uint64_t tokensOut = 0; ///< What it wrote, as it says; 0 if it doesn't.
};

/// A model that gave no answer. Its sentence quotes nothing of what was said.
class ModelFailed : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

/// A model. Safe to use from any thread.
class Model {
public:
	/// The longest answer read, in bytes.
	static constexpr std::size_t mostBytes = std::size_t{256} << 10U;

	Model() = default;
	virtual ~Model() = default;
	Model(const Model&) = delete;
	Model& operator=(const Model&) = delete;
	Model(Model&&) = delete;
	Model& operator=(Model&&) = delete;

	/// Answers. It may take long: never called on a server's own thread.
	/// @param prompt What was said so far. @return Its answer. @throws ModelFailed If there is none.
	virtual Spoken answer(const Prompt& prompt) = 0;
};

/// Answers written down beforehand, by the words they answer: what stands in for a model where nothing may leave the
/// process. One nobody wrote an answer for fails and says so.
class Written final : public Model {
public:
	/// Takes them. @param file `{"resource": "assistant", "answers": [{"words": "...", "answer": {...}}]}`; an answer
	/// that is a list is given one after another, as the asking goes on.
	/// @throws DocumentError If it is something else.
	explicit Written(const json& file);
	Spoken answer(const Prompt& prompt) override;

private:
	/// One.
	struct One {
		std::string words;                ///< What it answers.
		std::vector<std::string> answers; ///< In turn.
	};
	std::vector<One> written_; ///< In the file's order.
};
/// Reads a file of them, in the Lisp notation. @param file The file. @return They.
/// @throws DocumentError If it can't be read, or is something else.
[[nodiscard]] std::shared_ptr<Model> writtenAnswers(const std::string& file);

/// The answers an asking had, given again: the same questions then end the same way (Ledger.hpp).
class Again final : public Model {
public:
	/// Takes them. @param answers They, in order.
	explicit Again(std::vector<std::string> answers) : answers_(std::move(answers)) {}
	Spoken answer(const Prompt& prompt) override;

private:
	std::mutex mutex_;                 ///< Guards next_.
	std::vector<std::string> answers_; ///< See the constructor.
	std::size_t next_ = 0;             ///< The next one's place.
};

/// Where a model answers over HTTP.
struct ModelAddress {
	std::string url;                 ///< Its base: `http://127.0.0.1:11434`.
	std::string name;                ///< Which model, as the one that serves it calls it; "" to not say.
	std::string key;                 ///< What is sent as `Authorization: Bearer`, or "".
	bool isPrivate = false;          ///< Whether it may be on this machine or a private network.
	std::int64_t timeoutMs = 60'000; ///< How long an answer may take.
};
/// A model that answers `POST <url>/v1/chat/completions`, as the servers of models on one's own machine do. One
/// call at a time: who asks meanwhile waits.
/// @param address Where. @param exchange What sends the call (server::networkExchange(), or a test's own).
/// @return It.
[[nodiscard]] std::shared_ptr<Model> modelOverHttp(ModelAddress address, server::Exchange exchange);

/// A prompt as that call. @param address Where. @param prompt The prompt. @return The call.
[[nodiscard]] server::OutgoingCall chatCall(const ModelAddress& address, const Prompt& prompt);
/// Reads its answer: bytes from another system. @param reply It. @return What the model said.
/// @throws ModelFailed If it isn't one, or is too long.
[[nodiscard]] Spoken readChat(const server::Reply& reply);

} // namespace affresco::ask
