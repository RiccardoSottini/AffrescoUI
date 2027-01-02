# http: the listener. HTTP/1.1, WebSockets and server-sent events for declared routes. Knows core and net only: not the
# language, not the data, not the renderer
affrescoui_module(http
	# Bytes in, requests out; and the other way
	src/Answer.cpp
	src/RequestReader.cpp
	src/Text.cpp
	# Who may ask what
	src/Gate.cpp
	src/Router.cpp
	# The loop, its threads and its sockets
	src/Live.cpp
	src/Loop.cpp
	src/Poller.cpp
	src/Pool.cpp
	src/Requests.cpp
	src/SocketChannel.cpp
	src/Sockets.cpp)
find_package(Threads REQUIRED)
target_link_libraries(affrescoui_http PUBLIC affrescoui::core PRIVATE affrescoui::net Threads::Threads)
if(WIN32)
	target_link_libraries(affrescoui_http PRIVATE ws2_32) # Winsock
	target_compile_definitions(affrescoui_http PRIVATE NOMINMAX)
endif()
