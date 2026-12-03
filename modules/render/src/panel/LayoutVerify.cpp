/// @file
/// @brief The layout verify mode (see LayoutVerify.hpp): a subtree laid out incrementally is recorded, laid out again
/// as Window::invalidate() would have it (every panel, every size measured again), and compared.

#include "panel/LayoutVerify.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/core/Portable.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/render/Window.hpp"

#include <atomic>
#include <exception>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace affresco {

namespace detail {

namespace {

/// @brief The switch: read from the environment the first time it is asked.
/// @return It.
std::atomic<bool>& verifySwitch() noexcept {
	static std::atomic<bool> on{[] noexcept {
		try {
			return environmentVariable("AFFRESCOUI_VERIFY_LAYOUT") == "1";
		} catch(const std::exception&) { // no memory to read it: off
			return false;
		}
	}()};
	return on;
}

/// @brief The differences found.
/// @return Their count.
std::atomic<std::uint64_t>& mismatches() noexcept {
	static std::atomic<std::uint64_t> count{0};
	return count;
}

} // namespace

bool verifyingLayout() noexcept { return verifySwitch().load(std::memory_order_relaxed); }

void setVerifyLayout(bool on) noexcept { verifySwitch().store(on, std::memory_order_relaxed); }

std::uint64_t layoutMismatches() noexcept { return mismatches().load(std::memory_order_relaxed); }

} // namespace detail

namespace {

/// @brief What a pass decides for one panel.
struct Placed {
	const Panel* panel = nullptr; ///< The panel.
	Rect frame;                   ///< Its frame.
	Rect bounds;                  ///< Its frame, clipped.
	Rect clip;                    ///< Its children's clip.
	Vec2 scroll;                  ///< Its scroll offset (pulled back when the content shrank).
	bool shown = false;           ///< Whether it is shown.
};

/// @brief Writes a rectangle for the log.
/// @param rect The rectangle.
/// @return Its edges, left, top, right and bottom.
std::string text(const Rect& rect) {
	return std::format("({}, {}, {}, {})", rect.left, rect.top, rect.right, rect.bottom);
}

/// @brief Writes a vector for the log.
/// @param vec The vector.
/// @return Its two values.
std::string text(Vec2 vec) { return std::format("({}, {})", vec.x, vec.y); }

/// @brief Writes a flag for the log.
/// @param flag The flag.
/// @return "true" or "false".
std::string text(bool flag) { return flag ? "true" : "false"; }

/// @brief Names a panel for the log: its id, else its path of child indices from the subtree checked.
/// @param panel The panel.
/// @param top The subtree checked.
/// @return The name.
std::string nameOf(const Panel& panel, const Panel& top) {
	if(!panel.id().empty()) return std::string(panel.id());
	std::string path;
	for(const Panel* at = &panel; at != &top && at->parent(); at = at->parent()) {
		const auto siblings = at->parent()->children();
		std::size_t index = 0;
		while(index < siblings.size() && siblings[index].get() != at) ++index;
		path.insert(0, std::format("/{}", index));
	}
	return "root" + path;
}

/// @brief Records a subtree's results, depth first.
/// @param panel The subtree.
/// @param into Where to.
void recordPlaced(const Panel& panel, std::vector<Placed>& into) {
	into.push_back({&panel, panel.frame(), panel.bounds(), panel.childClip(), panel.scrollOffset(), panel.isShown()});
	for(const auto& child : panel.children()) recordPlaced(*child, into);
}

} // namespace

// The window's flags are put back as they were, so the check changes nothing but the panels it lays out again (laid
// out as a full pass would: when they differ, the full pass is the right one). A pass that found an anchor to a
// later panel is placed again by the window's second pass, which is checked instead
void Panel::checkFullPass(const Rect& origin, const Rect& clip, Vec2 parentSize, bool parentShown) {
	Window& window = *window_;
	if(window.forwardAnchor_) return;
	std::vector<Placed> incremental;
	recordPlaced(*this, incremental);

	const bool all = std::exchange(window.layoutAll_, true);
	++window.measureGeneration_;
	for(int pass = 0; pass < 2 && (pass == 0 || window.forwardAnchor_); ++pass) { // as Window::updateLayout() does
		++window.layoutPass_;
		window.forwardAnchor_ = false;
		layoutPass(origin, clip, parentSize, parentShown);
	}
	window.forwardAnchor_ = false;
	window.layoutAll_ = all;

	std::vector<Placed> full;
	recordPlaced(*this, full);
	const auto report = [this](const Panel& panel, std::string_view property, const std::string& a,
	                           const std::string& b) {
		++detail::mismatches();
		log(LogLevel::Warning,
		    std::format("layout check: {}.{}: incremental {}, full {}", nameOf(panel, *this), property, a, b));
	};
	if(incremental.size() != full.size()) {
		report(*this, "panels", std::to_string(incremental.size()), std::to_string(full.size()));
		return;
	}
	for(std::size_t i = 0; i < full.size(); ++i) {
		const Placed& a = incremental[i];
		const Placed& b = full[i];
		if(a.frame != b.frame) report(*b.panel, "frame", text(a.frame), text(b.frame));
		if(a.bounds != b.bounds) report(*b.panel, "bounds", text(a.bounds), text(b.bounds));
		if(a.clip != b.clip) report(*b.panel, "clip", text(a.clip), text(b.clip));
		if(a.scroll != b.scroll) report(*b.panel, "scroll", text(a.scroll), text(b.scroll));
		if(a.shown != b.shown) report(*b.panel, "shown", text(a.shown), text(b.shown));
	}
}

} // namespace affresco
