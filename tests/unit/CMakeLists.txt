# Unit tests (README.md). Every .cpp here is a unit test file and every .cpp in window/ a window test file: the globs
# pick a new one up when the build next runs, with no edit to this file. doctest is one header, used without its CMake
# project (SOURCE_SUBDIR has none); its main is in main.cpp, which both programs share.
cmake_language(DEFER CALL affrescoui_hide_test_windows) # AFFRESCOUI_HIDDEN=1 for its tests
FetchContent_Declare(doctest URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
	URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70 SOURCE_SUBDIR doctest)
FetchContent_MakeAvailable(doctest)

# Unit tests for the modules that need no window
file(GLOB affrescoui_unit_test_files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
# second_window.cpp draws (images of panels, second windows): it is a window test, below
list(REMOVE_ITEM affrescoui_unit_test_files ${CMAKE_CURRENT_SOURCE_DIR}/second_window.cpp)
if(NOT AFFRESCOUI_PLATFORM STREQUAL "sdl")
	list(FILTER affrescoui_unit_test_files EXCLUDE REGEX "/sdl_[^/]*\\.cpp$")
endif()
# audio_*.cpp test the audio module, which AFFRESCOUI_AUDIO=OFF leaves out
if(NOT AFFRESCOUI_AUDIO)
	list(FILTER affrescoui_unit_test_files EXCLUDE REGEX "/audio_[^/]*\\.cpp$")
endif()
add_executable(affrescoui_unit_tests ${affrescoui_unit_test_files} ${PROJECT_SOURCE_DIR}/modules/ui/screen/src/Png.cpp)
# Expression.hpp, Utf8.hpp, Sha256.hpp, Lines.hpp, Png.hpp and automation's Internal.hpp and PngReader.hpp stay private
target_include_directories(affrescoui_unit_tests PRIVATE $<TARGET_PROPERTY:affrescoui_view,INCLUDE_DIRECTORIES>
	${PROJECT_SOURCE_DIR}/modules/ui/render/src ${PROJECT_SOURCE_DIR}/modules/shared/vcs/src
	${PROJECT_SOURCE_DIR}/modules/shared/channel/src ${PROJECT_SOURCE_DIR}/modules/ui/screen/src
	${PROJECT_SOURCE_DIR}/modules/ui/automation/src ${PROJECT_SOURCE_DIR}/modules/shared/net/src
	${PROJECT_SOURCE_DIR}/modules/ui/services/src ${PROJECT_SOURCE_DIR}/modules/ui/speech/src
	${PROJECT_SOURCE_DIR}/modules/shared/lisp/src # its headers include each other by folder: "machine/Namespaces.hpp"
	${PROJECT_SOURCE_DIR}/apps/ui/shared) # Templates.hpp
# DOCTEST_CONFIG_USE_STD_HEADERS: doctest includes <ostream>, which printing a std::string_view a check compares needs
# (MSVC fails without it where no other header brought it in)
target_compile_definitions(affrescoui_unit_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS
	AFFRESCOUI_FONTS_DIR="${PROJECT_SOURCE_DIR}/examples/shared/fonts"
	AFFRESCOUI_TEST_FONTS_DIR="${PROJECT_SOURCE_DIR}/tests/render/fonts")
target_include_directories(affrescoui_unit_tests SYSTEM PRIVATE ${doctest_SOURCE_DIR})
target_include_directories(affrescoui_unit_tests SYSTEM PRIVATE ${AFFRESCOUI_GLAD_INCLUDE_DIRS}) # gles.cpp: gl/Shader.hpp
target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::automation) # all modules; screen.cpp loads screens, no window
target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::export) # pdf_export.cpp: PDF of a headless window's panels
target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::html) # html_*.cpp: a window as a page
target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::data) # data_*.cpp: the record store and migrations
target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::lisp) # lisp.cpp: the language
set_target_properties(affrescoui_unit_tests PROPERTIES CXX_EXTENSIONS OFF
	RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/, where the docs and tools/quality run it
target_compile_options(affrescoui_unit_tests PRIVATE ${AFFRESCOUI_WARNINGS})
# The checker's tests read the shipped templates, which must have no findings
target_compile_definitions(affrescoui_unit_tests PRIVATE
	AFFRESCOUI_EXAMPLES_DIRECTORY="${PROJECT_SOURCE_DIR}/examples"
	AFFRESCOUI_PROTOTYPES_DIR="${PROJECT_SOURCE_DIR}/rfcs/prototypes" # services.cpp starts the JSON-RPC prototype
	AFFRESCOUI_FAKE_ADAPTER="${PROJECT_SOURCE_DIR}/tests/dap/fake_adapter.py" # dap.cpp starts the fake debug adapter
	AFFRESCOUI_FAKE_LANGUAGE_SERVER="${PROJECT_SOURCE_DIR}/tests/lsp/fake_server.py") # lsp_service.cpp, the fake server
# remote_exchanges.cpp plays the live binding's recorded exchanges
set_source_files_properties(remote_exchanges.cpp PROPERTIES
	COMPILE_DEFINITIONS AFFRESCOUI_EXCHANGES="${PROJECT_SOURCE_DIR}/tests/exchanges")
# Those Python programs start with this interpreter, by its absolute path as a grant asks, on every system (POSIX has
# /usr/bin/env, Windows doesn't)
find_package(Python3 COMPONENTS Interpreter)
target_compile_definitions(affrescoui_unit_tests PRIVATE AFFRESCOUI_PYTHON="${Python3_EXECUTABLE}")
target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::documents) # document_server.cpp: the document server
target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui_app_server) # web_*.cpp: an app served over the web
target_include_directories(affrescoui_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/imaging/src) # web_request.cpp: io/Stb.hpp
target_include_directories(affrescoui_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/themes/src) # themes.cpp: Kits.hpp
# host_options.cpp tests the Launcher's command line (apps/ui/launcher/HostOptions.cpp), which needs no window
target_sources(affrescoui_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/apps/ui/launcher/HostOptions.cpp)
# host_first_use.cpp tests what a page of a browser asks the person about, and when (apps/ui/launcher/FirstUse.cpp)
target_sources(affrescoui_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/apps/ui/launcher/FirstUse.cpp)
# host_devices.cpp tests what "Open on another device" shares and its panel, and host_mirror.cpp the phone's end, on fakes
target_sources(affrescoui_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Devices.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Join.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/shared/MirrorLink.cpp ${PROJECT_SOURCE_DIR}/apps/ui/shared/MirroredApp.cpp)
# mobile_player.cpp tests what the player for phones does without one (apps/ui/player)
target_sources(affrescoui_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/apps/ui/player/src/AppData.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/player/src/Joining.cpp ${PROJECT_SOURCE_DIR}/apps/ui/player/src/ShelfCalls.cpp)
# mcp_*.cpp test the Model Context Protocol and the bridge to a running app
target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::mcp)
target_include_directories(affrescoui_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/mcp/src)
# scene3d*.cpp test the 3D module on Modello's sample models (examples/modello/assets/samples)
target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::scene3d)
if(AFFRESCOUI_AUDIO)
	target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::audio)
	target_compile_definitions(affrescoui_unit_tests PRIVATE AFFRESCOUI_TEST_SPEECH_HELPER) # macOS's: speech_server.cpp
