#pragma once

/// @file
/// A statement in use: its values, and the rows it gave.

#include "Connection.hpp"

#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace affresco::postgres {

/// See data::sql::Cursor. Every row is there once the first is: a statement says itself how many it reads.
class Cursor final : public data::sql::Cursor {
public:
	/// Uses a statement. @param connection The connection; outlives it. @param plan The statement.
	Cursor(Connection& connection, std::shared_ptr<Plan> plan) : connection_(connection), plan_(std::move(plan)) {}

	void bind(int index, std::string_view value) override { at(index) = std::string(value); }
	void bind(int index, std::int64_t value) override { at(index) = value; }
	void bindValue(int index, const json& value) override { at(index) = value; }
	bool step() override;
	void reset() noexcept override;
	[[nodiscard]] std::string_view text(int column) const noexcept override;
	[[nodiscard]] std::int64_t integer(int column) const noexcept override;
	[[nodiscard]] bool isNull(int column) const noexcept override;

private:
	/// A value as it was bound: a text and a number as they are, JSON as what it is bound to reads it.
	using Value = std::variant<std::monostate, std::string, std::int64_t, json>;
	/// A parameter's value. @param index From 1. @return It.
	Value& at(int index);

	Connection& connection_;         ///< The connection.
	std::shared_ptr<Plan> plan_;     ///< The statement.
	std::vector<Value> values_;      ///< What is bound.
	Given given_{nullptr, &PQclear}; ///< What it gave.
	int row_ = -1;                   ///< The row it is at.
};

} // namespace affresco::postgres
