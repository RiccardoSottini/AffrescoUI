/// @file
/// Fuzzes the readers of grants (modules/server/signin/Grant.hpp, modules/server/server/Grants.hpp): the record that is
/// kept, what somebody asks to hand on, and the form a person writes. The first byte picks which.
///
/// Each is refused with DocumentError only. A record that is read is written as it was and is within its bounds, one
/// changed anywhere has another signature, and what is asked for says nothing about whom it signs in.

#include "Fuzz.hpp"

#include <affresco/signin/Grant.hpp>
#include <affresco/server/Grants.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

using affresco::fuzz::broken;
using affresco::signin::Grant;
using affresco::signin::GrantLimits;

/// Checks that a grant is within its bounds, and that its condition can be judged. @param grant It.
void bounded(const Grant& grant) {
	if(grant.to.size() > GrantLimits::name || grant.note.size() > GrantLimits::note) broken("a text is too long");
	if(grant.roles.size() > GrantLimits::roles || (grant.may && grant.may->size() > GrantLimits::may))
		broken("a list is too long");
	if(grant.runs < 0 || grant.runs > GrantLimits::runs || grant.until < 0) broken("a number is out of its bounds");
}

/// Reads a record as the vault keeps it. @param text It.
void record(std::string_view text) {
	const Grant grant = affresco::signin::readRecord(text, "signature");
	bounded(grant);
	const affresco::json written = recordOf(grant);
	const Grant again = affresco::signin::readRecord(written.dump(), "signature");
	if(recordOf(again) != written) broken("a record isn't read back as it was written");
	Grant changed = grant;
	changed.until += 1;
	if(signatureOf(changed, "", "key") == signatureOf(grant, "", "key"))
		broken("a changed grant has its old signature");
	if(signatureOf(grant, "parent", "key") == signatureOf(grant, "", "key")) broken("its chain isn't signed");
}

/// Reads what is asked for. @param asked It.
void asking(const affresco::json& asked) {
	const Grant grant = affresco::signin::askedFor(asked);
	bounded(grant);
	if(grant.to.empty()) broken("it is for nobody");
	if(!grant.id.empty() || !grant.names.empty() || !grant.parent.empty() || !grant.by.empty() || !grant.way.empty())
		broken("somebody said whom their grant signs in");
	if(!grant.when.empty()) {
		const affresco::server::Condition when = affresco::server::readCondition(grant.when);
		if(!when.small()) broken("a grant holds code");
	}
}

} // namespace

/// libFuzzer's entry point.
/// @param data The input. @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	if(size == 0) return 0;
	const std::string_view text = affresco::fuzz::text(data + 1, size - 1);
	try {
		if(data[0] % 3 == 0) record(text);
		else if(data[0] % 3 == 1) asking(affresco::parseUntrusted(text));
		else asking(affresco::server::readGrantForm(text));
	} catch(const affresco::DocumentError&) {
		return 0; // refused, with what is wrong
	} catch(const affresco::json::parse_error&) {
		return 0; // parseUntrusted()'s
	}
	return 0;
}
