# The server side's tests, and those of the shared modules a server stands on: one doctest program that links only the
# modules it tests, and never the renderer. Every .cpp here is of it: the glob picks a new one up.
FetchContent_Declare(doctest URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
	URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70 SOURCE_SUBDIR doctest)
FetchContent_MakeAvailable(doctest)

file(GLOB affrescoui_server_test_files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
add_executable(affrescoui_server_tests ${affrescoui_server_test_files})
target_include_directories(affrescoui_server_tests SYSTEM PRIVATE ${doctest_SOURCE_DIR})
target_compile_definitions(affrescoui_server_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS
	AFFRESCOUI_EXAMPLES="${PROJECT_SOURCE_DIR}/examples" AFFRESCOUI_RFCS="${PROJECT_SOURCE_DIR}/rfcs"
	AFFRESCOUI_TUTORIAL="${PROJECT_SOURCE_DIR}/website/tutorial/shopping") # tutorial.cpp
target_compile_options(affrescoui_server_tests PRIVATE ${AFFRESCOUI_WARNINGS})
if(MSVC) # infrastructure_plan.cpp reads a variable with std::getenv
	target_compile_definitions(affrescoui_server_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
set_target_properties(affrescoui_server_tests PROPERTIES CXX_EXTENSIONS OFF
	RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::server_core) # a server on the example's program
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::telemetry) # telemetry_*.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::data) # telemetry_table.cpp: a table in a real store
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::contract) # contract_*.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::change) # change_*.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::api) # api_*.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::graphql) # graphql_*.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::conform) # conform.cpp: tests/exchanges
target_compile_definitions(affrescoui_server_tests PRIVATE AFFRESCOUI_EXCHANGES="${PROJECT_SOURCE_DIR}/tests/exchanges")
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::server_work) # work_*.cpp
# evidence*.cpp: what a review is shown, and the private headers of the ground its walks run on
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::evidence)
target_include_directories(affrescoui_server_tests PRIVATE $<TARGET_PROPERTY:affrescoui_evidence,SOURCE_DIR>/src)
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::infrastructure) # infrastructure_*.cpp
target_include_directories(affrescoui_server_tests PRIVATE
	$<TARGET_PROPERTY:affrescoui_infrastructure,SOURCE_DIR>/src) # GitIndex.hpp
# http_*.cpp: the listener, its private headers, and net's sockets for the tests' own client
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::http affrescoui::net)
target_include_directories(affrescoui_server_tests PRIVATE $<TARGET_PROPERTY:affrescoui_http,SOURCE_DIR>/src
	$<TARGET_PROPERTY:affrescoui_net,SOURCE_DIR>/src)
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::signin affrescoui::live) # live_*.cpp, signin.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::ask affrescoui::agents affrescoui::mcp) # asking.cpp, agents.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui_serving) # live_served.cpp: a server, served
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::document affrescoui::vcs) # console.cpp, tutorial.cpp
target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::spaces)                 # spaces*.cpp
add_test(NAME server COMMAND affrescoui_server_tests WORKING_DIRECTORY ${PROJECT_BINARY_DIR})

# The same tests, and those of the record store, on a PostgreSQL: where AFFRESCOUI_TEST_POSTGRES names one (Stores.hpp)
if(TARGET affrescoui_postgres)
	target_sources(affrescoui_server_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit/data_migrations.cpp
		${PROJECT_SOURCE_DIR}/tests/unit/data_refresh.cpp ${PROJECT_SOURCE_DIR}/tests/unit/data_store.cpp)
	target_include_directories(affrescoui_server_tests PRIVATE $<TARGET_PROPERTY:affrescoui_postgres,SOURCE_DIR>/src
		$<TARGET_PROPERTY:affrescoui_vcs,SOURCE_DIR>/src) # HistoryFiles.hpp: Sha256.hpp
	target_compile_definitions(affrescoui_server_tests PRIVATE AFFRESCOUI_WITH_POSTGRES)
	target_link_libraries(affrescoui_server_tests PRIVATE affrescoui::postgres)
endif()

# The command itself, as anyone runs it: serves the example, orders, restarts it (POSIX: it is stopped by a signal)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND AND NOT WIN32)
	add_test(NAME serve_osteria COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/serve_osteria.py
		$<TARGET_FILE:affrescoui_serve>)
	# The same, killed at every step of its work; on AFFRESCOUI_TEST_POSTGRES where there is one
	add_test(NAME kill_osteria COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/kill_osteria.py
		$<TARGET_FILE:affrescoui_serve>)
	set_tests_properties(kill_osteria PROPERTIES TIMEOUT 600)
	add_dependencies(affrescoui_server_tests affrescoui_serve)
	if(AFFRESCOUI_BUILD_TOOLS) # every conformance file, against the address of a server that the command serves
		add_test(NAME conform_osteria COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/conform_osteria.py
			$<TARGET_FILE:affrescoui_cli>)
		# What it recorded while it was served, asked of the example again and of a change to it
		add_test(NAME evidence_osteria COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/evidence_osteria.py
			$<TARGET_FILE:affrescoui_cli>)
		# The website's server tutorial, followed: its files written, its commands run, its answers compared
		add_test(NAME server_tutorial COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tutorial.py
			$<TARGET_FILE:affrescoui_cli>)
	endif()
endif()
