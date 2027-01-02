/// @file
/// Checks that a query gives what is taken of it (Checks.hpp).

#include "Checks.hpp"

#include <algorithm>

namespace affresco::graphql {

namespace {

/// Looks at one operation.
class Taker {
public:
	/// Starts. @param document The document. @param schema The schema. @param errors Gets what is wrong.
	Taker(const Document& document, const Schema& schema, Errors& errors)
	    : document_(document), schema_(schema), errors_(errors) {}

	/// Looks at what is taken of something. @param of Of what. @param selections It. @param pull What is given of it;
	/// null: its own fields. @param by The field of the root it came by.
	void look(const Type& of, const std::vector<Selection>& selections, const json& pull, const Field* by) {
		each(of, selections, [&](const Type& type, const Selection& one, const Field& field) {
			const Type* inner = schema_.type(field.type.named());
			if(!inner || field.does == Does::Schema || field.does == Does::Type) return;
			if(field.does != Does::Nothing) { // of the root, or of a payload
				if(inner->composite())
					look(*inner, one.selections, field.pull, field.does == Does::Record ? by : &field);
				return;
			}
			const Reach reach = type.model.empty() ? Reach{.own = true, .further = nullptr} : reachOf(field, pull);
			if(!reach.own && !reach.further) refuse(type, one, *by);
			else if(inner->composite()) inside(*inner, one, reach, by);
		});
	}

private:
	/// Looks at what is taken inside a field. @param inner Its type. @param one Where it is asked. @param reach How far
	/// it goes. @param by The field of the root it came by.
	void inside(const Type& inner, const Selection& one, const Reach& reach, const Field* by) {
		if(reach.further) return look(inner, one.selections, *reach.further, by);
		if(inner.model.empty()) return look(inner, one.selections, json(), by); // an object is given whole
		each(inner, one.selections, [&](const Type& to, const Selection& it, const Field& field) {
			if(field.part != "id" && field.does != Does::Name) refuse(to, it, *by);
		});
	}
	/// Does something with each field of a selection. @param of Of what. @param selections The selection.
	/// @param what Given the type, the field where it is asked, and the field.
	template <typename What> void each(const Type& of, const std::vector<Selection>& selections, const What& what) {
		for(const Selection& one : selections) {
			if(one.kind == Selection::Kind::Field) {
				if(const Field* field = Schema::field(of, one.name)) what(of, one, *field);
				continue;
			}
			const Fragment* fragment = one.kind == Selection::Kind::Spread ? document_.fragment(one.name) : nullptr;
			if(one.kind == Selection::Kind::Spread && !fragment) continue;
			const std::string& on = fragment ? fragment->on : one.on;
			const Type* type = on.empty() ? &of : schema_.type(on);
			if(type) each(*type, fragment ? fragment->selections : one.selections, what);
		}
	}
	/// Says that something isn't given. @param of Of what. @param one Where it is asked. @param by What was asked.
	void refuse(const Type& of, const Selection& one, const Field& by) {
		errors_.add(by.name + " doesn't give " + of.name + "." + one.name + ": its description says what it gives.",
		            one.at, of.name + "." + one.name, server::RefusalKind::Missing);
	}

	const Document& document_; ///< The document.
	const Schema& schema_;     ///< The schema.
	Errors& errors_;           ///< Gets what is wrong.
};

} // namespace

Reach reachOf(const Field& field, const json& pull) {
	if(field.does == Does::Name || field.part == "id") return {.own = true, .further = nullptr};
	if(!pull.is_array()) return {.own = !field.behind, .further = nullptr};
	Reach reach;
	for(const json& one : pull) {
		if(one.is_string() && one == field.part) reach.own = true;
		if(!one.is_object()) continue;
		if(const auto found = one.find(field.part); found != one.end()) reach.further = &*found;
	}
	return reach;
}

void checkTaking(const Document& document, const Schema& schema, const Type& root,
                 const std::vector<Selection>& selections, Errors& errors) {
	Taker(document, schema, errors).look(root, selections, json(), nullptr);
}

} // namespace affresco::graphql
