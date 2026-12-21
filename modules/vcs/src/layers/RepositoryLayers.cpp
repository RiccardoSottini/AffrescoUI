/// @file
/// vcs::Repository's layers (affresco/core/Layers.hpp): main's commits grouped by author into a stack, with the
/// installed features and the open proposals on top, and the document a view of them gives, each hidden layer's
/// runs taken out by the undo's three-way merge. A view only: nothing here commits, runs a step or touches the live
/// state. Not built yet: there are no layers, and every view is refused.

#include "affresco/vcs/Repository.hpp"

namespace affresco::vcs {

std::vector<LayerInfo> Repository::layers() const { return VersionControl::layers(); }

LayerComposition Repository::composeLayers(const LayerView& view) const { return VersionControl::composeLayers(view); }

} // namespace affresco::vcs
