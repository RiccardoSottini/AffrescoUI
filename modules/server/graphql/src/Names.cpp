/// @file
/// Names of a server's program as GraphQL has them (Names.hpp).

#include "Names.hpp"

#include <cstddef>

namespace affresco::graphql {

namespace {

/// Whether a byte is a small letter. @param c It. @return true if so.
bool isSmall(char c) noexcept { return c >= 'a' && c <= 'z'; }
/// Whether a byte is a large letter. @param c It. @return true if so.
bool isLarge(char c) noexcept { return c >= 'A' && c <= 'Z'; }
/// Whether a byte is a digit. @param c It. @return true if so.
bool isDigit(char c) noexcept { return c >= '0' && c <= '9'; }
/// A letter made large. @param c It. @return It.
char large(char c) noexcept { return isSmall(c) ? static_cast<char>(c - 32) : c; }

/// A name that starts as one may: with a letter, and never with the two marks that are GraphQL's own.
/// @param name It. @return It.
std::string begun(std::string name) {
	const std::size_t marks = name.find_first_not_of('_');
	if(marks == std::string::npos) return "x" + name;
	if(marks > 1) name.erase(0, marks - 1);
	return isDigit(name.front()) ? "_" + name : name;
}

} // namespace

std::string fieldName(std::string_view name) {
	std::string made;
	bool next = false; // a letter after a dash is large
	for(const char c : name) {
		if(isSmall(c) || isLarge(c) || isDigit(c) || c == '_') {
			made += next ? large(c) : c;
			next = false;
		} else {
			next = !made.empty();
		}
	}
	return begun(std::move(made));
}

std::string typeName(std::string_view name) {
	std::string made = fieldName(name);
	made.front() = large(made.front());
	return made;
}

std::string valueName(std::string_view value) {
	std::string made;
	for(std::size_t i = 0; i < value.size(); ++i) {
		const char c = value[i];
		if(isLarge(c) && i > 0 && (isSmall(value[i - 1]) || isDigit(value[i - 1]))) made += '_';
		made += isSmall(c) || isLarge(c) || isDigit(c) ? large(c) : '_';
	}
	return begun(std::move(made));
}

std::string oneOf(std::string_view name) {
	if(name.size() > 3 && name.ends_with("ies")) return std::string(name.substr(0, name.size() - 3)) + "y";
	if(name.size() > 1 && name.ends_with('s') && !name.ends_with("ss")) name.remove_suffix(1);
	return std::string(name);
}

std::string Taken::take(const std::string& name) {
	std::string made = name;
	for(int number = 2; !names_.insert(made).second; ++number) made = name + std::to_string(number);
	return made;
}

} // namespace affresco::graphql
