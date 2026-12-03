/// @file
/// @brief The system's secret store refuses a service or key it can't name, without reaching the store: a test must
/// not touch the person's Keychain.

#include <affresco/net/SignIn.hpp>

#include <doctest/doctest.h>

#ifdef __APPLE__
TEST_CASE("secret store: a service that isn't UTF-8 fails every call, before the Keychain") {
	// Its name can't become a CFString, so each call fails before it builds a query: nothing reaches the Keychain.
	const auto store = affresco::net::systemSecretStore("affrescoui-tests-\xff");
	REQUIRE(store != nullptr);
	CHECK_FALSE(store->write("affrescoui/test/a", "secret"));
	CHECK_FALSE(store->read("affrescoui/test/a").has_value());
	store->erase("affrescoui/test/a");
}
#endif
