# server evidence: how strong the case for a server program is, and for a change to it (README.md, RFC 0009 section 10.5)
add_library(affrescoui_evidence
	src/App.cpp
	src/CasePieces.cpp
	src/Evidence.cpp
	src/Ground.cpp
	src/Lives.cpp
	src/Reads.cpp
	src/Recorder.cpp
	src/ReplayPiece.cpp
	src/Runs.cpp
	src/StatesPiece.cpp
	src/Values.cpp
	src/Walk.cpp)
add_library(affrescoui::evidence ALIAS affrescoui_evidence)
target_include_directories(affrescoui_evidence PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(affrescoui_evidence PUBLIC cxx_std_23)
set_target_properties(affrescoui_evidence PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(affrescoui_evidence PRIVATE ${AFFRESCOUI_WARNINGS})
target_link_libraries(affrescoui_evidence PUBLIC affrescoui::server_core affrescoui::data nlohmann_json::nlohmann_json
	PRIVATE affrescoui::server_work affrescoui::notation)
