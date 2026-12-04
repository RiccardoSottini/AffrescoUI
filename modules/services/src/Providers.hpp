#pragma once

/// @file
/// @brief The general providers' factories, and what they share: a bounded set of worker threads, paths kept under a
/// root, and a UTF-8 check for text that goes into the document.

#include "affresco/services/Provider.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace affresco::services {

/// @brief The `fs` provider: a granted folder; read, write and list text files under it.
[[nodiscard]] std::unique_ptr<Provider> makeFileProvider();
/// @brief The `process` provider: a granted program, run with an input; its output lines are streamed.
[[nodiscard]] std::unique_ptr<Provider> makeProcessProvider();
/// @brief The `jsonrpc` provider: a granted program spoken to in JSON-RPC 2.0 over its stdin and stdout.
[[nodiscard]] std::unique_ptr<Provider> makeJsonRpcProvider();
/// @brief The `watch` provider: a granted folder; what changes under it is streamed, debounced.
[[nodiscard]] std::unique_ptr<Provider> makeWatchProvider();
/// @brief The `pty` provider: a granted program on a terminal of its own; its output is streamed, what is typed sent.
[[nodiscard]] std::unique_ptr<Provider> makePtyProvider();
/// @brief The `dap` provider: a granted debug adapter (a program, or a loopback port), spoken to in the Debug Adapter
/// Protocol.
[[nodiscard]] std::unique_ptr<Provider> makeDapProvider();
/// @brief The `lsp` provider: a granted language server, spoken to in the Language Server Protocol through `jsonrpc`;
/// its results normalised and bounded, its diagnostics a stream.
[[nodiscard]] std::unique_ptr<Provider> makeLspProvider();

/// @brief The `syntax` provider: text parsed with tree-sitter, its highlights and folds (no grant).
[[nodiscard]] std::unique_ptr<Provider> makeSyntaxProvider();

/// @brief Takes the text from terminal output that arrives in pieces (a split sequence waits for the next piece;
/// bytes that aren't UTF-8 become U+FFFD).
/// @param carry Bytes left from the piece before; on return, the incomplete sequence at this one's end.
/// @param bytes The piece.
/// @return The text, valid UTF-8.
[[nodiscard]] std::string takeTerminalText(std::string& carry, std::string_view bytes);

/// @brief Ends a call with the code "failed", never throwing: for a destructor, or for work that threw on a thread an
/// exception mustn't leave (it would end the app). If even that throws, the call hears nothing more.
/// @param call The call.
/// @param message Why, for people.
void failQuietly(Call& call, const char* message) noexcept;

/// @brief Runs a call's work, failing the call ("failed") if the work throws, so nothing escapes the thread it runs on.
/// @param call The call.
/// @param work The work.
template <typename Work> void runGuarded(Call& call, Work&& work) noexcept {
	try {
		std::forward<Work>(work)();
	} catch(...) { // an exception left on a worker thread would end the app
		failQuietly(call, "the call failed unexpectedly");
	}
}

/// @brief Worker threads, at most a few at once, all stopped and joined when it ends. Main thread only.
class Tasks {
public:
	/// @brief Starts an empty set.
	/// @param limit The most that may run at once.
	/// @param now Whether each work runs at once on the calling thread instead (ServiceContext::now).
	explicit Tasks(std::size_t limit, bool now = false) noexcept;
	/// @brief Asks every task to stop and waits for them.
	~Tasks();
	Tasks(const Tasks&) = delete;
	Tasks& operator=(const Tasks&) = delete;
	Tasks(Tasks&&) = delete;
	Tasks& operator=(Tasks&&) = delete;

	/// @brief Runs work on a thread of its own (or now, on this one, if the set was made so).
	/// @param work The work; its stop token says the set is ending.
	/// @return false if @p limit tasks are running already (the work then doesn't run).
	[[nodiscard]] bool run(std::function<void(std::stop_token)> work);

private:
	/// @brief One running task.
	struct Task {
		std::shared_ptr<std::atomic<bool>> done; ///< Set when its work returns.
		std::jthread thread;                     ///< Its thread.
	};
	std::size_t limit_;       ///< See the constructor.
	bool now_;                ///< See the constructor.
	std::vector<Task> tasks_; ///< Those started, finished ones pruned at each run().
};

/// @brief Resolves a path a screen gave against a root, following links, and keeps it under the root.
/// @param root The root (canonical).
/// @param relative The path, relative to the root ("" or "." for the root itself).
/// @return The resolved path, or std::nullopt if it is absolute, holds a NUL (the system would open a shorter name) or
/// leads outside the root.
[[nodiscard]] std::optional<std::filesystem::path> underRoot(const std::filesystem::path& root,
                                                             std::string_view relative);

/// @brief A path as UTF-8 with `/` between names, on every platform. Never path::string(): on Windows it converts to
/// the ANSI code page, throwing for a name outside it and giving bytes that aren't UTF-8 otherwise.
/// @param path The path.
/// @return Its text (on POSIX, its bytes as they are).
[[nodiscard]] std::string genericUtf8(const std::filesystem::path& path);

/// @brief A path from UTF-8 text with `/` between names.
/// @param text The text.
/// @return The path.
[[nodiscard]] std::filesystem::path pathFromUtf8(std::string_view text);

/// @brief Whether bytes are valid UTF-8 (no overlong forms, no surrogates), so they may become a JSON string.
/// @param bytes The bytes.
/// @return Whether they are.
[[nodiscard]] bool isUtf8(std::string_view bytes) noexcept;

/// @brief How a bounded read ended.
enum class ReadStatus : std::uint8_t {
	read,     ///< The text holds the whole file.
	notFound, ///< Not a file (missing, a folder, a link to neither).
	tooLarge, ///< Over the limit, or its size couldn't be known.
	failed,   ///< It couldn't be opened.
};

/// @brief Reads a file of at most `limit` bytes: its size, one read of that size, then on while it grows (one byte past
/// the limit at most), so a file over the limit is never read whole.
/// @param path The file (links followed).
/// @param limit The most bytes it may hold.
/// @param text Its bytes, when read (else unspecified).
/// @return How it ended.
[[nodiscard]] ReadStatus readBounded(const std::filesystem::path& path, std::uintmax_t limit, std::string& text);

/// @brief Reads a text file of at most 8 MiB for a call, or fails the call: notFound "no such file", tooLarge "the file
/// is over 8 MiB", failed "the file couldn't be read", notText "the file isn't UTF-8 text".
/// @param path The file (links followed).
/// @param call The call, failed if the file can't be had.
/// @return Its text, or std::nullopt once the call failed.
[[nodiscard]] std::optional<std::string> readTextFile(const std::filesystem::path& path, Call& call);

/// @brief Ends a call when either of two stop tokens asks: the call's own (cancelled, timed out) or its worker's
/// (the service is ending), running an action (e.g. ending a child process) once.
class EitherStop {
public:
	/// @brief Watches both tokens.
	/// @param first One.
	/// @param second The other.
	/// @param action What to run when either asks, on the thread that asked; at most once.
	EitherStop(const std::stop_token& first, const std::stop_token& second, std::function<void()> action);
	/// @brief Whether either asked.
	[[nodiscard]] bool requested() const noexcept;

private:
	/// @brief Runs the action, once.
	void fire() noexcept;

	std::function<void()> action_;                                                 ///< See the constructor.
	std::atomic<bool> fired_{false};                                               ///< Whether it ran.
	std::optional<std::stop_callback<std::function<void()>>> first_, second_;     ///< The watch on the second token.
	/// @var first_
	/// @brief The watch on the first token.
};

} // namespace affresco::services
