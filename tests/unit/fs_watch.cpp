/// @file
/// @brief The file watcher: ignore globs, a DirectoryModel's listing and its change ranges as files come and go, and
/// the `watch` provider's stream, confined to its root.

#include "Helpers.hpp"
#include "HistoryFiles.hpp"
#include "Providers.hpp"
#include "files/Watcher.hpp"

#include <affresco/services/DirectoryModel.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using affresco::ModelChange;
using affresco::services::DirectoryModel;
using affresco::services::globMatches;

namespace {

/// @brief How long one run of some work takes, measured over about as long a time at every size: at a quarter of the
/// largest size it runs four times, and the mean is given. A busy machine then interrupts every size alike, where the
/// fastest of a few short runs escapes what one long run can't. (A shared costOf() in Helpers.hpp could replace it.)
/// @param largest The largest size measured.
/// @param size This size.
/// @param once Runs the work once and says how many seconds what it measures took.
/// @return The seconds of one run.
double perRun(std::size_t largest, std::size_t size, const std::function<double()>& once) {
	const std::size_t times = std::max<std::size_t>(1, largest / size);
	double total = 0;
	for(std::size_t time = 0; time < times; ++time) total += once();
	return total / static_cast<double>(times);
}

/// @brief How long a test waits for the system at most: ten seconds, scaled as timeLimit() scales a build's times, so a
/// loaded or instrumented machine waits longer (only a failing wait waits that long).
constexpr std::chrono::milliseconds longestWait{static_cast<long long>(affresco::test::timeLimit(10.0) * 1000)};

/// @brief An executor whose posted tasks the test runs by hand, on the main thread.
class PumpedExecutor final : public affresco::Executor {
public:
	/// @brief Queues a task.
	/// @param task The task.
	void post(std::function<void()> task) override {
		const std::scoped_lock lock(mutex_);
		tasks_.push_back(std::move(task));
		posted_.notify_all();
	}
	/// @brief Runs posted tasks until a condition holds.
	/// @param done The condition, checked after each batch.
	/// @param most How long at most.
	/// @return Whether it held in time.
	bool pumpUntil(const std::function<bool()>& done, std::chrono::milliseconds most = longestWait) {
		const auto end = std::chrono::steady_clock::now() + most;
		while(!done()) {
			std::vector<std::function<void()>> tasks;
			{
				std::unique_lock lock(mutex_);
				if(!posted_.wait_until(lock, end, [this] { return !tasks_.empty(); })) return done();
				tasks.swap(tasks_);
			}
			for(const auto& task : tasks) task();
		}
		return true;
	}

private:
	std::mutex mutex_;                         ///< Guards tasks_.
	std::condition_variable posted_;           ///< Signalled at each post.
	std::vector<std::function<void()>> tasks_; ///< Waiting to run.
};

/// @brief A new, empty folder of its own under the system's temporary folder (a unique name, so two runs at once
/// never share it), by its canonical path, as roots are; removed with everything in it at the end.
struct WatchedFolder {
	affresco::test::TemporaryFolder made;                                 ///< The folder, removed at the end.
	std::filesystem::path path = std::filesystem::canonical(made.path()); ///< Its canonical path.
};

/// @brief Writes a text file.
/// @param path Where.
/// @param text What.
void writeText(const std::filesystem::path& path, const std::string& text) { std::ofstream(path) << text; }

/// @brief The paths of a model's rows, in order.
/// @param model The model.
/// @return The paths.
std::vector<std::string> paths(const DirectoryModel& model) {
	std::vector<std::string> all;
	for(std::size_t index = 0; index < model.size(); ++index) all.push_back(model.entry(index).path);
	return all;
}

/// @brief A subscription the test reads: its events, collected under a lock.
class StreamCall final : public affresco::services::Call {
public:
	/// @brief The arguments it was made with.
	const json& arguments() const noexcept override { return arguments_; }
	/// @brief The token of its stop source, which is never asked to stop.
	std::stop_token stopToken() const noexcept override { return stop_.get_token(); }
	/// @brief Ignores progress.
	void progress(json) override {}
	/// @brief Collects an event, under the lock. @param event The event.
	void event(json event) override {
		const std::scoped_lock lock(mutex_);
		events_.push_back(std::move(event));
	}
	/// @brief Ignores the end of the subscription.
	void finish(json) override {}
	/// @brief Ignores a failure.
	void fail(std::string, std::string, json) override {}
	/// @brief The paths the events named so far.
	/// @return The paths.
	std::vector<std::string> paths() {
		const std::scoped_lock lock(mutex_);
		std::vector<std::string> all;
		for(const json& event : events_)
			for(const json& change : event.at("changes")) all.push_back(change.at("path").get<std::string>());
		return all;
	}

private:
	json arguments_ = json::object(); ///< No arguments.
	std::stop_source stop_;           ///< Never asked.
	std::mutex mutex_;                ///< Guards events_.
	std::vector<json> events_;        ///< Those heard.
};

/// @brief Waits for a condition, polling.
/// @param done The condition.
/// @return Whether it held within longestWait.
bool waitFor(const std::function<bool()>& done) {
	const auto end = std::chrono::steady_clock::now() + longestWait;
	while(!done())
		if(std::chrono::steady_clock::now() > end) return false;
		else std::this_thread::sleep_for(std::chrono::milliseconds(10));
	return true;
}

} // namespace

