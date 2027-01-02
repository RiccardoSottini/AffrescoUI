#pragma once

/// @file
/// A store kept in a database of its own, as an infrastructure says it (RFC 0009 section 12.2).

#include "Secrets.hpp"

#include "affresco/infrastructure/Infrastructure.hpp"

#include <affresco/data/Where.hpp>

#include <string>
#include <string_view>

namespace affresco::infrastructure {

/// What is wrong with a database's `:url`, `:password`, `:signing` and `:schema`. @param is The product's keys. @return
/// It, or "". It quotes none of them.
[[nodiscard]] std::string_view wrongDatabase(const json& is);

/// Where a store that is a PostgreSQL is: `(postgres :url "postgresql://shop@db.example/shop" :password
/// storePassword :schema shop)`, the schema keeping several apps apart in one database; or at the address in the
/// process's own `AFFRESCOUI_RESOURCE_<store>`, for a document that leaves it to what starts the process.
/// @param infrastructure The infrastructure. @param store The resource. @param secrets What gives the password, by the
/// name `:password` says.
/// @return It; nothing is opened yet.
/// @throws DocumentError If it can't be reached from here, and why.
[[nodiscard]] data::Where databaseOf(const Infrastructure& infrastructure, const Resource& store,
                                     const Secrets& secrets);

/// The key a server signs with who may enter, where its processes share a store: the secret that `:signing` names.
/// @param infrastructure The infrastructure. @param store The resource. @param secrets What gives it.
/// @return It; "" where the document names none.
/// @throws DocumentError If it has no value, or one that is too short to be a key.
[[nodiscard]] std::string signingOf(const Infrastructure& infrastructure, const Resource& store,
                                    const Secrets& secrets);

} // namespace affresco::infrastructure
