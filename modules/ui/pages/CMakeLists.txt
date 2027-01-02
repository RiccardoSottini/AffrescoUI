# pages: an app over the web, as pages: the app runs here for each visitor, and their browser shows elements (RFC 0008).
# It listens on nothing and knows nothing of modules/server: apps/server joins it to the listener. The page's scripts
# and sheets (web/) are built in
set(affrescoui_web_assets)
foreach(asset "view.css viewSheet" "view.js viewScript" "live.js liveScript" "live.css liveSheet")
	string(REPLACE " " ";" asset ${asset})
	list(GET asset 0 file)
	list(GET asset 1 function)
	set(source ${CMAKE_CURRENT_BINARY_DIR}/${function}.cpp)
	add_custom_command(OUTPUT ${source}
		COMMAND ${CMAKE_COMMAND} -DINPUT=${PROJECT_SOURCE_DIR}/web/${file} -DOUTPUT=${source}
			-DFUNCTION=affresco::pages::assets::${function} -P ${PROJECT_SOURCE_DIR}/tools/affrescoui/Embed.cmake
		DEPENDS ${PROJECT_SOURCE_DIR}/web/${file} ${PROJECT_SOURCE_DIR}/tools/affrescoui/Embed.cmake
		COMMENT "Embedding web/${file} in the pages")
	list(APPEND affrescoui_web_assets ${source})
endforeach()

affrescoui_module(pages src/AppPages.cpp src/AppSession.cpp src/EngineFiles.cpp src/FirstPage.cpp src/LivePage.cpp
	src/PageEngine.cpp src/PageFonts.cpp src/PageMessage.cpp src/PageRequest.cpp src/StillPage.cpp src/WebFiles.cpp
	${affrescoui_web_assets})
set_target_properties(affrescoui_pages PROPERTIES EXCLUDE_FROM_ALL ON) # built where something uses it
# The render module's fonts, the net module's random bytes and the imaging module's deflate are theirs
target_include_directories(affrescoui_pages PRIVATE $<TARGET_PROPERTY:affrescoui_render,SOURCE_DIR>/src
	$<TARGET_PROPERTY:affrescoui_net,SOURCE_DIR>/src $<TARGET_PROPERTY:affrescoui_imaging,SOURCE_DIR>/src)
target_link_libraries(affrescoui_pages PUBLIC affrescoui affrescoui::html affrescoui::net PRIVATE affrescoui::imaging)
