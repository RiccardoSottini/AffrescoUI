# affrescoui: the command-line tool for screen files (README.md here). The target is affrescoui_cli, the program
# affrescoui (the library already has the target name affrescoui).
cmake_language(DEFER CALL affrescoui_hide_test_windows) # AFFRESCOUI_HIDDEN=1 for its tests

# The screen format's schema, built into the tool so that `check` works wherever it is installed
set(AFFRESCOUI_CLI_SCHEMA ${PROJECT_SOURCE_DIR}/schema/affrescoui-screen.schema.json)
set(AFFRESCOUI_CLI_SCHEMA_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/EmbeddedSchema.cpp)
add_custom_command(OUTPUT ${AFFRESCOUI_CLI_SCHEMA_SOURCE}
	COMMAND ${CMAKE_COMMAND} -DINPUT=${AFFRESCOUI_CLI_SCHEMA} -DOUTPUT=${AFFRESCOUI_CLI_SCHEMA_SOURCE}
		-DFUNCTION=affresco::cli::embeddedSchema -P ${CMAKE_CURRENT_SOURCE_DIR}/Embed.cmake
	DEPENDS ${AFFRESCOUI_CLI_SCHEMA} ${CMAKE_CURRENT_SOURCE_DIR}/Embed.cmake
	COMMENT "Embedding the screen schema in affrescoui")

# The entry point, the commands' shared helpers (Cli.hpp), the composition commands, JSON text and the schema checker
add_executable(affrescoui_cli main.cpp Cli.cpp ComposeCommand.cpp JsonText.cpp Schema.cpp ${AFFRESCOUI_CLI_SCHEMA_SOURCE}
	${PROJECT_SOURCE_DIR}/modules/ui/screen/src/Png.cpp) # the library's PNG encoder, which it keeps private
# commands/: one file per command, or per family of commands (main.cpp lists them)
target_sources(affrescoui_cli PRIVATE commands/CheckCommand.cpp commands/FormatCommands.cpp commands/WindowCommands.cpp commands/PageCommands.cpp
	commands/HistoryCommands.cpp commands/TestCommand.cpp commands/PolicyCommand.cpp commands/SchemaCommand.cpp
	commands/SignCommand.cpp commands/ImportCommand.cpp commands/MigrateCommand.cpp
	commands/ConvertCommand.cpp commands/StringsCommand.cpp commands/StringsReport.cpp commands/LispCommands.cpp
	commands/LispBindingCommand.cpp commands/SourceCommand.cpp commands/Shapes.cpp commands/ContractCommand.cpp
	commands/ServerFiles.cpp commands/InfrastructureCommands.cpp commands/EvidenceCommand.cpp)
if(NOT EMSCRIPTEN AND NOT AFFRESCOUI_PHONE) # an app as pages for any web server, which is a computer's
	target_sources(affrescoui_cli PRIVATE commands/SiteCommand.cpp commands/ConformCommand.cpp commands/ServeCommands.cpp)
	target_link_libraries(affrescoui_cli PRIVATE affrescoui::pages affrescoui::conform affrescoui::net
		affrescoui_serving)
	target_compile_definitions(affrescoui_cli PRIVATE AFFRESCOUI_EXCHANGES="${PROJECT_SOURCE_DIR}/tests/exchanges")
	target_include_directories(affrescoui_cli PRIVATE ${PROJECT_SOURCE_DIR}/apps/server) # MainLoop.hpp
	target_compile_definitions(affrescoui_cli PRIVATE AFFRESCOUI_CLI_SITE)
endif()
# `mcp`: an agent's connection to a running app, with the format guide built in
set(AFFRESCOUI_CLI_GUIDE_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/EmbeddedFormatGuide.cpp)
add_custom_command(OUTPUT ${AFFRESCOUI_CLI_GUIDE_SOURCE}
	COMMAND ${CMAKE_COMMAND} -DINPUT=${PROJECT_SOURCE_DIR}/SCREEN_FORMAT.md -DOUTPUT=${AFFRESCOUI_CLI_GUIDE_SOURCE}
		-DFUNCTION=affresco::cli::embeddedFormatGuide -P ${CMAKE_CURRENT_SOURCE_DIR}/Embed.cmake
	DEPENDS ${PROJECT_SOURCE_DIR}/SCREEN_FORMAT.md ${CMAKE_CURRENT_SOURCE_DIR}/Embed.cmake
	COMMENT "Embedding the format guide in affrescoui")
target_sources(affrescoui_cli PRIVATE commands/McpCommand.cpp ${AFFRESCOUI_CLI_GUIDE_SOURCE})
target_link_libraries(affrescoui_cli PRIVATE affrescoui::mcp affrescoui::services)
set_source_files_properties(commands/McpCommand.cpp PROPERTIES # apps/ui/shared/Assets.hpp names it
	COMPILE_DEFINITIONS AFFRESCOUI_EXAMPLES_ASSETS="${PROJECT_SOURCE_DIR}/examples")
