/// @file
/// The products reached by a protocol of nobody's own, and the adapters there are (Products.hpp).

#include "affresco/infrastructure/Products.hpp"

#include "affresco/infrastructure/Infrastructure.hpp"

#include "adapters/Aws.hpp"
#include "adapters/Compose.hpp"

#include <algorithm>
#include <array>

namespace affresco::infrastructure {

namespace {

using Takes = Product::Takes;   ///< Shorter below.
using Names = std::string_view; ///< A name.

/// What a database can be.
constexpr std::array<Names, 1> storeKind = {"store"};
/// What a log of events can be.
constexpr std::array<Names, 1> busKind = {"bus"};
/// What keeps bytes can be.
constexpr std::array<Names, 1> filesKind = {"files"};
/// What may forget can be.
constexpr std::array<Names, 1> cacheKind = {"cache"};
/// What answers words can be.
constexpr std::array<Names, 1> modelKind = {"model"};
/// What takes telemetry can be.
constexpr std::array<Names, 1> telemetryKind = {"telemetry"};
/// What a table can be.
constexpr std::array<Names, 2> tableKinds = {"queue", "telemetry"};
/// What a broker can be.
constexpr std::array<Names, 2> brokerKinds = {"queue", "bus"};
/// What memory can be: all of them.
constexpr std::array<Names, 7> everyKind = {"store", "queue", "bus", "files", "cache", "model", "telemetry"};

/// Of a part of a store.
constexpr std::array<Names, 1> inKeys = {"in"};
/// Of a SQLite file.
constexpr std::array<Names, 1> sqliteKeys = {"copyTo"};
/// Of a PostgreSQL: a provider's, or the one at an address, with the secrets that are its password and the key the
/// server signs with.
constexpr std::array<Names, 7> postgresKeys = {"product", "size", "copies", "url", "password", "signing", "schema"};
/// Of a bucket.
constexpr std::array<Names, 3> bucketKeys = {"product", "bucket", "url"};
/// Of a model.
constexpr std::array<Names, 4> modelKeys = {"product", "on", "url", "name"};
/// Of a collector.
constexpr std::array<Names, 2> otlpKeys = {"product", "to"};
/// Of a broker over AMQP.
constexpr std::array<Names, 3> amqpKeys = {"product", "url", "sessions"};
/// Of a server reached at an address.
constexpr std::array<Names, 2> serverKeys = {"product", "url"};

/// AMQP keeps an order only within a session. @param promise The promise. @param is Its options. @return Why not.
std::string_view amqpBreaks(std::string_view promise, const json& is) {
	if(promise == "orderBy" && !is.value("sessions", false))
		return "keeps no order without its sessions: say :sessions true";
	return "";
}
/// A topic of Kafka's keeps its order within a key, and never drops a repeat. @param promise The promise.
/// @return Why it can't keep it.
std::string_view kafkaBreaks(std::string_view promise, const json& /*is*/) {
	return promise == "dedupe" || promise == "delay" ? "hands every message over as soon as it can, repeats too" : "";
}

/// Whether this build has what speaks to a PostgreSQL (AFFRESCOUI_POSTGRES).
#ifdef AFFRESCOUI_WITH_POSTGRES
constexpr bool speaksPostgres = true;
#else
constexpr bool speaksPostgres = false;
#endif

/// The products.
constexpr std::array products = {
    Product{"sqlite", "a SQLite file", storeKind, sqliteKeys, Takes::Text, true},
    Product{"postgres", "a PostgreSQL", storeKind, postgresKeys, Takes::Nothing, speaksPostgres},
    Product{"table", "a table in the store", tableKinds, inKeys, Takes::Nothing, true},
    Product{"journal", "the journal of the store", busKind, inKeys, Takes::Nothing, true},
    Product{"folder", "a folder", filesKind, {}, Takes::Text, true},
    Product{"s3", "a bucket, through the S3 API", filesKind, bucketKeys},
    Product{"memory", "memory", everyKind, {}, Takes::Nothing, true},
    Product{"answers", "answers written down beforehand", modelKind, {}, Takes::Maybe, true},
    Product{"model", "a model", modelKind, modelKeys, Takes::Nothing, true},
    Product{"otlp", "a collector, over OTLP", telemetryKind, otlpKeys, Takes::Nothing, true},
    Product{"amqp", "a broker, over AMQP", brokerKinds, amqpKeys, Takes::Nothing, false, amqpBreaks},
    Product{"kafka", "a broker, over Kafka's protocol", busKind, serverKeys, Takes::Nothing, false, kafkaBreaks},
    Product{"redis", "a cache, over the Redis protocol", cacheKind, serverKeys},
};

} // namespace

const Adapter* adapterFor(std::string_view provider) noexcept {
	return provider == awsAdapter().name() ? &awsAdapter() : nullptr;
}

const Adapter* writerFor(const Infrastructure& infrastructure) {
	if(!infrastructure.provider().empty()) return adapterFor(infrastructure.provider());
	// Containers mount what they keep, and their secrets, at paths of their own; a laptop's files are beside the app
	const Resource* store = nullptr;
	for(const Resource& one : infrastructure.resources())
		if(one.kind == "store") store = &one;
	const bool isMounted = infrastructure.document().value("secrets", json::object()).value("type", "") == "files";
	const bool inContainer =
	    store && (store->is.value("value", "").starts_with('/') || (store->product == "postgres" && isMounted));
	return inContainer ? &composeAdapter() : nullptr;
}

std::string adaptersThere() { return std::string(awsAdapter().name()); }

const Product* productFor(std::string_view word, const Adapter* adapter) noexcept {
	// NOLINTNEXTLINE(readability-qualified-auto): an iterator, which only some libraries make a pointer
	if(const auto found = std::ranges::find(products, word, &Product::word); found != products.end()) return &*found;
	if(!adapter) return nullptr;
	const std::span<const Product> own = adapter->products();
	const auto found = std::ranges::find(own, word, &Product::word);
	return found == own.end() ? nullptr : &*found;
}

std::string builtInFor(std::string_view kind) {
	std::string words;
	for(const Product& product : products)
		if(product.builtIn && std::ranges::contains(product.kinds, kind))
			words += std::string(words.empty() ? "" : ", ").append(product.word);
	return words;
}

} // namespace affresco::infrastructure
