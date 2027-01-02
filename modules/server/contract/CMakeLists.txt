# contract: what a server offers one role, as data: derived, written, read, compared, and as OpenAPI (README.md, RFC 0009)
affrescoui_module(contract
	src/Compare.cpp
	src/Contract.cpp
	src/Derive.cpp
	src/OpenApi.cpp
	src/Types.cpp)
target_link_libraries(affrescoui_contract PUBLIC affrescoui::core affrescoui::server_core nlohmann_json::nlohmann_json
	PRIVATE affrescoui::notation)
