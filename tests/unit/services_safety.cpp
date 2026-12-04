/// @file
/// @brief The services' safety: a path holding a NUL is refused (the system would open a shorter name), children start
/// with SIGPIPE at its default and no signal blocked, names that aren't ASCII come back as they are, and work that
/// throws on a worker thread fails its call instead of ending the app.

#include "Providers.hpp"
#include "process/Process.hpp"
#include "process/Pty.hpp"
#include "search/SearchProvider.hpp"

#include <doctest/doctest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <functional>
#include <iterator>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <csignal>
#include <pthread.h>
#include <signal.h> // NOLINT(modernize-deprecated-headers): POSIX's sigset_t, pthread_sigmask
#include <unistd.h>
#endif

using affresco::json;
namespace services = affresco::services;

namespace {

/// @brief A call the test reads: its arguments, and how it ended.
class RecordedCall final : public services::Call {
public:
	/// @brief A call with arguments.
	/// @param arguments Its `with`.
	explicit RecordedCall(json arguments) : arguments_(std::move(arguments)) {}
	/// @brief The arguments it was made with.
	const json& arguments() const noexcept override { return arguments_; }
	/// @brief The token of its stop source, which is never asked to stop.
	std::stop_token stopToken() const noexcept override { return stop_.get_token(); }
	/// @brief Ignores progress.
	void progress(json /*progress*/) override {}
	/// @brief Ignores a stream's events.
	void event(json /*event*/) override {}
	/// @brief Keeps the result, under the lock. @param result The result.
	void finish(json result) override {
		const std::scoped_lock lock(mutex_);
		result_ = std::move(result);
	}
	/// @brief Keeps the failure's code, under the lock. @param code A short code.
	void fail(std::string code, std::string /*message*/, json /*data*/) override {
		const std::scoped_lock lock(mutex_);
		failure_ = std::move(code);
	}
	/// @brief The result, once finished.
	/// @return It, or std::nullopt.
	std::optional<json> result() {
		const std::scoped_lock lock(mutex_);
		return result_;
	}
	/// @brief The failure's code, once failed.
	/// @return It, or std::nullopt.
	std::optional<std::string> failure() {
		const std::scoped_lock lock(mutex_);
		return failure_;
	}

private:
	json arguments_;                     ///< See the constructor.
	std::stop_source stop_;              ///< Never asked.
	std::mutex mutex_;                   ///< Guards the rest.
	std::optional<json> result_;         ///< Once finished.
	std::optional<std::string> failure_; ///< Once failed.
};

/// @brief An executor that never runs anything: the services tested here post nothing.
class UnusedExecutor final : public affresco::Executor {
public:
	/// @brief Drops the task: nothing is posted.
	void post(std::function<void()> /*task*/) override {}
};

/// @brief A folder of the test's own under the temporary folder, removed at the end.
struct Folder {
	std::filesystem::path path; ///< The folder (canonical).

	/// @brief Makes it.
	/// @param name Its name.
	explicit Folder(const std::string& name) {
		const std::filesystem::path made = std::filesystem::temp_directory_path() /
		                                   ("affresco-" + name + "-" + std::to_string(std::random_device()()));
		std::filesystem::create_directories(made);
		path = std::filesystem::canonical(made);
	}
	/// @brief Removes it.
	~Folder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}
	Folder(const Folder&) = delete;
	Folder& operator=(const Folder&) = delete;
	Folder(Folder&&) = delete;
	Folder& operator=(Folder&&) = delete;
};

/// @brief Writes a file.
/// @param path The file.
/// @param text Its bytes.
void writeBytes(const std::filesystem::path& path, const std::string& text) {
	std::ofstream(path, std::ios::binary) << text;
}

/// @brief A file's bytes.
/// @param path The file.
/// @return Its bytes.
std::string bytesOf(const std::filesystem::path& path) {
	std::ifstream in(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), {}};
}

/// @brief A service of a provider on a root, each call's work run before invoke() returns (ServiceContext::now).
struct RootService {
	UnusedExecutor executor;                      ///< The main thread, unused.
	std::unique_ptr<services::Provider> provider; ///< The provider.
	std::unique_ptr<services::Service> service;   ///< The service.

