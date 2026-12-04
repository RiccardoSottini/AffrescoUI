/// @file
/// @brief The "search" workloads: the services' search engine (affresco/services/Search.hpp) over a generated folder
/// of 2,000 code-like files of 200 lines (about 10 MB): a word found in every file with one thread and with eight, an
/// expression, and a search capped at 100 results, which must stop early; the 100,000 files of a large folder listed;
/// an 8 MiB file read through an `fs` service; and a workspace of 10 `fs` and `search` services loaded and each called
/// once, with what it keeps (retainedBytes). No window.

#include "Bench.hpp"

#include <affresco/core/Executor.hpp>
#include <affresco/core/Services.hpp>
#include <affresco/services/Search.hpp>
#include <affresco/services/ServiceRegistry.hpp>

#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <fstream>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

namespace affresco::bench {
namespace {

/// @brief A folder of its own under the system's temporary folder holding the files, removed with the object.
struct TempFolder {
	/// @brief Where it is: a random name, so that runs don't meet.
	std::filesystem::path folder =
	    std::filesystem::temp_directory_path() / ("aui-bench-search-" + std::to_string(std::random_device{}()));

	/// @brief Writes the files, some per subfolder: lines of a few words, the same on every machine.
	/// @param files How many files.
	/// @param lines The lines of each.
	/// @param perFolder The files of each subfolder.
	TempFolder(std::size_t files, std::size_t lines, std::size_t perFolder = 10) {
		static constexpr const char* words[] = {"int", "value", "return", "if", "(count", "+", "1);", "// note"};
		std::filesystem::create_directories(folder);
		std::uint32_t random = 2017; // a linear congruential generator, as engine.cpp's
		for(std::size_t file = 0; file < files; ++file) {
			const std::filesystem::path sub = folder / ("module" + std::to_string(file / perFolder));
			std::filesystem::create_directories(sub);
			std::string text;
			for(std::size_t line = 0; line < lines; ++line) {
				random = random * 1664525u + 1013904223u;
				for(std::uint32_t word = 0, count = 3 + (random >> 8) % 6; word < count; ++word)
					(text += word ? " " : "\t") += words[(random >> (word + 4)) % std::size(words)];
				text += '\n';
			}
			std::ofstream(sub / ("file" + std::to_string(file) + ".cpp"), std::ios::binary) << text;
		}
	}
	/// @brief Removes the folder.
	~TempFolder() {
		std::error_code error;
		std::filesystem::remove_all(folder, error);
	}
	TempFolder(const TempFolder&) = delete;
	TempFolder& operator=(const TempFolder&) = delete;
};

/// @brief A workload searching the folder.
/// @param name Its name.
/// @param folder The folder.
/// @param query The query.
/// @return The workload.
Workload searching(std::string name, std::shared_ptr<const TempFolder> folder, services::SearchQuery query) {
	Workload workload{.name = std::move(name), .unit = "ms", .runs = 5};
	workload.step = [folder = std::move(folder), query = std::move(query)] {
		services::SearchSummary summary;
		std::size_t found = 0;
		const std::optional<std::string> error = services::searchFiles(
		    folder->folder, query, std::stop_token{},
		    [&found](services::SearchFile&& file) { found += file.matches.size(); }, summary);
		if(error) throw std::runtime_error("search: " + *error);
		if(found == 0) throw std::runtime_error("search: nothing found");
	};
	return workload;
}

/// @brief "search/files-100000": the files of a folder of 100,000, a hundred per subfolder, listed as a search would
/// search them. The folder is written at the first run, the warm-up, so only this workload pays for it.
/// @return The workload.
Workload listingLarge() {
	static constexpr std::size_t count = 100000;
	const auto folder = std::make_shared<std::unique_ptr<const TempFolder>>();
	Workload workload{.name = "search/files-100000", .unit = "ms", .runs = 5};
	workload.step = [folder] {
		if(!*folder) *folder = std::make_unique<const TempFolder>(count, 1, 100);
		services::SearchQuery query;
		query.maxFiles = count;
		std::vector<std::string> paths;
		bool truncated = false;
		const std::optional<std::string> error =
		    services::listFiles((*folder)->folder, query, std::stop_token{}, paths, truncated);
		if(error) throw std::runtime_error("files: " + *error);
		if(paths.size() != count) throw std::runtime_error("files: " + std::to_string(paths.size()) + " listed");
	};
	return workload;
}

/// @brief The main thread of a registry: what services post, run when the bench drains it.
class QueuedExecutor final : public Executor {
public:
	/// @brief Queues a task until drain(). @param task The task.
	void post(std::function<void()> task) override { tasks_.push_back(std::move(task)); }
	/// @brief Runs what was posted, and what that posts.
	void drain() {
		while(!tasks_.empty()) {
			const std::function<void()> task = std::move(tasks_.front());
			tasks_.pop_front();
			task();
		}
	}

private:
	std::deque<std::function<void()>> tasks_; ///< Posted, not yet run.
};

/// @brief A call whose result the bench checks: finished, with a result.
class CheckedCall final : public services::Call {
public:
	/// @brief A call with arguments.
	/// @param arguments Its `with`.
	explicit CheckedCall(json arguments) : arguments_(std::move(arguments)) {}
	/// @brief The arguments it was made with.
	const json& arguments() const noexcept override { return arguments_; }
	/// @brief A token that never asks to stop.
	std::stop_token stopToken() const noexcept override { return {}; }
	/// @brief Ignores progress.
	void progress(json /*progress*/) override {}
	/// @brief Ignores a stream's events.
	void event(json /*event*/) override {}
	/// @brief Keeps the result. @param result The result.
	void finish(json result) override { result_ = std::move(result); }
	/// @brief Throws the error, which fails the workload. @param code A short code. @param message For people.
	/// @throws std::runtime_error Always.
	void fail(std::string code, std::string message, json /*data*/) override {
		throw std::runtime_error(code + ": " + message);
	}
	/// @brief The result.
	/// @return It; null until finished.
	[[nodiscard]] const json& result() const noexcept { return result_; }

private:
	json arguments_; ///< See the constructor.
	json result_;    ///< Once finished.
};

/// @brief A registry whose services do each call's work before invoke() returns, on a root.
struct Workspace {
	QueuedExecutor executor;            ///< Its main thread.
	services::ServiceRegistry registry; ///< The registry.

