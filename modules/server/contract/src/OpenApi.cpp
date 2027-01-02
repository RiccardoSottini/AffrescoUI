/// @file
/// A contract as OpenAPI, and its types as JSON Schema (OpenApi.hpp).

#include "affresco/contract/OpenApi.hpp"

#include "Types.hpp"

#include <algorithm>
#include <array>

namespace affresco::contract {

namespace {

/// A word with its first letter large: a schema's name. @param word The word. @return It.
std::string large(std::string word) {
	if(!word.empty() && word.front() >= 'a' && word.front() <= 'z') word.front() = static_cast<char>(word.front() - 32);
	return word;
}

/// An object's schema. @param properties Its members' schemas. @param required Those that must be there. @return It.
json objectOf(json properties, json required) {
	json schema = {{"type", "object"}};
	if(!required.empty()) schema["required"] = std::move(required);
	schema["properties"] = std::move(properties);
	return schema;
}

/// A link to a component. @param place `schemas/Dish`. @return It.
json linkTo(const std::string& place) { return {{"$ref", "#/components/" + place}}; }

/// A body of JSON. @param schema Its schema. @return `{"application/json": {"schema": schema}}`.
json jsonBody(json schema) { return {{"application/json", {{"schema", std::move(schema)}}}}; }

/// Writes a contract's document.
class Describer {
public:
	/// Starts one. @param contract The contract. @param path Where the binding is served.
	Describer(const Contract& contract, const std::string& path) : contract_(contract), path_(path) {}

