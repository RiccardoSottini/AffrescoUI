# remote: a server of the client-server standard, from its client's side: its contract, what the client uses of it, and
# the live connection (README.md). It draws nothing, and opens no socket but through core's Network
affrescoui_module(remote
	src/Calls.cpp
	src/Connection.cpp
	src/Contract.cpp
	src/Fit.cpp
	src/Messages.cpp
	src/Taking.cpp
	src/Uses.cpp)
target_include_directories(affrescoui_remote PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(affrescoui_remote PUBLIC affrescoui::core nlohmann_json::nlohmann_json)
