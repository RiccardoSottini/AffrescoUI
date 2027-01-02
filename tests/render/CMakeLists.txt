# The rendering check (README.md): affrescoui_render_runner plays the scenarios in scenarios/*.json with the automation
# module and compares every picture with its golden image; check.py runs it. The runner is built next to the other
# programs, where check.py looks.
# It grants Forge's workspace (examples/forge/json/app.json) with forge/folder (a small fixed folder) open, a shell and git,
# and trusts the example catalogue's publisher.
cmake_language(DEFER CALL affrescoui_hide_test_windows) # AFFRESCOUI_HIDDEN=1 for its tests
set(forge_dir ${PROJECT_SOURCE_DIR}/examples/forge/json)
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
	# Each example's Lisp version draws its first frame exactly as its JSON version (parity.py): a few seconds
	if(AFFRESCOUI_BUILD_EXAMPLES)
		add_test(NAME lisp_parity COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/parity.py --build
		         ${PROJECT_BINARY_DIR} WORKING_DIRECTORY ${PROJECT_BINARY_DIR})
	endif()
endif()

# The host's own windows in Lisp (lisp/*.json) draw as their JSON versions, pixel for pixel: each scenario has the name
# of its JSON version's in scenarios/, which records its pictures in the build folder first (the golden images are
# git-ignored, and the rendering check records them only later), and the Lisp one is compared with them
file(GLOB affrescoui_lisp_twins CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/lisp/*.json)
foreach(file IN LISTS affrescoui_lisp_twins)
	cmake_path(GET file STEM name)
	set(pictures ${PROJECT_BINARY_DIR}/render-check-lisp/${name})
	file(MAKE_DIRECTORY ${pictures}/json ${pictures}/lisp ${pictures}/out)
	add_test(NAME scenarios/host/json/${name} COMMAND affrescoui_render_runner --goldens ${pictures}/json --update --out
	         ${pictures}/out ${CMAKE_CURRENT_SOURCE_DIR}/scenarios/${name}.json)
	set_tests_properties(scenarios/host/json/${name} PROPERTIES FIXTURES_SETUP host-${name})
	add_test(NAME scenarios/host/lisp/${name} COMMAND affrescoui_render_runner --goldens ${pictures}/json --out
	         ${pictures}/lisp ${file})
	set_tests_properties(scenarios/host/lisp/${name} PROPERTIES FIXTURES_REQUIRED host-${name})
endforeach()

# The templates' own scenarios (in their folders, examples/templates.lisp), Forge's, Modello's, Sinopia's and Tempera's: what each one
# does, checked headless, without a window or golden images; and the rendering check's screens'
# (screens/): where layout, images, icons and partial redraws put each node, held while they get faster.
# An app written as a Lisp program has its JSON version beside it: its scenarios are played on both. A scenarios file is
# <name>.scenario.lisp, or <name>.scenarios.json where that one isn't there
affrescoui_template_folders(template_folders)
list(APPEND template_folders modello/lisp sinopia/lisp tempera/lisp)
set(scenario_folders)
foreach(folder IN LISTS template_folders)
	list(APPEND scenario_folders ${folder})
	string(REGEX REPLACE "/lisp$" "/json" spelled "${folder}")
	if(NOT spelled STREQUAL folder AND IS_DIRECTORY ${PROJECT_SOURCE_DIR}/examples/${spelled})
		list(APPEND scenario_folders ${spelled})
	endif()
endforeach()
# The Lisp folders whose JSON twin is played on its own (Forge's is forge_dir) or by an end-to-end test
# (Arcadia's and Orrery's): their scenarios are played here too. Forge's Lisp catalogue is the same as its JSON one, so
# the runner's grants (forge_dir's catalogue, a fresh copy of forge/folder per scenario) serve both, and no folder is
# written to.
list(APPEND scenario_folders forge/lisp arcadia/lisp orrery/lisp player/json player/lisp)
list(TRANSFORM scenario_folders PREPEND ${PROJECT_SOURCE_DIR}/examples/ OUTPUT_VARIABLE template_globs)
list(APPEND template_globs ${forge_dir} ${CMAKE_CURRENT_SOURCE_DIR}/screens)
set(lisp_globs ${template_globs})
list(TRANSFORM lisp_globs APPEND /*.scenario.lisp)
list(TRANSFORM template_globs APPEND /*.scenarios.json)
file(GLOB AFFRESCOUI_TEMPLATE_SCENARIOS CONFIGURE_DEPENDS ${template_globs} ${lisp_globs})
foreach(file IN LISTS AFFRESCOUI_TEMPLATE_SCENARIOS) # the Lisp one of two
	string(REGEX REPLACE "\\.scenario\\.lisp$" ".scenarios.json" json_twin "${file}")
	if(NOT json_twin STREQUAL file)
		list(REMOVE_ITEM AFFRESCOUI_TEMPLATE_SCENARIOS ${json_twin})
	endif()
endforeach()
if(AFFRESCOUI_TEMPLATE_SCENARIOS)
	# Their captures (pictures they take for the gallery, not compared) go to the build folder
	file(MAKE_DIRECTORY ${PROJECT_BINARY_DIR}/scenario-captures)
	# A test per file (scenarios/<folder>/<name>, or scenarios/<folder>/lisp/<name> for a program's lisp folder beside
	# its JSON, all matched by ctest -R scenarios), so ctest --parallel spreads them: under the sanitizers, one after
	# another, they take longer than a test and the job may run
	foreach(file IN LISTS AFFRESCOUI_TEMPLATE_SCENARIOS)
		cmake_path(GET file PARENT_PATH folder)
		cmake_path(GET folder FILENAME name)
		set(notation "")
		if(name STREQUAL "json" OR name STREQUAL "lisp") # an example's source folder: named after the example
			if(name STREQUAL "lisp" AND IS_DIRECTORY ${folder}/../json)
				set(notation lisp/)
			endif()
			cmake_path(GET folder PARENT_PATH folder)
		endif()
		cmake_path(GET folder FILENAME folder)
		string(REGEX REPLACE "\\.scenario(s\\.json|\\.lisp)$" "" name "${file}")
		cmake_path(GET name FILENAME name)
		add_test(NAME scenarios/${folder}/${notation}${name} COMMAND affrescoui_render_runner --out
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