	/// Describes it. @return The document.
	json described() {
		json paths = json::object();
		for(const Query& query : contract_.queries) paths[path_ + "/" + query.name]["get"] = operation(query);
		for(const Command& command : contract_.commands) paths[path_ + "/" + command.name]["post"] = operation(command);
		for(const Topic& topic : contract_.topics) paths[path_ + "/topics/" + topic.name]["get"] = operation(topic);
		if(!contract_.models.empty()) paths[path_ + "/nodes/{id}"]["get"] = node();
		if(std::ranges::any_of(contract_.commands, [](const Command& one) { return one.undo.has_value(); }))
			paths[path_ + "/undo/{token}"]["post"] = undo();
		if(contract_.ask) paths[path_ + "/ask"]["post"] = ask();
		return {{"openapi", "3.2.0"},
		        {"info",
		         {{"title", large(contract_.server) + ", for the role " + contract_.role},
		          {"summary", "What the server offers this role over HTTP. Derived from its contract, never edited."},
		          {"version", contract_.commit.empty() ? "0" : contract_.commit}}},
		        {"security", json::array({json{{"session", json::array()}}})},
		        {"paths", std::move(paths)},
		        {"components", components()}};
	}

private:
	/// The name of a model's schema. @param model The model. @return `Dish`.
	[[nodiscard]] std::string schemaName(const Model& model) const {
		const std::string word = large(model.one);
		const auto same =
		    std::ranges::count_if(contract_.models, [&](const Model& one) { return large(one.one) == word; });
		return same == 1 && word != "Change" ? word : large(model.name);
	}
	/// What an answer may be. @param about What a good one is. @param content Its content. @return The responses.
	static json responses(const std::string& about, json content) {
		return {{"200", {{"description", about}, {"content", std::move(content)}}},
		        {"default", linkTo("responses/Refused")}};
	}
	/// The answer that has a value and a version. @param value The value's schema. @return Its schema.
	static json answerOf(json value) {
		return objectOf({{"value", std::move(value)}, {"version", {{"type", "integer"}}}},
		                json::array({"value", "version"}));
	}
	/// The schema of what a pull takes of a record. @param model Its model. @param pull The pull, or null: its fields.
	/// @return It.
	[[nodiscard]] json shapeOf(const Model& model, const json& pull) const {
		if(!pull.is_array()) return linkTo("schemas/" + schemaName(model));
		json properties = {{"id", {{"type", "string"}}}};
		json required = json::array({"id"});
		for(const json& part : pull) {
			if(part.is_string()) {
				const auto field = std::ranges::find(model.fields, part.get<std::string>(), &Field::name);
				if(field == model.fields.end()) continue;
				properties[field->name] = schemaOf(field->type);
				if(flagOf(field->type, "required")) required.push_back(field->name);
				continue;
			}
			for(const auto& [name, inner] : part.items()) properties[name] = beyond(model, name, inner);
		}
		return objectOf(std::move(properties), std::move(required));
	}
	/// The schema of what is beyond a reference or a relation. @param model The model. @param name Its name.
	/// @param pull What is taken there. @return It.
	[[nodiscard]] json beyond(const Model& model, const std::string& name, const json& pull) const {
		const auto relation = std::ranges::find(model.has, name, &Relation::name);
		const auto field = std::ranges::find(model.fields, name, &Field::name);
		const std::string to = relation != model.has.end()   ? relation->model
		                       : field != model.fields.end() ? field->type.value("to", "")
		                                                     : "";
		const Model* other = contract_.model(to);
		json shape = other ? shapeOf(*other, pull) : json::object();
		if(relation != model.has.end() && relation->many) return {{"type", "array"}, {"items", std::move(shape)}};
		return {{"oneOf", json::array({std::move(shape), json{{"type", "null"}}})}};
	}
	/// A query. @param query It. @return Its operation.
	[[nodiscard]] json operation(const Query& query) const {
		json parameters = json::array();
		for(const Argument& argument : query.arguments) {
			json one = {{"name", argument.name}, {"in", "query"}};
			if(flagOf(argument.type, "required")) one["required"] = true;
			if(!argument.about.empty()) one["description"] = argument.about;
			json schema = schemaOf(argument.type);
			const std::string kind = kindOf(argument.type);
			if(kind == "list" || kind == "map" || kind == "object") one["content"] = jsonBody(std::move(schema));
			else one["schema"] = std::move(schema);
			parameters.push_back(std::move(one));
		}
		if(!std::ranges::contains(query.arguments, "pull", &Argument::name))
			parameters.push_back(linkTo("parameters/Pull"));
		parameters.push_back(linkTo("parameters/Known"));
		json value = json::object();
		if(const Model* model = contract_.model(query.returns)) {
			value = shapeOf(*model, query.pull);
			if(query.one) value = {{"oneOf", json::array({std::move(value), json{{"type", "null"}}})}};
			else value = {{"type", "array"}, {"items", std::move(value)}};
		}
		json content = jsonBody(answerOf(std::move(value)));
		content["text/event-stream"] = {{"itemSchema", linkTo("schemas/Change")}};
		json answers =
		    responses("The answer, and the version of the records it is true at. Ask for text/event-stream to "
			          "be told when it changes.",
			          std::move(content));
		answers["304"] = {{"description", "Nothing has changed since the version in If-None-Match."}};
		return {{"operationId", query.name},
		        {"summary", query.about},
		        {"parameters", std::move(parameters)},
		        {"responses", std::move(answers)}};
	}
	/// A command. @param command It. @return Its operation.
	[[nodiscard]] json operation(const Command& command) const {
		json one = {{"operationId", command.name}, {"summary", command.about}};
		std::string more;
		if(command.reads) more += " It changes nothing.";
		if(command.undo) more += " It can be taken back. " + *command.undo;
		for(const std::string& sentence : command.outside) more += " Outside the server: " + sentence;
		while(more.ends_with(' ')) more.pop_back();
		if(!more.empty()) one["description"] = more.substr(1);
		one["parameters"] = json::array({linkTo("parameters/Key")});
		if(!command.arguments.empty())
			one["requestBody"] = {{"required", true}, {"content", jsonBody(schemaOf(command.arguments))}};
		json value = {{"type", "null"}};
		if(const Model* model = contract_.model(command.returns))
			value = {{"oneOf", json::array({linkTo("schemas/" + schemaName(*model)), json{{"type", "null"}}})}};
		json answer = answerOf(std::move(value));
		if(command.undo) answer["properties"]["undo"] = {{"type", "string"}};
		one["responses"] = responses("It is done.", jsonBody(std::move(answer)));
		return one;
	}
	/// A topic. @param topic It. @return Its operation.
	static json operation(const Topic& topic) {
		json properties = json::object();
		for(const Field& field : topic.fields) properties[field.name] = schemaOf(field.type);
		const json event = objectOf({{"id", {{"type", "string"}}},
		                             {"event", {{"const", topic.name}}},
		                             {"data",
		                              {{"type", "string"},
		                               {"contentMediaType", "application/json"},
		                               {"contentSchema", objectOf(std::move(properties), json::array())}}}},
		                            json::array());
		return {
		    {"operationId", topic.name},
		    {"summary", topic.about},
		    {"responses", responses("A stream of events, one each time it happens, for as long as the caller listens.",
			                        {{"text/event-stream", {{"itemSchema", event}}}})}};
	}
	/// One record by its id. @return Its operation.
	[[nodiscard]] json node() const {
		json kinds = json::array();
		for(const Model& model : contract_.models) kinds.push_back(linkTo("schemas/" + schemaName(model)));
		return {{"operationId", "node"},
		        {"summary", "One record by its id."},
		        {"parameters", json::array({inPath("id"), linkTo("parameters/Pull"), linkTo("parameters/Known")})},
		        {"responses", responses("The record, and the version it is true at.",
		                                jsonBody(answerOf({{"anyOf", std::move(kinds)}})))}};
	}
	/// Taking a run back. @return Its operation.
	static json undo() {
		return {{"operationId", "undo"},
		        {"summary", "Takes back what a command did, while it may be."},
		        {"parameters", json::array({inPath("token"), linkTo("parameters/Key")})},
		        {"responses", responses("It is taken back.", jsonBody(answerOf({{"type", "null"}})))}};
	}
	/// A parameter of a path. @param name Its name. @return It.
	static json inPath(const char* name) {
		return {{"name", name}, {"in", "path"}, {"required", true}, {"schema", {{"type", "string"}}}};
	}
	/// Asking in words. @return Its operation.
	static json ask() {
		const json text = {{"type", "string"}};
		const json picks = {{"type", "array"}, {"maxItems", 4}, {"items", text}};
		const json answer = objectOf({{"kind", {{"enum", json::array({"words", "command", "proposal"})}}},
		                              {"message", text},
		                              {"command", {{"type", "object"}}},
		                              {"proposal", text}},
		                             json::array({"kind", "message"}));
		return {
		    {"operationId", "ask"},
		    {"summary",
			 "Says what you want, in words. It is answered with words, a command to confirm, or a proposal."},
		    {"requestBody",
			 {{"required", true},
			  {"content", jsonBody(objectOf({{"words", {{"type", "string"}, {"maxLength", 2000}}}, {"picks", picks}},
			                                json::array({"words"})))}}},
		    {"responses", responses("The answer.", jsonBody(answer))}};
	}
	/// A parameter many operations take. @param name Its name. @param in Where it is. @param about What it is for.
	/// @return It.
	static json parameter(const char* name, const char* in, const char* about) {
		return {{"name", name}, {"in", in}, {"description", about}, {"schema", {{"type", "string"}}}};
	}
	/// What the operations share. @return It.
	[[nodiscard]] json components() const {
		const json text = {{"type", "string"}};
		json schemas = json::object();
		for(const Model& model : contract_.models) {
			json properties = {{"id", text}};
			json required = json::array({"id"});
			for(const Field& field : model.fields) {
				properties[field.name] = schemaOf(field.type);
				if(flagOf(field.type, "required")) required.push_back(field.name);
			}
			json schema = objectOf(std::move(properties), std::move(required));
			schema["description"] = model.about;
			schemas[schemaName(model)] = std::move(schema);
		}
		schemas["Change"] = objectOf({{"id", {{"type", "string"}, {"description", "The version."}}},
		                              {"event", {{"enum", json::array({"result", "change", "refused"})}}},
		                              {"data",
		                               {{"type", "string"},
		                                {"contentMediaType", "application/json"},
		                                {"description", "The whole value; or a JSON Patch of it; or why it ended."}}}},
		                             json::array());
		json key = parameter("Idempotency-Key", "header",
		                     "Chosen by the caller: the same key again gets the first answer, and runs nothing.");
		key["required"] = true;
		const json refused = objectOf(
		    {{"type", text},
			 {"title", text},
			 {"kind", {{"enum", json::array({"shape", "signIn", "rule", "missing", "limit", "behind", "failed"})}}},
			 {"rule", text},
			 {"at", text},
			 {"instead", {{"type", "object"}, {"description", "What can be done instead: a query, or a command."}}},
			 {"trace", text}},
		    json::array({"type", "title", "kind"}));
		return {{"securitySchemes", {{"session", {{"type", "http"}, {"scheme", "bearer"}}}}},
		        {"parameters",
		         {{"Key", std::move(key)},
		          {"Pull", parameter("pull", "query",
		                             "The part of the answer wanted, as names: state,total,lines(count,dish(name)).")},
		          {"Known", parameter("If-None-Match", "header", "The ETag of the answer the caller has.")}}},
		        {"responses",
		         {{"Refused",
		           {{"description", "A refusal, in words: its kind, the rule's own sentence, and the place in what was "
		                            "sent."},
		            {"content", {{"application/problem+json", {{"schema", refused}}}}}}}}},
		        {"schemas", std::move(schemas)}};
	}

