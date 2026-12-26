#pragma once

/// @file
/// format::PortalRoots: the portals a runtime has open, each a part of the app built live into another window's root
/// (Runtime::openPortal()).

#include "Events.hpp"
#include "Record.hpp"

#include "affresco/format/Portals.hpp"
#include "affresco/render/Panel.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco {
class Window;
} // namespace affresco

namespace affresco::format {

struct Engine;

/// The portals of a runtime: each builds the part an address names (an "#id", or a definition's program address),
/// in the row of the item it names if it lies in a repeat, into a window of the host's, with the part's own variables.
/// Its panels are the reconciler's like any other, so they update with what they read and run the part's handlers
/// as the person's input; after every update it finds its part again (update()): a part a revision or a change of
/// its list took away shows its last picture, dimmed, until it comes back (an undo).
///
/// Invariants: at most maxPortals are open; each portal's panels sit in a holder of its own, a child of its window's
/// root, which only it changes; a portal's source is a panel of the main tree with a record, or none (forgotten()
/// drops it before the panel goes). With no portal open nothing here allocates or runs. Callers: Runtime's portal
/// calls (open(), close(), list()), the reconciler (update(), forgotten(), rankOf()) and ~Runtime (closeAll()). Main
/// thread only.
class PortalRoots {
public:
	/// The most portals one runtime has open.
	static constexpr std::size_t maxPortals = 8;
	/// The longest address a portal takes, in bytes.
	static constexpr std::size_t maxAddress = 256;
	/// The longest item identity a portal takes, written as JSON, in bytes.
	static constexpr std::size_t maxIdentity = 128;

	/// The portals of an engine.
	/// @param engine The runtime; outlives this object.
	explicit PortalRoots(Engine& engine) noexcept : engine_(engine) {}

	/// Whether no portal is open.
	/// @return true if none is.
	[[nodiscard]] bool empty() const noexcept { return portals_.empty(); }
	/// Opens a portal: finds the part, builds it into the window's root and follows it.
	/// @param spec What it shows.
	/// @param window Where; outlives the portal.
	/// @return Its id; std::nullopt with the reason in Engine::portalError when it can't be opened.
	[[nodiscard]] std::optional<PortalId> open(const PortalSpec& spec, Window& window);
	/// Closes a portal: frees its panels, their readers and its window's hooks.
	/// @param id Its id; one with no portal open is ignored.
	void close(PortalId id);
	/// Closes every portal (~Runtime, before the runtime's hooks go).
	void closeAll();
	/// The portals open, in the order they were opened.
	/// @return They.
	[[nodiscard]] std::vector<PortalInfo> list() const;
	/// Finds every portal's part again after an update and brings the portal in line with it: built again from its
	/// record when that changed (its node or variables) or the update was full, the last picture when it is gone,
	/// built again when it is back. Returns at once with no portal open.
	/// @param full Whether the update evaluated everything (every portal is built again).
	/// @param created Whether the update created panels (only then may a part that is gone be back).
	void update(bool full, bool created);
	/// A panel's record is dropped: a portal that follows it finds its part again in the next update().
	/// @param panel The panel.
	void forgotten(const Panel& panel) noexcept;
	/// Where a portal comes among the readers, by the holder its panels are in.
	/// @param holder A child of a window's root.
	/// @return The portal's rank (its id), or std::nullopt for a panel that holds no portal.
	[[nodiscard]] std::optional<std::uint32_t> rankOf(const Panel& holder) const noexcept;

private:
	/// One portal open.
	struct Portal {
		PortalId id = 0;               ///< Its id, which is also its rank among the readers.
		PortalSpec spec{};             ///< What it shows.
		Window* window = nullptr;      ///< Where.
		Panel* holder = nullptr;       ///< The panel its part is in, a child of the window's root.
		Panel* part = nullptr;         ///< Its part as built; nullptr while it is gone.
		Panel* goneView = nullptr;     ///< The last picture and its label, while it is gone; else nullptr.
		const Panel* source = nullptr; ///< The main tree's panel it follows; nullptr once forgotten.
		CompiledRef node{};            ///< The source's node when its part was built.
		SharedScope locals{};          ///< The source's variables then.
		SharedScope row{};             ///< The scope of the row whose item it follows, or null.
		std::string itemVariable{};    ///< The variable that holds that row's item.
		Events::PortalHooks hooks{};   ///< Its window's hooks (Events::connectPortal()).
	};
	/// A part an address names, as found.
	struct Found {
		const Panel* panel = nullptr; ///< The source, or nullptr.
		SharedScope row{};            ///< The scope of the row it lies in, when an item was asked for.
		std::string itemVariable{};   ///< The variable that holds that row's item.
		bool anonymous = false;       ///< A panel at the address lies in a row whose item has no identity.
		bool current = false;         ///< The portal already shows it: its readers kept it up to date.
	};

	/// Finds the part a spec names in the main tree: the first panel at its address, in the order of the tree,
	/// whose innermost row's item has the spec's identity when it names one.
	/// @param spec What to find.
	/// @return What was found.
	[[nodiscard]] Found find(const PortalSpec& spec) const;
	/// Whether a panel sits at an address.
	/// @param panel The panel.
	/// @param address "#id" or a definition's program address.
	/// @return true if it does.
	[[nodiscard]] bool atAddress(const Panel& panel, const std::string& address) const;
	/// Whether a portal's source still shows its part: the item of its row still has the spec's identity.
	/// @param portal The portal; its source is set.
	/// @param full Whether the address is checked again (a revision may have moved the id or the definition).
	/// @return true if it does.
	[[nodiscard]] bool sourceHolds(const Portal& portal, bool full) const;
	/// Finds a portal's part where it was: at its source, when the source still shows it with the same variables (its
	/// address checked again after a full update or when the source was given another node).
	/// @param portal The portal.
	/// @param full Whether the update was full.
	/// @return The source, or nothing when the part has to be looked for.
	[[nodiscard]] Found atSource(const Portal& portal, bool full) const;
	/// Finds one portal's part again and brings the portal in line with it.
	/// @param portal The portal.
	/// @param full Whether the update was full.
	/// @param created Whether it created panels.
	void refind(Portal& portal, bool full, bool created);
	/// Builds a portal's part from its source, again in place if it is built (keeping focus, scroll and text), never
	/// tucked: a part put away in the app's window is still the whole of its portal's.
	/// @param portal The portal.
	/// @param found Its source.
	void build(Portal& portal, const Found& found);
	/// Takes a portal's part out and shows its last picture, dimmed, with a label saying it is gone.
	/// @param portal The portal; its part is built.
	void showGone(Portal& portal);
	/// The portal's built part and gone view taken out of its holder, their records dropped.
	/// @param portal The portal.
	void clear(Portal& portal);
	/// The text of the gone view: the app's translation of "portal.gone" if it has one, else English.
	/// @return The text.
	[[nodiscard]] std::string goneText() const;

	Engine& engine_;                               ///< The runtime.
	std::vector<std::unique_ptr<Portal>> portals_; ///< The portals open, in the order they were opened.
	PortalId next_ = 0;                            ///< The last id given.
};

} // namespace affresco::format
