/// @file
/// A store in a PostgreSQL (Database.hpp).

#include "Database.hpp"

#ifdef AFFRESCOUI_WITH_POSTGRES
#include <affresco/postgres/Postgres.hpp>
#endif

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <string_view>

namespace affresco::infrastructure {

namespace {

/// Whether a text is a secret's name. @param text It. @return true if so.
bool isName(std::string_view text) {
	return !text.empty() && text.size() <= 64 && std::ranges::all_of(text, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
	});
}

/// Whether a value can be the name of a store's schema, as the store itself has it. @param schema It. @return true if
/// so.
bool isSchema(const json& schema) {
	const std::string text = schema.is_string() ? schema.get<std::string>() : "";
	return !text.empty() && text.size() <= 48 && (text.front() < '0' || text.front() > '9') &&
	       !text.starts_with("pg_") && std::ranges::all_of(text, [](char c) {
		       return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
	       });
}

/// Whether an address holds a password. @param url It. @return true if so.
bool holdsPassword(std::string_view url) {
	const std::size_t start = url.find("://");
	if(start == std::string_view::npos) return false;
	const std::string_view rest = url.substr(start + 3);
	const std::size_t at = rest.find('@');
	return (at != std::string_view::npos && rest.substr(0, at).contains(':')) || url.contains("password=");
}

} // namespace

std::string_view wrongDatabase(const json& is) {
	const json url = is.value("url", json());
	if(!url.is_null()) {
		if(!url.is_string()) return ":url is a text";
		const std::string_view text = url.get_ref<const std::string&>();
		if(!text.starts_with("postgresql://")) return ":url is its address: \"postgresql://user@host:5432/database\"";
		if(holdsPassword(text)) return ":url holds a password: keep it with the secrets, and name it with :password";
	}
	if(const json schema = is.value("schema", json()); !schema.is_null() && !isSchema(schema))
		return ":schema is small letters, digits and _, at most 48, and doesn't begin with a digit";
	const auto names = [&is](const char* key) {
		const json secret = is.value(key, json());
		return secret.is_null() || (secret.is_string() && isName(secret.get<std::string>()));
	};
	if(!names("password")) return ":password is the name of a secret";
	if(!names("signing")) return ":signing is the name of a secret";
	return "";
}

std::string signingOf(const Infrastructure& infrastructure, const Resource& store, const Secrets& secrets) {
	constexpr std::size_t least = 32;
	const std::string name = store.is.value("signing", "");
	if(name.empty()) return "";
	std::string key = secrets ? secrets(name).value_or("") : "";
	if(key.size() < least)
		throw DocumentError(infrastructure.name() + ": the secret " + name + ", which signs who may enter, is " +
		                    (key.empty() ? "missing" : "too short") + ": it is at least " + std::to_string(least) +
		                    " random characters");
	return key;
}

data::Where databaseOf(const Infrastructure& infrastructure, const Resource& store, const Secrets& secrets) {
#ifdef AFFRESCOUI_WITH_POSTGRES
	const std::string variable = "AFFRESCOUI_RESOURCE_" + store.name;
	postgres::Options options;
	options.url = store.is.value("url", "");
	options.schema = store.is.value("schema", options.schema);
	if(options.url.empty()) {
		const char* given = std::getenv(variable.c_str()); // NOLINT(concurrency-mt-unsafe): nobody sets it
		options.url = given ? given : "";
	}
	if(!options.url.starts_with("postgresql://"))
		throw DocumentError(infrastructure.name() + ": " + store.name +
		                    " is a PostgreSQL with no address this build can sign in to: say :url "
		                    "\"postgresql://user@host/database\" and :password with a secret's name, or give " +
		                    variable + " such an address. Signing in with the provider's own identity isn't built yet");
	if(const std::string name = store.is.value("password", ""); !name.empty()) {
		options.password = secrets ? secrets(name).value_or("") : "";
		if(options.password.empty())
			throw DocumentError(infrastructure.name() + ": the secret " + name + ", the password of " + store.name +
			                    ", has no value");
	}
	return {[options] { return postgres::openPostgres(options); }, "a PostgreSQL"};
#else
	(void)secrets;
	throw DocumentError(infrastructure.name() + ": this build of the server can't use " + store.name);
#endif
}

} // namespace affresco::infrastructure
