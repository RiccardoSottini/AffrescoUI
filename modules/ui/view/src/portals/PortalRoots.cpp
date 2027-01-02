/// @file
/// format::PortalRoots: finding a portal's part, building it into its window, following it after every update and
/// showing it gone.

#include "PortalRoots.hpp"

#include "ViewEngine.hpp"
#include "Picks.hpp"

#include "affresco/render/ImageView.hpp"
#include "affresco/render/Label.hpp"
#include "affresco/render/Stack.hpp"
#include "affresco/render/Window.hpp"
#include "affresco/core/Utf8.hpp"

#include <algorithm>
#include <exception>
#include <ranges>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace affresco::format {

namespace {

/// How a definition's program address starts.
constexpr std::string_view programPrefix = "/program/";
/// The opacity of a gone part's last picture.
constexpr float goneOpacity = 0.35f;

/// What identifies an item, as Morph matches items: its "id", else its "ref", when a string or a number.
/// @param item The item.
/// @return The identity, or null when it has none.
json itemIdentity(const json& item) {
	if(!item.is_object()) return nullptr;
	for(const char* key : {"id", "ref"})
		if(const auto it = item.find(key); it != item.end() && (it->is_string() || it->is_number())) return *it;
	return nullptr;
}

/// Anchors a panel's four edges to its parent's, so it fills it.
/// @param panel The panel.
void fill(Panel& panel) {
	for(const Edge edge : {Edge::Top, Edge::Bottom, Edge::Left, Edge::Right}) panel.setAnchor(edge, px(0.0f));
}

/// The panel a portal's part is built in: one cell the size of the window, which the part fills.
/// @return The holder.
std::unique_ptr<Panel> makeHolder() {
	auto holder = std::make_unique<Grid>();
	holder->setColumns(std::vector<Track>{Track::fraction(1.0f)});
	holder->setRows(std::vector<Track>{Track::fraction(1.0f)});
	holder->setJustifyItems(CrossAlign::Stretch);
	holder->setAlignItems(CrossAlign::Stretch);
	fill(*holder);
	return holder;
}

/// Takes a child out of its parent and destroys it.
/// @param parent The parent.
/// @param child One of its children.
void destroyChild(Panel& parent, const Panel& child) {
	const auto children = parent.children();
	const auto it = std::ranges::find_if(children, [&child](const auto& owned) { return owned.get() == &child; });
	if(it == children.end()) return;
	const std::unique_ptr<Panel> taken = parent.takeChild(static_cast<std::size_t>(it - children.begin()));
}

/// The rows of a panel's repeats, by their panels: the scope each row's item is in, and the item's variable.
/// @param record The panel's record.
/// @return The rows; empty when it repeats nothing.
std::unordered_map<const Panel*, std::pair<SharedScope, const std::string*>> rowsOf(const Record& record) {
	std::unordered_map<const Panel*, std::pair<SharedScope, const std::string*>> rows;
	if(!record.list.tracked) return rows;
	for(const ListEntry& entry : record.list.entries) {
		if(!entry.repeat) continue;
		const std::string& variable = entry.compiledRepeat().item;
		for(const ListRow& row : entry.rows)
			if(row.panel && row.scope) rows.emplace(row.panel, std::pair{row.scope, &variable});
	}
	return rows;
}

/// Why a portal's spec is refused before its part is looked for: an address or an item identity too long, or an
/// identity that is neither a string nor a number.
/// @param spec The spec, untrusted.
/// @return The reason, or nullptr when it is within the limits.
const char* specRefusal(const PortalSpec& spec) {
	if(spec.address.size() > PortalRoots::maxAddress) return "its address is longer than 256 bytes";
	if(spec.item.is_null()) return nullptr;
	if(!spec.item.is_string() && !spec.item.is_number()) return "an item's identity is a string or a number";
	if(spec.item.dump().size() > PortalRoots::maxIdentity) return "its item's identity is longer than 128 bytes";
	return nullptr;
}

} // namespace

std::optional<PortalId> PortalRoots::open(const PortalSpec& spec, Window& window) {
	const std::string address = cutToCharacter(spec.address.substr(0, maxAddress + 1U), maxAddress);
	const auto refuse = [this, &address](std::string_view why) -> std::optional<PortalId> {
		engine_.portalError = "AffrescoUI screen: the portal of \"" + address + "\": " + std::string(why);
		return std::nullopt;
	};
	if(const char* why = specRefusal(spec)) return refuse(why);
	if(portals_.size() >= maxPortals) return refuse("at most 8 portals per app");
	if(!engine_.window) return refuse("the app isn't built");
	if(&window == engine_.window) return refuse("a portal opens in a window other than the app's");
	const Found found = find(spec);
	if(!found.panel) return refuse(found.anonymous ? "this list's items have no identity" : "no part at " + address);

	auto portal = std::make_unique<Portal>();
	portal->id = ++next_;
	portal->spec = spec;
	portal->window = &window;
	portal->holder = &window.root().addChild(makeHolder());
	try {
		build(*portal, found);
	} catch(const DocumentError& error) {
		clear(*portal);
		destroyChild(window.root(), *portal->holder);
		return refuse(error.what());
	}
	engine_.portalWindows.push_back(&window);
	portal->hooks = engine_.events.connectPortal(window);
	engine_.portalError.clear();
	portals_.push_back(std::move(portal));
	return portals_.back()->id;
}

