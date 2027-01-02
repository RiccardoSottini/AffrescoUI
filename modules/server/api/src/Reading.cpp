/// @file
/// Reads a request over HTTP as a call (Reading.hpp).

#include "affresco/api/Reading.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/telemetry/TraceContext.hpp>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <system_error>
#include <utility>

namespace affresco::api {

namespace {

/// The longest name in a pull.
constexpr std::size_t maxNameBytes = 64;

/// A refusal for what isn't as it should be. @param message Why. @param at The place. @return It.
server::Refusal shape(std::string message, std::string at) {
	return {.kind = server::RefusalKind::Shape, .message = std::move(message), .at = std::move(at)};
}

/// Whether a character is one of a name's. @param c It. @return true if so.
bool isNameCharacter(char c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

/// Reads a pull, one character after another.
class PullReader {
public:
	/// Starts. @param text The text.
	explicit PullReader(std::string_view text) : text_(text) {}
	/// Reads it. @return It.
	Read<json> read() {
		levels_.push_back({"", json::array()});
		while(at_ < text_.size())
			if(!step()) return shape("What to take is written as names: state,total,lines(count,dish(name)).", "pull");
		if(levels_.size() != 1) return shape("A parenthesis isn't closed.", "pull");
		if(afterComma_) return shape("A name is missing after the last comma.", "pull");
		return std::move(levels_.front().parts);
	}

private:
	/// A list of names being read.
	struct Level {
		std::string name; ///< What it is of.
		json parts;       ///< What was read.
	};
	/// Reads a name and what follows it, or a list's end. @return Whether it could.
	bool step() {
		if(text_[at_] == ')') return close();
		const std::size_t start = at_;
		while(at_ < text_.size() && isNameCharacter(text_[at_])) ++at_;
		std::string name(text_.substr(start, at_ - start));
		if(name.empty() || name.size() > maxNameBytes) return false;
		afterComma_ = false;
		if(at_ < text_.size() && text_[at_] == '(') {
			++at_;
			if(static_cast<int>(levels_.size()) > maxPullLevels) return false;
			levels_.push_back({std::move(name), json::array()});
			return true;
		}
		levels_.back().parts.push_back(std::move(name));
		return comma();
	}
	/// Reads the end of a list. @return Whether one ends here.
	bool close() {
		if(levels_.size() < 2 || afterComma_ || levels_.back().parts.empty()) return false;
		++at_;
		Level done = std::move(levels_.back());
		levels_.pop_back();
		json through = json::object();
		through[done.name] = std::move(done.parts);
		levels_.back().parts.push_back(std::move(through));
		return comma();
	}
	/// Reads what follows a name or a list: a comma, an end, or nothing more. @return Whether it is one of them.
	bool comma() {
		if(at_ == text_.size() || text_[at_] == ')') return true;
		if(text_[at_] != ',') return false;
		++at_;
		afterComma_ = true;
		return true;
	}

	std::string_view text_;     ///< The text.
	std::size_t at_ = 0;        ///< Where the reader is.
	std::vector<Level> levels_; ///< The lists it is in.
	bool afterComma_ = false;   ///< A name must come.
};

/// What a type's value is called, in a sentence. @param type The type. @return `a whole number`.
std::string_view calledOf(data::FieldType type) {
	switch(type) {
	case data::FieldType::Integer:
		return "a whole number";
	case data::FieldType::DateTime:
		return "a moment, in milliseconds since 1970";
	case data::FieldType::Number:
		return "a number";
	case data::FieldType::Boolean:
		return "true or false";
	case data::FieldType::List:
		return "a list, as JSON";
	default:
		return "an object, as JSON";
	}
}

} // namespace

Read<json> readPull(std::string_view text) {
	if(text.size() > maxPullBytes)
		return server::Refusal{.kind = server::RefusalKind::Limit, .message = "This asks for too much.", .at = "pull"};
	return PullReader(text).read();
}

Read<json> readValue(const data::Field& type, const std::string& text, const std::string& at) {
	using data::FieldType;
	switch(type.type) {
	case FieldType::String:
	case FieldType::Date:
	case FieldType::Enum:
	case FieldType::Reference:
		return json(text);
	default:
		break;
	}
	json value;
	try {
		value = parseUntrusted(text);
	} catch(const std::exception&) {
		value = nullptr; // "main" where a number is asked for
	}
	const bool number =
	    type.type == FieldType::Integer || type.type == FieldType::Number || type.type == FieldType::DateTime;
	const bool fits = number                            ? value.is_number()
	                  : type.type == FieldType::Boolean ? value.is_boolean()
	                  : type.type == FieldType::List    ? value.is_array()
	                                                    : value.is_object();
	if(!fits) return shape("This is " + std::string(calledOf(type.type)) + ".", at);
	return value;
}

Read<json> readFields(std::string_view text, const std::vector<server::Argument>& arguments, const std::string& at,
                      bool strict) {
	const auto fields = http::queryFields(text);
	if(!fields) return shape("These fields can't be read.", at);
	json values = json::object();
	for(const http::Header& field : *fields) {
		const auto argument = std::ranges::find(arguments, field.name, &server::Argument::name);
		if(argument == arguments.end()) {
			if(!strict) continue;
			return shape("There is no \"" + field.name.substr(0, maxNameBytes) + "\" to give here.",
			             at + "." + field.name.substr(0, maxNameBytes));
		}
		const std::string place = at + "." + field.name;
		if(values.contains(field.name)) return shape("\"" + field.name + "\" is given twice.", place);
		Read<json> value = readValue(argument->type, field.value, place);
		if(auto* refusal = std::get_if<server::Refusal>(&value)) return std::move(*refusal);
		values[field.name] = std::get<json>(std::move(value));
	}
	return values;
}

Read<server::Request> readQuery(const http::Call& call, const std::string& name,
                                const std::vector<server::Argument>& arguments) {
	server::Request request;
	request.verb = call.wantsEvents ? server::Verb::Watch : server::Verb::Read;
	request.name = name;
	request.trace = traceOf(call);
	std::vector<server::Argument> known = arguments;
	const bool own = std::ranges::contains(arguments, "pull", &server::Argument::name);
	if(!own) known.push_back({.name = "pull", .about = "", .type = {}});
	Read<json> values = readFields(call.query, known, "with", true);
	if(auto* refusal = std::get_if<server::Refusal>(&values)) return std::move(*refusal);
	request.with = std::get<json>(std::move(values));
	const auto pull = request.with.find("pull");
	if(own || pull == request.with.end()) return request;
	Read<json> taken = readPull(pull->get_ref<const std::string&>());
	if(auto* refusal = std::get_if<server::Refusal>(&taken)) return std::move(*refusal);
	request.pull = std::get<json>(std::move(taken));
	request.with.erase("pull");
	return request;
}

Read<server::Request> readRun(const http::Call& call, const std::string& name) {
	server::Request request;
	request.verb = server::Verb::Run;
	request.name = name;
	request.trace = traceOf(call);
	const auto key = call.headers.find("idempotency-key");
	if(key == call.headers.end() || key->second.empty())
		return shape("Give an Idempotency-Key of your own: the same key again gets the first answer, and runs nothing.",
		             "Idempotency-Key");
	request.key = key->second;
	if(call.body.empty()) return request; // whatever it is called: many clients call an empty body a form
	if(call.form) return shape("The arguments are a JSON object.", "with");
	try {
		request.with = parseUntrusted(call.body);
	} catch(const std::exception&) {
		return shape("The arguments aren't JSON, or nest too deeply.", "with");
	}
	return request;
}

std::string traceOf(const http::Call& call) {
	const auto header = call.headers.find("traceparent");
	if(header == call.headers.end()) return {};
	const auto context = telemetry::parseTraceparent(header->second);
	return context ? context->trace.text() : std::string();
}

std::optional<std::uint64_t> sinceOf(std::string_view lastEvent, std::string_view commit) {
	std::uint64_t version = 0;
	const std::string text(lastEvent);
	const auto read = std::from_chars(text.data(), text.data() + text.size(), version);
	if(read.ec != std::errc()) return std::nullopt; // an empty text too
	const std::string_view rest = lastEvent.substr(static_cast<std::size_t>(read.ptr - text.data()));
	if(rest.empty() || (rest.front() == '-' && rest.substr(1) == commit.substr(0, 8))) return version;
	return std::nullopt;
}

} // namespace affresco::api
