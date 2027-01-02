#pragma once

/// @file
/// A client of a server, run as its own document with no window: what its screen would show is read from it.

#include <affresco/core/Executor.hpp>
#include <affresco/core/Json.hpp>
#include <affresco/core/Loop.hpp>
#include <affresco/core/ProgramConsole.hpp>
#include <affresco/document/DocumentRuntime.hpp>
#include <affresco/document/Rules.hpp>
#include <affresco/net/Client.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace affresco::serving::test {

/// Runs what the network's thread posts when the test asks.
class Posted final : public Executor {
public:
	/// Keeps a task for the next run. @param task It.
	void post(std::function<void()> task) override {
		const std::scoped_lock lock(mutex_);
		tasks_.push_back(std::move(task));
	}
	/// Runs what was posted.
	void run() {
		std::vector<std::function<void()>> tasks;
		{
			const std::scoped_lock lock(mutex_);
			tasks.swap(tasks_);
		}
		for(const std::function<void()>& task : tasks) task();
	}

private:
	std::mutex mutex_;                         ///< Guards tasks_.
	std::vector<std::function<void()>> tasks_; ///< What waits.
};

/// A clock that goes.
class RealClock final : public Clock {
public:
	/// The time that goes by. @return The steady clock's seconds.
	[[nodiscard]] double seconds() const noexcept override {
		return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}
};

/// A client, open, with no window.
class Opened {
public:
	/// Opens it on a server. @param document Its screen. @param folder Where its files are. @param port The server's.
	Opened(json document, const std::string& folder, int port)
	    : versions_(rules_, std::move(document)), runtime_(versions_, folder) {
		const std::string address = "http://127.0.0.1:" + std::to_string(port);
		runtime_.onError.connect([this](const std::string& error) { errors.push_back(error); });
		runtime_.setExecutor(&posted_);
		REQUIRE_FALSE(network_.allow(address));
		runtime_.setNetwork(&network_);
		runtime_.setServerAddress(address);
		runtime_.start(loop_);
	}
	/// What an expression of the program gives now. @param text It, in Lisp. @return Its value, printed.
	std::string value(const std::string& text) {
		const ConsoleResult result = runtime_.console().evaluate(
		    {.text = text, .file = {}, .space = {}, .origin = {}, .line = 1, .column = 1, .wholeFile = false});
		CHECK_MESSAGE(!result.error, text << ": " << result.error.value_or(""));
		return result.values.empty() ? "" : result.values.back();
	}
	/// Waits until an expression gives something that holds a text. @param text The expression. @param holds The text.
	/// @return What it gave last.
	std::string await(const std::string& text, const std::string& holds) {
		const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(8);
		std::string last;
		do {
			posted_.run();
			loop_.turn();
			last = value(text);
			if(last.contains(holds)) return last;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		} while(std::chrono::steady_clock::now() < until);
		FAIL_CHECK(text << " never held " << holds << ": " << last);
		return last;
	}
	/// Puts something in the state, as the person does. @param name Its name. @param is It.
	void set(const std::string& name, const json& is) {
		const json change = {{"op", "replace"}, {"path", "/state/" + name}, {"value", is}};
		const RevisionResult done = versions_.submit({{"author", "user"}, {"patch", json::array({change})}});
		CHECK_MESSAGE(done.status == RevisionStatus::Applied, done.error);
	}
	/// Comes in with a token, at its door. @param token The token.
	void enter(const std::string& token) {
		(void)await("connection.server.signedOut", "true");
		set("token", token);
		act("enter");
	}
	/// Runs one of its actions. @param action Its name.
	void act(const std::string& action) { runtime_.runAction(action, nullptr); }

	std::vector<std::string> errors; ///< What went wrong in it.

private:
	RealClock clock_;                 ///< The time.
	TaskLoop loop_{clock_};           ///< What runs later.
	Posted posted_;                   ///< What the network says.
	net::Client network_{posted_};    ///< The way out.
	format::Rules rules_;             ///< The format's rules.
	vcs::Repository versions_;        ///< Its history.
	format::DocumentRuntime runtime_; ///< What runs it.
};

} // namespace affresco::serving::test