bool PortalRoots::showAlone(const PortalSpec& spec) {
	const auto refuse = [this](std::string_view why) {
		engine_.portalError = "AffrescoUI screen: the part to show alone: " + std::string(why);
		return false;
	};
	if(const char* why = specRefusal(spec)) return refuse(why);
	if(!engine_.window) return refuse("the app isn't built");
	const Found found = find(spec);
	if(!found.panel) return refuse(found.anonymous ? "this list's items have no identity" : "it isn't in the app");
	if(!alone_) alone_ = std::make_unique<Portal>();
	alone_->spec = spec;
	follow(*alone_, found);
	engine_.window->showAlone(found.panel);
	engine_.portalError.clear();
	return true;
}

void PortalRoots::showWhole() {
	alone_.reset();
	if(engine_.window) engine_.window->showAlone(nullptr);
}

std::optional<PortalSpec> PortalRoots::alone() const { return alone_ ? std::optional(alone_->spec) : std::nullopt; }

void PortalRoots::close(PortalId id) {
	const auto it = std::ranges::find(portals_, id, [](const auto& portal) { return portal->id; });
	if(it == portals_.end()) return;
	Portal& portal = **it;
	clear(portal);
	destroyChild(portal.window->root(), *portal.holder);
	engine_.events.disconnectPortal(*portal.window, portal.hooks);
	std::vector<Window*>& windows = engine_.portalWindows;
	if(const auto window = std::ranges::find(windows, portal.window); window != windows.end()) windows.erase(window);
	portals_.erase(it);
}

void PortalRoots::closeAll() {
	while(!portals_.empty()) close(portals_.back()->id);
}

std::vector<PortalInfo> PortalRoots::list() const {
	std::vector<PortalInfo> open;
	open.reserve(portals_.size());
	for(const auto& portal : portals_) open.push_back({portal->id, portal->spec, portal->part == nullptr});
	return open;
}

void PortalRoots::update(bool full, bool created) {
	for(const auto& portal : portals_) refind(*portal, full, created);
	if(alone_) refindAlone(full);
}

void PortalRoots::forgotten(const Panel& panel) noexcept {
	for(const auto& portal : portals_)
		if(portal->source == &panel) portal->source = nullptr;
	if(alone_ && alone_->source == &panel) alone_->source = nullptr;
}

std::optional<std::uint32_t> PortalRoots::rankOf(const Panel& holder) const noexcept {
	for(const auto& portal : portals_)
		if(portal->holder == &holder) return portal->id;
	return std::nullopt;
}

/* Finding */

PortalRoots::Found PortalRoots::find(const PortalSpec& spec) const {
	/// A panel to look at, and the innermost row it lies in.
	struct Visit {
		Panel* panel = nullptr;                ///< The panel.
		SharedScope row{};                     ///< Its row's scope, or null.
		const std::string* variable = nullptr; ///< Its row's item variable, or nullptr.
	};
	Found found;
	std::vector<Visit> pending{{&engine_.window->root(), {}, nullptr}};
	while(!pending.empty()) {
		const Visit visit = std::move(pending.back());
		pending.pop_back();
		const Record* record = engine_.reconciler.recordOf(visit.panel);
		if(!record) continue; // a factory's own panel: nothing below it is built from the document
		if(atAddress(*visit.panel, spec.address)) {
			if(spec.item.is_null()) return {visit.panel, nullptr, {}, false};
			const json identity = visit.row ? itemIdentity(visit.row->vars.value(*visit.variable, json())) : json();
			if(visit.row && identity == spec.item) return {visit.panel, visit.row, *visit.variable, false};
			found.anonymous = found.anonymous || (visit.row && identity.is_null());
		}
		const auto rows = rowsOf(*record);
		for(const auto& child : std::views::reverse(visit.panel->children())) { // the first child is looked at first
			const auto row = rows.find(child.get());
			pending.push_back(row == rows.end() ? Visit{child.get(), visit.row, visit.variable}
			                                    : Visit{child.get(), row->second.first, row->second.second});
		}
	}
	return found;
}

Panel* PortalRoots::panelOf(const PortalSpec& spec) const { return specRefusal(spec) ? nullptr : find(spec).panel; }

std::optional<json> PortalRoots::itemOf(const Panel& panel) const {
	for(const Panel* at = &panel; at; at = at->parent()) {
		const Record* record = engine_.reconciler.recordOf(at);
		if(!record || !record->node) continue;
		const auto& repeat = record->node->repeat;
		if(!repeat) continue;
		const json* item = record->locals ? record->locals->find(repeat->item) : nullptr;
		json identity = item ? itemIdentity(*item) : json();
		return identity.is_null() ? std::nullopt : std::optional(std::move(identity));
	}
	return json();
}

