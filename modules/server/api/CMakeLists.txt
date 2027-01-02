# api: a server's queries, commands, topics and routes over HTTP, joined to the listener (README.md, RFC 0009 section 6.1)
affrescoui_module(api
	src/Api.cpp
	src/Binding.cpp
	src/OwnRoutes.cpp
	src/Reading.cpp
	src/Routes.cpp
	src/Streams.cpp
	src/Writing.cpp)
target_link_libraries(affrescoui_api PUBLIC affrescoui::core affrescoui::http affrescoui::server_core
	PRIVATE affrescoui::contract affrescoui::telemetry)
