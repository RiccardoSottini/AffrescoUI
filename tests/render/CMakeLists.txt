# The rendering check (README.md): affrescoui_render_runner plays the scenarios in scenarios/*.json with the automation
# module and compares every picture with its golden image; check.py runs it. The runner is built next to the other
# programs, where check.py looks.
# It grants Forge's workspace (examples/forge/lisp/app.lisp) with forge/folder (a small fixed folder) open, a shell and git,
# and trusts the example catalogue's publisher.
cmake_language(DEFER CALL affrescoui_hide_test_windows) # AFFRESCOUI_HIDDEN=1 for its tests
set(forge_dir ${PROJECT_SOURCE_DIR}/examples/forge/lisp)
# The host's lens chooser (apps/ui/launcher/Lenses.cpp) and Sculpt (apps/ui/launcher/Sculpt.cpp, with no portals) are attached to
# each window, as the host does, and its Toolbox with Style (Toolbox.cpp and what it calls) where a scenario asks for
# them
add_executable(affrescoui_render_runner runner.cpp ${CMAKE_CURRENT_SOURCE_DIR}/surfaces/Surfaces.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Lenses.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/PersonFiles.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Forms.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Portals.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Sculpt.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Style.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Toolbox.cpp)
# surfaces/Surfaces.hpp here, Lenses.hpp in apps/ui/launcher
target_include_directories(affrescoui_render_runner PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/apps/ui/launcher)
# The example surfaces, and a failing one, draw with OpenGL (surfaces.json)
target_include_directories(affrescoui_render_runner SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/external/glad/include)
target_compile_definitions(affrescoui_render_runner PRIVATE
	AFFRESCOUI_FORGE_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/forge/folder" AFFRESCOUI_FORGE_DIRECTORY="${forge_dir}")
target_link_libraries(affrescoui_render_runner PRIVATE affrescoui::automation)
target_compile_options(affrescoui_render_runner PRIVATE ${AFFRESCOUI_WARNINGS})
set_target_properties(affrescoui_render_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
	add_test(NAME rendering COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check.py --build ${PROJECT_BINARY_DIR}
	         WORKING_DIRECTORY ${PROJECT_BINARY_DIR})
endif()

# The templates' own scenarios (in their folders, examples/templates.lisp), Forge's, Modello's, Sinopia's and Tempera's: what each one
# does, checked headless, without a window or golden images; and the rendering check's screens'
# (screens/): where layout, images, icons and partial redraws put each node, held while they get faster.
affrescoui_template_folders(scenario_folders)
# Forge's scenarios use the runner's grants: its catalogue, and a fresh copy of forge/folder for each
list(APPEND scenario_folders modello/lisp sinopia/lisp tempera/lisp forge/lisp arcadia/lisp orrery/lisp player/lisp)
list(TRANSFORM scenario_folders PREPEND ${PROJECT_SOURCE_DIR}/examples/)
list(TRANSFORM scenario_folders APPEND /*.scenario.lisp)
file(GLOB AFFRESCOUI_TEMPLATE_SCENARIOS CONFIGURE_DEPENDS ${scenario_folders}
	${CMAKE_CURRENT_SOURCE_DIR}/screens/*.scenarios.json)
if(AFFRESCOUI_TEMPLATE_SCENARIOS)
	# Their captures (pictures they take for the gallery, not compared) go to the build folder
	file(MAKE_DIRECTORY ${PROJECT_BINARY_DIR}/scenario-captures)
	# A test per file (scenarios/<folder>/<name>, all matched by ctest -R scenarios), so ctest --parallel spreads them:
	# under the sanitizers, one after another, they take longer than a test and the job may run
	foreach(file IN LISTS AFFRESCOUI_TEMPLATE_SCENARIOS)
		cmake_path(GET file PARENT_PATH folder)
		cmake_path(GET folder FILENAME name)
		if(name STREQUAL "lisp") # an example's source folder: named after the example
			cmake_path(GET folder PARENT_PATH folder)
		endif()
		cmake_path(GET folder FILENAME folder)
		string(REGEX REPLACE "\\.scenario(s\\.json|\\.lisp)$" "" name "${file}")
		cmake_path(GET name FILENAME name)
		add_test(NAME scenarios/${folder}/${name} COMMAND affrescoui_render_runner --out
		         ${PROJECT_BINARY_DIR}/scenario-captures ${file})
	endforeach()
	# A Lisp scenario test that failed every time it was first played is listed in lisp-baseline.txt (its name first on
	# its line): it stays registered, is expected to fail (so it passes until its app is fixed, and fails when it starts
	# passing, to be taken off the list), and has the label lisp-baseline, so a run can leave it out (-LE lisp-baseline)
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/lisp-baseline.txt)
	file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/lisp-baseline.txt baseline REGEX "^scenarios/")
	foreach(line IN LISTS baseline)
		string(REGEX MATCH "^[^ \t]+" test "${line}")
		if(TEST ${test})
			set_tests_properties(${test} PROPERTIES WILL_FAIL TRUE LABELS lisp-baseline)
		else()
			message(WARNING "lisp-baseline.txt names ${test}, which is not a test")
		endif()
	endforeach()
endif()
