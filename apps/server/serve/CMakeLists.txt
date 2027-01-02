# A server written in Lisp, served (apps/server/README.md): a library that joins the server side's modules, which the
# command-line tool has too, and a program of its own with no graphics
add_library(affrescoui_serving STATIC EXCLUDE_FROM_ALL AgentsPart.cpp AskingPart.cpp ChangingPart.cpp Clients.cpp
	Collector.cpp Commands.cpp HttpPart.cpp Infrastructure.cpp Neighbours.cpp ObjectivesPart.cpp OwnQueries.cpp Parts.cpp
	Serving.cpp SpacesPart.cpp TelemetryFile.cpp WorkPart.cpp)
target_include_directories(affrescoui_serving PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(affrescoui_serving PUBLIC affrescoui::infrastructure affrescoui::server_core affrescoui::signin
	affrescoui::live affrescoui::http affrescoui::server_work affrescoui::data affrescoui::telemetry affrescoui::ask
	affrescoui::evidence affrescoui::spaces PRIVATE affrescoui::api affrescoui::agents affrescoui::change affrescoui::graphql
	affrescoui::lisp affrescoui::net affrescoui::notation)
add_executable(affrescoui_serve main.cpp)
target_link_libraries(affrescoui_serve PRIVATE affrescoui_serving)
foreach(target affrescoui_serving affrescoui_serve)
	target_compile_features(${target} PRIVATE cxx_std_23)
	target_compile_options(${target} PRIVATE ${AFFRESCOUI_WARNINGS})
	set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
endforeach()
