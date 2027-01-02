# The windowing system of the render module (modules/ui/render/README.md, "Platforms"), included by CMakeLists.txt:
#
#   glfw   GLFW 3.4: windows on macOS, Windows and Linux, and the canvas of a browser build (the default)
#   sdl    SDL 3: iOS and Android, where it is the only one. It builds on a desktop too, where its tests run on SDL's
#          dummy video driver, with no window and no OpenGL; the desktop's programs stay GLFW's
#
# On a phone (AFFRESCOUI_PHONE) the backend is gles3, and what the system doesn't offer an app is left out or reports
# itself missing, as in a browser: processes, terminals, folder watching, file dialogs, and libcurl (modules/shared/net has the
# devices' link, which uses its own sockets). CMakePresets.json has a preset for each phone system.
if(IOS OR ANDROID)
	set(AFFRESCOUI_PHONE ON)
	set(AFFRESCOUI_PLATFORM_DEFAULT sdl)
else()
	set(AFFRESCOUI_PHONE OFF)
	set(AFFRESCOUI_PLATFORM_DEFAULT glfw)
endif()
set(AFFRESCOUI_PLATFORM ${AFFRESCOUI_PLATFORM_DEFAULT} CACHE STRING "The windowing system: glfw or sdl (SDL 3)")
set_property(CACHE AFFRESCOUI_PLATFORM PROPERTY STRINGS glfw sdl)
if(NOT AFFRESCOUI_PLATFORM MATCHES "^(glfw|sdl)$")
	message(FATAL_ERROR "AFFRESCOUI_PLATFORM is '${AFFRESCOUI_PLATFORM}': it must be glfw or sdl")
endif()
if(AFFRESCOUI_PHONE AND NOT AFFRESCOUI_PLATFORM STREQUAL "sdl")
	message(FATAL_ERROR "AFFRESCOUI_PLATFORM must be sdl on ${CMAKE_SYSTEM_NAME}: GLFW has no windows there")
endif()
if(EMSCRIPTEN AND NOT AFFRESCOUI_PLATFORM STREQUAL "glfw")
	message(FATAL_ERROR "AFFRESCOUI_PLATFORM must be glfw in a browser build (cmake/AffrescoUIWeb.cmake)")
endif()

if(AFFRESCOUI_PHONE)
	# The tests, benchmarks, fuzzers, desktop programs and installed package are the desktop build's
	foreach(desktop BUILD_TESTS BUILD_BENCHMARKS BUILD_FUZZERS BUILD_EXAMPLES BUILD_TOOLS)
		set(AFFRESCOUI_${desktop} OFF CACHE BOOL "" FORCE)
	endforeach()

	# No libcurl: a phone's system has none, and a build of our own would bring its TLS along. The net module keeps what
	# has its own sockets, the devices' link, and answers every request and connection that this app is offline.
	add_library(CURL::libcurl INTERFACE IMPORTED)
	# Gives the net module that answer in place of its curl sources (src/Web/curl/curl.h names libcurl's types).
	# target: affrescoui_net.
	function(affrescoui_phone_net target)
		get_target_property(sources ${target} SOURCES)
		list(REMOVE_ITEM sources src/http/Curl.cpp src/http/Worker.cpp src/websocket/WebSocketClient.cpp
			src/oauth/OAuthBrowser.cpp)
		set_property(TARGET ${target} PROPERTY SOURCES ${sources} src/Offline.cpp)
		target_include_directories(${target} PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/net/src/Web)
		target_link_libraries(${target} PRIVATE SDL3::SDL3) # opens web pages in the system's browser
	endfunction()
endif()
if(NOT AFFRESCOUI_PLATFORM STREQUAL "sdl" OR NOT "render" IN_LIST AFFRESCOUI_BUILT_MODULES)
	return()
endif()

# The host's programs and the C API hand GLFW's windows to code that calls it, and the package would name GLFW
foreach(needs_glfw BUILD_EXAMPLES BUILD_BENCHMARKS BUILD_CAPI BUILD_CAPI_SHARED INSTALL)
	set(AFFRESCOUI_${needs_glfw} OFF CACHE BOOL "" FORCE)
endforeach()
list(REMOVE_ITEM AFFRESCOUI_BUILT_MODULES capi)

set(AFFRESCOUI_SDL_VERSION 3.4.22)
block() # SDL's options stay SDL's
	# Video and its events are all the render module uses; the audio module has its own output
	foreach(unused AUDIO GPU RENDER CAMERA JOYSTICK HAPTIC POWER SENSOR DIALOG TRAY VULKAN METAL OPENVR TESTS
			TEST_LIBRARY EXAMPLES INSTALL UNINSTALL ANDROID_JAR)
		set(SDL_${unused} OFF)
	endforeach()
	if(ANDROID)
		# SDL's own activity loads a shared library, and calls the native half of its HID devices as it starts
		set(SDL_SHARED ON)
		set(SDL_STATIC OFF)
	else()
		set(SDL_HIDAPI OFF)
		set(SDL_SHARED OFF)
		set(SDL_STATIC ON)
	endif()
	FetchContent_Declare(sdl
		URL https://github.com/libsdl-org/SDL/releases/download/release-${AFFRESCOUI_SDL_VERSION}/SDL3-${AFFRESCOUI_SDL_VERSION}.tar.gz
		URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427 SYSTEM)
	FetchContent_MakeAvailable(sdl)
endblock()
FetchContent_GetProperties(sdl SOURCE_DIR sdl_SOURCE_DIR)
foreach(library SDL3-static SDL3-shared)
	if(TARGET ${library})
		set_target_properties(${library} PROPERTIES COMPILE_WARNING_AS_ERROR OFF) # its warnings are not ours to fix
	endif()
endforeach()
# SDL's folder, for an Android app: its activity is in android-project/app/src/main/java
set(AFFRESCOUI_SDL_SOURCE_DIR ${sdl_SOURCE_DIR} CACHE INTERNAL "SDL's sources")

# glfw: nothing, so that what names it on a link or include line stays the same
add_library(glfw INTERFACE)
