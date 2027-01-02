#pragma once

/// @file
/// format::LensLayer: the collections a person shows through lenses, their own view of the screen, never the
/// document's.

#include "affresco/format/Shapes.hpp"

#include "Expression.hpp"
#include "LensNodes.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace affresco {
class Panel;
} // namespace affresco

namespace affresco::format {

struct ViewEngine;
struct Record;
struct CompiledRepeat;
struct InnerRepeat;
class ComposedVersions;

/// A person's lenses: each shows one collection of the screen another way (a board, a calendar), as one of the kits'
/// lens components (`lens.board` and the like), and changes it only as the app's own steps would.
///
/// A lens is a view, never a change of the app: the document, its history, its diffs and what agents read stay as
/// written. The runtime's document (ComposedVersions::document()) has the node written at the collection's address
/// replaced by a use of the lens (lensReplacement()), which is given:
/// - `items`: the collection's items as they are now (`lensItems(address)`), read where the app reads them, so the
///   lens follows the data; each is its record merged with the item, with `__identity` (what identifies it, or null),
///   `__group` (its outer row's number, when an outer repeat groups it) and `__writable`;
/// - `map`: role to field ("date" to "due");
/// - `group`: `{field, labels, values}` when the items are grouped, else null;
/// - `onSet`: the action that changes one field of one item (write()).
///
/// Morph flies each item from where the app drew it to where the lens does: the root panel of every item, as the
/// app builds it and as the lens does (its node marked `"lensItem": "{{it.__identity}}"`), gets an item key made of
/// the address and the identity (afterUpdate()), which Morph matches for a lens's change only.
///
/// Invariants: with no lens chosen, nothing here runs but a test of active(). Main thread only.
class LensLayer {
public:
	/// Where a pick inside a lens lands (hitAt()).
	struct Hit {
		const Panel* root = nullptr; ///< The lens's root panel.
		std::string address{};       ///< The collection's address.
		std::string lens{};          ///< The lens's name.
		json identity{};             ///< The item picked, or null outside any item.
	};

	/// The most lenses chosen at once, and that restore() reads.
	static constexpr std::size_t mostChoices = 64;
	/// The most bytes of saved choices restore() reads.
	static constexpr std::size_t mostSaved = std::size_t{64} * 1024U;
	/// The most items a lens is given: the table draws up to this many, the others fewer.
	static constexpr std::size_t mostItems = 100000;
	/// The items read to tell a collection's fields, when its shape isn't known.
	static constexpr std::size_t sampled = 200;
	/// The most fields told of a collection's items, in first-seen order: a lens maps its roles to these.
	static constexpr std::size_t mostFields = 64;

	/// A layer for an engine.
	/// @param engine The runtime; outlives this object.
	explicit LensLayer(ViewEngine& engine) noexcept : engine_(engine) {}

	/// Shows a collection through a lens, or as written again.
	/// @param address The collection's address: a JSON Pointer to a node with a repeat of the root, a screen or an
	/// overlay, in the document as composed (lensTarget()).
	/// @param lens A component named `lens.*` that fits the collection; empty to show the collection as written.
	/// @param mapping Role to field, on top of the roles its shape gives; each a field its items have.
	/// @return Whether it was chosen: false for an address that isn't a collection's (or opts out with `"shape":
	/// false`), a lens that isn't one or doesn't fit, a malformed mapping, a lens the screen can't build (the
	/// collection is then shown as before), and clearing a collection with no lens.
	bool set(std::string_view address, std::string_view lens, const json& mapping);
	/// The lenses chosen, by address.
	/// @return Them.
	[[nodiscard]] std::vector<LensChoice> choices() const;
	/// The lenses chosen, to keep beside the document (the host's `lenses.json`).
	/// @return `{"lenses": [{"address", "lens", "mapping"}, ...]}`.
	[[nodiscard]] std::string toJson() const;
	/// Chooses the lenses toJson() saved, each as set() would: its text is untrusted, so it reads at most mostSaved
	/// bytes and mostChoices entries, and leaves out what set() refuses.
	/// @param text What toJson() gave.
	/// @return How many were chosen.
	std::size_t restore(std::string_view text);
	/// Whether any lens is chosen: nothing else here runs while none is.
	[[nodiscard]] bool active() const noexcept { return !choices_.empty(); }
	/// Draws the lenses chosen, or the document as written while a picture for agents is drawn: no choice changes,
	/// nothing is saved and onChanged() isn't told. The handlers are suspended meanwhile (Runtime::setLensesDrawn()).
	/// @param drawn false to draw the document as written, true to draw the lenses again.
	void setDrawn(bool drawn);