TEST_CASE("fs watch: ignore globs match a name anywhere, or a whole path") {
	CHECK(globMatches("node_modules", "src/node_modules"));
	CHECK(globMatches("*.o", "build/main.o"));
	CHECK_FALSE(globMatches("*.o", "main.oo"));
	CHECK(globMatches("build/**", "build/a/b.o"));
	CHECK_FALSE(globMatches("build/*", "build/a/b.o"));
	CHECK(globMatches("**/*.log", "a/b/c.log"));
	CHECK(globMatches("?.txt", "a.txt"));
	CHECK_FALSE(globMatches("src/*.cpp", "lib/src/a.cpp"));
}

TEST_CASE("fs watch: globs keep their meaning at the edges") {
	CHECK(globMatches("a/**/b", "a/b"));
	CHECK(globMatches("a/**/b", "a/x/y/b"));
	CHECK_FALSE(globMatches("a/**/b", "a/xb"));
	CHECK(globMatches("a/**", "a/"));
	CHECK(globMatches("**", "a/b/c"));
	CHECK(globMatches("a*/b", "a/b"));
	CHECK_FALSE(globMatches("a*/b", "ax/y/b"));
	CHECK_FALSE(globMatches("a?b", "a/b"));
	CHECK(globMatches("*", ""));
	CHECK_FALSE(globMatches("?", ""));
	CHECK(globMatches(std::string(300, 'a') + "*", std::string(301, 'a'))); // longer than the states on the stack
	CHECK_FALSE(globMatches(std::string(300, 'a') + "?", std::string(300, 'a')));
}

// Linear time is a growth: a name four times as long takes about four times as long to match, where a glob that
// backtracked would take longer at each size than the run has. A ratio, not a time, so a loaded or instrumented
// machine passes as an idle one does; the time limit only ends a run that backtracks
TEST_CASE("fs watch: a pathological ignore glob takes linear time" * doctest::timeout(affresco::test::timeLimit(10))) {
	// A screen gives the globs (up to 64, of up to 200 bytes): one that backtracked would stall the watcher's thread
	std::string glob;
	for(int star = 0; star < 40; ++star) glob += "*a";
	glob += 'b';
	const auto deep = [](std::size_t levels) {
		std::string path;
		for(std::size_t level = 0; level < levels; ++level) path += "a/";
		return path;
	};
	CHECK_FALSE(globMatches(glob, std::string(150, 'a')));
	CHECK_FALSE(globMatches(glob, "src/" + std::string(150, 'a')));
	CHECK_FALSE(globMatches("**/a/**/a/**/a/**/b", deep(64)));
	const std::vector<std::pair<std::string, std::function<std::string(std::size_t)>>> shapes = {
	    {glob, [](std::size_t size) { return std::string(size, 'a'); }},
	    {glob, [](std::size_t size) { return "src/" + std::string(size, 'a'); }},
	    {"**/a/**/a/**/a/**/b", [&](std::size_t size) { return deep(size / 2U); }}};
	for(const auto& [pattern, path] : shapes) {
		CAPTURE(pattern);
		const double growth = affresco::test::growthBelow(
		    8.0,
		    [&](std::size_t size) {
			    const std::string name = path(size);
			    bool matched = false;
			    const double seconds = perRun(600, size, [&] {
				    return affresco::test::secondsOf([&] { // many times: a single match is microseconds
					    for(int time = 0; time < 200; ++time) matched = globMatches(pattern, name) || matched;
				    });
			    });
			    CHECK_FALSE(matched);
			    return seconds;
		    },
		    600);
		CAPTURE(growth);
		CHECK(growth < 8.0);
	}
}

TEST_CASE("fs watch: a directory model lists folders first, by name, and leaves ignored paths out") {
	const WatchedFolder folder;
	std::filesystem::create_directories(folder.path / "src" / "deep");
	std::filesystem::create_directories(folder.path / ".git");
	writeText(folder.path / "b.txt", "b");
	writeText(folder.path / "a.txt", "a");
	writeText(folder.path / "src" / "main.cpp", "int main() {}");
	writeText(folder.path / "src" / "deep" / "x.hpp", "");
	PumpedExecutor executor;
	const auto model = DirectoryModel::open(executor, folder.path, {.ignore = {".git"}, .watch = false});
	REQUIRE(executor.pumpUntil([&] { return model->ready(); }));
	CHECK(paths(*model) ==
	      std::vector<std::string>{"src", "src/deep", "src/deep/x.hpp", "src/main.cpp", "a.txt", "b.txt"});
	CHECK(model->row(3) ==
	      json{{"path", "src/main.cpp"}, {"name", "main.cpp"}, {"kind", "file"}, {"depth", 1}, {"size", 13}});
	CHECK(model->row(0).at("size").is_null());
	CHECK(model->find("src/deep") == std::size_t{1});
	CHECK(model->subtreeEnd(0) == 4);
	CHECK_FALSE(model->find(".git"));
}

