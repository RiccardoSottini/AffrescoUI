/// @file
/// What a client asks, held against another contract of its server (Fit.hpp).

#include "affresco/remote/Fit.hpp"

#include <string_view>
#include <utility>

namespace affresco::remote {

namespace {

/// What doesn't fit, as the rest of a sentence; std::nullopt if it does.
using Misfit = std::optional<std::string>;

/// A member of an object. @param object It, or anything else. @param key The member's name. @return It, or null.
const json& member(const json& object, std::string_view key) {
	static const json none;
	if(!object.is_object()) return none;
	const auto found = object.find(key);
	return found == object.end() ? none : *found;
}

/// The form a type has on the wire. @param type The type. @return A part of a sentence.
std::string_view formOf(const json& type) {
	const json& kind = member(type, "type");
	if(kind == "integer") return "a whole number";
	if(kind == "number") return "a number";
	if(kind == "boolean") return "true or false";
	if(kind == "list") return "a list";
	if(kind == "object") return "a map";
	return "a text";
}

/// Compares the forms of a value. @param was The old type. @param is The new. @param name What has it.
/// @param given Whether the client is given it, and has to read it; else the client gives it.
/// @return What differs so that the client can't go on.
Misfit valueOf(const json& was, const json& is, const std::string& name, bool given);

/// Compares the fields of a map. @param was Its old type. @param is Its new. @param name What has it. @param given As
/// for valueOf(). @return What differs so that the client can't go on.
Misfit fieldsOf(const json& was, const json& is, const std::string& name, bool given) {
	const json &before = member(was, "fields"), &after = member(is, "fields");
	if(!after.is_object()) return std::nullopt;
	const auto placed = [&name](const std::string& field) { return std::string(name).append(".").append(field); };
	if(before.is_object())
		for(const auto& [field, type] : before.items()) {
			if(!after.contains(field)) return "\"" + placed(field) + "\" is gone";
			if(Misfit why = valueOf(type, after[field], placed(field), given)) return why;
		}
	if(given) return std::nullopt;
	for(const auto& [field, type] : after.items())
		if(member(type, "required") == true && !member(before, field).is_object())
			return "\"" + placed(field) + "\" is needed now";
	return std::nullopt;
}

Misfit valueOf(const json& was, const json& is, const std::string& name, bool given) {
	const std::string_view old = formOf(was), now = formOf(is);
	const bool wider =
	    given ? old == "a number" && now == "a whole number" : old == "a whole number" && now == "a number";
	if(old != now && !wider)
		return std::string("\"").append(name).append("\" was ").append(old).append(", and is ").append(now);
	if(member(was, "to") != member(is, "to")) return "\"" + name + "\" names another kind of record";
	if(now == "a list") return valueOf(member(was, "of"), member(is, "of"), name, given);
	return fieldsOf(was, is, name, given);
}

/// Compares the arguments a client may give. @param was The old query or command. @param is The new.
/// @param with Those it gives; std::nullopt: any. @return What is no longer taken.
Misfit argumentsOf(const json& was, const json& is, const std::optional<json>& with) {
	const json before = Contract::argumentTypes(was), after = Contract::argumentTypes(is);
	for(const auto& [name, type] : before.items()) {
		if(with && !(with->is_object() && with->contains(name))) continue;
		if(!after.contains(name)) return "it no longer takes \"" + name + "\"";
		if(Misfit why = valueOf(type, after[name], name, false)) return why;
	}
	for(const auto& [name, type] : after.items())
		if(member(type, "required") == true && !(with ? member(*with, name) : member(before, name)).is_null()) continue;
		else if(member(type, "required") == true) return "it needs \"" + name + "\" now";
	return std::nullopt;
}

/// Compares what two contracts say of the same answer, as far as a client reads it.
class Answers {
public:
	/// Compares. @param was The old contract. @param is The new.
	Answers(const Contract& was, const Contract& is) : was_(was), is_(is) {}

