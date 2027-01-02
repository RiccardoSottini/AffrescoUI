#pragma once

/// @file
/// PostgreSQL's way of saying what databases say differently (data/Engine.hpp).

#include <affresco/data/Engine.hpp>

namespace affresco::postgres {

/// A body is kept as it was written, and beside it as `jsonb`, which is what is compared: NULL for what is missing,
/// numbers before texts, texts by their bytes, as SQLite has it. The functions it uses are made with the table.
class PostgresDialect final : public data::sql::Dialect {
public:
	[[nodiscard]] const char* recordsToo() const override;
	[[nodiscard]] Value field(const std::string& body, const std::string& path) const override;
	[[nodiscard]] Value own(const std::string& column) const override;
	[[nodiscard]] std::string referred(const std::string& body, const std::string& path) const override;
	[[nodiscard]] std::string compare(const Value& value, std::string_view op,
	                                  const std::string& operand) const override;
	[[nodiscard]] std::string within(const Value& value, const std::string& list) const override;
	[[nodiscard]] std::string holds(const Value& value, const std::string& part) const override;
	[[nodiscard]] std::string starts(const Value& value, const std::string& start) const override;
	[[nodiscard]] std::string has(const std::string& body, const std::string& path,
	                              const std::string& item) const override;
	[[nodiscard]] std::string hasOneOf(const Value& value, const std::string& list) const override;
	[[nodiscard]] std::string order(const Value& value, bool descending) const override;
	[[nodiscard]] std::string isOneOf(const std::string& column, const std::string& list) const override;
	[[nodiscard]] std::string later(const std::string& one, const std::string& other) const override;
	[[nodiscard]] std::string givingBack(std::string_view column) const override;
	[[nodiscard]] const char* skipTaken() const override { return " FOR UPDATE SKIP LOCKED"; }
};

} // namespace affresco::postgres
