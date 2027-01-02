# live: the live binding: the six verbs as one JSON object per message over a WebSocket (README.md, RFC 0009 section 5)
affrescoui_module(live
	src/Binding.cpp
	src/Connection.cpp
	src/Reading.cpp
	src/Writing.cpp)
target_link_libraries(affrescoui_live PUBLIC affrescoui::core affrescoui::server_core affrescoui::http affrescoui::signin)