	/// @brief Creates it.
	/// @param made The provider.
	/// @param root The root (canonical).
	RootService(std::unique_ptr<services::Provider> made, const std::filesystem::path& root)
	    : provider(std::move(made)) {
		const services::Grant grant{root, "root", std::nullopt, ""};
		service = provider->create({{"root", "root"}}, {executor, grant, {}, {}, true});
	}
	/// @brief Invokes a method.
	/// @param name The method.
	/// @param call The call.
	/// @return The refusal, or std::nullopt.
	std::optional<std::string> invoke(const std::string& name, const std::shared_ptr<RecordedCall>& call) const {
		for(const services::MethodSpec& method : provider->methods(json::object()))
			if(method.name == name) return service->invoke(method, call);
		return "no such method";
	}
};

} // namespace

namespace {

/// @brief A lead byte's sequence by the Unicode Standard's table of well-formed byte sequences.
struct Lead {
	std::size_t length = 0; ///< Its bytes, or 0 if the byte leads none.
	unsigned low = 0x80;    ///< The second byte's smallest.
	unsigned high = 0xBF;   ///< The second byte's largest.
};

/// @brief What a byte leads.
/// @param lead The byte.
/// @return Its sequence.
Lead leadOf(unsigned lead) {
	if(lead < 0x80) return {.length = 1};
	if(lead >= 0xC2 && lead <= 0xDF) return {.length = 2};
	if(lead >= 0xE0 && lead <= 0xEF)
		return {.length = 3, .low = lead == 0xE0 ? 0xA0u : 0x80u, .high = lead == 0xED ? 0x9Fu : 0xBFu};
	if(lead >= 0xF0 && lead <= 0xF4)
		return {.length = 4, .low = lead == 0xF0 ? 0x90u : 0x80u, .high = lead == 0xF4 ? 0x8Fu : 0xBFu};
	return {};
}

/// @brief Whether bytes are well-formed UTF-8, by the table, one byte at a time: the reference isUtf8 is checked
/// against.
/// @param bytes The bytes.
/// @return Whether they are.
bool wellFormed(std::string_view bytes) {
	const auto at = [bytes](std::size_t index) { return static_cast<unsigned char>(bytes[index]); };
	for(std::size_t index = 0; index < bytes.size();) {
		const Lead lead = leadOf(at(index));
		if(lead.length == 0 || lead.length > bytes.size() - index) return false;
		if(lead.length > 1 && (at(index + 1) < lead.low || at(index + 1) > lead.high)) return false;
		for(std::size_t next = 2; next < lead.length; ++next)
			if(at(index + next) < 0x80 || at(index + next) > 0xBF) return false;
		index += lead.length;
	}
	return true;
}

} // namespace

TEST_CASE("services: isUtf8, eight ASCII bytes at a time, says what the byte-by-byte reference says") {
	// Mostly ASCII, as texts are, with the bytes that start, continue or break sequences at every offset
	constexpr std::array<unsigned char, 16> unusual{0x80, 0xBF, 0xC0, 0xC2, 0xDF, 0xE0, 0xED, 0xEF,
	                                                0xF0, 0xF4, 0xF5, 0xFF, 0xA0, 0x9F, 0x90, 0x8F};
	std::mt19937 random(2017); // NOLINT(bugprone-random-generator-seed): the same cases each run, so a failure repeats
	std::size_t valid = 0;
	for(int trial = 0; trial < 200000; ++trial) {
		std::string bytes(random() % 40, 'a');
		for(char& byte : bytes) {
			const unsigned roll = random() % 8;
			byte = static_cast<char>(roll < 6 ? 0x20 + random() % 0x5F : unusual.at(random() % unusual.size()));
		}
		const bool expected = wellFormed(bytes);
		valid += expected ? 1 : 0;
		std::string hex;
		for(const char byte : bytes) {
			const auto value = static_cast<unsigned char>(byte);
			hex += {"0123456789ABCDEF"[value >> 4], "0123456789ABCDEF"[value & 0xF], ' '};
		}
		REQUIRE_MESSAGE(services::isUtf8(bytes) == expected, hex);
	}
	CHECK(valid > 1000); // both answers were tried
	for(const std::string_view text : {"", "abcdefg", "abcdefgh", "abcdefghi", "abcdefgh\xC3\xA9", "abcdefg\xC3\xA9",
	                                   "abcdefgh\xC3", "\360\237\230\200abcdefgh", "abcdefghabcdefgh\x80"})
		CHECK(services::isUtf8(text) == wellFormed(text));
}

