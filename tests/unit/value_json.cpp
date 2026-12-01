/// @file
/// @brief Value::toJson() and evaluating a document write objects straight into their members: the results must be
/// exactly what setting each key in turn (`result[key] = ...`) built, for every kind of value. A differential test over
/// random values and documents, against that reference kept here.

#include "Expression.hpp"
#include "Value.hpp"

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <deque>
#include <limits>
#include <random>
#include <string>
#include <vector>

using affresco::json;
using affresco::format::Value;

namespace {

/// @brief Builds random values and documents from a seed, and keeps the JSON that borrowed values read.
class RandomValues {
public:
	/// @brief Starts from a seed.
	/// @param seed The seed.
	explicit RandomValues(std::uint32_t seed) : random_(seed) {}

	/// @brief A random value.
	/// @param depth How many more levels it may nest.
	/// @return The value.
	Value value(int depth) {
		switch(below(depth > 0 ? 11 : 7)) {
		case 0:
			return {};
		case 1:
			return Value::fromBoolean(below(2) == 1);
		case 2:
			return Value::fromInteger(static_cast<std::int64_t>(random_()) - (1LL << 31));
		case 3:
			return Value::fromNumber(static_cast<double>(random_()) / 7.0);
		case 4:
			return Value::fromText(text());
		case 5:
			return Value::fromJson(keep(json(std::numeric_limits<std::uint64_t>::max() - below(5))));
		case 6:
			return Value::fromInteger(below(3));
		case 7:
			return list(depth - 1);
		case 8:
			return object(depth - 1);
		case 9:
			return Value::fromJson(keep(document(depth - 1)));
		default:
			return Value::ownJson(document(depth - 1));
		}
	}

	/// @brief A random JSON document of plain values (no templates).
	/// @param depth How many more levels it may nest.
	/// @return The JSON.
	json document(int depth) {
		switch(below(depth > 0 ? 8 : 5)) {
		case 0:
			return nullptr;
		case 1:
			return static_cast<std::int64_t>(random_()) - (1LL << 31);
		case 2:
			return static_cast<double>(random_()) / 3.0;
		case 3:
			return text();
		case 4:
			return std::numeric_limits<std::uint64_t>::max() - below(5);
		case 5: {
			json items = json::array();
			for(std::uint32_t i = below(5); i > 0; --i) items.push_back(document(depth - 1));
			return items;
		}
		default: {
			json fields = json::object();
			for(std::uint32_t i = below(6); i > 0; --i) fields[key()] = document(depth - 1);
			return fields;
		}
		}
	}

	/// @brief A random document an expression evaluates: plain values, templates and operators, in lists and objects.
	/// @param depth How many more levels it may nest.
	/// @return The JSON.
	json templated(int depth) {
		static const std::vector<json> leaves = {
		    "{{state.count + 1}}",
		    "n{{state.items[0]}} and {{state.count}}",
		    "{{state.items}}",
		    "{{{a: 1, b: state.items, a: 2}}}",
		    "{{merge(state.card, {x: 1})}}",
		    "{{state.card}}",
		    "{{map(state.items, it + '!')}}",
		    json::parse(R"({"$add": [1, 2]})"),
		    json::parse(R"({"$object": {"k": "{{state.count}}", "j": [1, "{{state.items[1]}}"]}})")};
		const std::uint32_t pick = below(depth > 0 ? 6 : 3);
		if(pick == 0) return leaves[below(static_cast<std::uint32_t>(leaves.size()))];
		if(pick == 1) return document(0);
		if(pick == 2) return text();
		if(pick == 3) {
			json items = json::array();
			for(std::uint32_t i = below(5); i > 0; --i) items.push_back(templated(depth - 1));
			return items;
		}
		json fields = json::object();
		for(std::uint32_t i = below(6); i > 0; --i) fields[key()] = templated(depth - 1);
		return fields;
	}

private:
	/// @brief A random number below a bound.
	/// @param bound The bound.
	/// @return The number.
	std::uint32_t below(std::uint32_t bound) { return static_cast<std::uint32_t>(random_() % bound); }

	/// @brief A key from a few, so that keys repeat.
	/// @return It.
	std::string key() { return std::string(1, static_cast<char>('a' + below(5))); }

