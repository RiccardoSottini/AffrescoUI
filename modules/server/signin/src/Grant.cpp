/// @file
/// Grants written, read and signed (Grant.hpp).

#include "affresco/signin/Grant.hpp"

#include <affresco/core/Sha256.hpp>
#include <affresco/server/Grants.hpp>
#include <affresco/server/Moments.hpp>

#include <algorithm>
#include <array>
#include <utility>

namespace affresco::signin {

namespace {

/// Fails. @param what What is wrong. @throws DocumentError Always.
[[noreturn]] void wrong(const std::string& what) { throw DocumentError(what); }

/// Whether a text is a plain name. It has letters, digits, dots, hyphens and underscores, in parts joined by a slash.
/// @param text It. @param most Its longest. @return true if so.
bool isName(std::string_view text, std::size_t most) {
	if(text.empty() || text.size() > most || text.front() == '/' || text.back() == '/' || text.contains("//"))
		return false;
	return std::ranges::all_of(text, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ||
		       c == '_' || c == '/';
	});
}

/// A text. @param value It. @param key What it is. @param most Its longest. @return It.
std::string textIn(const json& value, const std::string& key, std::size_t most) {
	if(!value.is_string()) wrong(":" + key + " is a text");
	auto text = value.get<std::string>();
	if(text.size() > most) wrong(":" + key + " is too long");
	return text;
}

/// A list of names. @param value It. @param key What it is. @param most How many it may hold. @return They, once each.
std::vector<std::string> namesIn(const json& value, const std::string& key, std::size_t most) {
	if(!value.is_array() || value.empty() || value.size() > most) wrong(":" + key + " is a list of names");
	std::vector<std::string> names;
	for(const json& one : value) {
		if(!one.is_string() || !isName(one.get_ref<const std::string&>(), 200))
			wrong(":" + key + " is a list of names");
		if(!std::ranges::contains(names, one.get_ref<const std::string&>())) names.push_back(one.get<std::string>());
	}
	return names;
}

/// A whole number. @param value It. @param key What it is. @param least The least. @param most The most. @return It.
std::int64_t numberIn(const json& value, const std::string& key, std::int64_t least, std::int64_t most) {
	// one that doesn't fit is unsigned: it is compared before it is converted
	const bool fits = value.is_number_unsigned() ? value.get<std::uint64_t>() <= static_cast<std::uint64_t>(most)
	                                             : value.is_number_integer() && value.get<std::int64_t>() <= most;
	if(!fits || value.get<std::int64_t>() < least) wrong(":" + key + " is a whole number it can be");
	return value.get<std::int64_t>();
}

constexpr std::int64_t farthest = 253'402'300'799'999; ///< The last moment of the year 9999.
constexpr std::size_t maxCondition = 1000;             ///< The text of a condition.

/// Sets a field from what was kept or asked for. @param grant The grant. @param key The field. @param value It.
/// @return false if there is no such field in both.
bool setShared(Grant& grant, const std::string& key, const json& value) {
	if(key == "roles") grant.roles = namesIn(value, key, GrantLimits::roles);
	else if(key == "may") grant.may = namesIn(value, key, GrantLimits::may);
	else if(key == "when") {
		grant.when = textIn(value, key, maxCondition);
		(void)server::readCondition(grant.when);
	} else if(key == "runs") grant.runs = numberIn(value, key, 1, GrantLimits::runs);
	else if(key == "to") {
		grant.to = textIn(value, key, GrantLimits::name);
		if(!isName(grant.to, GrantLimits::name)) wrong(":to is a plain name: agent/assistant");
	} else return false;
	return true;
}

/// Sets a text of a kept grant that says whose it is. @param grant The grant. @param key The field. @param value It.
/// @return Whether it is one.
bool setText(Grant& grant, const std::string& key, const json& value) {
	struct Text {
		std::string_view key;       ///< Its key.
		std::size_t most;           ///< Its longest.
		std::string Grant::* where; ///< Where it goes.
	};
	static constexpr std::array<Text, 3> texts = {
	    {{"way", 16, &Grant::way}, {"id", 128, &Grant::id}, {"by", 200, &Grant::by}}};
	for(const Text& text : texts)
		if(text.key == key) {
			grant.*text.where = textIn(value, key, text.most);
			return true;
		}
	return false;
}

/// Sets a field that only a kept grant has. @param grant The grant. @param key The field. @param value It.
void setKept(Grant& grant, const std::string& key, const json& value) {
	const auto hex = [&](std::size_t size) {
		std::string text = textIn(value, key, size);
		const bool digits =
		    std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
		if(text.size() != size || !digits) wrong(":" + key + " is a hash");
		return text;
	};
	if(setText(grant, key, value)) return;
	if(key == "hash") {
		grant.secret.hash = hex(64);
		grant.secret.place = grant.secret.hash.substr(0, 16);
	} else if(key == "parent") grant.parent = hex(16);
	else if(key == "note") grant.note = textIn(value, key, GrantLimits::note);
	else if(key == "on") grant.on = namesIn(value, key, GrantLimits::may);
	else if(key == "until") grant.until = numberIn(value, key, 1, farthest);
	else if(key == "made") grant.made = numberIn(value, key, 0, farthest);
	else if(key == "names") {
		if(!value.is_object()) wrong(":names is a map");
		grant.names = value;
	} else wrong("a grant has no :" + key);
}

} // namespace

