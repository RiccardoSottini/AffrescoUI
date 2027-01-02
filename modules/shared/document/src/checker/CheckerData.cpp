/// @file
/// The checker's reading of the data layer: each collection and query under `data` holds a list of records with the
/// fields its model declares, and nothing else. Expressions read them as `data.<collection>` and `data.<query>`.

#include "CheckerImpl.hpp"
#include "ServerSpec.hpp"

#include "affresco/data/Model.hpp"

namespace affresco::format::checker {

void Checker::learnData() {
	data::Models models;
	try {
		models = data::parseModels(document_.value("models", json()));
	} catch(const DocumentError&) {
		return; // a malformed section is the section's to report: data then reads as anything
	}
	auto& fields = data_.get_ref<Shape::object_t&>();
	std::map<std::string, Shape> records;
	for(const auto& [name, model] : models) {
		Shape list = Shape::array({shapeOfType(data::schemaOf(model), 0)});
		records.emplace(name, list);
		fields.emplace_back(name, std::move(list));
	}
	const auto queries = document_.find("queries");
	if(queries == document_.end() || !queries->is_object()) return;
	for(const auto& [name, query] : queries->items()) {
		if(records.contains(name) || !query.is_object()) continue;
		if(remoteName(query.value("from", json()))) { // a server's: what its contract says it answers
			fields.emplace_back(name, shapeOfType(remoteShape(document_, query), 0));
			continue;
		}
		const auto from = records.find(query.value("from", std::string()));
		const bool counts = query.value("count", json(false)) != false;
		fields.emplace_back(name, counts || from == records.end() ? anything : from->second);
	}
}

} // namespace affresco::format::checker