	/// A lens's items, or their grouping (`lensItems(address, part)`): the collection's items evaluated in place,
	/// without building them, reading what the app's lists read.
	/// @param address The collection's address.
	/// @param part "" for the items, "group" for `{field, labels, values}` or null.
	/// @param locals The variables around the lens: the collection's own.
	/// @param where The call's place: only the one in the lens root's own "with" is answered (isLensCallAt()).
	/// @return The items, or the grouping.
	/// @throws DocumentError If the address has no lens, the call is anywhere else, or the collection can't be read.
	[[nodiscard]] json items(std::string_view address, std::string_view part, const Scope& locals,
	                         const std::string& where);
	/// Changes one field of one item, as a lens's `onSet` asks (`{item, field, value}` in its variables): a record's
	/// with the ordinary `update` step on its collection, under the data rules and as the person; an item that lies in
	/// the state with a `set` of its field. Anything else is refused, and reported.
	/// @param sender The lens's panel that runs it.
	/// @param locals Its variables: `item` (the identity), `field` and `value`.
	/// @param where Its place, for errors.
	void write(Panel& sender, const Scope& locals, const std::string& where);
	/// After an update, before the layout: gives the items of each lens, and of each collection a lens just left,
	/// their item keys, and tells of the lenses the document lost.
	void afterUpdate();
	/// Where a panel is, when it is inside a lens: below the root the layer built for a chosen collection
	/// (isLensRootOf()), never a node a document marks as one. The item is the nearest item root's (lensIdentityOf()).
	/// @param panel A panel of the window.
	/// @return The lens and the item, or std::nullopt outside every lens.
	[[nodiscard]] std::optional<Hit> hitAt(const Panel& panel) const;
	/// The collection a lens is put in place of, as the screen's collections tell it (shapes::findCollections()).
	struct Shown {
		std::string address{};               ///< Where it is written.
		json items = json::array();          ///< Its items now, each merged with its record, without the lens's marks.
		std::optional<ShapeGroup> group{};   ///< How an outer repeat groups them, when a field of theirs says which.
		const json* shape = nullptr;         ///< The written node's `shape`, or nullptr for none.
		SharedScope locals{};                ///< The variables the written node is built in.
		std::vector<std::string> fromView{}; ///< The roles its rows draw (Shape::fromView), each in `__<role>`.
		bool written = false;                ///< Its items are written out node by node (Shape::written).
	};
	/// The collection shown by the lens a panel is the root of: read as the lens reads it, at most mostDrawn items.
	/// @param panel A panel of the window.
	/// @return It, or std::nullopt if the panel is no lens's root, or the collection can't be read.
	[[nodiscard]] std::optional<Shown> shown(const Panel& panel) const;
	/// The document with no lens on it (ComposedVersions::unlensed()): what agents read, and what picks describe.
	/// @return It.
	[[nodiscard]] const json& written() const;
	/// Gives the document's own (the runtime's signal) the news that the lenses changed.
	/// @param listener Called after each change; empty for none.
	void onChanged(std::function<void()> listener) { changed_ = std::move(listener); }

private:
	/// One choice.
	struct Choice {
		std::string lens{};            ///< The lens.
		json mapping = json::object(); ///< As the person chose it.
		json use{};                    ///< The node it is shown with (lensUse()).
	};
	/// Where an item a lens shows can be changed.
	struct Target {
		std::string collection{}; ///< Its record's collection, or empty.
		std::string id{};         ///< Its record's id.
		std::string origin{};     ///< Or where it lies in the state, a JSON Pointer; empty for neither.
	};
	/// What a lens's items can change, as last read.
	struct Known {
		std::map<std::string, Target> targets{}; ///< By identity (its JSON text).
		std::string groupField{};                ///< The field that holds an item's group, or empty for none.
		std::vector<std::string> labels{};       ///< The groups' labels.
	};
	/// What a collection holds, read without building it (LensItems.cpp).
	struct Walk {
		json items = json::array();                     ///< The items, with their records and marks.
		std::optional<std::vector<std::string>> groups; ///< The outer rows' labels, when an outer repeat groups them.
		Known known{};                                  ///< What they can change.
		std::vector<std::string>
		    fields{}; ///< Their fields, in first-seen order (of the first sampled), mostFields at most.
		json computed = json::object();      ///< Role to the expression its `shape` computes it with.
		std::vector<std::string> fromView{}; ///< The computed roles read from what its rows draw (viewRoles()).
		std::optional<json> group;           ///< Their group, as a walk of the sampled ones gives it.
		/// Each collection's records by id as the data layer holds them, read once per walk; nullopt: ask the store.
		std::map<std::string, std::optional<std::unordered_map<std::string, const json*>>, std::less<>> stored{};
		/// The records the store gave (where stored is nullopt), by collection and id.
		std::map<std::string, json, std::less<>> fetched{};
	};
	/// The group of the items a walk read last, for the group the same lens's node reads next (items()).
	struct Grouped {
		std::string address{};         ///< The collection's address.
		const Scope* around = nullptr; ///< The variables around it.
		std::uint64_t state = 0;       ///< The state's version then (DocumentContext::stateVersion()).
		std::uint64_t store = 0;       ///< The store's changes() then.
		json group{};                  ///< The group (Walk::group), or null for none.
	};
	/// A change a lens asks for, as write() has checked it so far.
	struct Change {
		const Target* target = nullptr;                   ///< Where the item can be changed.
		std::string field{};                              ///< The field.
		json value{};                                     ///< The value, as given; then as it is written.
		const std::vector<std::string>* labels = nullptr; ///< The groups' labels when the field holds the item's group.
	};
	/// Clears a collection's lens, to show it as written again.
	/// @param address Its address.
	/// @return Whether it had one.
	bool clear(std::string_view address);
	/// Whether a field holds the group of each sampled item a walk read: equal to its outer row's number or label, and
	/// written where the item can be changed.
	/// @param read What the walk read.
	/// @param field The field.
	/// @return Whether it does.
	[[nodiscard]] bool holdsGroups(const Walk& read, const std::string& field) const;
	/// The field of grouped items that holds their group: one each sampled item has equal to its outer row's number
	/// or label, across two groups at least, and that can be written (a record's model has it, or the items lie in
	/// the state).
	/// @param read What a walk read.
	/// @return The field, or empty for none.
	[[nodiscard]] std::string groupFieldOf(const Walk& read) const;
	/// The version control that shows the lenses.
	/// @return It.
	[[nodiscard]] ComposedVersions& composed() const;
	/// Reads a collection's items: the outer repeat's list, then each inner one's with the outer item bound. Each
	/// item also holds the roles the node's `shape` computes, evaluated with `it` bound to it (computedField()). It
	/// runs within a work budget: the update's when one reads the items.
	/// @param address Its address.
	/// @param locals The variables around it.
	/// @param most The most items to read.
	/// @return What it holds.
	/// @throws DocumentError If it can't be read.
	[[nodiscard]] Walk walk(std::string_view address, const SharedScope& locals, std::size_t most) const;
	/// Reads the items of a collection written out node by node (writtenRuns()): one per shown node of its run, what
	/// shapes::writtenItem() reads of it, evaluated around it, identified by the node's id (or its place in the run)
	/// and never writable. Fields every item holds alike are left out, as the shape leaves them.
	/// @param result Gets the items and their fields.
	/// @param address The address of the run's first node.
	/// @param locals The variables around the run.
	/// @param most The most items to read.
	void walkWritten(Walk& result, std::string_view address, const SharedScope& locals, std::size_t most) const;
	/// Reads the items of a collection a repeat builds, for walk(): one per shown row, or per row of an inner repeat
	/// grouped by the outer row's label. Each item maps to the image its row is drawn into where the lens shows the
	/// app's rows (rowViews()).
	/// @param result Gets the items, their fields and groups.
	/// @param address The repeat's address.
	/// @param written The repeat's node, as written.
	/// @param locals The variables around it.
	/// @param at Where it is built.
	/// @param most The most items to read.
	void walkRepeat(Walk& result, std::string_view address, const json& written, const SharedScope& locals,
	                const std::string& at, std::size_t most) const;
	/// Reads the items of a `list`, `table` or `tree` that holds them itself (isListed()): its `items` evaluated around
	/// it, each identified by its `id` (or its place) and never writable. One that isn't a record is the item's
	/// `value`.
	/// @param result Gets the items and their fields.
	/// @param node The node, as written.
	/// @param locals The variables around it.
	/// @param at Where it is built.
	/// @param most The most items to read.
	void walkListed(Walk& result, const json& node, const SharedScope& locals, const std::string& at,
	                std::size_t most) const;
	/// Adds to a walk the roles its collection's rows draw (shapes::viewRoles()) that the chosen lens is given as
	/// computed fields (`__title`): the shape named them because the items' own fields name no title and no image.
	/// @param written The collection's node, as written.
	/// @param address Its address.
	/// @param read The walk: gets them in `computed` and `fromView`.
	void addViewRoles(const json& written, std::string_view address, Walk& read) const;
	/// Reads the items of one outer row's inner repeat, for walk().
	/// @param result Gets them.
	/// @param inner The inner repeat.
	/// @param scope The outer row's variables, with its node's "with" and "let".
	/// @param rowAt The outer row's built place.
	/// @param group The outer row's number.
	/// @param most The most items result holds after.
	void walkInner(Walk& result, const InnerRepeat& inner, SharedScope scope, const std::string& rowAt,
	               std::size_t group, std::size_t most) const;
	/// Adds an item a walk read: its record merged with it, its identity, its group and where it can be changed.
	/// @param result Gets it.
	/// @param item The item, as its repeat gives it.
	/// @param row Its row's variables, as its repeat binds them (they tell where it lies in the state).
	/// @param scoped They, with its node's "with" and "let".
	/// @param repeat Its repeat.
	/// @param key Its key (null for none).
	/// @param group Its outer row's number, for grouped items.
	void addItem(Walk& result, const json& item, const Scope& row, const Scope& scoped, const CompiledRepeat& repeat,
	             const json& key, std::optional<std::size_t> group) const;
	/// Where an item can be changed: in the state where it lies, else its record's collection, if exactly one holds a
	/// record with its identity and every field they share is equal (shapes::agreesWithRecord()).
	/// @param read The walk that read it: keeps the records it looked up.
	/// @param item The item, as its repeat gives it: only an object is a record's.
	/// @param identity Its identity (identityIn()).
	/// @param origin Where its row's item lies, a JSON Pointer; empty, or under "/~", for nowhere in the state.
	/// @param record Gets its record, valid while the walk is, or nullptr for none.
	/// @return The place; empty for none.
	[[nodiscard]] Target placeOf(Walk& read, const json& item, const json& identity, const std::string& origin,
	                             const json*& record) const;
	/// The record a collection holds with an id: in the records the data layer holds, when it holds them all as they
	/// are now, else in the store.
	/// @param read The walk asking: keeps the records it looked up, and those the store gave.
	/// @param collection The collection.
	/// @param id The id.
	/// @return The record, valid while the walk is; nullptr for none.
	[[nodiscard]] const json* heldRecord(Walk& read, const std::string& collection, const std::string& id) const;
	/// Sets a walk's group (Walk::group) from the items it read so far: labels, the field that holds them, values.
	/// @param read The walk; its known labels and group field are set too.
	/// @param labels The outer rows' labels (Walk::groups).
	void sampleGroup(Walk& read, const std::vector<std::string>& labels) const;
	/// Ends a walk an outer repeat groups: its group, if it read fewer items than it samples, and what it knows of
	/// the groups (all their labels, the field that holds them).
	/// @param result The walk.
	/// @param labels The outer rows' labels (Walk::groups).
	void endGroups(Walk& result, const std::vector<std::string>& labels) const;
	/// Where an item a lens shows can be changed, as its last read found it.
	/// @param known What the lens's items can change.
	/// @param item The item, or its identity.
	/// @return The place, or nullptr for an item that has none.
	[[nodiscard]] static const Target* targetIn(const Known& known, const json& item);
	/// Sets the field a change writes: the one asked, or, for "__group" and the field that holds the items' group,
	/// that field, with the groups' labels.
	/// @param known What the lens's items can change.
	/// @param asked The field asked for.
	/// @param change Gets the field, and the labels when it holds the group.
	/// @return Why it can't be changed, or empty.
	[[nodiscard]] static std::string fieldAsked(const Known& known, const std::string& asked, Change& change);
	/// Changes a record's field with the ordinary `update` step on its collection.
	/// @param sender The lens's panel that runs it.
	/// @param locals Its variables.
	/// @param change The change; its value becomes the one written.
	/// @param where Its place, for errors.
	/// @return Why it can't, or empty once done.
	std::string writeRecord(Panel& sender, const Scope& locals, Change& change, const std::string& where);
	/// Changes the field of an item that lies in the state with a `set` step.
	/// @param sender The lens's panel that runs it.
	/// @param locals Its variables.
	/// @param change The change; its value becomes the one written.
	/// @param where Its place, for errors.
	/// @return Why it can't, or empty once done.
	std::string writeState(Panel& sender, const Scope& locals, Change& change, const std::string& where);
	/// Runs one step a lens's change makes, with the value it writes as `lensValue`.
	/// @param sender The lens's panel that runs it.
	/// @param locals Its variables.
	/// @param step The step.
	/// @param value The value.
	/// @param where Its place, for errors.
	void runChange(Panel& sender, const Scope& locals, const json& step, json value, const std::string& where);
	/// The roles a collection's fields play, for a lens: its shape's when it is known, else the node's `shape`
	/// override and the fields named like a role, then the person's mapping on top. A role the override computes
	/// names the field each item holds its value in (walk() evaluates it per item).
	/// @param address Its address.
	/// @param fields Its fields.
	/// @param mapping The person's.
	/// @return Role to field, in the format's order of roles (the title first).
	[[nodiscard]] json roles(std::string_view address, const std::vector<std::string>& fields,
	                         const json& mapping) const;
	/// Puts the chosen lenses on the document and builds what changed, as a lens's change.
	void apply();
	/// Makes a choice and applies it; if the screen can't build it, puts back the one before and applies again.
	/// @param address The collection's address.
	/// @param choice The choice.
	/// @return Whether it was built.
	bool choose(const std::string& address, Choice choice);
	/// Builds the document with the lenses chosen, or with none while hidden (setDrawn()), and updates the panels.
	void build();
	/// Brings the panels in line with the document the lenses changed: only the lists of children they changed.
	/// @param before The document before, its values where they were when its nodes were compiled.
	void rebuild(const json& before);
	/// Gives the root panel of each item a collection shows as written its item key.
	/// @param address Its address.
	void stampWritten(const std::string& address);
	/// The identity of the item a panel of a lens shows, if it is an item's root: its node's `lensItem`, or the
	/// `__identity` of the item a repeat builds it for (the kits key their repeats by it).
	/// @param record The panel's record, with its node.
	/// @return The identity, or null for no item's root.
	[[nodiscard]] json lensIdentityOf(const Record& record) const;
	/// Gives the root panel of each item a lens shows its item key.
	/// @param root The lens's root panel.
	/// @param address The collection's address.
	void stampLens(Panel& root, const std::string& address);
	/// The variables around a collection's node, as its parent's panel last had them.
	/// @param address The collection's address.
	/// @return They; none when its parent isn't built.
	[[nodiscard]] SharedScope scopeAround(std::string_view address) const;
	/// The identity an item of a lens shows, by its node's `lensItem` marker, read without becoming a dependency.
	/// @param marker The marker as written.
	/// @param record The item's root panel's record.
	/// @return The identity, or null when it can't be read.
	[[nodiscard]] json identityOf(const json& marker, const Record& record) const;
	/// A lens's root panel.
	/// @param address The collection's address.
	/// @return It, or nullptr if none is built.
	[[nodiscard]] Panel* lensRoot(std::string_view address) const;
	/// A lens whose collection the person's document moved (it follows it) or lost (it goes): told by
	/// ComposedVersions, and told on after the update.
	/// @param from The address it had.
	/// @param to The address its collection has now; empty if it went away.
	void moved(const std::string& from, const std::string& to);

	ViewEngine& engine_;                                 ///< The runtime.
	std::map<std::string, Choice, std::less<>> choices_; ///< By address.
	std::map<std::string, Known, std::less<>> known_;    ///< By address: refreshed each time a lens's items are read.
	std::optional<Grouped> grouped_; ///< The group the last items() read on its way, until the next items().
	std::set<std::string, std::less<>> cleared_; ///< Collections a lens just left: their items get keys once built.
	bool lost_ = false;                          ///< A lens moved or was dropped: tell after the update.
	bool stamping_ = false;                      ///< A lens changed: give items their keys after the update.
	bool observing_ = false;                     ///< Listening to ComposedVersions' moves and drops.
	bool hidden_ = false;                        ///< The document is drawn as written (setDrawn()).
	std::function<void()> changed_;              ///< See onChanged().
};

/// The item key of an item a collection shows: the same for the panel the app builds for it and the lens's.
/// @param address The collection's address.
/// @param identity The item's identity (not null).
/// @return The key, never 0.
[[nodiscard]] std::uint64_t itemKeyOf(std::string_view address, const json& identity);

} // namespace affresco::format
