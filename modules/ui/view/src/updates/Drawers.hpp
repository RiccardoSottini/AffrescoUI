#pragma once

/// @file
/// format::giveDrawer(): the "More" drawer a row, a column, a grid or a stack gets once a child of its node may be
/// tucked away (the node key `tucked`).

namespace affresco {
class Panel;
} // namespace affresco

namespace affresco::format {

struct ViewEngine;
struct Record;

/// Gives a container its drawer (a Drawer, the "More" button), once, when a child of its node has the key `tucked`
/// (as written or bound): put among the children its factory made, before those built from the document, so the
/// lists of children never meet it; its layout places it last, shown only while a child is tucked. Choosing a part
/// from its menu runs that part's click (Events::keyClick()); it opens with the window's tool, Sculpt.
///
/// Called after each list of children is reconciled: with no child that has the key, it reads one flag per element
/// of "children" and does nothing else.
/// @param engine The runtime; the drawer calls into it only while it lives.
/// @param panel The panel, its children built.
/// @param record Its record: firstManaged counts the drawer.
void giveDrawer(ViewEngine& engine, Panel& panel, Record& record);

} // namespace affresco::format
