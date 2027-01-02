/// @file
/// What libpq is told (Settings.hpp).

#include "Settings.hpp"

#include <affresco/data/Model.hpp>

#include <libpq-fe.h>

#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <ranges>
#include <string_view>

namespace affresco::postgres {

namespace {

/// What an address may say.
constexpr std::array<std::string_view, 13> allowed = {"host",
                                                      "hostaddr",
                                                      "port",
                                                      "dbname",
                                                      "user",
                                                      "password",
                                                      "sslmode",
                                                      "sslrootcert",
                                                      "sslcert",
                                                      "sslkey",
                                                      "channel_binding",
                                                      "target_session_attrs",
                                                      "load_balance_hosts"};

/// Fails for an address. It never quotes it: it may hold a password. @param why Why.
[[noreturn]] void refused(const std::string& why) { throw data::DataError("io", "data: the store's address " + why); }

/// Whether a host is this machine. @param host It: a name, an address, or a socket's folder. @return true if so.
bool isHere(std::string_view host) {
	return host.empty() || host.starts_with('/') || host == "localhost" || host.starts_with("127.") || host == "::1";
}

/// Whether every host of a list is this machine. @param hosts They, between commas. @return true if so.
bool areHere(std::string_view hosts) {
	return std::ranges::all_of(std::views::split(hosts, ','),
	                           [](const auto& host) { return isHere(std::string_view(host.begin(), host.end())); });
}

/// Reads the address. @param url It. @return What it says.
std::map<std::string, std::string> saidBy(const std::string& url) {
	if(!url.starts_with("postgresql://") && !url.starts_with("postgres://")) refused("isn't a postgresql:// one");
	char* error = nullptr;
	const std::unique_ptr<PQconninfoOption, decltype(&PQconninfoFree)> read(PQconninfoParse(url.c_str(), &error),
	                                                                        &PQconninfoFree);
	PQfreemem(error); // it quotes the address
	if(!read) refused("can't be read");
	std::map<std::string, std::string> said;
	for(const PQconninfoOption* option = read.get(); option->keyword; ++option) {
		if(!option->val) continue;
		if(!std::ranges::contains(allowed, option->keyword))
			refused(std::format("says {}, which isn't taken from it", option->keyword));
		said[option->keyword] = option->val;
	}
	return said;
}

/// Sees to it that records don't travel in the open. @param settings The settings. @param unverified
/// Options::unverified.
void secure(Settings& settings, bool unverified) {
	if(settings.here) return;
	const std::string mode = settings.told.try_emplace("sslmode", "verify-full").first->second;
	settings.encrypted = mode == "verify-full" || mode == "verify-ca" || mode == "require";
	if(mode != "verify-full" && mode != "verify-ca" && !unverified)
		refused("says sslmode=" + mode + ": a database on another machine proves who it is (verify-full)");
	// The machine's own list of who to believe, unless it says which: a provider that signs its own certificates
	// publishes a file of them
	if(mode == "verify-full") settings.told.try_emplace("sslrootcert", "system");
}

} // namespace

bool isSchema(const std::string& name) noexcept {
	constexpr std::size_t longest = 48; // the channel's name, affresco_<schema>, has to fit in 63
	return !name.empty() && name.size() <= longest && (name.front() < '0' || name.front() > '9') &&
	       !name.starts_with("pg_") && std::ranges::all_of(name, [](char c) {
		       return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
	       });
}

Settings settingsOf(const Options& options) {
	if(!isSchema(options.schema)) throw data::DataError("io", "data: a schema is small letters, digits and _");
	Settings settings;
	settings.told = saidBy(options.url);
	const auto said = [&](const char* name) {
		const auto found = settings.told.find(name);
		return found == settings.told.end() ? std::string() : found->second;
	};
	if(said("host").empty() && said("hostaddr").empty()) refused("names no host"); // or the environment would
	settings.here = areHere(said("host")) && areHere(said("hostaddr"));
	secure(settings, options.unverified);
	if(!options.password.empty()) settings.told["password"] = options.password;
	settings.told.try_emplace("target_session_attrs", "read-write"); // of several hosts, the one that writes
	settings.told["client_encoding"] = "UTF8";
	settings.told["application_name"] = "affrescoui";
	settings.told["connect_timeout"] = std::to_string(std::max<std::int64_t>(options.connectMs / 1000, 2));
	settings.told["keepalives_idle"] = "20";
	settings.told["keepalives_interval"] = "5";
	settings.told["keepalives_count"] = "3";
	settings.told["tcp_user_timeout"] = std::to_string(options.statementMs + 5000);
	settings.told["options"] = std::format(
	    "-c search_path={} -c statement_timeout={} -c lock_timeout={} -c idle_in_transaction_session_timeout={} "
	    "-c client_min_messages=warning -c default_transaction_isolation=read\\ committed -c TimeZone=UTC",
	    options.schema, options.statementMs, options.lockMs, options.idleMs);
	return settings;
}

} // namespace affresco::postgres
