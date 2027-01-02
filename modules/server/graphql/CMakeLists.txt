# graphql: a server program as GraphQL: its schema for a role, documents read, checked and answered (README.md, RFC 0009)
affrescoui_module(graphql
	src/Cost.cpp
	src/Error.cpp
	src/Execution.cpp
	src/Graphql.cpp
	src/Introspection.cpp
	src/Lexer.cpp
	src/Library.cpp
	src/Merging.cpp
	src/Moments.cpp
	src/Names.cpp
	src/Parser.cpp
	src/Planner.cpp
	src/Print.cpp
	src/Schema.cpp
	src/SqliteLedger.cpp
	src/Subscription.cpp
	src/Taking.cpp
	src/Uses.cpp
	src/Validation.cpp
	src/ValueCheck.cpp
	src/Way.cpp
	src/Wire.cpp)
target_link_libraries(affrescoui_graphql PUBLIC affrescoui::core affrescoui::server_core affrescoui::contract affrescoui::api
	affrescoui::http PRIVATE affrescoui::data)
