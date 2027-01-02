/// @file
/// Fuzzes the reader of contracts (modules/server/contract): a file a client was given, from a server it doesn't know.
///
/// It is refused with DocumentError only. What is read is written, reads back as it was, describes itself as OpenAPI,
/// and is the same as itself when compared.

#include "Fuzz.hpp"

#include <affresco/contract/Compare.hpp>
#include <affresco/contract/OpenApi.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace contract = affresco::contract;

/// Reads one input as a contract's file. @param data The bytes. @param size How many. @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view text(reinterpret_cast<const char*>(data), size);
	try {
		const contract::Contract made = contract::read(text);
		if(contract::read(contract::write(made)) != made) affresco::fuzz::broken("a contract reads back as it was");
		if(contract::compare(made, made).change != contract::Change::Same)
			affresco::fuzz::broken("a contract is the same as itself");
		(void)contract::writeOpenApi(made);
	} catch(const affresco::DocumentError&) {
		return 0;
	}
	return 0;
}