TEST_CASE("services: a path holding a NUL is refused, never opened as the shorter name before it") {
	const Folder folder("nul");
	writeBytes(folder.path / "a", "kept");
	const std::string withNul("a\0b", 3);
	const RootService files(services::makeFileProvider(), folder.path);
	for(const json& with : {json{{"path", withNul}}, json{{"path", withNul}, {"text", "replaced"}}}) {
		const auto call = std::make_shared<RecordedCall>(with);
		const std::optional<std::string> refused = files.invoke(with.contains("text") ? "write" : "read", call);
		REQUIRE(refused);
		CHECK(refused.value_or("").starts_with("with.path: must be a path inside the root"));
		CHECK_FALSE(call->result());
	}
	for(const char* method : {"rename", "copy"}) {
		const auto call = std::make_shared<RecordedCall>(json{{"path", "a"}, {"to", std::string("c\0d", 3)}});
		const std::optional<std::string> refused = files.invoke(method, call);
		REQUIRE(refused);
		CHECK(refused.value_or("").starts_with("with.to: must be a path inside the root"));
	}
	CHECK(bytesOf(folder.path / "a") == "kept");
	CHECK_FALSE(std::filesystem::exists(folder.path / "c"));

	const RootService search(services::makeSearchProvider(), folder.path);
	const auto replace =
	    std::make_shared<RecordedCall>(json{{"path", withNul}, {"pattern", "kept"}, {"replacement", "x"}});
	CHECK(search.invoke("replace", replace) == "with.path: must be a path inside the root");
	CHECK_FALSE(replace->result());

	// A path without one still works
	const auto read = std::make_shared<RecordedCall>(json{{"path", "a"}});
	REQUIRE_FALSE(files.invoke("read", read));
	CHECK(read->result() == json{{"text", "kept"}});
}

TEST_CASE("services: work that throws on a worker fails its call instead of ending the app") {
	const Folder folder("throws");
	const RootService files(services::makeFileProvider(), folder.path);
	// The registry checks arguments against the schema first; given directly, a text that isn't one makes the work
	// throw
	const auto call = std::make_shared<RecordedCall>(json{{"path", "a.txt"}, {"text", 5}});
	REQUIRE_FALSE(files.invoke("write", call));
	CHECK(call->failure() == "failed");
	CHECK_FALSE(std::filesystem::exists(folder.path / "a.txt"));

	const auto guarded = std::make_shared<RecordedCall>(json::object());
	services::runGuarded(*guarded, [] { throw std::runtime_error("work that can't be done"); });
	CHECK(guarded->failure() == "failed");
	const auto fine = std::make_shared<RecordedCall>(json::object());
	services::runGuarded(*fine, [&fine] { fine->finish(json{{"done", true}}); });
	CHECK(fine->result() == json{{"done", true}});
	CHECK_FALSE(fine->failure());
}

namespace {

/// @brief What an fs `read` of a path gives.
/// @param files The service.
/// @param path The path.
/// @return The text, or the failure's code, or the refusal.
std::string readThrough(const RootService& files, const std::string& path) {
	const auto call = std::make_shared<RecordedCall>(json{{"path", path}});
	if(const std::optional<std::string> refused = files.invoke("read", call)) return "refused";
	if(const std::optional<std::string> failure = call->failure()) return *failure;
	if(const std::optional<json> result = call->result()) return result->at("text").get<std::string>();
	return "no answer";
}

} // namespace

TEST_CASE("services: an fs read gives files of up to 8 MiB of UTF-8 text, and fails as before for the rest") {
	const Folder folder("read");
	const std::size_t largest = std::size_t{8} << 20;
	writeBytes(folder.path / "empty", "");
	writeBytes(folder.path / "few", "a few");
	writeBytes(folder.path / "largest", std::string(largest, 'x'));
	writeBytes(folder.path / "over", std::string(largest + 1, 'x'));
	writeBytes(folder.path / "last", "caf\xC3");
	std::filesystem::create_directories(folder.path / "folder");
	const RootService files(services::makeFileProvider(), folder.path);
	CHECK(readThrough(files, "empty").empty());
	CHECK(readThrough(files, "few") == "a few");
	CHECK(readThrough(files, "largest").size() == largest);
	CHECK(readThrough(files, "over") == "tooLarge");
	CHECK(readThrough(files, "last") == "notText");
	CHECK(readThrough(files, "folder") == "notFound");
	CHECK(readThrough(files, "missing") == "notFound");
#ifndef _WIN32
	const Folder outside("read-outside");
	writeBytes(outside.path / "secret", "secret");
	std::filesystem::create_symlink(folder.path / "few", folder.path / "inside-link");
	std::filesystem::create_symlink(outside.path / "secret", folder.path / "outside-link");
	CHECK(readThrough(files, "inside-link") == "a few");
	CHECK(readThrough(files, "outside-link") == "refused");
#endif
}

