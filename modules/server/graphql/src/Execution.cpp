/// @file
/// Answers an operation (Execution.hpp): makes the server's calls, and shapes what they give.

#include "affresco/graphql/Execution.hpp"

#include "Checks.hpp"
#include "Introspection.hpp"
#include <affresco/server/Moments.hpp>
#include "Planner.hpp"
#include "affresco/graphql/Validation.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace affresco::graphql {

namespace {

using server::RefusalKind;

/// What a read takes of its records, as the server is asked it. Two fields of one name are one part of it.
/// @param schema The schema. @param sets What is taken of them. @param within What a caller may take; null: their own
/// fields. @return `["state", {"lines": ["count"]}]`.
json pullOf(const Schema& schema, const std::vector<const std::vector<Step>*>& sets, const json& within) {
	std::vector<std::pair<const Field*, std::vector<const std::vector<Step>*>>> parts;
	for(const std::vector<Step>* steps : sets)
		for(const Step& step : *steps) {
			if(step.field->does == Does::Name || step.field->part == "id") continue; // it is always given
			auto part = std::ranges::find(parts, step.field,
			                              &std::pair<const Field*, std::vector<const std::vector<Step>*>>::first);
			if(part == parts.end()) part = parts.insert(parts.end(), {step.field, {}});
			part->second.push_back(&step.steps);
		}
	json pull = json::array();
	for(const auto& [field, inner] : parts) {
		const Reach reach = reachOf(*field, within);
		if(reach.further) pull.push_back(json::object({{field->part, pullOf(schema, inner, *reach.further)}}));
		else pull.push_back(field->part);
	}
	return pull;
}

/// Shapes the values the server gave as they were asked.
class Shaper {
public:
	/// Starts. @param schema The schema. @param errors Gets why something is missing.
	Shaper(const Schema& schema, std::vector<Error>& errors) : schema_(schema), errors_(errors) {}

	/// Shapes one value. @param type Its type. @param step The field. @param value It, as the server gave it.
	/// @return It; nothing where it is null and never may be, so that what holds it is null too.
	std::optional<json> value(const TypeRef& type, const Step& step, const json& value) {
		if(!type.required) return shaped(type, step, value).value_or(json());
		TypeRef inner = type;
		inner.required = false;
		const std::size_t before = told_;
		std::optional<json> made = shaped(inner, step, value);
		if(made && !made->is_null()) return made;
		if(told_ == before) tell(step, RefusalKind::Missing, "\"" + step.field->name + "\" isn't there.");
		return std::nullopt;
	}
	/// Shapes the members of an object. @param type The object. @param steps What is taken. @param value It.
	/// @return It; nothing where one is null that never may be.
	std::optional<json> object(const Type& type, const std::vector<Step>& steps, const json& value) {
		json made = json::object();
		auto& members = made.get_ref<json::object_t&>();
		bool whole = true;
		for(const Step& step : steps) {
			path_.emplace_back(step.key);
			std::optional<json> member;
			if(step.field->does == Does::Name) member = type.name;
			else {
				const auto found = value.find(step.field->part);
				member = this->value(step.field->type, step, found == value.end() ? json() : *found);
			}
			path_.pop_back();
			if(!member) whole = false;
			else members.emplace_back(step.key, std::move(*member));
		}
		return whole ? std::optional<json>(std::move(made)) : std::nullopt;
	}
	/// Begins a field of the root. @param step It.
	void begin(const Step& step) { path_ = {step.key}; }
	/// Counts what is answered. @return The count.
	[[nodiscard]] Budget& budget() noexcept { return budget_; }

private:
	/// Shapes a value that may be null. @param type Its type. @param step The field. @param value It.
	/// @return It; nothing where it can't be told.
	std::optional<json> shaped(const TypeRef& type, const Step& step, const json& value) {
		budget_.spend();
		if(value.is_null()) return json();
		if(type.of) return list(*type.of, step, value);
		const Type* named = schema_.type(type.name);
		if(!named) return std::nullopt;
		if(named->kind != Type::Kind::Object) return leaf(*named, step, value);
		if(value.is_object()) return object(*named, step.steps, value);
		if(value.is_string() && !named->model.empty())
			return object(*named, step.steps, {{"id", value}}); // a reference
		return strange(step);
	}
	/// Shapes a list. @param of What of. @param step The field. @param value It. @return It.
	std::optional<json> list(const TypeRef& of, const Step& step, const json& value) {
		if(!value.is_array()) return strange(step);
		json made = json::array();
		bool whole = true;
		for(std::size_t i = 0; i < value.size(); ++i) {
			path_.emplace_back(i);
			std::optional<json> item = this->value(of, step, value[i]);
			path_.pop_back();
			if(item) made.push_back(std::move(*item));
			else whole = false;
		}
		return whole ? std::optional<json>(std::move(made)) : std::nullopt;
	}
	/// Shapes a scalar or an enum. @param type It. @param step The field. @param value The value. @return It.
	std::optional<json> leaf(const Type& type, const Step& step, const json& value) {
		if(type.kind == Type::Kind::Enum) {
			const auto found =
			    std::ranges::find_if(type.values, [&](const EnumValue& one) { return value == one.value; });
			return found == type.values.end() ? strange(step) : json(found->name);
		}
		if(type.holds == Holds::Moment)
			return value.is_number_integer() ? json(server::momentText(value.get<std::int64_t>())) : strange(step);
		if(type.holds == Holds::Whole) {
			const double number = value.is_number() ? value.get<double>() : 0.5;
			const bool fits = value.is_number_integer() && number >= std::numeric_limits<std::int32_t>::min() &&
			                  number <= std::numeric_limits<std::int32_t>::max();
			return fits ? value : strange(step);
		}
		if(value.is_string()) budget_.spend(value.get_ref<const std::string&>().size());
		else if(value.is_structured()) budget_.spend(value.dump(-1, ' ', false, json::error_handler_t::replace).size());
		return value;
	}
	/// Says that a value isn't of its type. @param step The field. @return Nothing.
	std::optional<json> strange(const Step& step) {
		tell(step, RefusalKind::Failed,
		     "\"" + step.field->name + "\" can't be told as " + step.field->type.text() + ".");
		return std::nullopt;
	}
	/// Says why something is missing. @param step The field. @param kind Why. @param message The same, as a sentence.
	void tell(const Step& step, RefusalKind kind, std::string message) {
		++told_;
		if(errors_.size() >= Limits::errors) return;
		Error error{.message = std::move(message), .locations = {step.at}, .path = path_};
		error.refusal.kind = kind;
		errors_.push_back(std::move(error));
	}

