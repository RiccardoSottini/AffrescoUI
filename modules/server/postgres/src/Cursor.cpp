/// @file
/// A statement in use (Cursor.hpp).

#include "Cursor.hpp"

#include <affresco/data/Model.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::postgres {

namespace {

constexpr Oid jsonbType = 3802;                           ///< PostgreSQL's number for jsonb, which never changes.
constexpr std::array<Oid, 3> integerTypes = {20, 21, 23}; ///< bigint, smallint, integer.

/// Refuses a text PostgreSQL can't hold: one with a character 0 in it. Cut there, it would be another text.
/// @param text It.
void checkWhole(std::string_view text) {
	constexpr char zero = '\0';
	if(text.contains(zero))
		throw data::DataError("invalid", "data: a text has a character 0 in it, which this store can't keep");
}

/// JSON as a parameter of type jsonb takes it. @param value It. @return Its text.
std::string jsonbOf(const json& value) {
	if(value.is_string()) checkWhole(value.get_ref<const std::string&>());
	if(value.is_array())
		for(const json& item : value)
			if(item.is_string()) checkWhole(item.get_ref<const std::string&>());
	return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

/// JSON as a parameter takes it. @param value It. @param type What the parameter is. @return Its text, or
/// std::nullopt for NULL.
std::optional<std::string> textOf(const json& value, Oid type) {
	if(value.is_null()) return std::nullopt;
	if(type == jsonbType) return jsonbOf(value);
	if(std::ranges::contains(integerTypes, type)) {
		if(value.is_boolean()) return value.get<bool>() ? "1" : "0";
		if(!value.is_number_integer()) throw data::DataError("invalid", "data: a whole number was expected");
	}
	if(value.is_string()) {
		checkWhole(value.get_ref<const std::string&>());
		return value.get<std::string>();
	}
	return value.dump();
}

} // namespace

Cursor::Value& Cursor::at(int index) {
	const auto place = static_cast<std::size_t>(std::max(index, 1) - 1);
	if(values_.size() <= place) values_.resize(place + 1);
	return values_[place];
}

bool Cursor::step() {
	if(given_) return ++row_ < PQntuples(given_.get());
	connection_.ready(*plan_);
	std::vector<std::optional<std::string>> texts(plan_->types.size());
	if(values_.size() > texts.size()) throw data::DataError("io", "data: a value for a parameter that isn't there");
	for(std::size_t i = 0; i < values_.size(); ++i) {
		if(const auto* text = std::get_if<std::string>(&values_[i])) {
			checkWhole(*text);
			texts[i] = *text;
		} else if(const auto* number = std::get_if<std::int64_t>(&values_[i])) texts[i] = std::to_string(*number);
		else if(const auto* value = std::get_if<json>(&values_[i])) texts[i] = textOf(*value, plan_->types[i]);
	}
	given_ = connection_.ask(*plan_, texts);
	row_ = 0;
	return PQntuples(given_.get()) > 0;
}

void Cursor::reset() noexcept {
	given_.reset();
	values_.clear();
	row_ = -1;
}

std::string_view Cursor::text(int column) const noexcept {
	if(!given_ || row_ < 0 || row_ >= PQntuples(given_.get()) || column >= PQnfields(given_.get())) return {};
	return {PQgetvalue(given_.get(), row_, column), static_cast<std::size_t>(PQgetlength(given_.get(), row_, column))};
}

std::int64_t Cursor::integer(int column) const noexcept {
	const std::string_view written = text(column);
	std::int64_t value = 0;
	(void)std::from_chars(written.data(), written.data() + written.size(), value);
	return value;
}

bool Cursor::isNull(int column) const noexcept {
	if(!given_ || row_ < 0 || row_ >= PQntuples(given_.get()) || column >= PQnfields(given_.get())) return true;
	return PQgetisnull(given_.get(), row_, column) != 0;
}

} // namespace affresco::postgres
