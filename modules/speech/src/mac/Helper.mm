/// @file
/// The host's side of the speech helper (Helper.hpp): the process started, its frames read, and what is made of them.

#include "Helper.hpp"

#import <Foundation/Foundation.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

/// The host's environment, some of which the helper gets.
extern char** environ;

namespace affresco::speech {

namespace {

/// The problem of a helper that ended without its last word: the system ends it when it won't let it ask.
/// @return It.
Problem helperEnded() {
	return {"permission", "macOS ended the speech helper: allow the microphone and speech recognition in System "
	                      "Settings > Privacy & Security"};
}

/// A problem frame's problem.
/// @param carried What the frame carries.
/// @return It.
Problem problemOf(std::string_view carried) {
	const std::size_t line = carried.find('\n');
	if(line == std::string_view::npos) return {"failed", std::string(carried)};
	return {std::string(carried.substr(0, line)), std::string(carried.substr(line + 1))};
}

/// Makes a process answerable for itself to the system's privacy settings, in place of the terminal or the editor
/// this one was started from: what debuggers and browsers do for the programs they start. Where the system has no such
/// call, it stays answerable to them.
/// @param attributes The attributes it is started with.
void answerForItself(posix_spawnattr_t& attributes) {
	using Disclaim = int (*)(posix_spawnattr_t*, int);
	const auto disclaim = reinterpret_cast<Disclaim>(dlsym(RTLD_DEFAULT, "responsibility_spawnattrs_setdisclaim"));
	if(disclaim) (void)disclaim(&attributes, 1);
}

/// Closes a file descriptor, if it is one.
/// @param file The descriptor; -1 from now on.
void closeFile(int& file) {
	if(file >= 0) (void)::close(std::exchange(file, -1));
}

/// Makes a pipe that no other child gets, but one started in between on another thread: macOS makes none that is so
/// from the start.
/// @param ends Gets its reading and writing ends.
/// @return Whether it was made.
bool makePipe(std::array<int, 2>& ends) {
	if(::pipe(ends.data()) != 0) return false;
	for(const int file : ends) (void)::fcntl(file, F_SETFD, FD_CLOEXEC);
	return true;
}

/// A session of the system's recogniser.
class SystemSession final : public Session {
public:
	/// Starts the helper.
	/// @param executor Runs the handlers on the main thread.
	/// @param helper The helper's program.
	/// @param language The language.
	/// @param handlers What hears it.
	SystemSession(Executor& executor, const std::filesystem::path& helper, const std::string& language,
	              Handlers handlers)
	    : handlers_(std::move(handlers)),
	      process_(executor, helper, helperRecognise, language,
		           {[this](FrameKind kind, const std::string& carried) { told(kind, carried); },
		            [this] { fail(helperEnded()); }}) {}

	/// @copydoc affresco::speech::Session::stop
	void stop() override { process_.stop(); }

private:
	/// Takes a frame.
	/// @param kind Its kind.
	/// @param carried What it carries.
	void told(FrameKind kind, const std::string& carried) {
		if(ended_) return;
		if(kind == FrameKind::Failed) {
			fail(problemOf(carried));
		} else if(kind == FrameKind::Final) {
			ended_ = true;
			const auto finished = handlers_.finished; // it may destroy this
			if(finished) finished(carried);
		} else if(kind == FrameKind::Started) {
			if(handlers_.started) handlers_.started();
		} else if(kind == FrameKind::Off) {
			const auto off = handlers_.off; // it may destroy this
			if(off) off();
		} else if(kind == FrameKind::Partial) {
			const auto partial = handlers_.partial; // it may destroy this
			if(partial) partial(carried);
		} else if(kind == FrameKind::Level && !carried.empty()) {
			if(handlers_.level) handlers_.level(static_cast<float>(static_cast<unsigned char>(carried[0])) / 100.0f);
		}
	}

	/// Ends for a problem.
	/// @param problem The problem.
	void fail(const Problem& problem) {
		if(std::exchange(ended_, true)) return;
		const auto failed = handlers_.failed; // it may destroy this
		if(failed) failed(problem);
	}

	Handlers handlers_;     ///< See the constructor.
	bool ended_ = false;    ///< finished or failed was called.
	HelperProcess process_; ///< The helper (last: destroyed first).
};

/// The microphone, in a helper.
class HelperCapture final : public Microphone {
public:
	/// Starts the helper.
	/// @param executor Runs the events on the main thread.
	/// @param helper The helper's program.
	/// @param events What hears it.
	HelperCapture(Executor& executor, const std::filesystem::path& helper, MicrophoneEvents events)
	    : events_(std::move(events)),
	      process_(executor, helper, helperMicrophone, "",
		           {[this](FrameKind kind, const std::string& carried) { told(kind, carried); },
		            [this] {
		                if(events_.failed) events_.failed(helperEnded());
	                }}) {}

private:
	/// Takes a frame.
	/// @param kind Its kind.
	/// @param carried What it carries.
	void told(FrameKind kind, const std::string& carried) const {
		if(kind == FrameKind::Started && events_.started) events_.started();
		else if(kind == FrameKind::Failed && events_.failed) events_.failed(problemOf(carried));
		else if(kind == FrameKind::Samples && events_.samples) {
			std::vector<std::int16_t> samples(carried.size() / sizeof(std::int16_t));
			std::memcpy(samples.data(), carried.data(), samples.size() * sizeof(std::int16_t));
			events_.samples(samples);
		}
	}

