# mcp: the Model Context Protocol (README.md here). A server any program can put tools, resources and prompts on, apart
# from its transport; and the bridge that gives an agent a running app over the host's sockets (affrescoui mcp).
# What the bridge offers, as data the website reads too: built in
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/tools.cpp
	COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tools.json -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/tools.cpp
		-DFUNCTION=affresco::mcp::embeddedTools -P ${PROJECT_SOURCE_DIR}/tools/affrescoui/Embed.cmake
	DEPENDS tools.json ${PROJECT_SOURCE_DIR}/tools/affrescoui/Embed.cmake
	VERBATIM)

affrescoui_module(mcp
	${CMAKE_CURRENT_BINARY_DIR}/tools.cpp
	src/protocol/Server.cpp  # what a server offers, its results, and the calls handlers answer
	src/protocol/Session.cpp # one client's conversation: messages in, messages out
	src/protocol/Stdio.cpp   # the stdio transport, and a thread per call
	src/bridge/Text.cpp       # text for an agent or the log, kept on its line
	src/bridge/HostLink.cpp   # the running app at the other end of its socket
	src/bridge/Replies.cpp    # what an agent is told of the host's replies
	src/bridge/AppCommands.cpp # the app's commands: listed, run and undone
	src/bridge/PointedAt.cpp  # what the person pointed at or drew, cleaned
	src/bridge/PickLines.cpp  # the same, told in lines
	src/bridge/Requests.cpp   # what people asked for, kept until it is answered
	src/bridge/Tools.cpp      # the tools that ask the host
	src/bridge/Files.cpp      # the tools that read files and run the affrescoui tool
	src/bridge/Bridge.cpp     # the server, its session and the link put together
	src/bridge/ScreenQueries.cpp) # the screen as an agent reads it, and the format guide by topic
target_link_libraries(affrescoui_mcp PUBLIC affrescoui::core nlohmann_json::nlohmann_json)
target_link_libraries(affrescoui_mcp PRIVATE affrescoui::channel)