TEST_CASE("services: a bounded read never holds more than one byte past its limit, though the file grows") {
	const Folder folder("grows");
	const std::filesystem::path path = folder.path / "growing";
	writeBytes(path, "");
	std::string text;
	CHECK(services::readBounded(folder.path / "missing", 4, text) == services::ReadStatus::notFound);
	CHECK(services::readBounded(folder.path, 4, text) == services::ReadStatus::notFound);
	writeBytes(path, "1234");
	CHECK(services::readBounded(path, 4, text) == services::ReadStatus::read);
	CHECK(text == "1234");
	writeBytes(path, "12345");
	CHECK(services::readBounded(path, 4, text) == services::ReadStatus::tooLarge);

	// A writer appends while the file is read: each read ends with at most the limit, or tooLarge
	const std::uintmax_t limit = std::uintmax_t{1} << 20;
	writeBytes(path, "");
	std::atomic<bool> done = false;
	std::thread writer([&] {
		std::ofstream out(path, std::ios::binary | std::ios::app);
		const std::string block(4096, 'y');
		for(std::uintmax_t written = 0; written < 2 * limit; written += block.size())
			out.write(block.data(), 4096).flush();
		done = true;
	});
	bool tooLarge = false;
	while(!tooLarge) {
		const bool finished = done;
		const services::ReadStatus status = services::readBounded(path, limit, text);
		REQUIRE((status == services::ReadStatus::read || status == services::ReadStatus::tooLarge));
		if(status == services::ReadStatus::read) CHECK(text.size() <= limit);
		else CHECK(text.size() <= limit + 1);
		tooLarge = status == services::ReadStatus::tooLarge;
		if(finished) break;
	}
	writer.join();
	CHECK(tooLarge);
}

#ifndef _WIN32

TEST_CASE("services: names that aren't ASCII are listed and searched as they are") {
	const Folder folder("names");
	writeBytes(folder.path / "\xC3\xA9.txt", "one");
	writeBytes(folder.path / "\xE6\x97\xA5\xE6\x9C\xAC.md", "two");
	const RootService files(services::makeFileProvider(), folder.path);
	const auto list = std::make_shared<RecordedCall>(json::object());
	REQUIRE_FALSE(files.invoke("list", list));
	REQUIRE(list->result());
	const json entries = list->result().value_or(json::object()).at("entries");
	REQUIRE(entries.size() == 2);
	CHECK(entries[0]["name"] == "\xC3\xA9.txt");
	CHECK(entries[1]["name"] == "\xE6\x97\xA5\xE6\x9C\xAC.md");

	const RootService search(services::makeSearchProvider(), folder.path);
	const auto listed = std::make_shared<RecordedCall>(json::object());
	REQUIRE_FALSE(search.invoke("files", listed));
	REQUIRE(listed->result());
	CHECK(listed->result().value_or(json::object()).at("files") == json{"\xC3\xA9.txt", "\xE6\x97\xA5\xE6\x9C\xAC.md"});
}

namespace {

/// @brief What a child wrote until it closed its output.
/// @param child The child.
/// @return Its output.
std::string outputOf(services::ChildProcess& child) {
	std::string output;
	std::array<char, 256> buffer{};
	for(std::ptrdiff_t count; (count = child.read(buffer.data(), buffer.size())) > 0;)
		output.append(buffer.data(), static_cast<std::size_t>(count));
	return output;
}

/// @brief What a terminal's program wrote until the terminal closed.
/// @param terminal The terminal.
/// @return Its output.
std::string outputOf(services::PseudoTerminal& terminal) {
	std::string output;
	std::array<char, 256> buffer{};
	for(std::size_t count; (count = terminal.read(buffer.data(), buffer.size())) > 0;)
		output.append(buffer.data(), count);
	return output;
}

/// @brief A shell that sends itself a signal, then says it is alive.
/// @param signal The signal's name, for kill.
/// @return Its launch.
services::Launch selfSignal(const std::string& signal) {
	return {"/bin/sh", {"-c", "kill -" + signal + " $$; echo alive"}, {}, std::nullopt};
}

/// @brief Waits for a file to appear, at most 10 seconds.
/// @param path The file.
/// @return Whether it did.
bool appears(const std::filesystem::path& path) {
	const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while(!std::filesystem::exists(path))
		if(std::chrono::steady_clock::now() > end) return false;
		else std::this_thread::sleep_for(std::chrono::milliseconds(10));
	return true;
}

} // namespace

