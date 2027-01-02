# An app written in JSON opens again after one command (convert_test.py)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
	add_test(NAME deprecated_convert COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/convert_test.py
		--convert $<TARGET_FILE:affrescoui_convert> --cli $<TARGET_FILE:affrescoui_cli>)
	# The tools for files written in JSON, on every screen the examples had in JSON (tools_test.py)
	add_test(NAME deprecated_tools COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools_test.py
		--convert $<TARGET_FILE:affrescoui_convert>)
endif()
