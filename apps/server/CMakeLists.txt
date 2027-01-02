# The web side of the server (README.md, "An app over the web"): what affrescoui_server, `affrescoui site`, the unit
# tests and the fuzzers share. The page's scripts and sheets (web/) are built in.
set(affrescoui_web_assets)
foreach(asset "view.css viewSheet" "view.js viewScript" "live.js liveScript" "live.css liveSheet")
	string(REPLACE " " ";" asset ${asset})
	list(GET asset 0 file)
	list(GET asset 1 function)
	set(source ${CMAKE_CURRENT_BINARY_DIR}/${function}.cpp)
	add_custom_command(OUTPUT ${source}
		COMMAND ${CMAKE_COMMAND} -DINPUT=${PROJECT_SOURCE_DIR}/web/${file} -DOUTPUT=${source}
			-DFUNCTION=affresco::server::assets::${function} -P ${PROJECT_SOURCE_DIR}/tools/affrescoui/Embed.cmake
		DEPENDS ${PROJECT_SOURCE_DIR}/web/${file} ${PROJECT_SOURCE_DIR}/tools/affrescoui/Embed.cmake
		COMMENT "Embedding web/${file} in the server")
	list(APPEND affrescoui_web_assets ${source})
endforeach()

add_library(affrescoui_web_server STATIC EXCLUDE_FROM_ALL AppServer.cpp AppSession.cpp EngineFiles.cpp FirstPage.cpp HttpRequest.cpp
	LivePage.cpp PageEngine.cpp PageFonts.cpp PageMessage.cpp StillPage.cpp WebConnection.cpp WebFiles.cpp WebListener.cpp ${affrescoui_web_assets})
target_include_directories(affrescoui_web_server PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
	PRIVATE ${PROJECT_SOURCE_DIR}/apps/ui/shared ${PROJECT_SOURCE_DIR}/modules/ui/render/src
	# The net module's own sockets, frames and rates, and the imaging module's deflate
	PUBLIC ${PROJECT_SOURCE_DIR}/modules/shared/net/src PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/imaging/src)
target_link_libraries(affrescoui_web_server PUBLIC affrescoui affrescoui::html affrescoui::net
	PRIVATE affrescoui::imaging)
target_compile_options(affrescoui_web_server PRIVATE ${AFFRESCOUI_WARNINGS})
set_target_properties(affrescoui_web_server PROPERTIES CXX_EXTENSIONS OFF)
