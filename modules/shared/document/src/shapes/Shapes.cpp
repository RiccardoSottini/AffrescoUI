/// @file
/// format::Shapes (Shapes.hpp): the roles registry, and the check of the node key `shape`, which the builder and the
/// checker share. The format's roles get their matchers from the inference (Roles.cpp), through the registry.

#include "affresco/document/Shapes.hpp"

#include "ShapeInference.hpp"

#include <algorithm>
#include <ranges>

namespace affresco::format {

bool isShapeRole(std::string_view name) noexcept { return std::ranges::find(shapeRoles, name) != shapeRoles.end(); }

std::optional<std::pair<std::string, std::string>> shapeProblem(const json& value) {
	if(value.is_boolean() && !value.get<bool>()) return std::nullopt; // opted out of lenses
	if(!value.is_object()) return std::pair{std::string(), std::string("expected false, or an object of roles")};
	for(const auto& [role, field] : value.items()) {
		if(!isShapeRole(role)) {
			std::string expected = "unknown role (expected ";
			for(std::size_t i = 0; i < shapeRoles.size(); ++i)
				expected.append(shapeRoles.at(i))
				    .append(i + 2 < shapeRoles.size()   ? ", "
					        : i + 1 < shapeRoles.size() ? " or "
					                                    : ")");
			return std::pair{"." + role, std::move(expected)};
		}
		if(!field.is_string() || field.get_ref<const std::string&>().empty())
			return std::pair{"." + role, std::string("expected a field name or an expression")};
	}
	return std::nullopt;
}

Shapes::Shapes() {
	roles_.reserve(shapeRoles.size());
	for(const std::string_view role : shapeRoles) roles_.emplace_back(std::string(role), RoleMatcher());
	shapes::registerBuiltInRoles(*this);
}

void Shapes::registerRole(std::string name, RoleMatcher matcher) {
	const auto known = std::ranges::find(roles_, name, &std::pair<std::string, RoleMatcher>::first);
	if(known != roles_.end()) known->second = std::move(matcher);
	else roles_.emplace_back(std::move(name), std::move(matcher));
}

std::vector<std::string> Shapes::roleNames() const {
	std::vector<std::string> names;
	names.reserve(roles_.size());
	for(const auto& role : roles_) names.push_back(role.first);
	return names;
}

const RoleMatcher* Shapes::matcherOf(std::string_view name) const noexcept {
	const auto known = std::ranges::find(roles_, name, &std::pair<std::string, RoleMatcher>::first);
	return known == roles_.end() || !known->second ? nullptr : &known->second;
}

} // namespace affresco::format
