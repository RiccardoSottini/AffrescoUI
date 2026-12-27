#pragma once

/// @file
/// What the AccessKit adapters of every platform share: the window's tree read into a flat table, the
/// AccessKit updates built from it (the whole tree, or what changed since the last one), and the actions queued from
/// the platform's threads and run on the main one.

#include "affresco/render/Accessibility.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX // windows.h's min and max macros would break std::min and std::max in every file including this one
#endif
#include <windows.h> // accesskit.h names HWND, WPARAM and LPARAM
#endif
#include <accesskit.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace affresco::platform {

/// One element of the flat table: an element without its children, and their ids.
struct FlatNode {
	AccessibleNode node;                 ///< The element, its children left out.
	std::vector<std::uint64_t> children; ///< Their ids, in order.
	std::uint64_t panel = 0;             ///< The accessibleId() of the panel that draws it; 0 for the window or a run.
	std::size_t items = 0;               ///< How many items those in it are of, shown or not; 0 when it isn't known.
	std::size_t columns = 0;             ///< How many cells the widest of them has.
	bool textRun = false;                ///< The text run inside a text field, which holds its value.
};

/// One window's tree as AccessKit sees it. Read on the main thread (refresh()); the updates may be asked for
/// from another, so the table is guarded by a mutex. AccessKit's callbacks take a pointer to it as their user data.
class AccessKitTree {
public:
	/// The id of the window's own element, the root of the tree.
	static constexpr std::uint64_t windowId = 1;

	/// A tree of a window, not read yet.
	/// @param window The window; it outlives the tree.
	/// @param scale What a window unit is in the platform's coordinates: 1 on macOS (points), the content scale
	/// elsewhere (pixels).
	AccessKitTree(Window& window, double scale);

	/// Changes what a window unit is in the platform's coordinates (the window moved to another display).
	/// @param scale The factor.
	void setScale(double scale) noexcept { scale_.store(scale); }
	/// Whether an assistive technology has asked for the tree, and not let go of it since.
	[[nodiscard]] bool active() const noexcept { return active_.load(); }
	/// Records that the assistive technology let go of the tree: it is not read until asked again.
	void deactivate() noexcept { active_.store(false); }
	/// Whether the tree was asked for from another thread since the last call: the main thread then reads it.
	[[nodiscard]] bool takeStale() noexcept { return stale_.exchange(false); }
	/// While active, reads the window's tree (main thread).
	/// @return Whether it changed since the last update sent.
	[[nodiscard]] bool readChanges();

	/// Reads the window's tree into the table (main thread).
	void refresh();
	/// Whether the table differs from what was last sent.
	[[nodiscard]] bool changed();
	/// An update with the whole table; what it holds counts as sent. Any thread.
	/// @return The update; AccessKit takes it.
	[[nodiscard]] accesskit_tree_update* fullUpdate();
	/// An update with the elements that changed since the last one sent, and the focus (main thread).
	/// @return The update; AccessKit takes it.
	[[nodiscard]] accesskit_tree_update* changes();

	/// Queues an action asked by the assistive technology, and wakes the event loop. Any thread.
	/// @param request The request; freed here.
	void queue(accesskit_action_request* request);
	/// Runs the actions queued (main thread).
	void runActions();

	/// AccessKit's activation callback: the whole tree, read now on the main thread, else the last one read.
	/// @param tree The AccessKitTree.
	/// @return The update.
	static accesskit_tree_update* activate(void* tree);
	/// AccessKit's update factory: the changes since the last update.
	/// @param tree The AccessKitTree.
	/// @return The update.
	static accesskit_tree_update* changesOf(void* tree);
	/// AccessKit's action callback: queues the request.
	/// @param request The request; freed.
	/// @param tree The AccessKitTree.
	static void act(accesskit_action_request* request, void* tree);
	/// AccessKit's deactivation callback (Linux).
	/// @param tree The AccessKitTree.
	static void release(void* tree);

private:
	/// One queued action.
	struct Request {
		AccessibleAction action; ///< What to do.
		std::uint64_t target;    ///< To which element.
		std::string value;       ///< For SetValue: the text, or the number written out.
	};
	/// What a reading of the tree gathers.
	struct Reading {
		std::unordered_map<std::uint64_t, FlatNode> table; ///< The elements by id.
		std::uint64_t focus = windowId;                    ///< The innermost element that has the focus.
	};

	/// Adds an element and those under it to a table, unless its id is there already.
	/// @param node The element.
	/// @param parent The element it is in, which gets its id.
	/// @param reading Where to add them.
	static void flatten(AccessibleNode& node, FlatNode& parent, Reading& reading);
	/// Runs one action (main thread).
	/// @param request The action.
	void run(const Request& request);
	/// The AccessKit node of an element of the table.
	/// @param flat The element.
	/// @return The node; the update takes it.
	[[nodiscard]] accesskit_node* build(const FlatNode& flat) const;

	Window* window_;                                    ///< The window.
	std::atomic<double> scale_;                         ///< See setScale().
	std::atomic<bool> active_{false};                   ///< See active().
	std::atomic<bool> stale_{false};                    ///< See takeStale().
	std::thread::id mainThread_;                        ///< The thread the window runs on.
	std::mutex mutex_;                                  ///< Guards what follows.
	std::unordered_map<std::uint64_t, FlatNode> nodes_; ///< The table, as last read.
	std::unordered_map<std::uint64_t, FlatNode> sent_;  ///< The table, as last sent.
	std::uint64_t focus_ = windowId;                    ///< The focus, as last read.
	std::uint64_t sentFocus_ = windowId;                ///< The focus, as last sent.
	std::vector<Request> requests_;                     ///< The actions queued.
};

} // namespace affresco::platform
