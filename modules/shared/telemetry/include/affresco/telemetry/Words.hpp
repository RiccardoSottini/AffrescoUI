#pragma once

/// @file
/// The fixed lists a span's words come from: what ran, how it ended, through which binding, and what its numbers count.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace affresco::telemetry {

/// What a definition is, in the program it belongs to.
enum class Sort : std::uint8_t {
	query,      ///< Read or watched.
	command,    ///< Run.
	topic,      ///< An event people and programs listen to.
	route,      ///< An address answered over HTTP.
	middleware, ///< Stands before calls.
	rule,       ///< Says who may, or what must hold.
	store,      ///< A resource that keeps records.
	queue,      ///< A resource that keeps messages.
	model,      ///< A resource that answers words.
	worker,     ///< Takes messages from a queue.
	job,        ///< Runs by the clock.
	step,       ///< A workflow's step; its owner is the workflow.
	connection, ///< An operation of another system; its owner is the connection.
	function    ///< Any other definition, which a log line may be written in.
};

/// What a span is of.
enum class Kind : std::uint8_t {
	run,        ///< A command, asked by a caller.
	read,       ///< A query, asked once.
	watch,      ///< A query or a topic, followed; inside another span, what its watchers were told.
	ask,        ///< Something asked in words.
	propose,    ///< A revision offered.
	decide,     ///< A decision about a revision.
	route,      ///< A route answered.
	job,        ///< A job run by the clock.
	worker,     ///< A worker's try at a message.
	step,       ///< A workflow's step.
	middleware, ///< A middleware before a call.
	rule,       ///< A rule decided.
	store,      ///< Records read and written.
	journal,    ///< The journal's entry.
	queue,      ///< Messages put in a queue.
	topic,      ///< An event published.
	connection, ///< A call to another system.
	model       ///< A model asked.
};

/// How a definition ended.
enum class Outcome : std::uint8_t {
	none,      ///< Nothing to say: its time or its numbers say it.
	done,      ///< It did what was asked.
	refused,   ///< A rule, a middleware or a limit said no: the app working.
	failed,    ///< The server's own fault, or the other system's.
	passed,    ///< A middleware let the call through.
	may,       ///< A rule allowed the viewer.
	holds,     ///< A rule that must hold does.
	sent,      ///< A message or an event is on its way.
	setAside,  ///< A message given up on, for a person to see.
	takenBack, ///< A workflow's step, undone.
	missing    ///< Another system has no such thing.
};

/// Why a call was refused, as its answer's `kind` says it.
enum class Refusal : std::uint8_t {
	none,    ///< It wasn't refused.
	shape,   ///< An argument is missing or of the wrong type.
	signIn,  ///< Nobody is signed in.
	rule,    ///< A rule or a middleware refused it.
	missing, ///< No such thing for this viewer.
	limit,   ///< Too large, too often, too slow.
	behind   ///< The caller's contract is too old.
};

/// The way a call arrived.
enum class Binding : std::uint8_t {
	inside,  ///< From the server itself: a worker, a job, a step.
	live,    ///< The live binding.
	http,    ///< HTTP.
	graphql, ///< GraphQL.
	mcp      ///< MCP.
};

/// What a number in a span counts.
enum class Count : std::uint8_t {
	none,      ///< Nothing.
	reads,     ///< Records read.
	writes,    ///< Records written.
	entry,     ///< The journal's entry, which is the version a write made.
	messages,  ///< Messages sent.
	watchers,  ///< Watchers told.
	bytes,     ///< The size of a patch, a body or a file.
	tries,     ///< Which try this is, from 1.
	status,    ///< The status another system answered with, or a route did.
	tokens,    ///< Tokens a model read and wrote.
	costMicros ///< What a model's answer cost, in millionths of the budget's currency.
};

/// How much a log line matters.
enum class Level : std::uint8_t {
	debug, ///< For whoever is building it.
	info,  ///< Something happened.
	warn,  ///< Something a person may want to look at.
	error  ///< Something is wrong.
};

inline constexpr std::size_t kinds = 18;    ///< How many kinds of span there are.
inline constexpr std::size_t outcomes = 11; ///< How many outcomes there are.
inline constexpr std::size_t bindings = 5;  ///< How many bindings there are.

/// The word for a kind of span. @param kind The kind. @return For example "run".
[[nodiscard]] std::string_view word(Kind kind) noexcept;
/// The word for an outcome. @param outcome The outcome. @return For example "done"; empty for none.
[[nodiscard]] std::string_view word(Outcome outcome) noexcept;
/// The word for a refusal. @param refusal The refusal. @return For example "signIn"; empty for none.
[[nodiscard]] std::string_view word(Refusal refusal) noexcept;
/// The word for a binding. @param binding The binding. @return For example "live".
[[nodiscard]] std::string_view word(Binding binding) noexcept;
/// The word for what a number counts. @param count What it counts. @return For example "reads"; empty for none.
[[nodiscard]] std::string_view word(Count count) noexcept;
/// The word for a level. @param level The level. @return For example "info".
[[nodiscard]] std::string_view word(Level level) noexcept;

/// The kind of span a word names. @param text The word. @return The kind, or std::nullopt.
[[nodiscard]] std::optional<Kind> kindOf(std::string_view text) noexcept;
/// The outcome a word names. @param text The word. @return The outcome, or std::nullopt.
[[nodiscard]] std::optional<Outcome> outcomeOf(std::string_view text) noexcept;
/// The binding a word names. @param text The word. @return The binding, or std::nullopt.
[[nodiscard]] std::optional<Binding> bindingOf(std::string_view text) noexcept;
/// What a word counts. @param text The word. @return What it counts, or std::nullopt.
[[nodiscard]] std::optional<Count> countOf(std::string_view text) noexcept;
/// The level a word names. @param text The word. @return The level, or std::nullopt.
[[nodiscard]] std::optional<Level> levelOf(std::string_view text) noexcept;

/// Whether an answer of this kind goes to a caller: the six verbs, and a route.
/// @param kind The kind.
/// @return true if so.
[[nodiscard]] constexpr bool answersCaller(Kind kind) noexcept { return kind <= Kind::route; }

} // namespace affresco::telemetry
