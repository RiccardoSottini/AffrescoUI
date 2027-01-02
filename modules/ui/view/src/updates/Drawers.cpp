/// @file
/// format::giveDrawer(): the "More" drawer of a container whose children may be tucked away.

#include "Drawers.hpp"

#include "ChildList.hpp"
#include "ViewEngine.hpp"
#include "Record.hpp"

#include "affresco/render/Drawer.hpp"
#include "affresco/render/Stack.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

namespace affresco::format {

void giveDrawer(ViewEngine& engine, Panel& panel, Record& record) {
	const ListState& list = record.list;
	if(!list.tracked ||
	   std::ranges::none_of(list.entries, [](const ListEntry& entry) { return entry.node && entry.node->tucked; }))
		return;
	if(!dynamic_cast<Stack*>(&panel) && !dynamic_cast<Grid*>(&panel)) return; // only these place a drawer
	const auto& children = panel.children();
	for(std::size_t i = 0; i < std::min(record.firstManaged, children.size()); ++i)
		if(dynamic_cast<const Drawer*>(children[i].get())) return; // it has one
	auto drawer = std::make_unique<Drawer>();
	drawer->setOpen(engine.window && engine.window->tool() == Tool::Sculpt);
	drawer->onChosen.connect([&engine, alive = std::weak_ptr<bool>(engine.alive)](Panel& item) {
		if(!alive.expired()) engine.events.keyClick(item); // the runtime may be gone, its panels kept
	});
	panel.insertChild(std::min(record.firstManaged, children.size()), std::move(drawer));
	++record.firstManaged;
}

} // namespace affresco::format
