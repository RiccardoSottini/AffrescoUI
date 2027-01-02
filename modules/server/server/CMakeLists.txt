# server: a server written in Lisp: its document, its definitions checked, and its runtime (README.md, RFC 0009)
add_library(affrescoui_server_core
	src/Access.cpp
	src/Answer.cpp
	src/Asking.cpp
	src/Builder.cpp
	src/Cases.cpp
	src/Check.cpp
	src/CheckCode.cpp
	src/Conditions.cpp
	src/DeepThread.cpp
	src/Environment.cpp
	src/Forms.cpp
	src/Grants.cpp
	src/Home.cpp
	src/Host.cpp
	src/Moments.cpp
	src/Names.cpp
	src/Older.cpp
	src/Own.cpp
	src/Pacing.cpp
	src/Program.cpp
	src/Reach.cpp
	src/Reading.cpp
	src/Records.cpp
	src/Running.cpp
	src/Schedule.cpp
	src/Server.cpp
	src/Typing.cpp
	src/Watched.cpp
	src/Watching.cpp
	src/Words.cpp
	src/Zones.cpp)
add_library(affrescoui::server_core ALIAS affrescoui_server_core)
target_include_directories(affrescoui_server_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(affrescoui_server_core PUBLIC cxx_std_23)
set_target_properties(affrescoui_server_core PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(affrescoui_server_core PRIVATE ${AFFRESCOUI_WARNINGS})
target_link_libraries(affrescoui_server_core PUBLIC affrescoui::core affrescoui::lisp affrescoui::data affrescoui::telemetry
	nlohmann_json::nlohmann_json PRIVATE affrescoui::notation)
find_package(Threads REQUIRED)
target_link_libraries(affrescoui_server_core PRIVATE Threads::Threads) # Home.cpp, DeepThread.cpp