std::optional<PortalSpec> PortalRoots::specOf(const Panel& panel) const {
	std::optional<json> item = panel.id().empty() ? std::nullopt : itemOf(panel);
	if(!item) return std::nullopt;
	PortalSpec spec{"#" + panel.id(), std::move(*item), {}};
	return panelOf(spec) == &panel ? std::optional(std::move(spec)) : std::nullopt;
}

bool PortalRoots::atAddress(const Panel& panel, const std::string& address) const {
	const std::string& id = panel.id();
	if(id.empty()) return false;
	if(address.starts_with('#')) return std::string_view(address).substr(1) == id;
	if(!address.starts_with(programPrefix)) return false;
	const std::optional<json> source = programSource(engine_, id);
	return source && source->value("address", std::string()) == address;
}

bool PortalRoots::sourceHolds(const Portal& portal, bool full) const {
	if(full && !atAddress(*portal.source, portal.spec.address)) return false;
	if(portal.spec.item.is_null()) return true;
	return portal.row && itemIdentity(portal.row->vars.value(portal.itemVariable, json())) == portal.spec.item;
}

/* Following */

PortalRoots::Found PortalRoots::atSource(const Portal& portal, bool full) const {
	if(!portal.source) return {};
	const Record* record = engine_.reconciler.recordOf(portal.source);
	if(!record || record->locals != portal.locals) return {};
	// A panel given another node may now be another part (a revision moved this one away): its address says
	const bool sameNode = record->node == portal.node;
	if(!sourceHolds(portal, full || !sameNode)) return {};
	const bool current = !full && portal.part && sameNode;
	return {portal.source, portal.row, portal.itemVariable, false, current};
}

// Laid out where it is, so it is up to date with everything but which panel it is
void PortalRoots::refindAlone(bool full) {
	Found found = atSource(*alone_, full);
	if(!found.panel) found = find(alone_->spec);
	if(found.panel) {
		follow(*alone_, found);
		engine_.window->showAlone(found.panel);
		return;
	}
	showWhole();
	engine_.scheduler.defer([&runtime = engine_.runtime] { runtime.onAloneGone(); }); // once this update is over
}

void PortalRoots::follow(Portal& portal, const Found& found) const {
	const Record& record = *engine_.reconciler.recordOf(found.panel);
	portal.source = found.panel;
	portal.node = record.node;
	portal.locals = record.locals;
	portal.row = found.row;
	portal.itemVariable = found.itemVariable;
}

void PortalRoots::refind(Portal& portal, bool full, bool created) {
	if(!portal.part && !full && !created) return; // gone, and nothing was built that could bring it back
	Found found = atSource(portal, full);
	if(found.current) return;
	if(!found.panel) found = find(portal.spec);
	try {
		if(found.panel) build(portal, found);
		else if(portal.part) showGone(portal);
	} catch(const DocumentError& error) {
		engine_.report(error.what());
		if(portal.part || !portal.goneView) showGone(portal);
	}
}

void PortalRoots::build(Portal& portal, const Found& found) {
	if(!portal.part) portal.holder->removeChildren(); // the gone view
	portal.goneView = nullptr;
	try {
		portal.part = &engine_.reconciler.buildPortal(*found.panel, *portal.holder, portal.part);
	} catch(...) {
		clear(portal);
		throw;
	}
	portal.part->setTucked(false); // put away in the app's own window, it is still the whole of its portal's
	follow(portal, found);
}

void PortalRoots::showGone(Portal& portal) {
	std::shared_ptr<const Bitmap> picture;
	if(portal.part) {
		try {
			picture = portal.window->renderToImage(*portal.holder, portal.window->contentScale());
		} catch(const std::exception&) { // NOLINT(bugprone-empty-catch): too large to keep: the label alone
		}
	}
	clear(portal);
	portal.source = nullptr;
	portal.locals = nullptr;
	portal.row = nullptr;
	auto view = std::make_unique<Panel>();
	if(picture) {
		auto image = std::make_unique<ImageView>();
		image->setBitmap(picture);
		image->setFit(ImageFit::contain);
		image->setOpacity(goneOpacity);
		fill(*image);
		view->addChild(std::move(image));
	}
	auto label = std::make_unique<Label>(goneText());
	label->setAlignment(Align::Center, Align::Center);
	label->setWrap(true);
	fill(*label);
	view->addChild(std::move(label));
	portal.goneView = &portal.holder->addChild(std::move(view));
}

void PortalRoots::clear(Portal& portal) {
	for(const auto& child : portal.holder->children()) engine_.reconciler.forgetSubtree(*child);
	portal.holder->removeChildren();
	portal.part = nullptr;
	portal.goneView = nullptr;
}

std::string PortalRoots::goneText() const {
	if(const std::string* text = engine_.document.strings().find("portal.gone")) return *text;
	return "This part is no longer in the app";
}

} // namespace affresco::format
