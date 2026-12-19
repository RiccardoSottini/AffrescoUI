/// @file
/// The checker's rules for keys only some places take: `tucked` on a child (it goes to its parent's "More" drawer),
/// and `filter` on a collection (it narrows the collection's items).

#include "CheckerImpl.hpp"

namespace affresco::format::checker {

void Checker::walkPlacedKeys(const Prepared& node, bool child) {
	if(!child && node.value("tucked") != nullptr)
		report(node.where("tucked"), "only a child of a row, a column, a grid or a stack can be tucked",
		       "move \"tucked\" to one of this node's children");
	if(node.value("filter") != nullptr && !isCollection(node))
		report(node.where("filter"), "only a collection has a filter: a repeat, a list, a table or a tree",
		       "put \"filter\" on the repeat, or on the node it fills");
}

} // namespace affresco::format::checker
