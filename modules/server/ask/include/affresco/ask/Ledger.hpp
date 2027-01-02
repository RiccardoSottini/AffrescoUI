#pragma once

/// @file
/// What was asked in words, and what came of it, kept beside the server's records: it bounds what each viewer may ask,
/// it is the list of what an app's people want next (`:ask :keep`), and it holds each answer of the model as an input,
/// so that an asking can be played again exactly.

#include <affresco/core/Json.hpp>
#include <affresco/data/Where.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::ask {

/// One asking.
struct Asked {
	std::int64_t number = 0;         ///< Its place in the ledger, given by it.
	std::int64_t at = 0;             ///< When, in ms since 1970.
	std::string viewer{};            ///< Who asked.
	std::string agent{};             ///< The agent they asked through, or "".
	std::string role{};              ///< The first of their roles.
	std::string words{};             ///< What they asked.
	json picks = json::array();      ///< What they pointed at.
	std::string commit{};            ///< The program's commit.
	std::uint64_t version = 0;       ///< The version of the records when it was asked.
	std::string kind{};              ///< `words`, `command`, `proposal` or `refused`; "" while it is answered.
	std::string message{};           ///< The answer's sentence.
	std::string proposal{};          ///< The proposal made of it, or "".
	bool wanted = false;             ///< The app couldn't do it: it is something its people want.
	std::uint64_t tokens = 0;        ///< What the model read and wrote for it.
	std::uint64_t cost = 0;          ///< What that cost, in millionths of the budget's currency.
	std::vector<std::string> said{}; ///< The model's answers, in order.

	/// It for whoever may read it: without what the model said on the way. @return `{"at", "viewer", "words", ...}`.
	[[nodiscard]] json toJson() const;
};

/// What bounds the asking of one viewer, and of all of them together. A stretch of a day ends now.
struct Bounds {
	std::size_t perMinute = 6;           ///< The askings of a viewer in a minute.
	std::uint64_t tokensPerDay = 50'000; ///< What a viewer's askings may use in a day.
	std::uint64_t costPerDay =
	    0; ///< What everyone's may cost in a day, in millionths of the budget's currency; 0: unbounded.
};

/// What was used in the last day.
struct Used {
	std::uint64_t tokens = 0; ///< By the viewer.
	std::uint64_t cost = 0;   ///< By everyone.
};

/// Where askings are kept. Safe to use from any thread, and by several processes.
class Ledger {
public:
	Ledger() = default;
	virtual ~Ledger() = default;
	Ledger(const Ledger&) = delete;
	Ledger& operator=(const Ledger&) = delete;
	Ledger(Ledger&&) = delete;
	Ledger& operator=(Ledger&&) = delete;

	/// Counts an asking and writes it down, unless its viewer asked too often in the last minute.
	/// @param asked It; its `number` is set. @param perMinute See Bounds. @return Whether it may go on.
	virtual bool begin(Asked& asked, std::size_t perMinute) = 0;
	/// Writes down how far one got: its tokens, what the model said, its end. @param asked It.
	virtual void write(const Asked& asked) = 0;
	/// What was used. @param viewer By whom. @param now The time. @return It.
	[[nodiscard]] virtual Used used(const std::string& viewer, std::int64_t now) = 0;
	/// The askings that are kept, the latest first. @param viewer Of one viewer; "" for all.
	/// @param onlyWanted Only what the app couldn't do. @param most How many. @return They.
	[[nodiscard]] virtual std::vector<Asked> all(const std::string& viewer, bool onlyWanted, std::size_t most) = 0;
	/// One of them, with what the model said. @param number Its place. @return It, or std::nullopt.
	[[nodiscard]] virtual std::optional<Asked> one(std::int64_t number) = 0;
	/// Forgets what was said before a time. What was used stays for its day, with nobody's words.
	/// @param before The time, in ms since 1970. @param now The time now.
	virtual void forget(std::int64_t before, std::int64_t now) = 0;
};

/// A ledger in tables of its own, which may be beside the records: the processes that share them share what was used.
/// @param where Where; by itself, in memory. @return It.
/// @throws data::DataError If it can't be opened.
[[nodiscard]] std::shared_ptr<Ledger> openLedger(const data::Where& where);

} // namespace affresco::ask
