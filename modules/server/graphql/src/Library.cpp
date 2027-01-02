/// @file
/// The schemas and the documents of a program (Library.hpp).

#include "Library.hpp"

#include <affresco/contract/Contract.hpp>

namespace affresco::graphql {

std::shared_ptr<const Schema> Library::schema(const Reader& reader) const {
	const std::scoped_lock lock(mutex_);
	std::shared_ptr<const Schema>& schema = schemas_[reader];
	if(!schema)
		schema = std::make_shared<const Schema>(
		    schemaOf(contract::contractOf(*program_, reader.role, reader.agent), reader.agent));
	return schema;
}

std::variant<std::shared_ptr<const Prepared>, std::vector<Error>>
Library::document(const Reader& reader, const std::string& text, const std::string& hash) const {
	const std::pair<Reader, std::string> key{reader, hash};
	{
		const std::scoped_lock lock(mutex_);
		if(const auto found = documents_.find(key); found != documents_.end()) return found->second;
	}
	auto made = prepare(text, schema(reader));
	const auto* prepared = std::get_if<std::shared_ptr<const Prepared>>(&made);
	if(!prepared) return made;
	const std::scoped_lock lock(mutex_);
	if(text_ + text.size() > mostText) { // whatever is still asked is read again
		documents_.clear();
		text_ = 0;
	}
	if(documents_.emplace(key, *prepared).second) text_ += text.size();
	return made;
}

} // namespace affresco::graphql