target_sources(affrescoui_cli PRIVATE commands/PackageCommands.cpp commands/CatalogueCommand.cpp) # packages, the catalogue
# The host's lens chooser, attached to each window `test` plays on, as affrescoui_launcher attaches it
target_sources(affrescoui_cli PRIVATE ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Lenses.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/PersonFiles.cpp)
target_include_directories(affrescoui_cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}) # for commands/: Cli.hpp
set_target_properties(affrescoui_cli PROPERTIES OUTPUT_NAME affrescoui CXX_EXTENSIONS OFF
	RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
target_link_libraries(affrescoui_cli PRIVATE affrescoui::automation affrescoui::html affrescoui::lisp) # and through it, the whole library
target_link_libraries(affrescoui_cli PRIVATE affrescoui::infrastructure) # where it runs (InfrastructureCommands.cpp)
# What an app's server offers: its contract, and as a GraphQL schema (ContractCommand.cpp)
target_link_libraries(affrescoui_cli PRIVATE affrescoui::contract affrescoui::graphql)
target_link_libraries(affrescoui_cli PRIVATE affrescoui::evidence) # the case for an app's server (EvidenceCommand.cpp)
# SocketDir.hpp (the socket folder's checks) and Lenses.hpp are shared with affrescoui_launcher; Png.hpp and
# FeatureSignatures.hpp are the library's
target_include_directories(affrescoui_cli PRIVATE ${PROJECT_SOURCE_DIR}/examples/shared ${PROJECT_SOURCE_DIR}/apps/ui/shared ${PROJECT_SOURCE_DIR}/apps/ui/launcher ${PROJECT_SOURCE_DIR}/modules/ui/screen/src
	$<TARGET_PROPERTY:affrescoui_document,INCLUDE_DIRECTORIES> ${PROJECT_SOURCE_DIR}/modules/shared/vcs/src)
target_include_directories(affrescoui_cli SYSTEM PRIVATE $<TARGET_PROPERTY:glfw,INTERFACE_INCLUDE_DIRECTORIES>)
target_compile_options(affrescoui_cli PRIVATE ${AFFRESCOUI_WARNINGS})
target_compile_definitions(affrescoui_cli PRIVATE AFFRESCOUI_VERSION="${PROJECT_VERSION}")
if(AFFRESCOUI_BUILD_EXAMPLES)
	# The example apps' own types, as affrescoui_launcher has them, so their templates run and render the same
	target_include_directories(affrescoui_cli PRIVATE ${PROJECT_SOURCE_DIR}/examples)
	target_include_directories(affrescoui_cli SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/external/glad/include)
	target_compile_definitions(affrescoui_cli PRIVATE AFFRESCOUI_CLI_EXAMPLE_TYPES)
endif()

if(AFFRESCOUI_INSTALL)
	install(TARGETS affrescoui_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(AFFRESCOUI_BUILD_TESTS)
	# Every command on every template (check.py here); `render` needs a window, so a display or Xvfb (on Windows,
	# whose CI runners have no OpenGL 4.1, it isn't checked). The programs are in the folder of the build's
	# configuration (Release/ with Visual Studio's generator).
	find_package(Python3 COMPONENTS Interpreter)
	if(Python3_FOUND)
		set(headless "")
		if(WIN32)
			set(headless --headless) # not a generator expression: elsewhere it would pass an empty argument
		endif()
		add_test(NAME cli COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check.py
			--build $<TARGET_FILE_DIR:affrescoui_cli> ${headless})
	endif()
	# The schema and SCREEN_FORMAT.md's tables are generated from the registries: fails if they are out of date
	add_test(NAME cli-reference COMMAND affrescoui_cli schema -o schema/affrescoui-screen.schema.json --types examples
		--doc SCREEN_FORMAT.md --check WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
	# Osteria's contracts are derived from its server: fails if they are out of date
	add_test(NAME cli-contract COMMAND affrescoui_cli contract examples/osteria --role guest --check
		WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
	# ... and every infrastructure this build has an adapter for is planned and drawn, with no provider asked
	foreach(infrastructure laptop memory container aws)
		add_test(NAME cli-infrastructure-${infrastructure} COMMAND affrescoui_cli infrastructure plan examples/osteria
			${infrastructure} WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
	endforeach()
	add_test(NAME cli-map COMMAND affrescoui_cli map examples/osteria aws WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
	# Sinopia's slide sorter into Tempera (examples/tempera/<notation>/sorter): proven with its adapter, playing Tempera's
	# scenarios; not proven without one, nor with the broken one. In each version of the two apps: <name> for the JSON,
	# <name>_lisp for the Lisp programs
	foreach(notation json lisp)
		set(suffix "")
		set(entry index.screen.json)
		if(notation STREQUAL "lisp")
			set(suffix _lisp)
			set(entry index.screen.lisp)
		endif()
		set(sorter examples/tempera/${notation}/${entry} examples/sinopia/${notation}/features/slide-sorter)
		set(adapters examples/tempera/${notation}/sorter)
		add_test(NAME tempera_sorter_proof${suffix} COMMAND affrescoui_cli check --compose ${sorter}
			--adapter ${adapters}/sorter.adapter.${notation} WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
		add_test(NAME tempera_sorter_unadapted${suffix} COMMAND affrescoui_cli check --compose ${sorter}
			WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
		add_test(NAME tempera_sorter_broken${suffix} COMMAND affrescoui_cli check --compose ${sorter}
			--adapter ${adapters}/broken.adapter.${notation} WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
		set_tests_properties(tempera_sorter_unadapted${suffix} tempera_sorter_broken${suffix} PROPERTIES WILL_FAIL TRUE)
	endforeach()
endif()