	MicrophoneEvents events_; ///< See the constructor.
	HelperProcess process_;   ///< The helper (last: destroyed first).
};

} // namespace

/* The process */

HelperProcess::HelperProcess(Executor& executor, const std::filesystem::path& program, const std::string& mode,
                             const std::string& language, Events events)
    : executor_(executor), events_(std::move(events)) {
	std::array<int, 2> in{-1, -1};
	std::array<int, 2> out{-1, -1};
	if(makePipe(wake_) && makePipe(in) && makePipe(out)) {
		posix_spawn_file_actions_t files = nullptr;
		posix_spawn_file_actions_init(&files);
		posix_spawn_file_actions_adddup2(&files, in[0], STDIN_FILENO);
		posix_spawn_file_actions_adddup2(&files, out[1], STDOUT_FILENO);
		posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
		posix_spawnattr_t attributes = nullptr;
		posix_spawnattr_init(&attributes);
		posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT); // no other file of the host's reaches it
		answerForItself(attributes);
		std::array<std::string, 4> words{program.string(), helperArgument, mode, language};
		std::array<char*, 5> arguments{words[0].data(), words[1].data(), words[2].data(), words[3].data(), nullptr};
		std::vector<std::string> carried = helperEnvironment(environ);
		std::vector<char*> environment;
		for(std::string& variable : carried) environment.push_back(variable.data());
		environment.push_back(nullptr);
		pid_t started = -1;
		if(::posix_spawn(&started, words[0].c_str(), &files, &attributes, arguments.data(), environment.data()) == 0)
			process_ = started;
		posix_spawnattr_destroy(&attributes);
		posix_spawn_file_actions_destroy(&files);
	}
	closeFile(in[0]);
	closeFile(out[1]);
	input_ = in[1];
	output_ = out[0];
	if(process_ < 0) {
		post([this] {
			const auto frame = events_.frame; // it may destroy this
			if(frame) frame(FrameKind::Failed, "failed\nthe speech helper can't be started");
		});
		return;
	}
	(void)::fcntl(input_, F_SETNOSIGPIPE, 1); // a helper already gone is no reason to end the host
	reader_ = std::thread([this] { read(); });
}

HelperProcess::~HelperProcess() {
	alive_.reset();
	if(process_ > 0) (void)::kill(process_, SIGKILL); // the microphone goes off with it
	const char byte = 'w';
	if(wake_[1] >= 0) (void)!::write(wake_[1], &byte, 1); // and the reading ends
	if(reader_.joinable()) reader_.join();
	if(process_ > 0)
		while(::waitpid(process_, nullptr, 0) < 0 && errno == EINTR) {
		}
	closeFile(input_);
	closeFile(output_);
	for(int& file : wake_) closeFile(file);
}

void HelperProcess::stop() const {
	const char byte = 's';
	if(input_ >= 0) (void)!::write(input_, &byte, 1);
}

bool HelperProcess::waitForOutput() const {
	std::array<pollfd, 2> files{{{output_, POLLIN, 0}, {wake_[0], POLLIN, 0}}};
	while(::poll(files.data(), static_cast<nfds_t>(files.size()), -1) < 0)
		if(errno != EINTR) return false;
	return files[1].revents == 0;
}

void HelperProcess::read() {
	FrameReader frames;
	std::vector<char> bytes(std::size_t{16} * 1024);
	while(waitForOutput()) {
		const ssize_t count = ::read(output_, bytes.data(), bytes.size());
		if(count < 0 && errno == EINTR) continue;
		if(count <= 0) break;
		const bool more = frames.read({bytes.data(), static_cast<std::size_t>(count)},
		                              [this](FrameKind kind, std::string_view carried) {
			                              post([this, kind, copy = std::string(carried)] {
				                              const auto frame = events_.frame; // it may destroy this
				                              if(frame) frame(kind, copy);
			                              });
		                              });
		if(!more) break;
	}
	post([this] {
		const auto ended = events_.ended; // it may destroy this
		if(ended) ended();
	});
}

void HelperProcess::post(std::function<void()> event) {
	executor_.post([alive = std::weak_ptr<bool>(alive_), event = std::move(event)] {
		if(!alive.expired()) event();
	});
}

/* What is made of it */

std::vector<std::string> helperEnvironment(const char* const* environment) {
	constexpr std::array<std::string_view, 8> kept{"HOME", "USER",   "LOGNAME",  "TMPDIR",
	                                               "LANG", "LC_ALL", "LC_CTYPE", "__CF_USER_TEXT_ENCODING"};
	std::vector<std::string> carried;
	for(; environment && *environment; ++environment) {
		const std::string_view variable = *environment;
		if(std::ranges::contains(kept, variable.substr(0, variable.find('=')))) carried.emplace_back(variable);
	}
	return carried;
}

std::optional<Problem> helperProblem() {
	@autoreleasepool {
		NSDictionary* const said = NSBundle.mainBundle.infoDictionary;
		if(said[@"NSMicrophoneUsageDescription"] && said[@"NSSpeechRecognitionUsageDescription"]) return std::nullopt;
	}
	return Problem{"none", "this program doesn't say why it would use the microphone, so macOS wouldn't let it"};
}

SystemRecogniser::SystemRecogniser(Executor& executor, std::filesystem::path helper)
    : executor_(executor), helper_(std::move(helper)) {}

std::optional<Problem> SystemRecogniser::problem() const { return helperProblem(); }

std::unique_ptr<Session> SystemRecogniser::listen(Request request, Handlers handlers) {
	return std::make_unique<SystemSession>(executor_, helper_, request.language, std::move(handlers));
}

OpenMicrophone systemMicrophone(Executor& executor, const std::filesystem::path& helper) {
	if(helper.empty() || helperProblem()) return nullptr;
	return [&executor, helper](MicrophoneEvents events) -> std::unique_ptr<Microphone> {
		return std::make_unique<HelperCapture>(executor, helper, std::move(events));
	};
}

} // namespace affresco::speech