endif()
target_compile_definitions(affrescoui_unit_tests PRIVATE
	AFFRESCOUI_MODELLO_SAMPLES="${PROJECT_SOURCE_DIR}/examples/modello/assets/samples")
target_include_directories(affrescoui_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/examples ${PROJECT_SOURCE_DIR}/examples/shared)
# intelligence*.cpp test the providers, settings and agent (modules/ui/intelligence)
target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::intelligence)
target_compile_definitions(affrescoui_unit_tests PRIVATE AFFRESCOUI_EXAMPLES_ASSETS="${PROJECT_SOURCE_DIR}/examples")
add_test(NAME unit COMMAND affrescoui_unit_tests WORKING_DIRECTORY ${PROJECT_BINARY_DIR})
# The longest test: in a parallel ctest it starts first, beside the scenarios, rather than last once they have ended
# (ctest runs the costliest first, and a fresh build has no times of its own)
set_tests_properties(unit PROPERTIES COST 100000)

# sdl_*.cpp test the SDL platform on its dummy video driver, with no window: only a build with it has them
if(AFFRESCOUI_PLATFORM STREQUAL "sdl")
	target_link_libraries(affrescoui_unit_tests PRIVATE SDL3::SDL3)
	return() # the window tests' windows are GLFW's
endif()
# Tests that need a window (an OpenGL context), so a display or Xvfb, like the rendering check: timers, review
# steps, shapes, pictures. Helpers.hpp is shared with the unit tests.
file(GLOB affrescoui_window_test_files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/window/*.cpp)
add_executable(affrescoui_window_tests ${CMAKE_CURRENT_SOURCE_DIR}/main.cpp ${affrescoui_window_test_files}
	${CMAKE_CURRENT_SOURCE_DIR}/second_window.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/ChangesWindow.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Devices.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Draw.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Forms.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Lenses.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/PersonFiles.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Style.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Portals.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Sculpt.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Toolbox.cpp)
# devices_join.cpp joins an app shared over the real link, on the loopback
target_sources(affrescoui_window_tests PRIVATE ${PROJECT_SOURCE_DIR}/apps/ui/launcher/DevicesLink.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/HostOptions.cpp ${PROJECT_SOURCE_DIR}/apps/ui/launcher/Join.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/launcher/Joined.cpp ${PROJECT_SOURCE_DIR}/apps/ui/shared/MirrorLink.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/shared/MirroredApp.cpp)
target_compile_definitions(affrescoui_window_tests PRIVATE AFFRESCOUI_EXAMPLES_ASSETS="${PROJECT_SOURCE_DIR}/examples")
# glyphs.cpp draws with render's private gl::QuadRenderer, so it sees render's src and glad
target_include_directories(affrescoui_window_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
	${PROJECT_SOURCE_DIR}/modules/ui/render/src ${PROJECT_SOURCE_DIR}/apps/ui/shared # idle.cpp: Templates.hpp
	${PROJECT_SOURCE_DIR}/modules/ui/screen/src) # portal_pixels.cpp: an agent's picture (pictures/OffscreenImages.hpp)
target_include_directories(affrescoui_window_tests SYSTEM PRIVATE ${doctest_SOURCE_DIR}
	$<TARGET_PROPERTY:glfw,INTERFACE_INCLUDE_DIRECTORIES> ${AFFRESCOUI_GLAD_INCLUDE_DIRS})
target_compile_definitions(affrescoui_window_tests PRIVATE GLFW_INCLUDE_NONE DOCTEST_CONFIG_USE_STD_HEADERS
	AFFRESCOUI_EXAMPLES_DIRECTORY="${PROJECT_SOURCE_DIR}/examples"
	AFFRESCOUI_FONTS_DIR="${PROJECT_SOURCE_DIR}/examples/shared/fonts"
	AFFRESCOUI_TEST_FONTS_DIR="${PROJECT_SOURCE_DIR}/tests/render/fonts")
target_link_libraries(affrescoui_window_tests PRIVATE affrescoui::automation) # and through it, the library
target_link_libraries(affrescoui_window_tests PRIVATE affrescoui::intelligence) # portal_pixels.cpp: the outline
set_target_properties(affrescoui_window_tests PROPERTIES CXX_EXTENSIONS OFF
	RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/, where the docs and tools/quality run it
target_compile_options(affrescoui_window_tests PRIVATE ${AFFRESCOUI_WARNINGS})
add_test(NAME window COMMAND affrescoui_window_tests WORKING_DIRECTORY ${PROJECT_BINARY_DIR})
# GLFW loads the GLX library at each glfwInit() and unloads it, with Mesa's driver, at each glfwTerminate(); after
# about 190 of those in one process Mesa's GLX finds no framebuffer configuration ("GLX: No GLXFBConfigs returned"),
# and the window tests start an Application per case. Linked, the library stays loaded for the whole run.
if(UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
	find_library(AFFRESCOUI_GLX_LIBRARY NAMES libGLX.so.0 GLX)
	if(AFFRESCOUI_GLX_LIBRARY)
		target_link_libraries(affrescoui_window_tests PRIVATE "-Wl,--no-as-needed" "${AFFRESCOUI_GLX_LIBRARY}"
			"-Wl,--as-needed")
	endif()
endif()
# window/accessibility_*.cpp read a window's tree through the platform's API: on macOS, NSAccessibility (Objective-C++),
# on Windows, UI Automation, and on Linux, AT-SPI when libatspi is installed
if(TARGET affrescoui_accesskit)
	target_compile_definitions(affrescoui_window_tests PRIVATE AFFRESCOUI_ACCESSIBILITY)
	if(APPLE)
		set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/window/accessibility_mac.cpp PROPERTIES LANGUAGE OBJCXX
			COMPILE_OPTIONS -fobjc-arc)
		target_link_libraries(affrescoui_window_tests PRIVATE "-framework AppKit")
	elseif(WIN32)
		target_link_libraries(affrescoui_window_tests PRIVATE ole32 oleaut32 uiautomationcore)
	else()
		find_package(PkgConfig QUIET)
		if(PKG_CONFIG_FOUND)
			# GObject too: the test releases AT-SPI's objects with g_object_unref, and atspi-2.pc doesn't link it
			pkg_check_modules(AFFRESCOUI_ATSPI QUIET IMPORTED_TARGET atspi-2 gobject-2.0)
		endif()
		if(AFFRESCOUI_ATSPI_FOUND)
			target_compile_definitions(affrescoui_window_tests PRIVATE AFFRESCOUI_ATSPI_TEST)
			target_link_libraries(affrescoui_window_tests PRIVATE PkgConfig::AFFRESCOUI_ATSPI)
		endif()
	endif()
endif()
