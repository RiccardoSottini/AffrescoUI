/// @file
/// The checker's look at the "portal" step: a part named by a literal address ("#id", or a path of ids) must be
/// one of the screen's nodes, since a pop-out button that names none would only fail when the person presses it.

#include "CheckerImpl.hpp"

#include "affresco/document/NodeIds.hpp"

#include <string>
#include <string_view>

namespace affresco::format::checker {

void Checker::walkPortalStep(const json& step, const std::string& place) {
	const json& value = step["portal"];
	const bool spelled = value.is_object() && value.contains("of");
	const json& address = spelled ? value["of"] : value == "close" ? step.value("of", json()) : value;
	const std::string at = place + (spelled ? ".portal.of" : value == "close" ? ".of" : ".portal");
	if(!address.is_string() || isDynamic(address)) return; // computed, or missing: the runtime says so
	const std::string_view path = address.get_ref<const std::string&>();
	if(!path.starts_with('#')) return; // a program address ("/program/..."), named by the program's own checks
	checkPortalIds(path, at);
}

void Checker::checkPortalIds(std::string_view path, const std::string& at) {
	std::size_t start = 0u;
	while(start < path.size()) {
		const std::size_t space = path.find(' ', start);
		std::string_view id =
		    path.substr(start, space == std::string_view::npos ? std::string_view::npos : space - start);
		if(id.starts_with('#')) id.remove_prefix(1);
		if(!id.empty() && !findNodeWithId(document_, id))
			report(at, "no node has the id '" + std::string(id) + "'",
			       hint([&] { return hintFor(id, nodeIds(document_), "#", ""); }));
		if(space == std::string_view::npos) break;
		start = space + 1u;
	}
}

} // namespace affresco::format::checker