	/// Compares an answer. @param was The old query or command. @param is The new. @param pull What is read of it, or
	/// null for all. @return What differs.
	[[nodiscard]] Misfit of(const json& was, const json& is, const json& pull) const {
		const json &before = member(was, "returns"), &after = member(is, "returns");
		if(before.is_object() != after.is_object())
			return before.is_object() ? "it gives one, where it gave several" : "it gives several, where it gave one";
		const json* const old = was_.returned(was);
		const json* const now = is_.returned(is);
		if((old == nullptr) != (now == nullptr)) return "it gives something else";
		if(!old) return before.is_object() ? valueOf(before, after, "the answer", true) : std::nullopt;
		return record(*old, *now, pull.is_null() ? member(was, "pull") : pull, 0);
	}

private:
	/// Compares a record. @param was Its old model. @param is Its new one. @param pull What is read of it, or null for
	/// its fields. @param depth How deep it is. @return What differs.
	[[nodiscard]] Misfit record(const json& was, const json& is, const json& pull, int depth) const {
		if(depth > ContractLimits::depth) return std::nullopt; // no deeper: the contract says no more of it
		if(!pull.is_array()) {
			const json& fields = member(was, "fields");
			if(fields.is_object())
				for(const auto& [name, type] : fields.items())
					if(Misfit why = field(was, is, name)) return why;
			return std::nullopt;
		}
		for(const json& part : pull) {
			if(part.is_string())
				if(Misfit why = field(was, is, part.get_ref<const std::string&>())) return why;
			if(!part.is_object()) continue;
			for(const auto& [name, inner] : part.items())
				if(Misfit why = further(was, is, name, inner, depth)) return why;
		}
		return std::nullopt;
	}
	/// Compares what is beyond a field. @param was The old model. @param is The new. @param name The field.
	/// @param pull What is read there. @param depth How deep the model is. @return What differs.
	[[nodiscard]] Misfit further(const json& was, const json& is, const std::string& name, const json& pull,
	                             int depth) const {
		const auto [old, many] = was_.beyond(was, name);
		const auto [now, several] = is_.beyond(is, name);
		if(!old) return std::nullopt;
		if(!now) return "\"" + name + "\" is no longer given";
		if(many != several) return "\"" + name + "\" gives " + (several ? "several" : "one");
		return record(*old, *now, pull, depth + 1);
	}
	/// Compares a field. @param was The old model. @param is The new. @param name The field. @return What differs.
	[[nodiscard]] static Misfit field(const json& was, const json& is, const std::string& name) {
		const json& before = member(member(was, "fields"), name);
		if(before.is_null()) return std::nullopt; // `id`, or a name that says where to go further
		const json& after = member(member(is, "fields"), name);
		if(after.is_null()) return "\"" + name + "\" is no longer given";
		return valueOf(before, after, name, true);
	}

	const Contract& was_; ///< The old contract.
	const Contract& is_;  ///< The new.
};

/// The name of a contract's server, to begin a sentence. @param contract It. @return It.
std::string serverOf(const Contract& contract) {
	const std::string name = contract.server();
	return name.empty() ? "The server" : name;
}

/// Runs a check that throws. @param check It. @return What it said, or std::nullopt.
template <typename Check> Misfit said(const Check& check) {
	try {
		check();
	} catch(const DocumentError& error) {
		return error.what();
	}
	return std::nullopt;
}

} // namespace

std::optional<std::string> Fit::query(const std::string& name, const json& with, const json& pull) const {
	const json* const now = is_.query(name);
	if(!now) return serverOf(is_) + " no longer answers \"" + name + "\".";
	const json* const old = was_.query(name);
	Misfit why = old ? argumentsOf(*old, *now, std::optional<json>(with)) : std::nullopt;
	if(!why && old) why = Answers(was_, is_).of(*old, *now, pull);
	if(!why) // what it writes out is checked as it is when the app is opened
		why = said([&] {
			Contract::checkArguments(*now, with, "with");
			is_.checkPull(*now, pull, "pull");
		});
	if(!why) return std::nullopt;
	return serverOf(is_) + " answers \"" + name + "\" otherwise now: " + *why + ".";
}

std::optional<std::string> Fit::command(const std::string& name, const std::optional<json>& with, bool read) const {
	const json* const now = is_.command(name);
	if(!now) return serverOf(is_) + " no longer does \"" + name + "\".";
	const json* const old = was_.command(name);
	Misfit why = old ? argumentsOf(*old, *now, with) : std::nullopt;
	if(!why && old && read) why = Answers(was_, is_).of(*old, *now, nullptr);
	if(!why && with) why = said([&] { Contract::checkArguments(*now, *with, "with"); });
	if(!why) return std::nullopt;
	return serverOf(is_) + " does \"" + name + "\" otherwise now: " + *why + ".";
}

std::optional<std::string> Fit::topic(const std::string& name) const {
	const json* const now = is_.topic(name);
	if(!now) return serverOf(is_) + " no longer tells of \"" + name + "\".";
	const json* const old = was_.topic(name);
	if(!old) return std::nullopt;
	const json& fields = member(*old, "fields");
	if(fields.is_object())
		for(const auto& [field, type] : fields.items()) {
			const json& after = member(member(*now, "fields"), field);
			const Misfit why =
			    after.is_null() ? "\"" + field + "\" is no longer given" : valueOf(type, after, field, true);
			if(why) return serverOf(is_) + " tells of \"" + name + "\" otherwise now: " + *why + ".";
		}
	return std::nullopt;
}

} // namespace affresco::remote
