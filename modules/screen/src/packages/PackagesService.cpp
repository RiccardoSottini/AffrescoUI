/// @file
/// @brief The `packages` service (PackagesService.hpp): `export`, `inspect`, `install`, `catalogue` and `setAside`,
/// each on a thread of its own (or at once, for scripted runs), every message naming the roots a screen knows instead
/// of the folders they are. The methods' work is in PackagesVersions.cpp and PackagesCatalogue.cpp.

#include "packages/PackagesService.hpp"
#include "affresco/core/Portable.hpp"
#include "affresco/format/Package.hpp"

#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace affresco::detail {

namespace fs = std::filesystem;

PlaceNames::PlaceNames(const PackagesGrant& grant) {
	for(const auto& [name, root] : grant.roots) add(root, name + ":");
	if(!grant.dataDirectory.empty()) add(grant.dataDirectory, "data:");
	add(fs::temp_directory_path(), "");
	for(const char* variable : {"HOME", "USERPROFILE"})
		if(const std::optional<std::string> home = affresco::environmentVariable(variable); home && !home->empty())
			add(*home, "~/");
	// The longest first, so a root inside the home folder is named as the root
	std::ranges::sort(places_, [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
}

std::string PlaceNames::operator()(std::string text) const {
	for(const auto& [path, name] : places_)
		for(auto at = text.find(path); at != std::string::npos; at = text.find(path, at + name.size())) {
			std::size_t length = path.size();
			if(at + length < text.size() && (text[at + length] == '/' || text[at + length] == '\\')) ++length;
			text.replace(at, length, name);
		}
	return text;
}

std::vector<std::string> PlaceNames::privateTexts() const {
	std::vector<std::string> texts;
	for(const auto& [path, name] : places_)
		if(!name.empty()) texts.push_back(path);
	return texts;
}

void PlaceNames::add(const fs::path& folder, const std::string& name) {
	std::error_code error;
	for(const fs::path& path : {fs::absolute(folder, error).lexically_normal(), fs::weakly_canonical(folder, error)}) {
		std::string text = path.string();
		while(text.size() > 1 && (text.back() == '/' || text.back() == '\\')) text.pop_back();
		if(text.size() > 1 && std::ranges::none_of(places_, [&](const auto& place) { return place.first == text; }))
			places_.emplace_back(std::move(text), name);
	}
}

namespace {

using services::Call;
using services::Effect;
using services::MethodSpec;

/// @brief The most calls that run at once.
constexpr std::size_t maxCalls = 4;

/// @brief The longest author's name.
constexpr std::size_t maxAuthorLength = 200;

/// @brief The `packages` service.
class PackagesService final : public services::Service {
public:
	/// @brief Serves a grant.
	/// @param grant What it may touch.
	/// @param now Whether each call's work runs before invoke() returns (ServiceContext::now).
	PackagesService(PackagesGrant grant, bool now) : grant_(std::move(grant)), now_(now) {}
	/// @brief Asks each call's work to stop, and waits for it.
	~PackagesService() override {
		for(Task& task : tasks_) task.thread.request_stop();
		tasks_.clear(); // joins
	}
	PackagesService(const PackagesService&) = delete;
	PackagesService& operator=(const PackagesService&) = delete;
	PackagesService(PackagesService&&) = delete;
	PackagesService& operator=(PackagesService&&) = delete;

	/// @brief Starts a call to one of its methods. Main thread; returns at once (or once done, for scripted runs).
	/// @param method The method (its arguments already checked).
	/// @param call Where the result goes.
	/// @return An error if the call can't start, else std::nullopt.
	std::optional<std::string> invoke(const MethodSpec& method, std::shared_ptr<Call> call) override {
		std::erase_if(tasks_, [](const Task& task) { return task.done->load(); });
		if(tasks_.size() >= maxCalls) return "busy: " + std::to_string(maxCalls) + " packages are being made already";
		auto work = [this, name = method.name, call](const std::stop_token& stop) { run(name, *call, stop); };
		if(now_) {
			work(std::stop_token{});
			return std::nullopt;
		}
		auto done = std::make_shared<std::atomic<bool>>(false);
		std::jthread thread([work = std::move(work), done](const std::stop_token& stop) {
			work(stop);
			done->store(true);
		});
		tasks_.push_back({std::move(done), std::move(thread)});
		return std::nullopt;
	}

private:
	/// @brief One call's work, on its thread.
	struct Task {
		std::shared_ptr<std::atomic<bool>> done = {}; ///< Set when its work returns.
		std::jthread thread = {};                     ///< Its thread.
	};

	/// @brief Does a call's work and ends it.
	/// @param method The method's name.
	/// @param call The call.
	/// @param stop The service's stop token.
	void run(const std::string& method, Call& call, const std::stop_token& stop) const {
		const PlaceNames names(grant_);
		try {
			const json& with = call.arguments();
			json result;
			if(method == "export") result = exportVersion(grant_, with, stop);
			else if(method == "inspect") result = inspectVersion(grant_, with);
			else if(method == "catalogue") result = catalogueEntries(grant_);
			else if(method == "setAside") result = setAsideData(grant_, with);
			else result = installVersion(grant_, with, stop);
			call.finish(std::move(result));
		} catch(const PackagesFailure& failure) {
			call.fail(failure.code(), names(failure.what()));
		} catch(const std::exception& failure) {
			call.fail("failed", names(failure.what()));
		}
	}

	PackagesGrant grant_;     ///< See the constructor.
	bool now_ = false;        ///< See the constructor.
	std::vector<Task> tasks_; ///< The calls started, finished ones pruned at each invoke().
};

/// @brief The schema of a text of at most some bytes.
/// @param most The most.
/// @return It.
json textOf(std::size_t most) { return {{"type", "string"}, {"maxLength", most}}; }

/// @brief The schema of a root's, an app folder's or a catalogue's name.
/// @return It.
json nameText() { return {{"type", "string"}, {"minLength", 1}, {"maxLength", maxShortText}}; }

/// @brief The schema of a call's arguments: an object of exactly these properties.
/// @param properties Each property's schema.
/// @param required The ones a call must give.
/// @return It: type, required (if any), properties and additionalProperties, in that order.
json argumentsOf(json properties, json required = json::array()) {
	json schema = {{"type", "object"}};
	if(!required.empty()) schema["required"] = std::move(required);
	schema["properties"] = std::move(properties);
	schema["additionalProperties"] = false;
	return schema;
}

/// @brief `export`: a package of an app in a root.
/// @return Its method.
MethodSpec exportMethod() {
	return {"export",
	        Effect::Read,
	        false,
	        false,
	        argumentsOf({{"root", nameText()},
	                     {"app", nameText()},
	                     {"name", textOf(format::maxPackageNameLength)},
	                     {"release", textOf(32)},
	                     {"description", textOf(format::maxPackageDescriptionLength)},
	                     {"author", textOf(maxAuthorLength)},
	                     {"whole", {{"type", "boolean"}}}},
	                    {"root", "app", "name"}),
	        "a package of an app in a root, its changes or the whole app: {package, summary, leftOut: {records, "
	        "commits}}"};
}

/// @brief `inspect`: what installing a package would do.
/// @return Its method.
MethodSpec inspectMethod() {
	return {"inspect",
	        Effect::Read,
	        false,
	        false,
	        argumentsOf({{"package", {{"type", "object"}}}, {"catalogue", nameText()}, {"release", textOf(32)}}),
	        "what installing a package (or a catalogue's entry: catalogue, release?) would do, against the copy of "
	        "its app a root holds: {summary, listed?}, with its problems"};
}

/// @brief `install`: a package installed as a new app.
/// @return Its method.
MethodSpec installMethod() {
	return {"install",
	        Effect::Write,
	        false,
	        false,
	        argumentsOf({{"package", {{"type", "object"}}},
	                     {"catalogue", nameText()},
	                     {"release", textOf(32)},
	                     {"id", nameText()},
	                     {"name", {{"type", "string"}, {"minLength", 1}, {"maxLength", format::maxPackageNameLength}}}},
	                    {"id", "name"}),
	        "installs a package (or a catalogue's entry: catalogue, release?) as a new app in the writable root, its "
	        "changes a proposal only the person accepts: {id, sub, proposal}"};
}

/// @brief `catalogue`: the entries of the granted catalogue.
/// @return Its method.
MethodSpec catalogueMethod() {
	return {"catalogue",
	        Effect::Read,
	        false,
	        false,
	        argumentsOf(json::object()),
	        "the entries of the catalogue the host grants: {name, updated, signed, entries: [{id, kind, title, "
	        "description, release, base, installed}]}"};
}

/// @brief `setAside`: the data kept for a folder set aside.
/// @return Its method.
MethodSpec setAsideMethod() {
	return {"setAside",
	        Effect::Write,
	        false,
	        false,
	        argumentsOf({{"app", nameText()}}, {"app"}),
	        "sets aside (never erases) the data kept for a folder of the writable root, its app deleted or a new one "
	        "about to open there, so that it starts empty: {moved}"};
}

/// @brief The `packages` provider.
class PackagesProvider final : public services::Provider {
public:
	/// @brief Serves a grant.
	/// @param grant What it may touch.
	explicit PackagesProvider(PackagesGrant grant) : grant_(std::move(grant)) {}

	/// @brief The name declarations use.
	/// @return "packages".
	std::string_view name() const override { return "packages"; }
	/// @brief One sentence for the catalog.
	/// @return It.
	std::string_view about() const override {
		return "the host's apps exported as one shared file, and shared files or a catalogue's entries reviewed and "
		       "installed as new apps, and the data of an app deleted set aside";
	}
	/// @brief The JSON Schema of its configuration.
	/// @return An empty object: it takes none.
	json configurationSchema() const override {
		return {{"type", "object"}, {"additionalProperties", false}, {"properties", json::object()}};
	}
	/// @brief Its methods.
	/// @return export, inspect, install, catalogue and setAside.
	std::vector<MethodSpec> methods(const json& /*configuration*/) const override {
		// None may be added by a revision: what it reads and writes is the person's apps, not the screen's
		return {exportMethod(), inspectMethod(), installMethod(), catalogueMethod(), setAsideMethod()};
	}
	/// @brief Creates the service. Main thread.
	/// @param context What it works with: whether calls run at once.
	/// @return The service.
	std::unique_ptr<services::Service> create(const json& /*configuration*/,
	                                          services::ServiceContext context) override {
		return std::make_unique<PackagesService>(grant_, context.now);
	}

private:
	PackagesGrant grant_; ///< See the constructor.
};

} // namespace

} // namespace affresco::detail

namespace affresco {

std::unique_ptr<services::Provider> makePackagesProvider(PackagesGrant grant) {
	return std::make_unique<detail::PackagesProvider>(std::move(grant));
}

} // namespace affresco
