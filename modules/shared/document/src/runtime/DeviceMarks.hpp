#pragma once

/// @file
/// format::DeviceMarks: at an app's home, which places of the state and of the records hold what another device wrote,
/// or what was worked out from it.

#include "Expression.hpp"
#include "MarkedParts.hpp"
#include "Reads.hpp"

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::data {
struct FollowReport;
} // namespace affresco::data

namespace affresco::format {

struct Engine;

/// The places marked: of the state ("/board/title") and of the records ("/~d/<collection>/<id>/<field>").
///
/// A device's write marks what it changes. While a step runs, what its values read is traced (MarkedReads), and what it
/// writes is marked if it came from a marked place; what comes from none takes the mark off. A step refuses a marked
/// value where it decides what runs or what is reached: the name of an action, the argument of a decision on the app's
/// versions or runs, what a use of a service or a connection names (Running::deciding()). So content a device wrote is
/// shown, stored and sent as any other, and never chooses.
///
/// Bounded: past maxPlaces, a new mark's whole top-level place (a key of the state, a collection) is marked instead.
/// Kept across restarts: the state's with the state file, the records' in their store. Invariants: main thread only;
/// nothing is traced, and nothing costs, until the first mark (active()).
class DeviceMarks final : public MarkSource {
public:
	static constexpr std::size_t maxPlaces = 1024; ///< Places marked one by one.

	/// No marks yet.
	/// @param engine The runtime; outlives this object.
	explicit DeviceMarks(Engine& engine) noexcept : engine_(engine) {}

	/// Whether any place was ever marked here: values are traced from then on, also those kept from before a mark went.
	/// @return It.
	[[nodiscard]] bool active() const noexcept { return active_; }
	/// Values are traced from now on: a field shows what another device wrote, which no place holds (Record::handed).
	void activate() noexcept { active_ = true; }

	/* Reading */

	/// The marked parts of what a place holds.
	/// @param place The place, of the state or a record.
	/// @return They.
	[[nodiscard]] MarkedParts parts(std::string_view place) const override;
	/// As parts(), for a value copied from the place before the running event: a mark that went or moved since counts.
	/// @param place The place.
	/// @return They.
	[[nodiscard]] MarkedParts partsShown(std::string_view place) const override;
	/// Whether a computed value was worked out from a marked place.
	/// @param name Its name.
	/// @return It; true when it can't be told.
	[[nodiscard]] bool marksComputed(std::string_view name) const override;
	/// The marked parts of a value of a screen-wide variable: `data`, `settings`, `proposals`, one the host builds.
	/// @param name Its name.
	/// @param place The place read inside it.
	/// @return They.
	[[nodiscard]] MarkedParts variable(std::string_view name, std::string_view place) const override;

	/// The marked parts of records, or of one, as a step gives them.
	/// @param collection Their collection.
	/// @param records A list of records, or a record.
	/// @return They, as places inside it.
	[[nodiscard]] MarkedParts records(std::string_view collection, const json& records) const;
	/// The marked parts of a variable a scope sees.
	/// @param scope The scope.
	/// @param name The variable's name; "" for the event.
	/// @return They.
	[[nodiscard]] MarkedParts inScope(const Scope& scope, std::string_view name) const;
	/// The marked parts of all the variables a scope sees, and of its event, as they are now.
	/// @param scope The scope.
	/// @return They; null when there are none.
	[[nodiscard]] std::shared_ptr<const ScopeMarks> of(const Scope& scope) const;

	/* Writing */

	/// Another device wrote a place: what differs is marked.
	/// @param place The place.
	/// @param before What it held; nullptr for nothing.
	/// @param after What it holds; nullptr when it was removed.
	void changed(const std::string& place, const json* before, const json* after);
	/// A place was written.
	/// @param place The place.
	/// @param parts The marked parts of what it holds now; empty takes its marks off.
	/// @return Whether a mark went, or came.
	bool wrote(const std::string& place, const MarkedParts& parts);
	/// The place a path leads to, about to be written. A member that isn't there yet and that another device's words
	/// name on the way is kept as named by them: its key is theirs, so it is marked whatever is written there. So is a
	/// place already marked that they lead to.
	/// @param find Works the place out; called again to tell what it read.
	/// @return The place.
	[[nodiscard]] json::json_pointer placed(const std::function<json::json_pointer()>& find);
	/// Whether a place lies at or in a member another device's words named (placed()).
	/// @param place The place.
	/// @return It.
	[[nodiscard]] bool named(std::string_view place) const;
	/// Marks a place if another device's words named it, after a write there that failed: what lies on the way may be
	/// made.
	/// @param place The place.
	void keepNamed(const std::string& place);
	/// Marks a place whole.
	/// @param place The place.
	void mark(const std::string& place);
	/// Items were put in a list, or taken out: the marks after them move with their items.
	/// @param list The list's place.
	/// @param index The first item.
	/// @param count How many.
	/// @param removed Whether they were taken out.
	void moved(const std::string& list, std::size_t index, std::size_t count, bool removed);
	/// What a place held earlier is back (an undo, a restored version): marks taken off since count again.
	/// @param place The place, or one around those it is about.
	void restored(std::string_view place);
	/// As restored(), for the records an undo wrote.
	/// @param before The store's changes() before it.
	void restoredRecords(std::uint64_t before);
	/// An update ended: what the screen shows is what the places hold (partsShown()).
	void updated() noexcept { recent_.clear(); }
	/// Another version is shown, or main again: its writes leave the marks as they were.
	void followVersion();

