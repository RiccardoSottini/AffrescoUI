/// @file
/// Unit tests for the vcs module: a move or a copy that fails where it lands is refused with a hint, not thrown.

#include "Helpers.hpp"

#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <string>

using affresco::json;
using affresco::RevisionStatus;
using affresco::test::permissionsScreen;

// Before, the paths of a failed move were put in a list that nlohmann::json read as an object (every pair began with
// a string), and the hint read them as pairs: a json::type_error left submit(), and the host with it
TEST_CASE("vcs: a move or a copy past the end of a list is refused, not thrown") {
	const affresco::format::Rules rules;
	affresco::vcs::Repository repository(rules, permissionsScreen());

	for(const json& revision :
	    {json{{"author", "studio"},
	          {"patch", {{{"op", "move"}, {"from", "/root/children/1"}, {"path", "/root/children/99"}}}}},
	     json{{"author", "studio"},
	          {"patch", {{{"op", "copy"}, {"from", "/root/children/1"}, {"path", "/root/children/99"}}}}},
	     json{{"author", "studio"}, {"move", {{"#title", "#board/children/99"}}}}}) {
		CAPTURE(revision.dump());
		affresco::RevisionResult result;
		REQUIRE_NOTHROW(result = repository.submit(revision));
		CHECK(result.status == RevisionStatus::Rejected);
		CHECK(result.error.starts_with("AffrescoUI screen: revision."));
	}
	CHECK(repository.head().number == 0);
	CHECK(repository.document() == permissionsScreen());
}
