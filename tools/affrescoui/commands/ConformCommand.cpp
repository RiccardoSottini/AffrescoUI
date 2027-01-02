/// @file
/// `affrescoui conform`: plays the conformance files (tests/exchanges, RFC 0009 section 20) against a server at an
/// address, whoever wrote it.

#include "Cli.hpp"

#include "MainLoop.hpp"

#include <affresco/conform/NetworkWay.hpp>
#include <affresco/core/Sha256.hpp>
#include <affresco/net/Client.hpp>
#include <affresco/net/Url.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::cli {

namespace {

using conform::Exchange;
using How = conform::Played::How; ///< How a file went.

/// Reads the files to play. @param given Files and folders. @return They: those that ask very often last, as a server
/// makes whoever does wait.
std::vector<Exchange> exchangesOf(const std::vector<std::string>& given) {
	std::vector<std::filesystem::path> files;
	for(const std::string& name : given) {
		if(!std::filesystem::is_directory(name)) {
			files.emplace_back(name);
			continue;
		}
		for(const auto& entry : std::filesystem::recursive_directory_iterator(name))
			if(entry.path().extension() == ".jsonl") files.push_back(entry.path());
	}
	std::ranges::sort(files);
	std::vector<Exchange> made;
	for(const std::filesystem::path& file : files) {
		try {
			made.push_back(conform::readExchange(file.generic_string(), readFile(file)));
		} catch(const DocumentError& error) {
			throw FileProblem(error.what());
		}
	}
	const auto often = [](const Exchange& exchange) {
		return std::ranges::any_of(exchange.lines, [](const auto& line) { return line.message.contains("times"); });
	};
	std::ranges::stable_partition(made, [&](const Exchange& exchange) { return !often(exchange); });
	return made;
}

/// Reads whom to speak for. @param file `{"guest": "a token"}`, or nothing. @return The tokens.
std::map<std::string, std::string> tokensOf(const std::optional<std::string>& file) {
	std::map<std::string, std::string> tokens;
	if(!file) return tokens;
	const std::string text = readFile(*file);
	json said;
	try {
		said = parseUntrusted(text);
	} catch(const std::exception&) {
		throw FileProblem(*file + ": not JSON");
	}
	for(const auto& [who, token] : said.items()) {
		if(!token.is_string()) throw FileProblem(*file + R"(: it says who has which token: {"guest": "..."})");
		tokens[who] = token.get<std::string>();
	}
	return tokens;
}

/// Reads what is already so. @param text `the records; an hour when the kitchen takes orders`. @return Each part.
std::set<std::string> needsOf(std::string_view text) {
	std::set<std::string> needs;
	while(!text.empty()) {
		const std::size_t end = std::min(text.find(';'), text.size());
		std::string_view one = text.substr(0, end);
		while(one.starts_with(' ')) one.remove_prefix(1);
		while(one.ends_with(' ')) one.remove_suffix(1);
		if(!one.empty()) needs.emplace(one);
		text.remove_prefix(std::min(end + 1, text.size()));
	}
	return needs;
}

/// Where the files of this computer's source tree are. @return The folder, or "" if there is none.
std::string ownFiles() {
	const std::string folder = AFFRESCOUI_EXCHANGES;
	return std::filesystem::is_directory(folder) ? folder : "";
}

/// `conform`: plays the standard's exchanges against a server at an address (commands/ConformCommand.cpp).
/// @param args The arguments.
/// @return How it ended: Success if every file played was kept, and one was.
Exit runConform(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 2> valued = {"--tokens", "--has"};
	const Arguments arguments(args, valued, {});
	std::vector<std::string> given = arguments.positional();
	if(given.empty()) throw UsageError("expected the server's address: https://osteria.example");
	const std::optional<net::Url> url = net::parseUrl(given.front());
	if(!url || (url->scheme != "https" && url->scheme != "http"))
		throw UsageError("\"" + given.front() + "\" isn't an address: https://osteria.example");
	given.erase(given.begin());
	if(given.empty()) given.push_back(ownFiles());
	if(given.front().empty()) throw UsageError("expected the files to play: this program was built without them");
	const std::vector<Exchange> exchanges = exchangesOf(given);

	server::MainLoop loop;
	net::Client client(loop);
	if(const auto error = client.allow(url->origin())) throw UsageError(*error);
	if(const auto error = client.allow("ws" + url->origin().substr(4))) throw UsageError(*error); // the live binding
	const auto turn = [&loop](std::chrono::milliseconds most) { (void)loop.turn(most); };
	const std::map<std::string, std::string> tokens = tokensOf(arguments.value("--tokens"));
	const std::set<std::string> has = needsOf(arguments.value("--has").value_or(""));
	std::random_device random; // a key that nobody has used, on a server that keeps them
	const auto fresh = [&random] {
		return sha256::hex(std::to_string(random()) + std::to_string(random())).substr(0, 24);
	};

	std::array<std::size_t, 3> counts{};
	for(const Exchange& exchange : exchanges) {
		conform::NetworkWay way(client, turn, {.address = url->origin(), .tokens = tokens, .has = has});
		const conform::Played played = conform::play(exchange, way, conform::Names(fresh));
		++counts.at(static_cast<std::size_t>(played.how));
		static constexpr std::array<std::string_view, 3> words = {"kept    ", "broken  ", "skipped "};
		std::cout << words.at(static_cast<std::size_t>(played.how)) << exchange.name;
		if(played.how != How::Kept) std::cout << ": line " << played.line << ": " << played.why;
		std::cout << "\n";
	}
	std::cout << counts[0] << " kept, " << counts[1] << " broken, " << counts[2] << " skipped\n";
	return counts[0] > 0 && counts[1] == 0 ? Exit::Success : Exit::Problems;
}

} // namespace

Command conformCommand() {
	return {
	    "conform", "<address> [file | folder]... [--tokens FILE] [--has \"NEED; NEED\"]",
	    "Play the standard's recorded exchanges against a server: what is sent, and what must come back; --tokens is "
	    "a "
	    "JSON file with a token for each role, and --has says what is already so on that server",
	    runConform};
}

} // namespace affresco::cli
