# The Toolbox sweep (README.md): sweep.py writes scenarios that choose every tool in every example app and point it at
# the app's parts; affrescoui_toolbox_runner plays them headless on windows that carry the host's Toolbox, as an app's
# window in the host does, and writes what each did for sweep.py to judge.
cmake_language(DEFER CALL affrescoui_hide_test_windows) # AFFRESCOUI_HIDDEN=1 for its tests
add_executable(affrescoui_toolbox_runner runner.cpp ${PROJECT_SOURCE_DIR}/tests/render/surfaces/Surfaces.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Draw.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Forms.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Lenses.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/PersonFiles.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Style.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Portals.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Sculpt.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Toolbox.cpp)
# surfaces/Surfaces.hpp in tests/render, the tools' headers in apps/ui/launcher
target_include_directories(affrescoui_toolbox_runner PRIVATE ${PROJECT_SOURCE_DIR}/tests/render
	${PROJECT_SOURCE_DIR}/apps/ui/launcher ${PROJECT_SOURCE_DIR}/apps/ui/shared)
target_include_directories(affrescoui_toolbox_runner SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/external/glad/include)
target_link_libraries(affrescoui_toolbox_runner PRIVATE affrescoui::automation)
target_compile_options(affrescoui_toolbox_runner PRIVATE ${AFFRESCOUI_WARNINGS})
set_target_properties(affrescoui_toolbox_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
	# Smoke mode: two apps, both notations, every tool; the invariants marked "must" hold (findings are reported)
	add_test(NAME toolbox_sweep COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/sweep.py --smoke --build
	         ${PROJECT_BINARY_DIR} --out ${PROJECT_BINARY_DIR}/toolbox-sweep WORKING_DIRECTORY ${PROJECT_BINARY_DIR})
	# 135 s on a busy 8-core Mac: twice the room of a 2-core runner's, beside the other tests
	set_tests_properties(toolbox_sweep PROPERTIES TIMEOUT 600)
endif()
