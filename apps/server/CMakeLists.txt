# An app over the web (README.md): modules/ui/pages joined to the listener, modules/server/http. The one place that knows
# both; what affrescoui_server and the unit tests share
add_library(affrescoui_app_server STATIC EXCLUDE_FROM_ALL AppServer.cpp)
target_include_directories(affrescoui_app_server PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(affrescoui_app_server PUBLIC affrescoui::pages affrescoui::http)
target_compile_options(affrescoui_app_server PRIVATE ${AFFRESCOUI_WARNINGS})
set_target_properties(affrescoui_app_server PROPERTIES CXX_EXTENSIONS OFF)
