# conform: recorded exchanges with a server, and playing them against one (README.md, RFC 0009 section 20)
affrescoui_module(conform
	src/Exchange.cpp
	src/NetworkWay.cpp
	src/Player.cpp)
target_link_libraries(affrescoui_conform PUBLIC affrescoui::core nlohmann_json::nlohmann_json)