	/// @brief A text of 0, 16, 17 or 300 bytes: around the inline limit and well past it.
	/// @return It.
	std::string text() {
		static constexpr std::array<std::size_t, 4> sizes{0, 16, 17, 300};
		return std::string(sizes[below(4)], static_cast<char>('a' + below(26)));
	}

	/// @brief A random list.
	/// @param depth How many more levels its items may nest.
	/// @return It.
	Value list(int depth) {
		std::vector<Value> items;
		for(std::uint32_t i = below(5); i > 0; --i) items.push_back(value(depth));
		return Value::fromList(std::move(items));
	}

	/// @brief A random object, often given the same key more than once.
	/// @param depth How many more levels its fields may nest.
	/// @return It.
	Value object(int depth) {
		std::vector<Value::Field> fields;
		for(std::uint32_t i = below(8); i > 0; --i) fields.push_back({key(), value(depth)});
		return Value::fromObject(std::move(fields));
	}

	/// @brief Keeps a JSON value alive as long as the test, for a value that borrows it.
	/// @param value It.
	/// @return It, kept.
	const json& keep(json value) { return kept_.emplace_back(std::move(value)); }

	std::mt19937 random_;   ///< The source.
	std::deque<json> kept_; ///< What borrowed values read; a deque never moves what it holds.
};

/// @brief What Value::toJson() built by setting each key of an object in turn: the reference.
/// @param value The value.
/// @return Its JSON.
json referenceJson(const Value& value) {
	if(value.isList()) {
		json result = json::array();
		for(std::size_t i = 0; i < value.size(); ++i) result.push_back(referenceJson(value.item(i)));
		return result;
	}
	if(value.isObject()) {
		json result = json::object();
		for(const Value::Field& field : value.fields()) result[field.key] = referenceJson(field.value);
		return result;
	}
	return value.toJson(); // a scalar: unchanged
}

/// @brief What evaluating a document built by setting each key of an object in turn: the reference.
/// @param value The document.
/// @param context What it sees.
/// @return Its value.
json referenceDocument(const json& value, const affresco::format::Context& context) {
	if(affresco::format::isDynamic(value)) return affresco::format::evaluate(value, context, "test");
	if(value.is_object()) {
		json result = json::object();
		for(const auto& [key, item] : value.items()) result[key] = referenceDocument(item, context);
		return result;
	}
	if(value.is_array()) {
		json result = json::array();
		for(const json& item : value) result.push_back(referenceDocument(item, context));
		return result;
	}
	return value;
}

} // namespace

TEST_CASE("value json: toJson() of random values is what setting each key in turn builds") {
	RandomValues random(20261130u);
	std::size_t objects = 0;
	for(int round = 0; round < 2000; ++round) {
		const Value value = random.value(6);
		const json built = value.toJson();
		const json reference = referenceJson(value);
		REQUIRE(built.dump() == reference.dump());
		REQUIRE(built == reference);
		objects += value.isObject() ? 1u : 0u;
	}
	CHECK(objects > 100); // the rounds reached objects, not only scalars
}

TEST_CASE("value json: an object given a key twice keeps its first place and its last value") {
	const Value value = Value::fromObject({{"a", Value::fromInteger(1)},
	                                       {"b", Value::fromInteger(2)},
	                                       {"a", Value::fromText("again")},
	                                       {"c", Value::fromList({Value::fromInteger(3)})}});
	CHECK(value.toJson().dump() == R"({"a":"again","b":2,"c":[3]})");
	CHECK(value.toJson().dump() == referenceJson(value).dump());
}

TEST_CASE("value json: evaluating random documents is what setting each key in turn builds") {
	static const json state = {
	    {"count", 3}, {"items", {"x", "y", "z"}}, {"card", {{"title", "a long title of a card"}, {"done", false}}}};
	static const json window = json::object(), revision = 1, event = json::object(), globals = json::object();
	static const affresco::format::Scope locals{nullptr, nullptr, json::object(), {}, {}};
	const affresco::format::Context context{state, window, revision, event, locals, globals, nullptr};
	RandomValues random(7u);
	for(int round = 0; round < 2000; ++round) {
		const json document = random.templated(6);
		const json built = affresco::format::evaluate(document, context, "test");
		const json reference = referenceDocument(document, context);
		REQUIRE(built.dump() == reference.dump());
		REQUIRE(built == reference);
	}
}
