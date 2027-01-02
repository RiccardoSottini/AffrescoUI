# The server side's tests, and those of the shared modules a server stands on: one doctest program that links only the
# modules it tests, and never the renderer. Every .cpp here is a test file: the glob picks a new one up.
FetchContent_Declare(doctest URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
	URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70 SOURCE_SUBDIR doctest)
FetchContent_MakeAvailable(doctest)

file(GLOB affrescoui_server_test_files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
add_executable(affrescoui_server_tests ${affrescoui_server_test_files})
target_include_directories(affrescoui_server_tests SYSTEM PRIVATE ${doctest_SOURCE_DIR})
target_compile_definitions(affrescoui_server_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS
	AFFRESCOUI_EXAMPLES="${PROJECT_SOURCE_DIR}/examples")
target_compile_options(affrescoui_server_tests PRIVATE ${AFFRESCOUI_WARNINGS})
set_target_properties(affrescoui_server_tests PROPERTIES CXX_EXTENSIONS OFF
	RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::server_core) # a server on the example's program
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::telemetry) # telemetry_*.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::data) # telemetry_table.cpp: a table in a real store
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::contract) # contract_*.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::api) # api_*.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::conform) # conform.cpp: tests/exchanges
target_compile_definitions(affrescoui_server_tests PRIVATE AFFRESCOUI_EXCHANGES="${PROJECT_SOURCE_DIR}/tests/exchanges")
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::server_work) # work_*.cpp
# http_*.cpp: the listener, its private headers, and net's sockets for the tests' own client
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::http affrescoui::net)
target_include_directories(affrescoui_server_tests PRIVATE $<TARGET_PROPERTY:affrescoui_http,SOURCE_DIR>/src
	$<TARGET_PROPERTY:affrescoui_net,SOURCE_DIR>/src)
add_test(NAME server COMMAND affrescoui_server_tests WORKING_DIRECTORY ${PROJECT_BINARY_DIR})
