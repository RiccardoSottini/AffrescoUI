#pragma once

/// @file
/// The example's infrastructures, and one written in a test, on the example's server.

#include "Osteria.hpp"

#include <affresco/infrastructure/Infrastructure.hpp>

#include <string>
#include <utility>
#include <vector>

namespace affresco::infrastructure::test {

/// An infrastructure's file in the example. @param name `aws`. @return It.
inline std::string fileOf(const std::string& name) {
	return std::string(AFFRESCOUI_EXAMPLES) + "/osteria/infrastructure/" + name + ".infrastructure.lisp";
}
/// One of the example's, on its server. @param name `aws`. @return It.
inline Infrastructure example(const std::string& name) {
	return Infrastructure(readInfrastructure(fileOf(name)), *server::test::osteria());
}
/// The example's laptop with some of its definitions replaced, added, or taken out by an empty text.
/// @param changes Names and texts. @param name The infrastructure to start from. @return Its source.
inline json changed(const std::vector<std::pair<std::string, std::string>>& changes,
                    const std::string& name = "laptop") {
	json source = readInfrastructure(fileOf(name));
	json& file = source["program"][name + ".infrastructure.lisp"];
	for(const auto& [definition, text] : changes) {
		if(text.empty()) file.erase(definition);
		else file[definition] = text;
	}
	return source;
}
/// Why a source is refused. @param source It. @return Every error, a line each; "" if it isn't.
inline std::string refusal(const json& source) {
	try {
		(void)Infrastructure(source, *server::test::osteria());
	} catch(const ProgramError& error) {
		return error.what();
	}
	return "";
}

} // namespace affresco::infrastructure::test