	const Schema& schema_;       ///< The schema.
	std::vector<Error>& errors_; ///< Gets why something is missing.
	std::vector<json> path_;     ///< Where in the answer it is.
	std::size_t told_ = 0;       ///< Errors so far, those left out too.
	Budget budget_;              ///< Counts what is answered.
};

} // namespace

/// What an operation holds.
struct Execution::Impl {
	std::shared_ptr<const Prepared> prepared;           ///< The document.
	const Operation* operation = nullptr;               ///< The operation.
	Asked asked;                                        ///< What came with it.
	std::unique_ptr<const Planner> planner;             ///< Knows its variables.
	std::vector<Step> steps;                            ///< What it begins with.
	std::vector<std::optional<server::Answer>> answers; ///< The server's, for each of them.
	server::Request watch;                              ///< Subscription: the call.

	/// Whether a field asks the server. @param step It. @return true if so.
	[[nodiscard]] static bool asksServer(const Step& step) noexcept {
		return step.field->does != Does::Schema && step.field->does != Does::Type && step.field->does != Does::Name;
	}
	/// A field as a call. @param step It. @return The call.
	[[nodiscard]] server::Request requestOf(const Step& step) const {
		server::Request request;
		request.binding = "graphql";
		request.trace = asked.trace;
		request.name = step.field->part;
		switch(step.field->does) {
		case Does::Node:
			request.name.clear();
			request.node = step.arguments.value("id", "");
			break;
		case Does::Command: {
			request.verb = server::Verb::Run;
			const json given = step.arguments.value("input", json());
			if(given.is_object()) request.with = given;
			if(!asked.key.empty()) request.key = asked.key + "/" + step.key;
			break;
		}
		case Does::Query: {
			request.with = step.arguments;
			const Type* record = prepared->schema->type(step.field->type.named());
			if(record && !record->model.empty())
				request.pull = pullOf(*prepared->schema, {&step.steps}, step.field->pull);
			break;
		}
		default:
			break;
		}
		return request;
	}
	/// Asks the server one thing. @param server The server. @param viewer Who asks. @param step What.
	/// @return The answer.
	[[nodiscard]] server::Answer ask(server::Server& server, const server::Viewer& viewer, const Step& step) const {
		if(step.field->does != Does::Undo) return server.call(viewer, requestOf(step));
		return server.undo(viewer, step.arguments.value("token", ""),
		                   asked.key.empty() ? "" : asked.key + "/" + step.key);
	}
	/// Shapes a payload. @param step The field of `Mutation`. @param result What the server gave.
	/// @param shaper Shapes. @return It.
	[[nodiscard]] static std::optional<json> payload(const Step& step, const server::Result& result, Shaper& shaper) {
		json made = json::object();
		for(const Step& inner : step.steps) {
			const Does does = inner.field->does;
			std::optional<json> value;
			if(does == Does::Record) value = shaper.value(inner.field->type, inner, result.value);
			else if(does == Does::Token) value = result.undo.empty() ? json() : json(result.undo);
			else if(does == Does::Name) value = step.field->type.name;
			else value = true;
			made[inner.key] = std::move(value).value_or(json());
		}
		return made;
	}
	/// Shapes what the server gave for a field. @param step The field. @param result It. @param shaper Shapes.
	/// @return It.
	[[nodiscard]] std::optional<json> shaped(const Step& step, const server::Result& result, Shaper& shaper) const {
		const Does does = step.field->does;
		if(does == Does::Command || does == Does::Undo) return payload(step, result, shaper);
		if(does != Does::Node) return shaper.value(step.field->type, step, result.value);
		const Type* record = prepared->schema->record(result.model);
		if(!record || !result.value.is_object()) return json();
		return shaper.object(*record, planner->steps(*record, step.from), result.value);
	}
	/// Answers one field. @param i Which. @param response Gets its errors and its version. @param shaper Shapes.
	/// @return Its value; nothing if it is null and never may be.
	[[nodiscard]] std::optional<json> answered(std::size_t i, Response& response, Shaper& shaper) const {
		const Step& step = steps[i];
		shaper.begin(step);
		if(step.field->does == Does::Name) return prepared->schema->root(operation->kind)->name;
		if(!asksServer(step)) return described(*prepared->schema, step, shaper.budget());
		server::Refusal refusal{.kind = RefusalKind::Limit, .message = "This wasn't asked: the rest took too long."};
		if(const std::optional<server::Answer>& answer = answers[i]) {
			if(const auto* result = std::get_if<server::Result>(&*answer)) {
				response.version = std::max(response.version.value_or(0), result->version);
				return shaped(step, *result, shaper);
			}
			refusal = std::get<server::Refusal>(*answer);
		}
		response.errors.push_back(errorOf(refusal, step.at, step.key, step.field->does == Does::Command));
		if(step.field->type.required) return std::nullopt;
		return json();
	}
	/// Answers with some of the fields' values. @param response Gets it. @param each Gives a field's value.
	template <typename Each> void fill(Response& response, const Each& each) const {
		Shaper shaper(*prepared->schema, response.errors);
		json data = json::object();
		auto& members = data.get_ref<json::object_t&>();
		bool whole = true;
		try {
			for(std::size_t i = 0; i < steps.size(); ++i) {
				std::optional<json> value = each(i, shaper);
				if(value) members.emplace_back(steps[i].key, std::move(*value));
				else whole = false;
			}
		} catch(const TooMuch& error) {
			Error told{.message = error.what(), .locations = {operation->at}};
			told.refusal.kind = RefusalKind::Limit;
			response.errors.push_back(std::move(told));
			whole = false;
		}
		response.data = whole ? std::move(data) : json();
	}
};

