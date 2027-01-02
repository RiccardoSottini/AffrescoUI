/// @file
/// The example server's program (Osteria.hpp).

#include "Osteria.hpp"

#include <affresco/server/Reading.hpp>

namespace affresco::server::test {

std::shared_ptr<const Program> osteria() {
	static const std::shared_ptr<const Program> program = std::make_shared<const Program>(
	    readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp"), "c1");
	return program;
}

} // namespace affresco::server::test
