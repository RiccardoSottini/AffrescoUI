# What existed only for apps written in JSON (README.md here): built by the `deprecated` preset and by nothing else.
add_subdirectory(tools/convert)
if(AFFRESCOUI_BUILD_TESTS)
	add_subdirectory(tests)
endif()
