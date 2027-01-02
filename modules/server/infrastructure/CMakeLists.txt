# infrastructure: where a server runs, as a document checked against it (README.md, RFC 0009 section 12)
affrescoui_module(infrastructure
	src/Checks.cpp
	src/Conditions.cpp
	src/Conventions.cpp
	src/Database.cpp
	src/Durations.cpp
	src/Grants.cpp
	src/GitIndex.cpp
	src/Infrastructure.cpp
	src/Judging.cpp
	src/Map.cpp
	src/Plan.cpp
	src/Products.cpp
	src/Provided.cpp
	src/Reading.cpp
	src/ResourceChecks.cpp
	src/Secrets.cpp
	src/Values.cpp
	src/Words.cpp
	src/adapters/Aws.cpp
	src/adapters/AwsConfiguration.cpp
	src/adapters/AwsNetwork.cpp
	src/adapters/AwsProcesses.cpp
	src/adapters/AwsResources.cpp
	src/adapters/Command.cpp
	src/adapters/Compose.cpp)
target_link_libraries(affrescoui_infrastructure PUBLIC affrescoui::core affrescoui::server_core affrescoui::data
	nlohmann_json::nlohmann_json PRIVATE affrescoui::net affrescoui::notation affrescoui::lisp
	affrescoui::telemetry)
if(TARGET affrescoui_postgres) # AFFRESCOUI_POSTGRES: a store can be a PostgreSQL
	target_link_libraries(affrescoui_infrastructure PRIVATE affrescoui::postgres)
	target_compile_definitions(affrescoui_infrastructure PRIVATE AFFRESCOUI_WITH_POSTGRES)
endif()
