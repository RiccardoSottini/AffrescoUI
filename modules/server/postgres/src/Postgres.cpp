/// @file
/// Opening a PostgreSQL (Postgres.hpp).

#include "affresco/postgres/Postgres.hpp"

#include "Connection.hpp"

namespace affresco::postgres {

std::shared_ptr<data::sql::Engine> openPostgres(const Options& options) {
	return std::make_shared<Connection>(options);
}

} // namespace affresco::postgres
