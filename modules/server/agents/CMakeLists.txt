# agents: a server program over the Model Context Protocol, for the agents people use (README.md, RFC 0009 section 6.3)
affrescoui_module(agents
	src/Agents.cpp
	src/Conversation.cpp
	src/Offer.cpp
	src/Reach.cpp
	src/Tools.cpp)
target_link_libraries(affrescoui_agents PUBLIC affrescoui::core affrescoui::http affrescoui::server_core
	PRIVATE affrescoui::ask affrescoui::contract affrescoui::mcp affrescoui::net)