	const Contract& contract_; ///< The contract.
	const std::string& path_;  ///< Where the binding is served.
};

/// What a schema calls a kind of type. @param kind The kind. @return Its name.
std::string schemaKind(const std::string& kind) {
	if(kind == "number" || kind == "integer" || kind == "boolean" || kind == "object") return kind;
	if(kind == "list") return "array";
	if(kind == "map") return "object";
	return kind == "dateTime" ? "integer" : "string";
}

/// Writes the schema of an object's fields. @param type The object's type. @param schema Gets it.
void addFields(const json& type, json& schema) {
	json required = json::array();
	json properties = json::object();
	for(const auto& [name, inner] : type["fields"].items()) {
		properties[name] = schemaOf(inner);
		if(flagOf(inner, "required") && !inner.contains("default")) required.push_back(name);
	}
	if(!required.empty()) schema["required"] = std::move(required);
	schema["properties"] = std::move(properties);
}

/// Writes the schema of a type's own kind. @param type The type. @param schema Gets it.
void addKind(const json& type, json& schema) {
	const std::string kind = kindOf(type);
	schema["type"] = schemaKind(kind);
	if(kind == "date") schema["format"] = "date";
	if(kind == "enum") schema["enum"] = type["values"];
	if(kind == "list" && type.contains("of")) schema["items"] = schemaOf(type["of"]);
	if(kind == "map" && type.contains("of")) schema["additionalProperties"] = schemaOf(type["of"]);
	if(kind == "object" && type.contains("fields")) addFields(type, schema);
}

/// What a type says of itself that its schema can't. @param type The type. @return A sentence, or "".
std::string noteOf(const json& type) {
	const std::string kind = kindOf(type);
	if(kind == "dateTime") return "In milliseconds since 1970, UTC.";
	if(kind == "reference") return "An id, of " + type.value("to", "") + ".";
	return "";
}

} // namespace

json schemaOf(const json& type, const std::string& about) {
	json schema = json::object();
	const std::string said = about.empty() ? type.value("description", "") : about;
	if(const std::string text = said.empty() ? noteOf(type) : said; !text.empty()) schema["description"] = text;
	addKind(type, schema);
	const bool map = kindOf(type) == "map";
	for(const char* key : {"minimum", "maximum", "minLength", "maxLength", "minItems", "maxItems", "default"})
		if(type.contains(key)) schema[map && std::string_view(key) == "maxItems" ? "maxProperties" : key] = type[key];
	return schema;
}

json schemaOf(const std::vector<Argument>& arguments) {
	json properties = json::object();
	json required = json::array();
	for(const Argument& argument : arguments) {
		properties[argument.name] = schemaOf(argument.type, argument.about);
		if(flagOf(argument.type, "required") && !argument.type.contains("default")) required.push_back(argument.name);
	}
	json schema = objectOf(std::move(properties), std::move(required));
	schema["additionalProperties"] = false;
	return schema;
}

json openApiOf(const Contract& contract, const std::string& path) { return Describer(contract, path).described(); }

std::string writeOpenApi(const Contract& contract, const OpenApiOptions& options) {
	return openApiOf(contract, options.path).dump(options.minified ? -1 : 2) + "\n";
}

} // namespace affresco::contract