bool Prepared::describes(const Operation& one) const {
	if(one.kind != Operation::Kind::Query) return false;
	const Type& query = *schema->root(one.kind);
	const auto about = [&](const auto& self, const std::vector<Selection>& selections) -> bool {
		return std::ranges::all_of(selections, [&](const Selection& part) {
			if(part.kind == Selection::Kind::Field) {
				const Field* field = Schema::field(query, part.name);
				return field && (field->does == Does::Schema || field->does == Does::Type || field->does == Does::Name);
			}
			const Fragment* fragment = part.kind == Selection::Kind::Spread ? document.fragment(part.name) : nullptr;
			return self(self, fragment ? fragment->selections : part.selections);
		});
	};
	return about(about, one.selections);
}

const Operation* Prepared::operation(std::string_view name) const noexcept {
	if(name.empty()) return document.operations.size() == 1 ? &document.operations.front() : nullptr;
	const auto found = std::ranges::find(document.operations, name, &Operation::name);
	return found == document.operations.end() ? nullptr : &*found;
}

std::variant<std::shared_ptr<const Prepared>, std::vector<Error>> prepare(std::string_view text,
                                                                          std::shared_ptr<const Schema> schema) {
	auto made = std::make_shared<Prepared>();
	made->schema = std::move(schema);
	try {
		made->document = parse(text);
	} catch(const SyntaxError& wrong) {
		Error error{.message = wrong.what(), .locations = {wrong.at()}};
		error.unreadable = true;
		if(wrong.limit()) error.refusal.kind = RefusalKind::Limit;
		return std::vector<Error>{std::move(error)};
	}
	std::vector<Error> errors = validate(made->document, *made->schema);
	if(!errors.empty()) return errors;
	made->parts = partsUsed(made->document, *made->schema);
	return made;
}