Kept kept(const std::string& secret) {
	const std::string hash = sha256::hex(secret);
	return {.place = hash.substr(0, 16), .hash = hash};
}

json recordOf(const Grant& grant) {
	json record = {{"hash", grant.secret.hash}, {"way", grant.way}, {"id", grant.id}, {"made", grant.made}};
	if(!grant.names.empty()) record["names"] = grant.names;
	const auto text = [&](const char* key, const std::string& value) {
		if(!value.empty()) record[key] = value;
	};
	text("to", grant.to);
	text("by", grant.by);
	text("parent", grant.parent);
	text("note", grant.note);
	text("when", grant.when);
	if(!grant.roles.empty()) record["roles"] = grant.roles;
	if(grant.may) record["may"] = *grant.may;
	if(!grant.on.empty()) record["on"] = grant.on;
	if(grant.until != 0) record["until"] = grant.until;
	if(grant.runs != 0) record["runs"] = grant.runs;
	return record;
}

Grant readRecord(std::string_view record, std::string signature) {
	if(record.size() > GrantLimits::bytes) wrong("a grant is larger than one is");
	json read;
	try {
		read = parseUntrusted(record);
	} catch(const std::exception&) {
		wrong("a grant isn't what was kept");
	}
	if(!read.is_object()) wrong("a grant is a map");
	Grant grant;
	for(const auto& [key, value] : read.items())
		if(!setShared(grant, key, value)) setKept(grant, key, value);
	if(grant.secret.hash.empty() || grant.id.empty() || (grant.way != "code" && grant.way != "token"))
		wrong("a grant says whom it lets in, and how");
	if(grant.when.empty() != grant.on.empty()) wrong(":when and what it is about go together");
	grant.signature = std::move(signature);
	return grant;
}

Grant askedFor(const json& asked) {
	if(!asked.is_object()) wrong("a grant is a map");
	Grant grant;
	for(const auto& [key, value] : asked.items()) {
		if(setShared(grant, key, value)) continue;
		if(key == "about") grant.note = textIn(value, key, GrantLimits::note);
		else if(key == "until" && value.is_string()) {
			const std::optional<std::int64_t> moment = server::momentOf(value.get_ref<const std::string&>());
			if(!moment || *moment <= 0 || *moment > farthest) wrong(":until is a moment: 2027-01-16T03:00:00Z");
			grant.until = *moment;
		} else if(key == "until") grant.until = numberIn(value, key, 1, farthest);
		else wrong("a grant has no :" + key);
	}
	if(grant.to.empty()) wrong("a grant says who holds it: :to agent/assistant");
	return grant;
}

std::string signatureOf(const Grant& grant, std::string_view parent, std::string_view key) {
	return sha256::keyedHex(key, "affrescoui grant 1\n" + std::string(parent) + "\n" +
	                                 recordOf(grant).dump(-1, ' ', false, json::error_handler_t::replace));
}

} // namespace affresco::signin
