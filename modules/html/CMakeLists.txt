# html: a window as the elements of a web page (README.md here): read from the panel tree, kept up to date with small
# changes, and written as a file. Fonts in a file are cut down with the subsetter the export module builds.

# The page's style sheet is the site's own file (web/view.css): the static file holds the same one
set(affrescoui_view_sheet ${PROJECT_SOURCE_DIR}/web/view.css)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${affrescoui_view_sheet})
file(READ ${affrescoui_view_sheet} AFFRESCOUI_VIEW_SHEET)
configure_file(src/ViewSheet.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/ViewSheet.hpp @ONLY)

affrescoui_module(html
	src/Assets.cpp
	src/Builder.cpp
	src/Css.cpp
	src/Document.cpp
	src/DrawingPainter.cpp
	src/Fidelity.cpp
	src/Keys.cpp
	src/Names.cpp
	src/Page.cpp
	src/PageReader.cpp
	src/Rows.cpp
	src/Texts.cpp
	src/View.cpp
	src/Widgets.cpp)
# Headless.hpp, the frame of a window that draws nothing, and Utf8.hpp are the render module's own
target_include_directories(affrescoui_html PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated
	${PROJECT_SOURCE_DIR}/modules/render/src)
target_link_libraries(affrescoui_html PUBLIC affrescoui::render PRIVATE affrescoui_harfbuzz_subset)
