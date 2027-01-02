/// @file
/// The words of the fixed lists.

#include "affresco/telemetry/Words.hpp"

#include <array>

namespace affresco::telemetry {

namespace {

constexpr std::array<std::string_view, kinds> kindWords = {
    "run",  "read",       "watch", "ask",   "propose", "decide", "route", "job",        "worker",
    "step", "middleware", "rule",  "store", "journal", "queue",  "topic", "connection", "model"}; ///< In Kind's order.
constexpr std::array<std::string_view, outcomes> outcomeWords = {
    "",      "done", "refused",  "failed",    "passed", "may",
    "holds", "sent", "setAside", "takenBack", "missing"}; ///< In Outcome's order.
constexpr std::array<std::string_view, 7> refusalWords = {"",        "shape", "signIn", "rule",
                                                          "missing", "limit", "behind"}; ///< In Refusal's order.
constexpr std::array<std::string_view, bindings> bindingWords = {"inside", "live", "http", "graphql",
                                                                 "mcp"}; ///< In Binding's order.
constexpr std::array<std::string_view, 11> countWords = {
    "",      "reads", "writes", "entry",  "messages",  "watchers",
    "bytes", "tries", "status", "tokens", "costMicros"};                                   ///< In Count's order.
constexpr std::array<std::string_view, 4> levelWords = {"debug", "info", "warn", "error"}; ///< In Level's order.

/// The word at an enumerator's place. @param words The words. @param value The enumerator. @return Its word, or "".
template <typename Words, typename Value> std::string_view at(const Words& words, Value value) noexcept {
	const auto index = static_cast<std::size_t>(value);
	return index < words.size() ? words[index] : std::string_view();
}

/// The enumerator a word is of. @param words The words. @param text The word. @return It, or std::nullopt.
template <typename Value, typename Words>
std::optional<Value> named(const Words& words, std::string_view text) noexcept {
	for(std::size_t i = 0; i < words.size(); ++i)
		if(words[i] == text) return static_cast<Value>(i);
	return std::nullopt;
}

} // namespace

std::string_view word(Kind kind) noexcept { return at(kindWords, kind); }
std::string_view word(Outcome outcome) noexcept { return at(outcomeWords, outcome); }
std::string_view word(Refusal refusal) noexcept { return at(refusalWords, refusal); }
std::string_view word(Binding binding) noexcept { return at(bindingWords, binding); }
std::string_view word(Count count) noexcept { return at(countWords, count); }
std::string_view word(Level level) noexcept { return at(levelWords, level); }

std::optional<Kind> kindOf(std::string_view text) noexcept { return named<Kind>(kindWords, text); }
std::optional<Outcome> outcomeOf(std::string_view text) noexcept { return named<Outcome>(outcomeWords, text); }
std::optional<Binding> bindingOf(std::string_view text) noexcept { return named<Binding>(bindingWords, text); }
std::optional<Count> countOf(std::string_view text) noexcept { return named<Count>(countWords, text); }
std::optional<Level> levelOf(std::string_view text) noexcept { return named<Level>(levelWords, text); }

} // namespace affresco::telemetry
