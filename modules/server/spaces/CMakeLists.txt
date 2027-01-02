# server spaces: people's own programs beside a server's, which run as them and never as more (README.md, RFC 0009 section 11)
affrescoui_module(spaces
	src/Adopting.cpp
	src/Asked.cpp
	src/Kept.cpp
	src/Space.cpp
	src/Spaces.cpp
	src/Text.cpp)
target_link_libraries(affrescoui_spaces PUBLIC affrescoui::core affrescoui::server_core
	PRIVATE affrescoui::data affrescoui::server_work)
