# affrescoui_convert: writes an app that was written in JSON in Lisp, and the other tools for files written in JSON.
# It shares the command-line tool's reading of arguments and files, and of a screen's visible text.
set(AFFRESCOUI_TOOL ${PROJECT_SOURCE_DIR}/tools/affrescoui)
add_executable(affrescoui_convert main.cpp AppConverter.cpp ConvertCommand.cpp JsonCommands.cpp StringsCommand.cpp
	MigrateCommand.cpp LispBindingCommand.cpp ${AFFRESCOUI_TOOL}/Cli.cpp ${AFFRESCOUI_TOOL}/JsonText.cpp
	${AFFRESCOUI_TOOL}/commands/StringsCommand.cpp ${AFFRESCOUI_TOOL}/commands/StringsReport.cpp)
set_target_properties(affrescoui_convert PROPERTIES CXX_EXTENSIONS OFF RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
target_include_directories(affrescoui_convert PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${AFFRESCOUI_TOOL}
	# What the library keeps private: the expression parser, and the names of a screen's data
	$<TARGET_PROPERTY:affrescoui_document,INCLUDE_DIRECTORIES> ${PROJECT_SOURCE_DIR}/modules/ui/screen/src)
target_link_libraries(affrescoui_convert PRIVATE affrescoui affrescoui::lisp affrescoui::notation)
target_compile_options(affrescoui_convert PRIVATE ${AFFRESCOUI_WARNINGS})
