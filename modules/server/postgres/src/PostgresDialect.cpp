/// @file
/// PostgreSQL's way of saying things (PostgresDialect.hpp).

#include "PostgresDialect.hpp"

#include <format>

namespace affresco::postgres {

namespace {

/// The column kept beside a body. @param body `body`, or `r1.body`. @return `doc`, or `r1.doc`.
std::string documentOf(const std::string& body) { return body.substr(0, body.size() - 4) + "doc"; }

/// A value as a text, for what looks inside one. @param value The value. @return It.
std::string textOf(const data::sql::Dialect::Value& value) {
	return value.text ? value.sql : "(" + value.sql + " #>> '{}')";
}

/// A value as JSON. @param value The value. @return It.
std::string jsonOf(const data::sql::Dialect::Value& value) {
	return value.text ? "to_jsonb(" + value.sql + ")" : value.sql;
}

} // namespace

const char* PostgresDialect::recordsToo() const {
	return R"sql(
ALTER TABLE records ADD COLUMN IF NOT EXISTS doc jsonb GENERATED ALWAYS AS (body::jsonb) STORED;
DO $$ BEGIN
	CREATE TYPE affresco_key AS (kind int, number numeric, string text COLLATE "C");
EXCEPTION WHEN duplicate_object THEN NULL;
END $$;
CREATE OR REPLACE FUNCTION affresco_sorted(jsonb) RETURNS affresco_key LANGUAGE sql IMMUTABLE STRICT PARALLEL SAFE AS $$
	SELECT CASE jsonb_typeof($1)
		WHEN 'number' THEN ROW(1, ($1 #>> '{}')::numeric, '')::affresco_key
		WHEN 'boolean' THEN ROW(1, ($1 #>> '{}')::boolean::int, '')::affresco_key
		ELSE ROW(2, 0, $1 #>> '{}')::affresco_key END
$$;
CREATE OR REPLACE FUNCTION affresco_items(jsonb) RETURNS SETOF jsonb LANGUAGE sql IMMUTABLE STRICT PARALLEL SAFE AS $$
	SELECT jsonb_array_elements(CASE jsonb_typeof($1) WHEN 'array' THEN $1 ELSE jsonb_build_array($1) END)
$$;
)sql";
}

data::sql::Dialect::Value PostgresDialect::field(const std::string& body, const std::string& path) const {
	return {.sql = std::format("NULLIF({} -> substr({}::text, 3), 'null'::jsonb)", documentOf(body), path),
	        .text = false};
}

data::sql::Dialect::Value PostgresDialect::own(const std::string& column) const {
	if(column == "id" || column.ends_with(".id")) return {.sql = column, .text = true};
	return {.sql = "to_jsonb(" + column + ")", .text = false};
}

std::string PostgresDialect::referred(const std::string& body, const std::string& path) const {
	return std::format("({} ->> substr({}::text, 3))", documentOf(body), path);
}

std::string PostgresDialect::compare(const Value& value, std::string_view op, const std::string& operand) const {
	if(value.text) return std::format("{} {} {}::text", value.sql, op, operand);
	if(op == "=" || op == "!=") return std::format("{} {} {}::jsonb", value.sql, op, operand);
	return std::format("affresco_sorted({}) {} affresco_sorted({}::jsonb)", value.sql, op, operand);
}

std::string PostgresDialect::within(const Value& value, const std::string& list) const {
	if(value.text) return isOneOf(value.sql, list);
	return std::format("{} IN (SELECT jsonb_array_elements({}::jsonb))", value.sql, list);
}

std::string PostgresDialect::holds(const Value& value, const std::string& part) const {
	return std::format("strpos({}, {}::text) > 0", textOf(value), part);
}

std::string PostgresDialect::starts(const Value& value, const std::string& start) const {
	return std::format("starts_with({}, {}::text)", textOf(value), start);
}

std::string PostgresDialect::has(const std::string& body, const std::string& path, const std::string& item) const {
	return std::format("EXISTS (SELECT 1 FROM affresco_items({}) AS item(value) WHERE item.value = {}::jsonb)",
	                   field(body, path).sql, item);
}

std::string PostgresDialect::hasOneOf(const Value& value, const std::string& list) const {
	return std::format("EXISTS (SELECT 1 FROM affresco_items({}) AS item(value) WHERE item.value IN "
	                   "(SELECT jsonb_array_elements({}::jsonb)))",
	                   jsonOf(value), list);
}

std::string PostgresDialect::order(const Value& value, bool descending) const {
	return (value.text ? value.sql : "affresco_sorted(" + value.sql + ")") +
	       (descending ? " DESC NULLS LAST" : " ASC NULLS FIRST");
}

std::string PostgresDialect::isOneOf(const std::string& column, const std::string& list) const {
	return std::format("{} IN (SELECT jsonb_array_elements_text({}::jsonb))", column, list);
}

std::string PostgresDialect::later(const std::string& one, const std::string& other) const {
	return std::format("GREATEST({}, {})", one, other);
}

std::string PostgresDialect::givingBack(std::string_view column) const { return " RETURNING " + std::string(column); }

} // namespace affresco::postgres
