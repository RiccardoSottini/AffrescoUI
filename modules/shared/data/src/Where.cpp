/// @file
/// Opening what holds records (Where.hpp).

#include "affresco/data/Where.hpp"

namespace affresco::data {

std::string Where::text() const {
	if(isShared()) return name;
	return file.empty() ? "memory" : file.string();
}

Store Where::open() const { return isShared() ? Store::over(connects()) : Store(file); }

std::unique_ptr<Store> Where::openOwned() const {
	return std::unique_ptr<Store>(new Store(open())); // NOLINT(modernize-make-unique): a Store is never moved
}

sql::Database Where::connect() const { return isShared() ? sql::Database(connects()) : sql::Database(file); }

} // namespace affresco::data
