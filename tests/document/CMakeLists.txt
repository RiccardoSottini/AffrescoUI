# The document module on its own: a program that links it and nothing of the interface, and a check that nothing it
# reaches, directly or through a library, draws, opens a window or shapes text.

# Every library a target reaches, private ones too: a static library brings them all to the program that links it.
function(affrescoui_reached target into)
	set(waiting ${target})
	set(reached "")
	while(waiting)
		list(POP_FRONT waiting next)
		string(REGEX REPLACE "^\\$<LINK_ONLY:(.*)>$" "\\1" next "${next}")
		if(NOT next OR next IN_LIST reached)
			continue()
		endif()
		list(APPEND reached "${next}")
		if(NOT TARGET ${next})
			continue()
		endif()
		get_target_property(alias ${next} ALIASED_TARGET)
		if(alias)
			list(APPEND waiting ${alias})
			continue()
		endif()
		foreach(property LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
			get_target_property(links ${next} ${property})
			if(links)
				list(APPEND waiting ${links})
			endif()
		endforeach()
	endwhile()
	set(${into} "${reached}" PARENT_SCOPE)
endfunction()

affrescoui_reached(affrescoui_document reached)
foreach(library IN LISTS reached)
	if(library MATCHES "affrescoui(_|::)(render|view|format|export|html|scene3d|imaging|audio|speech|services|themes|affrescoui|harfbuzz|syntax)|^affrescoui$|glfw|glad|freetype|OpenGL|Cocoa|accesskit")
		message(FATAL_ERROR "affrescoui::document reaches ${library}: a document runs with no renderer, window or font "
			"engine (modules/shared/document/README.md)")
	endif()
endforeach()

FetchContent_GetProperties(doctest) # declared in tests/unit
add_executable(affrescoui_document_tests main.cpp)
target_include_directories(affrescoui_document_tests SYSTEM PRIVATE ${doctest_SOURCE_DIR})
target_compile_definitions(affrescoui_document_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS
	AFFRESCOUI_DOCUMENT_TESTS="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(affrescoui_document_tests PRIVATE affrescoui::document affrescoui::vcs affrescoui::lisp)
target_compile_options(affrescoui_document_tests PRIVATE ${AFFRESCOUI_WARNINGS})
add_test(NAME document COMMAND affrescoui_document_tests)
