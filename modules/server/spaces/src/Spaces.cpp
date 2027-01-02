/// @file
/// The spaces beside a server: which there are, and who is let into which (Parts.hpp).

#include "Parts.hpp"

#include <affresco/core/Sha256.hpp>
#include <affresco/data/Model.hpp>
#include <affresco/server/Program.hpp>

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace affresco::spaces {

namespace fs = std::filesystem;
using server::Answer;
using server::Refusal;
using server::RefusalKind;

namespace {

constexpr std::string_view aloneStart = "my-"; ///< What the databases of one person's spaces are called first.

} // namespace

Refusal noSuchSpace() {
	return {.kind = RefusalKind::Missing, .message = "There is no such space, or nothing of that name in it for you."};
}

fs::path Spaces::Impl::fileOf(const Whose& whose) const {
	if(options.kept.empty()) return {};
	// A role's name is letters and digits; a person's id is anything, so its hash names the file
	return options.kept / (whose.alone() ? std::string(aloneStart) + sha256::hex(whose.person).substr(0, 32) + ".sqlite"
	                                     : whose.key + ".sqlite");
}

Space* Spaces::Impl::open(Whose whose) {
	if(spaces.size() >= options.limits.spaces) return nullptr;
	const fs::path file = fileOf(whose);
	std::string key = whose.key;
	auto made = std::make_unique<Space>(shared, options, std::move(whose), file, ++slots);
	return spaces.emplace(std::move(key), std::move(made)).first->second.get();
}

Space* Spaces::Impl::team(const std::string& name) {
	if(const auto found = spaces.find(name); found != spaces.end()) return found->second.get();
	if(name != aloneName && data::isName(name) && shared.program().roles().contains(name))
		return open({.key = name, .name = name, .role = name});
	wrong.push_back("spaces/" + name + " isn't a role of the server, so nobody would be let in: it is left out.");
	return nullptr;
}

void Spaces::Impl::openTeams() {
	std::error_code error;
	if(!options.folder.empty() && fs::is_directory(options.folder, error)) {
		for(const fs::directory_entry& entry : fs::directory_iterator(options.folder, error)) {
			const std::string name = entry.path().filename().string();
			if(name.starts_with('.') || entry.is_symlink(error) || !entry.is_directory(error)) continue;
			Space* space = team(name);
			if(!space) continue;
			try {
				space->seed(filesOf(entry.path(), options.limits));
			} catch(const std::exception& failed) {
				wrong.push_back("spaces/" + name + ": " + failed.what());
			}
		}
	}
	for(const std::string& name : options.teams) (void)team(name);
}

void Spaces::Impl::openAlone() {
	if(options.kept.empty()) return;
	std::error_code error;
	for(const fs::directory_entry& entry : fs::directory_iterator(options.kept, error)) {
		const std::string file = entry.path().filename().string();
		if(!file.starts_with(aloneStart) || !file.ends_with(".sqlite") || !entry.is_regular_file(error)) continue;
		json whose;
		try {
			whose = data::Store(entry.path()).kept(whoseName);
		} catch(const std::exception& failed) {
			wrong.push_back(file + ": " + failed.what());
		}
		if(!whose.is_object()) continue;
		const std::string person = whose.value("person", "");
		const Whose found{.key = std::string(aloneName) + "/" + person,
		                  .name = aloneName,
		                  .role = aloneRole,
		                  .person = person,
		                  .way = whose.value("way", ""),
		                  .names = whose.value("names", json::object())};
		if(!person.empty() && fileOf(found).filename() == file) (void)open(found);
	}
}

std::string Spaces::Impl::keyOf(const server::Viewer& viewer, const std::string& space) {
	return space == aloneName ? space + "/" + viewer.id : space;
}

bool Spaces::Impl::isOf(const server::Viewer& now, const Whose& whose) const {
	if(now.id.empty()) return false;
	if(!whose.alone()) return std::ranges::contains(now.roles, whose.role);
	return now.id == whose.person && now.hasOneOf({options.alone.begin(), options.alone.end()});
}

std::variant<Spaces::Impl::Entered, Refusal> Spaces::Impl::enter(const server::Viewer& viewer,
                                                                 const std::string& name) {
	if(viewer.id.empty()) return Refusal{.kind = RefusalKind::SignIn, .message = "Sign in first."};
	const std::size_t slash = name.find('/');
	const std::string space = name.substr(0, slash);
	const std::string rest = slash == std::string::npos ? "" : name.substr(slash + 1);
	if(rest.empty() || server::Beside::names(rest)) return noSuchSpace();
	const server::Viewer now = shared.asNow(viewer);
	if(now.roles.empty() && !viewer.grant.empty())
		return Refusal{.kind = RefusalKind::SignIn, .message = "What let you in has ended."};
	const auto found = spaces.find(keyOf(viewer, space));
	if(found == spaces.end() || !isOf(now, found->second->whose())) return noSuchSpace();
	if(!viewer.grant.empty() && options.grants) {
		const auto standing = options.grants->standing(viewer.grant, options.clock());
		const auto some = [](const server::Link& link) { return link.when.has_value(); };
		if(!standing || std::ranges::any_of(standing->links, some))
			return Refusal{.kind = RefusalKind::Rule,
			               .message = "You were let in for some records of the server only, and a space has none of "
			                          "them.",
			               .rule = "grant"};
	}
	return Entered{.space = found->second.get(), .name = rest};
}

Spaces::Spaces(server::Server& shared, Options options)
    : impl_(std::make_unique<Impl>(
          Impl{.shared = shared, .options = std::move(options), .spaces = {}, .wrong = {}, .beginning = {}})) {
	if(!impl_->options.kept.empty()) {
		std::error_code error;
		fs::create_directories(impl_->options.kept, error);
		if(error) throw std::runtime_error("The spaces can't be kept: " + error.message());
		fs::permissions(impl_->options.kept, fs::perms::owner_all, error); // nobody else of this machine reads them
	}
	impl_->openTeams();
	impl_->openAlone();
}

Spaces::~Spaces() = default;

Answer Spaces::call(server::Server& /*server*/, const server::Viewer& viewer, const server::Request& request) {
	const auto entered = impl_->enter(viewer, request.name);
	if(const auto* refusal = std::get_if<Refusal>(&entered)) return *refusal;
	const auto& [space, name] = std::get<Impl::Entered>(entered);
	server::Request own = request;
	own.name = name;
	own.node.clear(); // a record is asked for by a query
	const server::Viewer inside = space->inside(viewer);
	Answer answer = space->within([&](server::Server& server) { return server.call(inside, own); },
	                              request.verb == server::Verb::Run);
	if(auto* result = std::get_if<server::Result>(&answer); result && !result->undo.empty())
		result->undo.insert(0, space->whose().name + "/");
	return answer;
}

Answer Spaces::watch(server::Server& /*server*/, const server::Viewer& viewer, const server::Request& request,
                     const std::string& connection, std::function<void(const server::Change&)> told,
                     std::uint64_t& id) {
	const auto entered = impl_->enter(viewer, request.name);
	if(const auto* refusal = std::get_if<Refusal>(&entered)) return *refusal;
	const auto& [space, name] = std::get<Impl::Entered>(entered);
	server::Request own = request;
	own.name = name;
	own.node.clear();
	own.since.reset(); // its version says nothing of what it reads of the shared server
	return space->watch(space->inside(viewer), own, connection, std::move(told), id);
}

Answer Spaces::undo(server::Server& /*server*/, const server::Viewer& viewer, const std::string& token,
                    const std::string& key) {
	const auto entered = impl_->enter(viewer, token);
	if(const auto* refusal = std::get_if<Refusal>(&entered)) return *refusal;
	const auto& [space, name] = std::get<Impl::Entered>(entered);
	const server::Viewer inside = space->inside(viewer);
	return space->within([&](server::Server& server) { return server.undo(inside, name, key); }, true);
}

bool Spaces::offers(server::Server& /*server*/, const server::Viewer& viewer, const std::string& command) {
	const auto entered = impl_->enter(viewer, command);
	const auto* let = std::get_if<Impl::Entered>(&entered);
	return let && let->space->offers(let->space->inside(viewer), let->name);
}

void Spaces::unwatch(std::uint64_t id) {
	for(const auto& [key, space] : impl_->spaces) space->unwatch(id);
}
void Spaces::leave(const std::string& connection) {
	for(const auto& [key, space] : impl_->spaces) space->leave(connection);
}
void Spaces::told(server::Server& /*server*/, const std::string& topic, const json& event, const std::string& id) {
	for(const auto& [key, space] : impl_->spaces) space->told(topic, event, id);
}
void Spaces::moved(server::Server& /*server*/) {
	for(const auto& [key, space] : impl_->spaces) space->moved();
}

bool Spaces::turn() {
	bool more = false;
	for(const auto& [key, space] : impl_->spaces) more = space->turn() || more;
	return more;
}

std::optional<std::int64_t> Spaces::next() const {
	std::optional<std::int64_t> first;
	for(const auto& [key, space] : impl_->spaces)
		if(const std::optional<std::int64_t> next = space->next()) first = std::min(first.value_or(*next), *next);
	return first;
}

std::vector<std::string> Spaces::problems() const {
	std::vector<std::string> said = impl_->wrong;
	for(const auto& [key, space] : impl_->spaces)
		if(!space->why().empty()) said.push_back("The space " + key + " doesn't run: " + space->why());
	return said;
}

} // namespace affresco::spaces
