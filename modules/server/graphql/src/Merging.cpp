/// @file
/// Checks that what is answered under one name is one thing (Checks.hpp).
///
/// Being the same is compared with the first of each name, never each with each, so it costs as much as the document
/// is long. Fields of two types a record can't both be may differ in what they are, though not in their shape.

#include "Checks.hpp"

#include <algorithm>
#include <string_view>

namespace affresco::graphql {

namespace {

/// A field where it is asked.
struct Asked {
	const Type* parent = nullptr;    ///< Of what.
	const Field* field = nullptr;    ///< Which.
	const Selection* from = nullptr; ///< Where the document asks.
};
/// Fields by what they are answered under.
using ByKey = std::map<std::string_view, std::vector<Asked>>;

/// Whether two values are the same as written. @param one One. @param other The other. @return true if so.
bool same(const Value& one, const Value& other) {
	const auto member = [](const auto& a, const auto& b) { return a.first == b.first && same(a.second, b.second); };
	return one.kind == other.kind && one.text == other.text && std::ranges::equal(one.items, other.items, same) &&
	       std::ranges::equal(one.fields, other.fields, member);
}

/// Whether two fields are given the same. @param one One. @param other The other. @return true if so.
bool sameArguments(const Selection& one, const Selection& other) {
	return one.arguments.size() == other.arguments.size() &&
	       std::ranges::all_of(one.arguments, [&](const Given& given) {
		       const auto its = std::ranges::find(other.arguments, given.name, &Given::name);
		       return its != other.arguments.end() && same(given.value, its->value);
	       });
}

/// Looks at one operation.
class Merger {
public:
	/// Starts. @param document The document. @param schema The schema. @param errors Gets what is wrong.
	Merger(const Document& document, const Schema& schema, Errors& errors)
	    : document_(document), schema_(schema), errors_(errors) {}

	/// Gathers fields. @param parent Of what. @param selections They, and fragments of them. @param into Gets them.
	void gather(const Type& parent, const std::vector<Selection>& selections, ByKey& into) const {
		for(const Selection& one : selections) {
			if(one.kind == Selection::Kind::Field) {
				if(const Field* field = Schema::field(parent, one.name))
					into[one.key()].push_back({&parent, field, &one});
				continue;
			}
			const Fragment* fragment = one.kind == Selection::Kind::Spread ? document_.fragment(one.name) : nullptr;
			if(one.kind == Selection::Kind::Spread && !fragment) continue;
			const std::string& on = fragment ? fragment->on : one.on;
			const Type* type = on.empty() ? &parent : schema_.type(on);
			if(type) gather(*type, fragment ? fragment->selections : one.selections, into);
		}
	}
	/// Checks that all of each name have one shape, whatever records they are of. @param fields They.
	void shapes(const ByKey& fields) {
		for(const auto& [key, all] : fields) {
			for(const Asked& one : all)
				if(!sameShape(all.front().field->type, one.field->type)) differ(key, all.front(), one);
			shapes(inside(all));
		}
	}
	/// Checks that all of each name are the same field, with the same arguments, where a record can be both.
	/// @param fields They.
	void fields(const ByKey& fields) {
		for(const auto& [key, all] : fields) {
			std::vector<const Type*> objects;
			for(const Asked& one : all)
				if(one.parent->kind == Type::Kind::Object && !std::ranges::contains(objects, one.parent))
					objects.push_back(one.parent);
			if(objects.empty()) objects.push_back(all.front().parent);
			for(const Type* object : objects) {
				std::vector<Asked> together;
				for(const Asked& one : all)
					if(one.parent == object || one.parent->kind == Type::Kind::Interface) together.push_back(one);
				for(const Asked& one : together)
					if(one.field->name != together.front().field->name ||
					   !sameArguments(*one.from, *together.front().from))
						differ(key, together.front(), one);
				this->fields(inside(together));
			}
		}
	}

private:
	/// The fields taken inside some. @param all They. @return Them.
	[[nodiscard]] ByKey inside(const std::vector<Asked>& all) const {
		ByKey made;
		for(const Asked& one : all)
			if(const Type* type = schema_.type(one.field->type.named())) gather(*type, one.from->selections, made);
		return made;
	}
	/// Whether two types are written the same way in an answer. @param one One. @param other The other.
	/// @return true if so.
	[[nodiscard]] bool sameShape(const TypeRef& one, const TypeRef& other) const {
		if(one.required != other.required || static_cast<bool>(one.of) != static_cast<bool>(other.of)) return false;
		if(one.of) return sameShape(*one.of, *other.of);
		const Type* a = schema_.type(one.name);
		const Type* b = schema_.type(other.name);
		return one.name == other.name || (a && b && a->composite() && b->composite());
	}
	/// Says that two aren't one. @param key What both are answered under. @param one One. @param other The other.
	void differ(std::string_view key, const Asked& one, const Asked& other) {
		Error error{.message = "\"" + std::string(key) + "\" would be both " + one.parent->name + "." +
		                       one.field->name + " and " + other.parent->name + "." + other.field->name +
		                       ", or the same with other arguments: give one of them a name of its own.",
		            .locations = {one.from->at, other.from->at}};
		errors_.add(std::move(error));
	}

	const Document& document_; ///< The document.
	const Schema& schema_;     ///< The schema.
	Errors& errors_;           ///< Gets what is wrong.
};

} // namespace

void checkMerging(const Document& document, const Schema& schema, const Type& root,
                  const std::vector<Selection>& selections, Errors& errors) {
	Merger merger(document, schema, errors);
	ByKey fields;
	merger.gather(root, selections, fields);
	merger.shapes(fields);
	merger.fields(fields);
}

} // namespace affresco::graphql
