# The shipped templates' folders in examples/, as examples/templates.lisp lists them (examples/README.md): the rendering
# check plays their scenarios, and the browser build preloads them.

# Sets <variable> to the templates' folders (e.g. "flow/lisp"), in the list's order; a change to the list configures
# again.
function(affrescoui_template_folders variable)
	set(file ${PROJECT_SOURCE_DIR}/examples/templates.lisp)
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
	file(STRINGS ${file} lines REGEX "^[ {]:[a-z-]+ \"[a-z/-]+\"}?$") # a template a line: its name, then its folder
	list(TRANSFORM lines REPLACE "^[ {]:[a-z-]+ \"([a-z/-]+)\"}?$" "\\1" OUTPUT_VARIABLE folders)
	set(${variable} ${folders} PARENT_SCOPE)
endfunction()