TEST_CASE("services: a search replace in a file that can't be read fails, never giving an empty text to write back") {
	const Folder folder("replace");
	writeBytes(folder.path / "locked.txt", "value");
	writeBytes(folder.path / "open.txt", "value");
	std::filesystem::permissions(folder.path / "locked.txt", std::filesystem::perms::none);
	const RootService search(services::makeSearchProvider(), folder.path);
	const json with = {{"pattern", "value"}, {"replacement", "other"}};
	auto locked = with, open = with;
	locked["path"] = "locked.txt";
	open["path"] = "open.txt";
	const auto refused = std::make_shared<RecordedCall>(locked);
	REQUIRE_FALSE(search.invoke("replace", refused));
	if(::geteuid() != 0) { // root reads it anyway
		CHECK(refused->failure() == "failed");
		CHECK_FALSE(refused->result());
	}
	const auto replaced = std::make_shared<RecordedCall>(open);
	REQUIRE_FALSE(search.invoke("replace", replaced));
	CHECK(replaced->result() == json{{"text", "other"}, {"replacements", 1}});
	std::filesystem::permissions(folder.path / "locked.txt", std::filesystem::perms::owner_all);
}

TEST_CASE("services: a child or a terminal's program ends on SIGPIPE, though the host ignores it") {
	// The host ignores SIGPIPE (a write to a child that ended must fail, not end it); a child must not inherit that
	const auto child = services::ChildProcess::start(selfSignal("PIPE"));
	CHECK_FALSE(outputOf(*child).contains("alive"));
	CHECK(child->wait() == -1); // a signal ended it
	const auto terminal = services::PseudoTerminal::start(selfSignal("PIPE"), {80, 24});
	CHECK_FALSE(outputOf(*terminal).contains("alive"));
	CHECK(terminal->wait() == -1);

	// A detached program: its inner shell ends by the signal, the outer one says it is done
	const Folder folder("detached");
	const services::Launch detached{"/bin/sh",
	                                {"-c", "/bin/sh -c 'kill -PIPE $$; echo alive > alive'; echo done > done"},
	                                folder.path,
	                                std::nullopt};
	CHECK(services::startDetached(detached) > 0);
	REQUIRE(appears(folder.path / "done"));
	CHECK_FALSE(std::filesystem::exists(folder.path / "alive"));
}

TEST_CASE("services: a child or a terminal started from a thread that blocks a signal starts with none blocked") {
	std::string childOutput, terminalOutput;
	int childCode = 0, terminalCode = 0;
	std::thread([&] {
		sigset_t blocked;
		sigemptyset(&blocked);
		sigaddset(&blocked, SIGUSR1);
		pthread_sigmask(SIG_BLOCK, &blocked, nullptr);
		const auto child = services::ChildProcess::start(selfSignal("USR1"));
		childOutput = outputOf(*child);
		childCode = child->wait();
		const auto terminal = services::PseudoTerminal::start(selfSignal("USR1"), {80, 24});
		terminalOutput = outputOf(*terminal);
		terminalCode = terminal->wait();
	}).join();
	CHECK_FALSE(childOutput.contains("alive"));
	CHECK(childCode == -1);
	CHECK_FALSE(terminalOutput.contains("alive"));
	CHECK(terminalCode == -1);
}

TEST_CASE("services: a terminal opens in no folder whose name holds a NUL") {
	const Folder folder("pty-nul");
	std::filesystem::create_directories(folder.path / "sub");
	UnusedExecutor executor;
	const auto provider = services::makePtyProvider();
	const services::Grant grant{folder.path, "root", services::ProcessGrant{"/bin/sh", {"-c", "pwd"}, {}, {}}, "sh"};
	const auto service = provider->create({{"process", "sh"}}, {executor, grant, {}, {}});
	for(const std::string& given : {std::string("sub\0x", 5), (folder.path / "sub").string() + std::string("\0x", 2)})
		for(const services::MethodSpec& method : provider->methods(json::object()))
			if(method.name == "open")
				CHECK(service->invoke(
				    method, std::make_shared<RecordedCall>(json{{"cols", 80}, {"rows", 24}, {"folder", given}})));
}

#endif
