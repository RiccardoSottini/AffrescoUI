# Clients against a server that is really there: Osteria's two, in hidden windows, and `affrescoui serve`. POSIX: the
# server is stopped by a signal. Needs a window, as the window tests do.
add_executable(affrescoui_osteria_clients osteria.cpp)
target_link_libraries(affrescoui_osteria_clients PRIVATE affrescoui::affrescoui)
target_compile_definitions(affrescoui_osteria_clients PRIVATE AFFRESCOUI_OSTERIA="${PROJECT_SOURCE_DIR}/examples/osteria")
target_compile_options(affrescoui_osteria_clients PRIVATE ${AFFRESCOUI_WARNINGS})
set_target_properties(affrescoui_osteria_clients PROPERTIES CXX_EXTENSIONS OFF
	RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
add_test(NAME osteria_clients COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/osteria.py
	$<TARGET_FILE:affrescoui_serve> $<TARGET_FILE:affrescoui_osteria_clients>)
