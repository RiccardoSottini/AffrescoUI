/// @file
/// SQLite's way of saying what databases say differently (Engine.hpp).

#include "affresco/data/Engine.hpp"

#include <format>

namespace affresco::data::sql {

Dialect::Value Dialect::field(const std::string& body, const std::string& path) const {
	return {.sql = "json_extract(" + body + ", " + path + ")", .text = false};
}

Dialect::Value Dialect::own(const std::string& column) const { return {.sql = column, .text = false}; }

std::string Dialect::referred(const std::string& body, const std::string& path) const { return field(body, path).sql; }

std::string Dialect::compare(const Value& value, std::string_view op, const std::string& operand) const {
	return std::format("{} {} {}", value.sql, op, operand);
}

std::string Dialect::within(const Value& value, const std::string& list) const { return isOneOf(value.sql, list); }

std::string Dialect::holds(const Value& value, const std::string& part) const {
	return std::format("instr({}, {}) > 0", value.sql, part);
}

std::string Dialect::starts(const Value& value, const std::string& start) const {
	return std::format("substr({0}, 1, length({1})) = {1}", value.sql, start);
}

std::string Dialect::has(const std::string& body, const std::string& path, const std::string& item) const {
	return std::format("EXISTS (SELECT 1 FROM json_each({}, {}) WHERE value = {})", body, path, item);
}

std::string Dialect::hasOneOf(const Value& value, const std::string& list) const {
	return std::format("EXISTS (SELECT 1 FROM json_each({}) AS item WHERE {})", value.sql, isOneOf("item.value", list));
}

std::string Dialect::order(const Value& value, bool descending) const {
	return value.sql + (descending ? " DESC" : " ASC");
}

std::string Dialect::isOneOf(const std::string& column, const std::string& list) const {
	return std::format("{} IN (SELECT value FROM json_each({}))", column, list);
}

std::string Dialect::later(const std::string& one, const std::string& other) const {
	return std::format("MAX({}, {})", one, other);
}

std::string Dialect::givingBack(std::string_view /*column*/) const { return {}; }

const Dialect& sqliteDialect() noexcept {
	static const Dialect dialect;
	return dialect;
}

} // namespace affresco::data::sql
