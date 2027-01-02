/// @file
/// What a server does by itself and how it is served, compared (AccessLines.hpp).

#include "AccessLines.hpp"

#include <array>
#include <cstdint>
#include <utility>

namespace affresco::change {

namespace {

using server::Definition;

/// Compares the work nobody asks for as they are: it runs as the role it names. @param versions The two.
/// @param more See compareDoors(). @param less See there.
void compareWork(const Versions& versions, const More& more, const Less& less) {
	for(const char* const kind : {"defworker", "defjob", "defworkflow"}) {
		const std::string what = std::string("The ") + (kind + 3) + " ";
		for(const Definition* work : versions.after.all(kind)) {
			const std::string as = work->options.value("as", "");
			const std::string runs = as.empty() ? "" : ", which runs as " + withArticle(as);
			const Definition* was = versions.before.find(kind, work->name);
			if(!was) // what it does as that role isn't judged
				more(std::string(what).append(work->name).append(runs).append(", is new: ").append(work->about), false);
			else if(was->options.value("as", "") != as)
				more(what + work->name + " now runs as " + withArticle(as) + ".", false);
			else if(doneBy(versions.before, versions.reachBefore, *was) !=
			        doneBy(versions.after, versions.reachAfter, *work))
				more(std::string(what).append(work->name).append(runs).append(", does something else."), false);
		}
		for(const Definition* was : versions.before.all(kind))
			if(!versions.after.find(kind, was->name)) less(what + was->name + " is gone.");
	}
}

/// What a connection says under a key, as text. @param connection It. @param key The key. @return Its value, or "".
std::string said(const Definition& connection, const char* key) {
	const json value = connection.options.value(key, json());
	if(value.is_null()) return "";
	return value.is_string() ? value.get<std::string>() : value.dump();
}

/// What a connection's calls carry to say who calls. @param connection It. @return `the secret paymentsKey`, or "".
std::string secretOf(const Definition& connection) {
	const json auth = connection.options.value("auth", json());
	const json name = auth.is_object() ? auth.value("secret", json()) : json();
	return name.is_string() ? "the secret " + name.get<std::string>() : said(connection, "auth");
}

/// Compares the systems the server calls: whoever answers at an address is told what is sent there, with the secret it
/// is sent with. @param versions The two. @param more See compareDoors(). @param less See there.
void compareConnections(const Versions& versions, const More& more, const Less& less) {
	for(const Definition* connection : versions.after.all("defconnection")) {
		const Definition* was = versions.before.find("defconnection", connection->name);
		const std::string with = secretOf(*connection);
		const std::string url = said(*connection, "url");
		const std::string carrying = with.empty() ? "." : ", with " + with + ".";
		if(!was) {
			std::string calls = "The server may now call ";
			calls.append(url).append(" (").append(connection->name).append(")").append(carrying);
			more(calls, true);
			continue;
		}
		if(url != said(*was, "url")) {
			std::string goes = "What is sent to ";
			goes.append(connection->name).append(" now goes to ").append(url).append(carrying);
			more(goes, true);
		}
		if(with != secretOf(*was) && !with.empty())
			more("The calls to " + connection->name + " now carry " + with + ".", true);
		else if(url == said(*was, "url") && !versions.same(connection->name))
			more("What is sent to " + connection->name + " is decided in another way.", false);
	}
	for(const Definition* connection : versions.before.all("defconnection"))
		if(!versions.after.find("defconnection", connection->name))
			less("The server no longer calls " + connection->name + ".");
}

/// Compares whom a key of the `defserver` names. @param was Its value before. @param is After. @param key The list in
/// it. @param does What they may do. @param more See compareDoors(). @param less See there.
void compareNamed(const json& was, const json& is, const char* key, const std::string& does, const More& more,
                  const Less& less) {
	const std::set<std::string> old = namesIn(was, key), now = namesIn(is, key);
	for(const std::string& role : now)
		if(!old.contains(role)) more(someone(role) + " may now " + does + ".", true);
	for(const std::string& role : old)
		if(!now.contains(role)) less(someone(role) + " may no longer " + does + ".");
}

/// Compares what one person may ask of the server. @param versions The two. @param more See compareDoors().
/// @param less See there.
void compareLimits(const Versions& versions, const More& more, const Less& less) {
	const auto of = [](const server::Bounds& bounds) {
		return std::to_array<std::pair<const char*, std::uint64_t>>(
		    {{"runMs", static_cast<std::uint64_t>(bounds.runMs)},
			 {"operations", bounds.operations},
			 {"memoryMb", bounds.bytes >> 20U},
			 {"queryRows", bounds.queryRows},
			 {"listRows", bounds.listRows},
			 {"bodyKb", bounds.bodyKb},
			 {"runsPerMinute", bounds.runsPerMinute},
			 {"watches", bounds.watches}});
	};
	const auto old = of(versions.before.bounds()), now = of(versions.after.bounds());
	for(std::size_t i = 0; i < now.size(); ++i) {
		const auto& [name, limit] = now[i];
		if(limit > old[i].second)
			more(std::string("Everyone may use more of the server: ") + name + " is " + std::to_string(limit) +
			         ", not " + std::to_string(old[i].second) + ".",
			     true);
		if(limit < old[i].second)
			less(std::string("Everyone may use less of the server: ") + name + " is " + std::to_string(limit) +
			     ", not " + std::to_string(old[i].second) + ".");
	}
}

} // namespace

void compareServer(const Versions& versions, const More& more, const Less& less) {
	compareWork(versions, more, less);
	compareConnections(versions, more, less);
	compareLimits(versions, more, less);
	const json &was = versions.before.server().options, &is = versions.after.server().options;
	const json none = json::object();
	json wasAsked = was.value("ask", none), isAsked = is.value("ask", none);
	compareNamed(wasAsked, isAsked, "for", "ask in their own words", more, less);
	for(json* const asked : {&wasAsked, &isAsked}) asked->erase("for");
	if(wasAsked != isAsked) more("What is asked in words is answered or kept in another way.", false);
	compareNamed(was.value("spaces", none), is.value("spaces", none), "alone", "make a program of their own", more,
	             less);
	const json oldWays = was.value("serve", none), ways = is.value("serve", none);
	for(const auto& [way, at] : ways.items())
		if(!oldWays.contains(way)) more("The server may now be reached in another way: " + way + ".", true);
	for(const auto& [way, at] : oldWays.items())
		if(!ways.contains(way)) less("The server is no longer reached by " + way + ".");
	// Said above, by AccessLines.cpp, or changed by no revision. Anything else a server comes to say is told here
	const std::set<std::string> judged{"ask",     "spaces", "serve",      "limits",
	                                   "origins", "signIn", "middleware", "version"};
	for(const auto& [key, value] : is.items())
		if(!judged.contains(key) && was.value(key, json()) != value)
			more("What the server says of :" + key + " changes, which isn't judged.", false);
	for(const auto& [key, value] : was.items())
		if(!judged.contains(key) && !is.contains(key))
			more("The server no longer says :" + key + ", which isn't judged.", false);
}

} // namespace affresco::change
