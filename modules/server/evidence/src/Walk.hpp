#pragma once

/// @file
/// Every state the records can be brought to by calls of anyone, breadth first, so that what is found first is the
/// shortest way there (RFC 0009 section 10.5, States).

#include "Ground.hpp"
#include "Values.hpp"

#include <affresco/evidence/Evidence.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace affresco::evidence {

/// A command somebody runs.
struct Step {
	server::Viewer viewer; ///< Who.
	std::string command;   ///< What.
	json with;             ///< Its arguments.

	/// It for a person. @return `guest-7 runs placeOrder {...}`.
	[[nodiscard]] std::string text() const;
};

/// Commands run one after another from some records, and the rule they break.
struct Path {
	std::string rule;        ///< The rule.
	json given;              ///< The records it starts from, as a case's `:given`.
	std::int64_t at = 0;     ///< The time it happens at.
	std::uint64_t seed = 0;  ///< Where new ids come from.
	std::vector<Step> steps; ///< The commands.
	std::string broken;      ///< The record that doesn't hold the rule at the end: `orders order_1`.

	/// It as the line that runs it again holds it. @return It.
	[[nodiscard]] json toJson() const;
	/// Reads one. @param written toJson()'s. @return It. @throws DocumentError If it isn't one.
	[[nodiscard]] static Path fromJson(const json& written);
};

/// How a record's field goes from value to value.
struct Life {
	std::string model;                                                       ///< The model.
	std::string field;                                                       ///< The field.
	std::map<std::pair<std::string, std::string>, std::set<std::string>> to; ///< Commands, by from and to; "" is none.
	std::map<std::pair<std::string, std::string>, std::set<std::string>>
	    refused; ///< Rules, by value and command, where they refuse the command at that value and not at another.
	std::set<std::string> tried; ///< The values every command was tried at.

	/// Adds what another walk saw. @param other The same life.
	void add(const Life& other);

	/// It as a diagram. @return Mermaid's `stateDiagram-v2`.
	[[nodiscard]] std::string mermaid() const;
};

/// What a walk needs.
struct WalkOptions {
	std::shared_ptr<const server::Program> program;    ///< The program.
	std::vector<std::pair<json, std::int64_t>> starts; ///< The records to start from, and when.
	std::vector<server::Viewer> viewers;               ///< Who calls.
	std::set<std::string> rules;                       ///< The rules to judge each state by (Server::unheld()).
	std::uint64_t seed = 0;                            ///< Where new ids come from.
	Budget budget{};                                   ///< What it may cost.
	Breadth breadth = Breadth::Wide;                   ///< How many values each argument is tried with.
};

/// What a walk found.
struct Walked {
	std::size_t calls = 0;   ///< The calls made.
	std::size_t states = 0;  ///< The different states met.
	std::size_t starts = 0;  ///< The starts that hold the rules themselves.
	std::size_t depth = 0;   ///< Every sequence of so many calls was tried.
	std::size_t records = 0; ///< States with more of one model than a start has and this aren't gone on from.
	bool cut = false;        ///< Whether there was such a state.
	bool whole = false;      ///< Nothing was left to try.
	std::map<std::string, Path> broken; ///< The shortest way to break each rule, by rule.
	std::vector<Life> lives;            ///< The lives of the records' fields that are an enum.
	std::string failure;                ///< A call that failed for a fault of the program, or "".
	std::string unjudged;               ///< Why the rules can't be judged, or "".
};

/// Walks. @param options What. @return What it found.
[[nodiscard]] Walked walk(const WalkOptions& options);

/// Goes down a path. @param program The program. @param path It; `broken` is filled in.
/// @return Whether the rule is broken at its end, every step having been let through.
[[nodiscard]] bool breaks(const std::shared_ptr<const server::Program>& program, Path& path);

/// Takes out of a path the records it doesn't need. @param program The program. @param path A path that breaks its
/// rule. @return One that still does.
[[nodiscard]] Path shortened(const std::shared_ptr<const server::Program>& program, Path path);

} // namespace affresco::evidence
