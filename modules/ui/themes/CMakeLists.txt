# themes: the kits' components and the themes' design tokens, Lisp files the build makes into one document in the
# library, offered to every document through core's ComponentLibrary (README.md here). Uses core, and lisp, which builds
# the files' tree. The format never links it: affresco::Screen (the composition root) and the other entry points install
# it.

# The files, in the order a document's lookups see them; a new kit or theme is one more line here
set(AFFRESCOUI_THEMES_FILES
	components/core.lisp components/form.lisp components/bars.lisp components/overlays.lisp
	components/controls.lisp components/dock.lisp components/panels.lisp components/chat.lisp
	tokens/kit.lisp)
# The lenses: components named "lens.<name>", which show a collection another way (one file each, in lenses/), and
# the header they share (lensHeader)
set(AFFRESCOUI_THEMES_LENSES lenses/header.lisp lenses/table.lisp lenses/board.lisp lenses/calendar.lisp
	lenses/gallery.lisp)
list(APPEND AFFRESCOUI_THEMES_FILES ${AFFRESCOUI_THEMES_LENSES})
list(TRANSFORM AFFRESCOUI_THEMES_FILES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/ OUTPUT_VARIABLE themes_inputs)

# The kits are built while the library compiles, by a tool of the build's own (tool/kits.cpp), so that no program
# builds them as it starts. A build for another machine can't run what it compiles: it takes a tool built for this one
# (AFFRESCOUI_KITS_TOOL, a native build's affrescoui_kits), or embeds the files, which each program then builds as it
# starts, some 15 ms of a desktop's.
set(AFFRESCOUI_KITS_TOOL "" CACHE FILEPATH
	"When cross-compiling: a native build's affrescoui_kits, which builds the kits")
set(themes_native ON)
if(CMAKE_CROSSCOMPILING)
	set(themes_native OFF)
elseif(APPLE AND CMAKE_OSX_ARCHITECTURES AND NOT CMAKE_HOST_SYSTEM_PROCESSOR IN_LIST CMAKE_OSX_ARCHITECTURES)
	set(themes_native OFF) # the other kind of Mac: this one may have nothing to run its programs with
endif()
if(AFFRESCOUI_KITS_TOOL)
	set(themes_tool ${AFFRESCOUI_KITS_TOOL})
elseif(themes_native)
	add_executable(affrescoui_kits tool/kits.cpp src/Kits.cpp)
	target_include_directories(affrescoui_kits PRIVATE src)
	target_link_libraries(affrescoui_kits PRIVATE affrescoui::core affrescoui::lisp nlohmann_json::nlohmann_json)
	target_compile_features(affrescoui_kits PRIVATE cxx_std_23)
	set_target_properties(affrescoui_kits PROPERTIES CXX_EXTENSIONS OFF)
	target_compile_options(affrescoui_kits PRIVATE ${AFFRESCOUI_WARNINGS})
	set(themes_tool affrescoui_kits)
endif()

# What the library embeds: the kits as one document, or the files
set(themes_folder ${CMAKE_CURRENT_SOURCE_DIR})
set(themes_files ${AFFRESCOUI_THEMES_FILES})
set(themes_built ${themes_inputs})
if(themes_tool)
	set(themes_folder ${CMAKE_CURRENT_BINARY_DIR})
	set(themes_files kits.json)
	set(themes_built ${CMAKE_CURRENT_BINARY_DIR}/kits.json)
	add_custom_command(OUTPUT ${themes_built}
		COMMAND ${themes_tool} ${themes_built} ${CMAKE_CURRENT_SOURCE_DIR} ${AFFRESCOUI_THEMES_FILES}
		DEPENDS ${themes_tool} ${themes_inputs}
		COMMENT "Building the kits" VERBATIM)
endif()
set(themes_embedded ${CMAKE_CURRENT_BINARY_DIR}/Embedded.cpp)
add_custom_command(OUTPUT ${themes_embedded}
	COMMAND ${CMAKE_COMMAND} -DBASE=${themes_folder} -DOUTPUT=${themes_embedded}
		"-DFILES=${themes_files}" -P ${CMAKE_CURRENT_SOURCE_DIR}/src/Embed.cmake
	DEPENDS ${themes_built} ${CMAKE_CURRENT_SOURCE_DIR}/src/Embed.cmake
	COMMENT "Embedding the kits" VERBATIM)

affrescoui_module(themes src/Themes.cpp src/Kits.cpp ${themes_embedded})
target_link_libraries(affrescoui_themes PUBLIC affrescoui::core nlohmann_json::nlohmann_json
	PRIVATE affrescoui::lisp)
