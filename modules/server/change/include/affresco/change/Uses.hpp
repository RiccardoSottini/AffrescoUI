#pragma once

/// @file
/// Who uses what of a server (RFC 0009 section 10.2): what clients say at `hello`, and what other callers were seen to
/// call.

#include <affresco/contract/Compare.hpp>
#include <affresco/contract/Contract.hpp>
#include <affresco/core/Json.hpp>
#include <affresco/remote/Uses.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>

namespace affresco::change {

/// Remembers, for 30 days, what each caller uses. It keeps no person: a caller is a hash. The lists that clients send
/// are kept once each, by the role they were sent with and their hash, for as long as somebody is known to have them.
class Uses {
public:
	static constexpr std::int64_t days = 30;         ///< How long a caller that isn't seen is still counted.
	static constexpr std::size_t mostCallers = 5000; ///< Beyond them, the one seen longest ago is forgotten.
	static constexpr std::size_t mostOfOne = 16;     ///< The callers one person may be, of any name and role.
	static constexpr std::size_t mostLists = 500;    ///< Beyond them, the one sent longest ago is forgotten.
	static constexpr std::size_t listBytes = 16'384; ///< The longest list, as text.
	static constexpr std::size_t mostItems = 512;    ///< The places a caller over HTTP may be seen asking for.
	static constexpr std::size_t itemBytes = 200;    ///< The longest place, and the longest name.

	/// A client says at its hello which list it uses. @param person Who it is for; only a hash is kept.
	/// @param client Its name. @param role The role whose contract it follows. @param hash The list's hash.
	/// @param now The time, in ms since 1970. @return Whether that role has sent the list; if not, nothing is noted.
	bool has(const std::string& person, const std::string& client, const std::string& role, const std::string& hash,
	         std::int64_t now);
	/// A client sends the list of what it uses, which takes the place of the one it had.
	/// @param person As for has(). @param client Its name. @param role Its role. @param hash The hash it says the list
	/// has. @param list remote::Uses::toJson(), from anyone. @param now The time, in ms since 1970.
	/// @return Why it isn't kept, in a sentence, or nothing.
	std::optional<std::string> said(const std::string& person, const std::string& client, const std::string& role,
	                                const std::string& hash, const json& list, std::int64_t now);
	/// A caller over HTTP or another protocol has asked for something: that is added to what it asked before.
	/// @param person The caller; only a hash is kept. @param name What it is called: a user agent, an operation's name.
	/// @param role Its role. @param item The place, as a contract's differences name them: `queries.menu`.
	/// @param now The time, in ms since 1970.
	void called(const std::string& person, const std::string& name, const std::string& role, const std::string& item,
	            std::int64_t now);

	/// What a change of a role's contract means to those who use it.
	/// @param contract The role's contract now. @param comparison The change. @param now The time, in ms since 1970.
	/// @return `{"clients": {"known", "break", "bridged", "who"}, "callers": {the same}}`; `who` names at most 20 of
	/// those that break, each with the place.
	[[nodiscard]] json meaning(const contract::Contract& contract, const contract::Comparison& comparison,
	                           std::int64_t now) const;

	/// The callers, the one seen last first, for whoever keeps the app: none of them says who it is.
	/// @return `[{"id", "name", "client", "role", "day", "items": [place]}]`; `day` in days since 1970.
	[[nodiscard]] json seen() const;
	/// It all, to keep. @return It.
	[[nodiscard]] json toJson() const;
	/// Reads it back; what is malformed is left out. @param kept toJson(). @return It.
	[[nodiscard]] static Uses fromJson(const json& kept);

private:
	/// Someone who calls.
	struct Caller {
		std::string list;                          ///< A client: the key of its list. Else "", and it was seen calling.
		std::string name;                          ///< Its name.
		std::string role;                          ///< Its role.
		std::int64_t day = 0;                      ///< The day it was last seen.
		std::map<std::string, std::int64_t> items; ///< Seen calling: the places, and the day each was last used.
	};
	/// A list that was sent.
	struct List {
		remote::Uses uses;    ///< It.
		std::int64_t day = 0; ///< The day it was last named.
	};
	/// A caller, made room for. @param client Whether it is a client. @param person Who. @param name Its name.
	/// @param role Its role. @param day Today. @return It.
	Caller& callerOf(bool client, const std::string& person, const std::string& name, const std::string& role,
	                 std::int64_t day);
	/// Forgets the lists that nobody has any more.
	void tidyLists();

	std::map<std::string, Caller> callers_; ///< By the hash of who they are, and then of their name and role.
	std::map<std::string, List> lists_;     ///< By role and hash.
};

/// Where a client that uses some things would notice that a contract changes, as its differences name the places:
/// `queries.menu.pull.price`, and `models.dishes.fields.price`, which that is.
/// @param uses What it uses. @param contract The contract it follows.
/// @return They.
[[nodiscard]] std::set<std::string> placesOf(const remote::Uses& uses, const contract::Contract& contract);

} // namespace affresco::change
