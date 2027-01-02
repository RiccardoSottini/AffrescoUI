/// @file
/// Events as other servers read them (CloudEvent.hpp).

#include "affresco/server/CloudEvent.hpp"

#include "Traces.hpp"

#include <affresco/net/Url.hpp>
#include <affresco/telemetry/TraceContext.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <utility>

namespace affresco::server {

namespace {

constexpr int maxDataDepth = 32; ///< Of an event's data.

/// A server's name backwards: what its events' types begin with. @param source `https://shop.example`.
/// @return `example.shop`.
std::string backwards(const std::string& source) {
	const std::optional<net::Url> url = net::parseUrl(source);
	if(!url) return "";
	std::string made;
	for(std::size_t end = url->host.size(); end > 0;) {
		const std::size_t dot = url->host.rfind('.', end - 1);
		const std::size_t from = dot == std::string::npos ? 0 : dot + 1;
		if(from < end) made += (made.empty() ? "" : ".") + url->host.substr(from, end - from);
		end = dot == std::string::npos ? 0 : dot;
	}
	return made;
}

/// Reads an attribute. @param event The event. @param name The attribute. @param text Gets it, or stays "".
/// @return false if it is there and isn't a text within its bounds.
bool attribute(const json& event, const char* name, std::string& text) {
	const auto found = event.find(name);
	if(found == event.end()) return true;
	if(!found->is_string()) return false;
	text = found->get<std::string>();
	return !text.empty() && text.size() <= CloudEvent::maxAttributeBytes &&
	       std::ranges::none_of(text, [](unsigned char letter) { return letter < 0x20 || letter == 0x7f; });
}

/// Reads an event's attributes, the trace aside. @param read The event. @param event Gets them.
/// @return false if one that must be there isn't, or one isn't within its bounds, or its data isn't JSON.
bool attributes(const json& read, CloudEvent& event) {
	std::string version;
	std::string kind;
	const std::array<std::pair<const char*, std::string*>, 8> named = {{{"specversion", &version},
	                                                                    {"id", &event.id},
	                                                                    {"source", &event.source},
	                                                                    {"type", &event.type},
	                                                                    {"time", &event.time},
	                                                                    {"subject", &event.subject},
	                                                                    {"dataschema", &event.dataschema},
	                                                                    {"datacontenttype", &kind}}};
	for(const auto& [name, text] : named)
		if(!attribute(read, name, *text)) return false;
	return version.starts_with("1.") && !event.id.empty() && !event.source.empty() && !event.type.empty() &&
	       (kind.empty() || kind.starts_with("application/json"));
}

} // namespace

std::string CloudEvent::topic() const { return type.substr(type.rfind('.') + 1); }

json CloudEvent::toJson() const {
	json made = {{"specversion", "1.0"}, {"id", id}, {"source", source}, {"type", type}};
	if(!time.empty()) made["time"] = time;
	if(!subject.empty()) made["subject"] = subject;
	made["datacontenttype"] = "application/json";
	if(!dataschema.empty()) made["dataschema"] = dataschema;
	if(!traceparent.empty()) made["traceparent"] = traceparent;
	made["data"] = data;
	return made;
}

CloudEvent eventOf(const Program& program, const data::Message& message, const std::string& source) {
	CloudEvent event;
	event.id = std::to_string(message.version) + (message.part == 0 ? "" : "." + std::to_string(message.part));
	event.source = source;
	const std::string server = backwards(source);
	event.type = (server.empty() ? "" : server + ".") + message.name;
	event.time = telemetry::timeText(message.time * 1000000, false);
	event.dataschema = source + (source.ends_with('/') ? "" : "/") + "contract/topics/" + message.name;
	event.data = message.body;
	if(const std::optional<telemetry::TraceContext> trace = traceOf(message.trace))
		event.traceparent = telemetry::traceparent(*trace);
	const Definition* topic = program.find("deftopic", message.name);
	if(!topic || !message.body.is_object()) return event;
	for(const Argument& field : server::Program::typed(*topic, "fields")) { // the first record it names
		const auto value = message.body.find(field.name);
		if(field.type.type != data::FieldType::Reference || value == message.body.end() || !value->is_string())
			continue;
		event.subject = value->get<std::string>();
		break;
	}
	return event;
}

std::optional<CloudEvent> readEvent(std::string_view text) {
	if(text.size() > CloudEvent::maxBytes) return std::nullopt;
	json read;
	try {
		read = parseUntrusted(text);
	} catch(const std::exception&) {
		return std::nullopt;
	}
	if(!read.is_object() || nestingDepth(read) > maxDataDepth) return std::nullopt;
	CloudEvent event;
	if(read.contains("data_base64") || !attributes(read, event)) return std::nullopt;
	if(!attribute(read, "traceparent", event.traceparent) || !telemetry::parseTraceparent(event.traceparent))
		event.traceparent.clear();
	event.data = read.value("data", json());
	return event;
}

} // namespace affresco::server