namespace {

/// @brief Makes small changes in a watched folder of its own, checking after each that the rows its changes report,
/// applied to the rows before, are the rows after.
/// @return How many resets it reported.
std::size_t resetsWhileChanging() {
	const WatchedFolder folder;
	std::filesystem::create_directories(folder.path / "old" / "inner");
	writeText(folder.path / "old" / "inner" / "one.txt", "1");
	writeText(folder.path / "keep.txt", "k");
	PumpedExecutor executor;
	const auto model =
	    DirectoryModel::open(executor, folder.path, {.ignore = {}, .debounce = std::chrono::milliseconds(20)});
	REQUIRE(executor.pumpUntil([&] { return model->ready(); }));
	CHECK(model->watching());
	REQUIRE(model->size() == 4);
	std::vector<std::string> rows = paths(*model); // what the changes say the rows are
	std::size_t resets = 0;
	(void)model->onChange.connect([&](const ModelChange& change) { // sent as each change is made
		const auto first = rows.begin() + static_cast<std::ptrdiff_t>(std::min(change.first, rows.size()));
		switch(change.kind) {
		case ModelChange::Kind::Inserted:
			for(std::size_t at = 0; at < change.count; ++at)
				rows.insert(first + static_cast<std::ptrdiff_t>(at), model->entry(change.first + at).path);
			break;
		case ModelChange::Kind::Removed: {
			const std::size_t end = std::min(change.first + change.count, rows.size());
			if(change.first < end) rows.erase(first, rows.begin() + static_cast<std::ptrdiff_t>(end));
			break;
		}
		case ModelChange::Kind::Changed: break; // the same paths
		case ModelChange::Kind::Reset:
			++resets;
			rows = paths(*model);
			break;
		}
	});

	writeText(folder.path / "new.txt", "n");
	REQUIRE(executor.pumpUntil([&] { return model->find("new.txt").has_value(); }));
	CHECK(paths(*model) == std::vector<std::string>{"old", "old/inner", "old/inner/one.txt", "keep.txt", "new.txt"});
	CHECK(rows == paths(*model));

	std::filesystem::remove_all(folder.path / "old");
	REQUIRE(executor.pumpUntil([&] { return !model->find("old").has_value(); }));
	CHECK(paths(*model) == std::vector<std::string>{"keep.txt", "new.txt"});
	CHECK(rows == paths(*model));

	std::filesystem::create_directories(folder.path / "made" / "sub");
	writeText(folder.path / "made" / "sub" / "f.txt", "f");
	REQUIRE(executor.pumpUntil([&] { return model->find("made/sub/f.txt").has_value(); }));
	CHECK(paths(*model) == std::vector<std::string>{"made", "made/sub", "made/sub/f.txt", "keep.txt", "new.txt"});
	CHECK(rows == paths(*model));
	return resets;
}

} // namespace

// The rows the changes report, applied to the rows before, are the rows after: however the system splits its events
// (under load one removal can come as several), the ranges say what happened, and no small change is a reset. The
// system may drop events under load, and the watcher then lists the folder again (a reset): a reset only fails the
// case when it comes on every try, as a model that resets on small changes does, never when the system dropped
// events once
TEST_CASE("fs watch: a watched model reports what changes as ranges of rows") {
	std::size_t resets = resetsWhileChanging();
	for(int again = 0; again < 2 && resets > 0; ++again) resets = std::min(resets, resetsWhileChanging());
	CHECK(resets == 0);
}

TEST_CASE("fs watch: the watch provider streams changes under its root, without ignored ones, at most 4 at once") {
	const WatchedFolder folder;
	PumpedExecutor executor;
	const auto provider = affresco::services::makeWatchProvider();
	const json configuration = {{"root", "work"}, {"ignore", {"*.tmp"}}, {"debounce", 20}};
	auto service = provider->create(configuration, {executor, {folder.path, "work", std::nullopt, ""}, {}, {}});
	const auto call = std::make_shared<StreamCall>();
	REQUIRE_FALSE(service->subscribe("changes", call));
	CHECK(service->subscribe("other", call));
	writeText(folder.path / "scratch.tmp", "");
	writeText(folder.path / "seen.txt", "");
	REQUIRE(waitFor([&] { return std::ranges::contains(call->paths(), std::string("seen.txt")); }));
	CHECK_FALSE(std::ranges::contains(call->paths(), std::string("scratch.tmp")));
	for(const std::string& path : call->paths()) CHECK_FALSE(path.starts_with(".."));
	for(int more = 0; more < 3; ++more) CHECK_FALSE(service->subscribe("changes", std::make_shared<StreamCall>()));
	CHECK(service->subscribe("changes", std::make_shared<StreamCall>()));
}