	/// @brief Grants the folder as the root "workspace" and loads the services.
	/// @param folder The folder.
	/// @param section The services' declarations.
	Workspace(const std::filesystem::path& folder, const json& section) {
		registry.addRoot("workspace", folder);
		registry.setExecutor(&executor);
		registry.setInline(true);
		if(!registry.load(section).empty()) throw std::runtime_error("workspace: a service was refused");
	}
	/// @brief Calls a method and checks it finished.
	/// @param service The service.
	/// @param method The method.
	/// @param with Its arguments.
	/// @return Its result.
	json call(std::string_view service, std::string_view method, json with) {
		const auto call = std::make_shared<CheckedCall>(std::move(with));
		if(const std::optional<std::string> refused = registry.invoke(service, method, call))
			throw std::runtime_error(std::string(service) + "." + std::string(method) + ": " + *refused);
		executor.drain();
		if(call->result().is_null()) throw std::runtime_error(std::string(method) + ": no result");
		return call->result();
	}
};

/// @brief "search/read-8mb": an 8 MiB text file read through an `fs` service.
/// @param folder A folder of the bench's own.
/// @return The workload.
Workload readLargest(std::shared_ptr<const TempFolder> folder) {
	std::ofstream(folder->folder / "largest.txt", std::ios::binary) << std::string(std::size_t{8} << 20, 'x');
	auto workspace =
	    std::make_shared<Workspace>(folder->folder, json{{"files", {{"provider", "fs"}, {"root", "workspace"}}}});
	Workload workload{.name = "search/read-8mb", .unit = "ms", .runs = 9};
	workload.step = [folder = std::move(folder), workspace = std::move(workspace)] {
		if(workspace->call("files", "read", {{"path", "largest.txt"}})["text"].get_ref<const std::string&>().size() !=
		   std::size_t{8} << 20)
			throw std::runtime_error("search/read-8mb: not the whole file");
	};
	return workload;
}

/// @brief "search/workspace-10": a workspace of 5 `fs` and 5 `search` services loaded and each called once; its
/// retainedBytes is what the loaded workspace keeps.
/// @param folder A folder of the bench's own.
/// @return The workload.
Workload workspaceOfTen(std::shared_ptr<const TempFolder> folder) {
	json section = json::object();
	for(int index = 0; index < 5; ++index) {
		section["files" + std::to_string(index)] = {{"provider", "fs"}, {"root", "workspace"}};
		section["search" + std::to_string(index)] = {{"provider", "search"}, {"root", "workspace"}};
	}
	const auto kept = std::make_shared<std::unique_ptr<Workspace>>();
	Workload workload{.name = "search/workspace-10", .unit = "us", .runs = 9};
	workload.prepare = [kept] { *kept = nullptr; };
	workload.step = [folder = std::move(folder), section = std::move(section), kept] {
		*kept = std::make_unique<Workspace>(folder->folder, section);
		for(int index = 0; index < 5; ++index) {
			(void)(*kept)->call("files" + std::to_string(index), "list", {{"path", "."}});
			(void)(*kept)->call("search" + std::to_string(index), "files", {{"folder", "module0"}});
		}
	};
	return workload;
}

} // namespace

std::vector<Workload> searchWorkloads(Context&) {
	const auto folder = std::make_shared<const TempFolder>(2000, 200);
	const services::SearchQuery word{.pattern = "value",
	                                 .options = {},
	                                 .include = {},
	                                 .exclude = {},
	                                 .maxResults = services::SearchQuery::mostResults,
	                                 .threads = 1};
	services::SearchQuery threads = word;
	threads.threads = 8;
	services::SearchQuery expression = word;
	expression.pattern = R"(\bvalue\s+\S+)";
	expression.options.regex = true;
	services::SearchQuery capped = word;
	capped.maxResults = 100;
	std::vector<Workload> workloads;
	workloads.push_back(searching("search/word", folder, word));
	workloads.push_back(searching("search/word-8-threads", folder, threads));
	workloads.push_back(searching("search/regex", folder, expression));
	workloads.push_back(searching("search/capped", folder, capped));
	workloads.push_back(listingLarge());
	workloads.push_back(readLargest(std::make_shared<const TempFolder>(0, 0)));
	workloads.push_back(workspaceOfTen(folder));
	return workloads;
}

} // namespace affresco::bench
