# server work: queues, jobs, workflows and events, and the calls to other systems (README.md, RFC 0009 section 3.7)
add_library(affrescoui_server_work
	src/CloudEvent.cpp
	src/Connections.cpp
	src/Exchanges.cpp
	src/Names.cpp
	src/Performing.cpp
	src/WorkCases.cpp
	src/Works.cpp)
add_library(affrescoui::server_work ALIAS affrescoui_server_work)
target_include_directories(affrescoui_server_work PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(affrescoui_server_work PUBLIC cxx_std_23)
set_target_properties(affrescoui_server_work PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(affrescoui_server_work PRIVATE ${AFFRESCOUI_WARNINGS})
target_link_libraries(affrescoui_server_work PUBLIC affrescoui::server_core affrescoui::data affrescoui::telemetry
	nlohmann_json::nlohmann_json PRIVATE affrescoui::net affrescoui::notation)
