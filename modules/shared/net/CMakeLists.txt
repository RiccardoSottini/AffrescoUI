# net: the network (HTTP(S) requests, server-sent events and WebSocket connections over libcurl, and remote peers
# over WebSocket, RFC 0003)
affrescoui_module(net
	# The client, URLs, TCP sockets, rates by address and random bytes
	src/AddressRate.cpp
	src/Client.cpp
	src/PrivateAddress.cpp
	src/Random.cpp
	src/Tcp.cpp
	src/Url.cpp
	# devices/: the link with the person's other devices: its protocol (over Monocypher) and the device's end
	src/devices/DeviceAddress.cpp
	src/devices/DeviceLink.cpp
	src/devices/DeviceProtocol.cpp
	# http/: requests over libcurl, on the worker thread, and the streams they read
	src/http/Body.cpp
	src/http/Curl.cpp
	src/http/Http.cpp
	src/http/Streams.cpp
	src/http/Worker.cpp
	# oauth/: sign-in (OAuth 2 and OpenID Connect): the browser, the loopback redirect and the device flow
	src/oauth/LoopbackRedirect.cpp
	src/oauth/OAuth.cpp
	src/oauth/OAuthBrowser.cpp
	src/oauth/OAuthDevice.cpp
	src/oauth/OAuthSignIn.cpp
	src/oauth/OAuthTimer.cpp
	# peers/: remote peers over WebSocket (RFC 0003)
	src/peers/PeerConnection.cpp
	src/peers/PeerHandshake.cpp
	src/peers/RemotePeers.cpp
	# websocket/: WebSocket connections and their frames
	src/websocket/WebSocketClient.cpp
	src/websocket/WebSocketFrames.cpp)
if(EMSCRIPTEN) # the browser's fetch and WebSocket in place of libcurl (cmake/AffrescoUIWeb.cmake)
	affrescoui_web_net(affrescoui_net)
	target_sources(affrescoui_net PRIVATE src/nrepl/EditorServerWeb.cpp) # a page can't listen for an editor
	target_sources(affrescoui_net PRIVATE src/devices/DeviceServerWeb.cpp # nor for a device
		src/devices/DeviceSocketWeb.cpp) # the browser's WebSocket, with binary messages
else()
	# nrepl/: the editor server, so that an nREPL client evaluates into the running app: bencode and the wire, then
	# the protocol (the operations, sessions, the clients' own forms and the person's pairing)
	target_sources(affrescoui_net PRIVATE
		src/nrepl/Bencode.cpp
		src/nrepl/EditorConnection.cpp
		src/nrepl/EditorServer.cpp
		src/nrepl/ClientForms.cpp
		src/nrepl/EditorOps.cpp
		src/nrepl/EditorPeer.cpp
		src/nrepl/EditorSessions.cpp
		src/nrepl/Pairing.cpp)
	# The device server, and the device's socket over TCP
	target_sources(affrescoui_net PRIVATE
		src/devices/DeviceConnection.cpp
		src/devices/DeviceKeys.cpp
		src/devices/DeviceProbe.cpp
		src/devices/DeviceServer.cpp
		src/devices/DeviceSite.cpp
		src/devices/DeviceSocketTcp.cpp
		src/devices/LocalAddresses.cpp)
endif()
if(AFFRESCOUI_PHONE) # connections report that they are offline; the device link has its own sockets
	affrescoui_phone_net(affrescoui_net)
endif()
# Monocypher (cmake/AffrescoUISignatures.cmake), private to the device link. The format module compiles its own copy: a
# static archive's object is taken once, whichever module needs it first. Its warnings are not ours to fix
target_sources(affrescoui_net PRIVATE ${AFFRESCOUI_MONOCYPHER_DIR}/monocypher.c)
target_include_directories(affrescoui_net SYSTEM PRIVATE ${AFFRESCOUI_MONOCYPHER_DIR})
set_source_files_properties(${AFFRESCOUI_MONOCYPHER_DIR}/monocypher.c PROPERTIES
	COMPILE_OPTIONS $<IF:$<C_COMPILER_ID:MSVC>,/w,-w> SKIP_LINTING ON)
# nlohmann_json is public: SignIn.hpp includes core's Identity.hpp, whose json is nlohmann's
target_link_libraries(affrescoui_net PUBLIC affrescoui::core nlohmann_json::nlohmann_json PRIVATE CURL::libcurl)
# The system's secret store (SignIn's refresh tokens) and its random bytes
if(WIN32)
	target_sources(affrescoui_net PRIVATE src/secrets/SecretStoreWindows.cpp)
	target_link_libraries(affrescoui_net PRIVATE ws2_32 iphlpapi advapi32 bcrypt shell32) # Winsock, addresses, Credential
	# Manager, random
	# curl's headers bring in windows.h, whose min and max macros break std::min and std::max
	target_compile_definitions(affrescoui_net PRIVATE NOMINMAX)
elseif(APPLE) # macOS and iOS
	target_sources(affrescoui_net PRIVATE src/secrets/SecretStoreApple.cpp)
	target_link_libraries(affrescoui_net PRIVATE "-framework Security" "-framework CoreFoundation")
else()
	target_sources(affrescoui_net PRIVATE src/secrets/SecretStoreLinux.cpp)
	target_link_libraries(affrescoui_net PRIVATE ${CMAKE_DL_LIBS}) # libsecret, loaded at run time if installed
endif()