json Response::toJson() const {
	json made = json::object();
	for(const Error& error : errors) made["errors"].push_back(error.toJson());
	if(data) made["data"] = *data;
	if(version) made["extensions"] = {{"version", *version}};
	return made;
}

Execution::Execution(std::shared_ptr<const Prepared> prepared, const Asked& asked) : impl_(std::make_unique<Impl>()) {
	const auto untried = [](std::string message, std::string at) {
		Error error{.message = std::move(message)};
		error.refusal.at = std::move(at);
		return Untried(std::move(error));
	};
	impl_->operation = prepared->operation(asked.operation);
	if(!impl_->operation)
		throw untried(asked.operation.empty() ? "Say which operation of this document to answer."
		                                      : "There is no operation of this name in the document.",
		              "operationName");
	if(!asked.variables.is_object() && !asked.variables.is_null())
		throw untried("The variables are an object, by name.", "variables");
	impl_->prepared = std::move(prepared);
	impl_->asked = asked;
	impl_->planner =
	    std::make_unique<const Planner>(impl_->prepared->document, *impl_->prepared->schema, *impl_->operation,
		                                asked.variables.is_null() ? json::object() : asked.variables);
	impl_->steps = impl_->planner->steps(*impl_->prepared->schema->root(impl_->operation->kind), *impl_->operation);
	impl_->answers.resize(impl_->steps.size());
	if(impl_->operation->kind != Operation::Kind::Subscription) return;
	impl_->watch = impl_->requestOf(impl_->steps.front());
	impl_->watch.verb = server::Verb::Watch;
}

Execution::~Execution() = default;

Operation::Kind Execution::kind() const noexcept { return impl_->operation->kind; }

bool Execution::asks() const noexcept { return std::ranges::any_of(impl_->steps, Impl::asksServer); }

void Execution::ask(server::Server& server, const server::Viewer& viewer) {
	const auto began = std::chrono::steady_clock::now();
	for(std::size_t i = 0; i < impl_->steps.size(); ++i) {
		if(!Impl::asksServer(impl_->steps[i])) continue;
		if(std::chrono::steady_clock::now() - began > impl_->asked.most) return;
		impl_->answers[i] = impl_->ask(server, viewer, impl_->steps[i]);
	}
}

Response Execution::answer() {
	Response response;
	impl_->fill(response, [&](std::size_t i, Shaper& shaper) { return impl_->answered(i, response, shaper); });
	return response;
}

const server::Request& Execution::watched() const { return impl_->watch; }

Response Execution::told(const json& value, std::uint64_t version) {
	Response response;
	response.version = version;
	impl_->fill(response, [&](std::size_t i, Shaper& shaper) {
		shaper.begin(impl_->steps[i]);
		return shaper.value(impl_->steps[i].field->type, impl_->steps[i], value);
	});
	return response;
}

Response Execution::ended(const server::Refusal& refusal) const {
	Response response;
	response.errors.push_back(errorOf(refusal, impl_->steps.front().at, impl_->steps.front().key, false));
	return response;
}

} // namespace affresco::graphql