	/* Keeping */

	/// The marks of the state, as JSON.
	/// @return They; null when there are none.
	[[nodiscard]] json stateMarks() const;
	/// Takes marks as kept, added to those here. What isn't as stateMarks() gives it is left out.
	/// @param marks They.
	void addMarks(const json& marks);
	/// Writes the records' marks to their store, if they changed.
	void keepRecords();
	/// Records were changed to fit another version of their models: a field may have gone into any other, so those
	/// with a marked one are marked whole.
	/// @param report What happened.
	void migrated(const data::FollowReport& report);
	/// Reads the records' marks from their store, which was just set.
	void readRecords();

private:
	/// Places, sorted: those inside one follow each other.
	using Places = std::set<std::string, std::less<>>;

	/// The marked parts of what a place holds, by some places.
	/// @param places The places.
	/// @param place The place.
	/// @param parts Gets them.
	static void collect(const Places& places, std::string_view place, MarkedParts& parts);
	/// Adds a place, within the bound.
	/// @param places Where.
	/// @param place The place.
	static void add(Places& places, const std::string& place);
	/// Takes a place and those inside it out.
	/// @param places From where.
	/// @param place The place.
	/// @return They.
	static Places take(Places& places, std::string_view place);
	/// Has a mark around a place become marks on all that lies beside the place, so the place can lose it. A mark
	/// around more than a few members stays as it is.
	/// @param place The place, as it is after it was written.
	void split(const std::string& place);
	/// As changed(), for an object that stays one.
	/// @param place The place.
	/// @param before What it held.
	/// @param after What it holds.
	void changedMembers(const std::string& place, const json& before, const json& after);
	/// As changed(), for a list that stays one: items put in or taken out move the others' marks.
	/// @param place The place.
	/// @param before What it held.
	/// @param after What it holds.
	void changedItems(const std::string& place, const json& before, const json& after);
	/// What a place holds now.
	/// @param place The place, of the state or inside a record.
	/// @param record Gets the record it lies in, which the result points into.
	/// @return It; nullptr for nothing, or for a whole collection.
	[[nodiscard]] const json* lyingAt(const std::string& place, json& record) const;
	/// Whether what was read meets a mark.
	/// @param reads What was read.
	/// @param depth How many computed values led here.
	/// @return It; true when it can't be told.
	[[nodiscard]] bool reached(const ReadSet& reads, int depth) const;
	/// Whether a place read meets a mark.
	/// @param place The place, of the state, the records, a computed value or a variable.
	/// @param depth How many values led here.
	/// @return It.
	[[nodiscard]] bool reachedPlace(std::string_view place, int depth) const;
	/// The marked parts of `data` at a place inside it.
	/// @param place The place.
	/// @return They.
	[[nodiscard]] MarkedParts data(std::string_view place) const;
	/// The marked parts of a list of records.
	/// @param collection The collection they are of.
	/// @param records The list, as read.
	/// @return They, "/<position>/<field>" each.
	[[nodiscard]] MarkedParts list(std::string_view collection, const json& records) const;
	/// The marked parts of `settings`, whose values lie by the dots of their keys.
	/// @return They.
	[[nodiscard]] MarkedParts settings() const;
	/// Notes that the records' marks changed, if a place is one of theirs.
	/// @param place The place.
	void note(std::string_view place) noexcept;

	Engine& engine_;              ///< The runtime.
	Places marks_;                ///< The marked places.
	Places recent_;               ///< Those that went or moved since the last update ended.
	Places past_;                 ///< Those that went: what held them may come back (restored()).
	Places named_;                ///< Members other devices' words named (placed()).
	std::optional<Places> main_;  ///< Main's marks, while another version is shown.
	bool active_ = false;         ///< See active().
	bool recordsChanged_ = false; ///< The records' marks aren't those of their store.
};

/// The place of a record: "/~d/<collection>/<id>".
/// @param collection Its collection.
/// @param id Its id.
/// @return The place.
[[nodiscard]] std::string recordPlace(std::string_view collection, std::string_view id);

/// A copy of a scope chain as one shared scope, for work that runs later (timers).
/// @param scope The scope.
/// @param marks What another device wrote: the copy keeps what of it the variables hold.
/// @return The copy.
inline SharedScope snapshot(const Scope& scope, const DeviceMarks& marks) {
	std::vector<const Scope*> chain;
	for(const Scope* s = &scope; s; s = s->parent) chain.push_back(s);
	json vars = json::object();
	for(const Scope* s : std::views::reverse(chain)) vars.update(s->vars); // inner scopes win
	SharedScope copy = extend(nullptr, std::move(vars));
	copy->marks = marks.of(scope);
	return copy;
}

} // namespace affresco::format
