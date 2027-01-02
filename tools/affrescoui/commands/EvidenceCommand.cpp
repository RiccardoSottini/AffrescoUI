/// @file
/// `affrescoui evidence`: how strong the case for an app's server is, or for a change to it (modules/server/evidence).

#include "Cli.hpp"

#include <affresco/evidence/App.hpp>
#include <affresco/evidence/Recorder.hpp>
#include <affresco/server/Program.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::cli {

namespace {

/// An app, its errors told with where they are. @param given Its folder or a file of it. @return It.
/// @throws FileProblem With every error found.
evidence::App appAt(const std::string& given) {
	try {
		return evidence::readApp(given);
	} catch(const server::ProgramError& error) {
		std::string all;
		for(const server::Finding& finding : error.findings())
			if(finding.error) all += (all.empty() ? "" : "\n") + finding.text();
		throw FileProblem(all);
	} catch(const DocumentError& error) {
		throw FileProblem(error.what());
	}
}

/// An option that is a number. @param arguments The command line. @param name The option. @param most The largest.
/// @return It, or std::nullopt if it wasn't given. @throws UsageError If it isn't one, or is larger.
std::optional<std::uint64_t> numberOf(const Arguments& arguments, std::string_view name, std::uint64_t most) {
	const std::optional<std::string> written = arguments.value(name);
	if(!written) return std::nullopt;
	std::uint64_t number = 0;
	const char* const end = written->data() + written->size();
	const auto [at, wrong] = std::from_chars(written->data(), end, number);
	if(wrong != std::errc() || at != end || number > most)
		throw UsageError(std::string(name) + " expects a whole number, " + std::to_string(most) + " at most");
	return number;
}

/// The pieces of an earlier `--json`. @param file The file. @return They. @throws FileProblem If it holds something
/// else.
std::vector<evidence::Piece> earlierIn(const std::string& file) {
	try {
		std::vector<evidence::Piece> pieces;
		const json kept = parseUntrusted(readFile(file));
		if(!kept.is_array()) throw DocumentError("this isn't what --json printed");
		for(const json& piece : kept) pieces.push_back(evidence::Piece::fromJson(piece));
		return pieces;
	} catch(const DocumentError& error) {
		throw FileProblem(file + ": " + error.what());
	}
}

/// Sets what is bounded, and which pieces are wanted. @param arguments The command line. @param question Gets them.
void limit(const Arguments& arguments, evidence::Question& question) {
	constexpr std::uint64_t hour = 3600;
	constexpr std::uint64_t many = 10'000'000;
	if(const auto seconds = numberOf(arguments, "--seconds", hour))
		question.budget.ms = static_cast<std::int64_t>(*seconds) * 1000;
	if(const auto calls = numberOf(arguments, "--calls", many))
		question.budget.calls = static_cast<std::size_t>(*calls);
	if(const auto seed = numberOf(arguments, "--seed", UINT32_MAX)) question.seed = *seed;
	std::string names = arguments.value("--only").value_or("");
	while(!names.empty()) {
		const std::size_t end = std::min(names.find(','), names.size());
		question.only.insert(names.substr(0, end));
		names.erase(0, end + 1);
	}
}

/// `evidence`: how strong the case for an app's server is, or for a change to it (commands/EvidenceCommand.cpp).
/// @param args The arguments.
/// @return How it ended: Problems if a piece is broken.
Exit runEvidence(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 8> valued = {"--before",  "--earlier", "--runs", "--only",
	                                                           "--seconds", "--calls",   "--seed", "--again"};
	static constexpr std::array<std::string_view, 1> flags = {"--json"};
	const Arguments arguments(args, valued, flags);
	if(arguments.positional().size() != 1) throw UsageError("expected one app");
	const evidence::App after = appAt(arguments.positional().front());
	std::optional<evidence::App> before;
	if(const auto given = arguments.value("--before")) before = appAt(*given);
	evidence::Question question = evidence::questionOf(after, before ? &*before : nullptr);
	limit(arguments, question);
	if(const auto file = arguments.value("--earlier")) question.earlier = earlierIn(*file);
	std::optional<evidence::Runs> runs;
	if(const auto file = arguments.value("--runs")) {
		if(!std::filesystem::exists(*file)) throw FileProblem(*file + ": there is no such file");
		question.runs = &runs.emplace(*file);
	}
	std::vector<evidence::Piece> pieces;
	if(const auto line = arguments.value("--again")) {
		try {
			pieces = {evidence::again(question, *line)};
		} catch(const DocumentError& error) {
			throw UsageError(std::string("--again: ") + error.what());
		}
	} else {
		pieces = evidence::gather(question);
		if(pieces.empty()) throw UsageError("--only: no piece is called that");
	}
	if(arguments.flag("--json")) {
		json all = json::array();
		for(const evidence::Piece& piece : pieces) all.push_back(piece.toJson());
		std::cout << all.dump(-1, ' ', false, json::error_handler_t::replace) << '\n';
	} else {
		std::cout << evidence::print(pieces);
	}
	const bool broken = std::ranges::any_of(
	    pieces, [](const evidence::Piece& piece) { return piece.verdict == evidence::Verdict::Broken; });
	return broken ? Exit::Problems : Exit::Success;
}

} // namespace

Command evidenceCommand() {
	return {
	    "evidence",
	    "<app> [--before APP] [--earlier FILE] [--runs FILE] [--only NAME,...] [--seconds N] [--calls N] [--seed N] "
	    "[--again LINE] [--json]",
	    "Print how strong the case for an app's server is, or for a change to it (--before): its cases, whether they "
	    "watch its rules, the states its commands reach, recorded calls, and work done twice; --again runs one "
	    "failure "
	    "once more; --earlier takes what --json printed for the app before",
	    runEvidence};
}

} // namespace affresco::cli
