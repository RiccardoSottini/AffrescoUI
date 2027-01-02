cmake_minimum_required(VERSION 3.25)
if(POLICY CMP0156) # libraries de-duplicated where the linker resolves in any order (Apple ld warns on repeats)
	cmake_policy(SET CMP0156 NEW)
endif()
project(AffrescoUI VERSION 2.1.0 LANGUAGES C CXX)
if(APPLE)
	enable_language(OBJC OBJCXX) # the render module's native menus and colour scheme (Cocoa); OBJC first, for GLFW's .m files
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Optimised unless asked otherwise (-DCMAKE_BUILD_TYPE=Debug): the runtime evaluates the whole screen on every update
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

option(AFFRESCOUI_BUILD_EXAMPLES "Build the examples" ${PROJECT_IS_TOP_LEVEL})
option(AFFRESCOUI_BUILD_TESTS "Build the rendering check and the unit tests (tests/)" ${PROJECT_IS_TOP_LEVEL})
option(AFFRESCOUI_BUILD_FUZZERS "Build the libFuzzer targets (tests/fuzz); needs clang, instruments the whole build" OFF)
option(AFFRESCOUI_TEST_DEVICES "For a check with a browser, never a release: AFFRESCOUI_DEVICES_TEST opens \"Open on another device\"" OFF)
option(AFFRESCOUI_BUILD_BENCHMARKS "Build the benchmarks (tests/perf)" OFF)
option(AFFRESCOUI_BUILD_TOOLS "Build the affrescoui command-line tool (tools/affrescoui)" ${PROJECT_IS_TOP_LEVEL})
option(AFFRESCOUI_BUILD_CAPI "Build the C API (modules/ui/capi) and its test (tests/capi)" ${PROJECT_IS_TOP_LEVEL})
option(AFFRESCOUI_BUILD_CAPI_SHARED "Also build the C API as one shared library, libaffresco (bindings/python loads it)" OFF)
if(AFFRESCOUI_BUILD_TESTS)
	enable_testing() # before any add_subdirectory: a subdirectory added earlier keeps its tests from ctest
endif()
# Every test runs with AFFRESCOUI_HIDDEN=1: its windows never come on screen, in the Dock or in the app switcher
# (CONTRIBUTING.md). Each directory that adds tests defers a call to its end, when they all exist
function(affrescoui_hide_test_windows)
	get_property(tests DIRECTORY PROPERTY TESTS)
	if(tests)
		set_property(TEST ${tests} APPEND PROPERTY ENVIRONMENT AFFRESCOUI_HIDDEN=1)
	endif()
endfunction()
cmake_language(DEFER CALL affrescoui_hide_test_windows)
if(AFFRESCOUI_BUILD_CAPI_SHARED)
	set(AFFRESCOUI_BUILD_CAPI ON CACHE BOOL "" FORCE)
	set(CMAKE_POSITION_INDEPENDENT_CODE ON) # before the dependencies: the static libraries go into the shared one
endif()

# The fuzz targets' sources can also be compiled alone, without libFuzzer, so that clang-tidy finds them in
# compile_commands.json (tools/quality/run.sh)
option(AFFRESCOUI_COMPILE_FUZZ_SOURCES "Compile tests/fuzz without libFuzzer, for tools that read the build" OFF)
# The modules, and which of them this build has: AFFRESCOUI_MODULES
include(cmake/AffrescoUIModules.cmake)

if(AFFRESCOUI_BUILD_FUZZERS)
	if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
		message(FATAL_ERROR "AFFRESCOUI_BUILD_FUZZERS needs clang with libFuzzer, which Apple clang doesn't have: "
			"see tests/fuzz/README.md")
	endif()
	# Everything is built with coverage for libFuzzer and the sanitizers, so the libraries the targets call are
	# explored and checked too. -O1 -g as libFuzzer recommends; a Debug build also keeps the assertions.
	add_compile_options(-fsanitize=fuzzer-no-link,address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
		-O1 -g)
	add_link_options(-fsanitize=address,undefined)
endif()

# Only static libraries can be installed (cmake/AffrescoUIInstall.cmake says why), so a shared build leaves it off
if(BUILD_SHARED_LIBS)
	set(AFFRESCOUI_INSTALL_DEFAULT OFF)
else()
	set(AFFRESCOUI_INSTALL_DEFAULT ${PROJECT_IS_TOP_LEVEL})
endif()
option(AFFRESCOUI_INSTALL "Generate the install rules and the AffrescoUI CMake package" ${AFFRESCOUI_INSTALL_DEFAULT})

include(FetchContent)

# GLFW: windows, OpenGL context, input. The versions pinned here are also the ones the installed package asks for.
set(AFFRESCOUI_GLFW_VERSION 3.4)
include(cmake/AffrescoUITemplates.cmake) # the templates' folders (examples/templates.lisp)
include(cmake/AffrescoUIWeb.cmake) # the browser build: GLFW's Emscripten port and the browser's network instead
include(cmake/AffrescoUIPlatform.cmake) # AFFRESCOUI_PLATFORM: glfw, or sdl (always on iOS and Android), with SDL 3
if("render" IN_LIST AFFRESCOUI_BUILT_MODULES)
if(NOT TARGET glfw)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL ${AFFRESCOUI_INSTALL} CACHE BOOL "" FORCE) # installed static libraries link it
# The release archive, pinned by its hash like the other dependencies (a git tag can be moved)
FetchContent_Declare(glfw
	URL https://github.com/glfw/glfw/releases/download/${AFFRESCOUI_GLFW_VERSION}/glfw-${AFFRESCOUI_GLFW_VERSION}.zip
	URL_HASH SHA256=b5ec004b2712fd08e8861dc271428f048775200a2df719ccf575143ba749a3e9
	# One change: on a Mac without a GPU, Apple's software OpenGL instead of no window, in cmake/AffrescoUIGlfwPatch.cmake
	PATCH_COMMAND ${CMAKE_COMMAND} -DFILE=<SOURCE_DIR>/src/nsgl_context.m
		-P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/AffrescoUIGlfwPatch.cmake
	SYSTEM)
FetchContent_MakeAvailable(glfw)
endif()
# Warnings as errors are for our code: GLFW's own warnings (e.g. sprintf, deprecated in recent macOS SDKs) must not
# fail the build
if(AFFRESCOUI_PLATFORM STREQUAL "glfw")
	set_target_properties(glfw PROPERTIES COMPILE_WARNING_AS_ERROR OFF)
endif()
# The OpenGL backend: gl41 (the default) or gles3, through ANGLE, Mesa's EGL or WebGL2
include(cmake/AffrescoUIAngle.cmake)
endif()

# nlohmann/json: the documents (format, vcs and channel modules; the rendering engine for GPU surfaces' parameters)
set(AFFRESCOUI_JSON_VERSION 3.11.3)
set(JSON_Install ${AFFRESCOUI_INSTALL} CACHE BOOL "" FORCE) # core/Json.hpp includes it
FetchContent_Declare(json URL https://github.com/nlohmann/json/releases/download/v${AFFRESCOUI_JSON_VERSION}/json.tar.xz
	URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d SYSTEM)
FetchContent_MakeAvailable(json)

# FreeType and HarfBuzz: the text of the rendering engine
if("render" IN_LIST AFFRESCOUI_BUILT_MODULES)
	include(cmake/AffrescoUIText.cmake)
endif()

# libcurl with the platform's TLS: the network module (RFC 0003, decision D3)
if("net" IN_LIST AFFRESCOUI_BUILT_MODULES AND NOT EMSCRIPTEN AND NOT AFFRESCOUI_PHONE)
	include(cmake/AffrescoUINetwork.cmake)
endif()

# Monocypher: the Ed25519 signatures of features and catalogues (RFC 0004, decision D12), and the devices' links
if("net" IN_LIST AFFRESCOUI_BUILT_MODULES OR "document" IN_LIST AFFRESCOUI_BUILT_MODULES)
	include(cmake/AffrescoUISignatures.cmake)
endif()
# SQLite: the record store of the data module (screens' "models" and their records)
if("data" IN_LIST AFFRESCOUI_BUILT_MODULES)
	include(cmake/AffrescoUISqlite.cmake)
endif()
# libvterm: the VT terminal emulator of the format's `terminal` node
if("view" IN_LIST AFFRESCOUI_BUILT_MODULES)
	include(cmake/AffrescoUITerminal.cmake)
endif()

# The Lucide icon font the templates and the rendering check use (decision D11), vendored and pinned by its hash: lucide.ttf
# of lucide-static 1.48.0 (examples/shared/fonts/README.md)
file(SHA256 ${CMAKE_CURRENT_SOURCE_DIR}/examples/shared/fonts/Lucide.ttf AFFRESCOUI_LUCIDE_SHA256)
if(NOT AFFRESCOUI_LUCIDE_SHA256 STREQUAL "eaf30a2a0d2ec0cfbf7ab69ed6dc6e39b7e5e2f0255c17856dcb0b73a15584bb")
	message(FATAL_ERROR "examples/shared/fonts/Lucide.ttf isn't lucide-static 1.48.0's lucide.ttf (its hash differs)")
endif()

# Strict warnings for our C++ code only (not for glad.c or dependencies)
if(MSVC)
	# /utf-8 isn't a warning, but goes wherever these do: the sources are UTF-8, and MSVC reads the ANSI code page
	set(AFFRESCOUI_WARNINGS /W4 /permissive- /utf-8)
else()
	set(AFFRESCOUI_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
		-Wnon-virtual-dtor -Woverloaded-virtual)
endif()

# PCRE2 and affresco::TextPattern: the regular expressions of the editor's find, the search service and documents
if("render" IN_LIST AFFRESCOUI_BUILT_MODULES OR "services" IN_LIST AFFRESCOUI_BUILT_MODULES
		OR "document" IN_LIST AFFRESCOUI_BUILT_MODULES)
	include(cmake/AffrescoUIRegex.cmake)
endif()

# miniaudio: the audio module's devices and decoders
if("audio" IN_LIST AFFRESCOUI_BUILT_MODULES)
	include(cmake/AffrescoUIAudio.cmake)
endif()

# AccessKit: the accessibility tree of each window, for screen readers (decision D8)
if("render" IN_LIST AFFRESCOUI_BUILT_MODULES)
	include(cmake/AffrescoUIAccessibility.cmake)
endif()
# tree-sitter and its grammars: the syntax service and the editor's highlighting, folds and brackets
if("services" IN_LIST AFFRESCOUI_BUILT_MODULES)
	include(cmake/AffrescoUISyntax.cmake)
endif()

# The library is a set of modules, each its own target. They depend on each other only as shown here; anything
# crossing a module boundary goes through the interfaces in core (ARCHITECTURE.md). Each module lists its sources in
# modules/<group>/<name>/CMakeLists.txt, so a new file touches only its own module's list. Three groups: modules/shared
# reaches neither side, and modules/ui (what draws) and modules/server (what serves) never reach each other. What each
# needs, and which are built, is in cmake/AffrescoUIModules.cmake.
#
#   core     interfaces + Signal: Executor, Channel, VersionControl, DocumentRules   (header-only)
#   notation the notations documents are written in: JSON, and Lisp (S-expressions)  core
#   lisp     the language: reader, compiler, machine, programs and their pure build  core, notation
#   data     records: typed models, SQLite, queries, the journal, migrations         core
#   render   rendering engine: windows, panels, text, OpenGL                         core
#   html     a window as the elements of a web page: read, kept up to date, written    core, render
#   document a built document with no window: rules, the checker, expressions, features core, data, lisp, notation
#   view     the nodes of a screen: types, properties, layout, events, the runtime    document, render, services
#   format   both of them, for an application that shows screens                      document, view
#   telemetry  what a server says about itself: spans, measurements, log lines       core   (modules/shared)
#   server   a server in Lisp: its document, its checks and its runtime               core, lisp, data   (modules/server)
#   themes   kits' components and themes' tokens, as Lisp files built in            core, lisp
#   vcs      version control: commits, branches, permission rules, review, change sets  core
#   channel  communication: process/stdio channels, the live protocol                core, notation
#   mcp      the Model Context Protocol: a server of tools and resources, an app's    core, channel
#   net      network: HTTP(S), SSE and WebSocket over libcurl                        core
#   remote   a client of a server: its contract, and its live connection             core   (modules/shared)
#   services services: folders, programs and JSON-RPC servers a screen calls         core
#   audio    audio: an output that mixes files, bytes, streams and generators       core   (AFFRESCOUI_AUDIO)
#   speech   speech: the person's words as text, recognised on their computer        core, net, audio
#   affrescoui  affresco::Screen, which puts them together                         all of the above
#   automation  scenarios: scripted checks a screen ships with, played headless     affrescoui
#   intelligence  providers of intelligence and the agent an app's assistant talks to  affrescoui, speech
#
# affrescoui_module(<name> <sources...>) makes the target affrescoui_<name> with the alias affrescoui::<name>, its
# public headers in the module's include/, its private ones in its src/, and the strict warnings.
function(affrescoui_module name)
	add_library(affrescoui_${name} ${ARGN})
	add_library(affrescoui::${name} ALIAS affrescoui_${name})
	target_include_directories(affrescoui_${name} PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
	target_compile_features(affrescoui_${name} PUBLIC cxx_std_23)
	set_target_properties(affrescoui_${name} PROPERTIES CXX_EXTENSIONS OFF)
	target_compile_options(affrescoui_${name} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${AFFRESCOUI_WARNINGS}>)
endfunction()

foreach(module IN LISTS AFFRESCOUI_BUILT_MODULES)
	add_subdirectory(modules/${AFFRESCOUI_GROUP_${module}}/${module})
endforeach()

# cmake --install: the libraries, their headers and the AffrescoUI package for find_package
if(AFFRESCOUI_INSTALL)
	include(cmake/AffrescoUIInstall.cmake)
endif()

if(AFFRESCOUI_PHONE)
	add_subdirectory(apps/ui/player) # the player: the example apps on a phone, and joining one that runs on a computer
endif()

if(AFFRESCOUI_WHOLE_SERVER)
	add_subdirectory(apps/server/serve) # a server in Lisp, served: `affrescoui serve`, and affrescoui_serve
endif()

if(AFFRESCOUI_BOTH_SIDES)
	add_subdirectory(apps/server) # its pages joined to the listener: a library, built where something uses it
endif()

if(AFFRESCOUI_BUILD_EXAMPLES)
	# affrescoui_launcher, the stock host: renders any screen and accepts peers; without a file it opens the Launcher
	add_executable(affrescoui_launcher apps/ui/launcher/host.cpp apps/ui/launcher/ChangesWindow.cpp
		apps/ui/launcher/Permissions.cpp apps/ui/launcher/Forms.cpp apps/ui/launcher/Lenses.cpp
		apps/ui/launcher/Opened.cpp apps/ui/launcher/PersonFiles.cpp apps/ui/launcher/Sculpt.cpp
		apps/ui/launcher/Style.cpp apps/ui/launcher/Portals.cpp apps/ui/launcher/Session.cpp apps/ui/launcher/Toolbox.cpp
		apps/ui/launcher/HostOptions.cpp apps/ui/launcher/Draw.cpp apps/ui/shared/MirrorLink.cpp
		apps/ui/shared/MirroredApp.cpp)
	target_link_libraries(affrescoui_launcher PRIVATE affrescoui::intelligence affrescoui::speech) # the assistant's
	# providers, and what the person says to it
	target_include_directories(affrescoui_launcher PRIVATE apps/ui/shared)
	target_include_directories(affrescoui_launcher SYSTEM PRIVATE external/glad/include)
	if(NOT EMSCRIPTEN) # the open apps' live tiles, drawn offscreen in the Launcher's context (a browser tab opens no app)
		target_sources(affrescoui_launcher PRIVATE apps/ui/launcher/Tiles.cpp)
		# "Open on another device": the panel, the code and the devices (a browser tab is the phone's end, below)
		target_sources(affrescoui_launcher PRIVATE apps/ui/launcher/Devices.cpp apps/ui/launcher/DevicesLink.cpp
			apps/ui/launcher/Join.cpp apps/ui/launcher/Joined.cpp) # "Join a running app": this computer as another's device
		if(AFFRESCOUI_TEST_DEVICES)
			target_compile_definitions(affrescoui_launcher PRIVATE AFFRESCOUI_TEST_DEVICES)
		endif()
		target_include_directories(affrescoui_launcher SYSTEM PRIVATE $<TARGET_PROPERTY:glfw,INTERFACE_INCLUDE_DIRECTORIES>)
	else()
		target_sources(affrescoui_launcher PRIVATE apps/ui/launcher/Mirror.cpp # the phone's end
			apps/ui/launcher/PageChannel.cpp # ... and a served page's
			apps/ui/launcher/Page.cpp apps/ui/launcher/FirstUse.cpp) # a page of the site: its apps, and what it asks when first used
	endif()
	# A proposal's evidence plays its scenarios; automation brings the library with it (linking both twice makes the
	# linker warn about a duplicate library)
	target_link_libraries(affrescoui_launcher PRIVATE affrescoui::automation)
	target_compile_options(affrescoui_launcher PRIVATE ${AFFRESCOUI_WARNINGS})
	if(EMSCRIPTEN) # the page's elements in place of its canvas, where the page asks for them
		target_link_libraries(affrescoui_launcher PRIVATE affrescoui::html)
	endif()
	target_compile_definitions(affrescoui_launcher PRIVATE AFFRESCOUI_EXAMPLES_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/examples")
	# The key whose signature on catalogue/index.json the Launcher trusts ("ed25519:..."): the release key's public half,
	# set by the release job; empty in a development build, which then trusts no catalogue (catalogue/README.md)
	set(AFFRESCOUI_CATALOGUE_KEY "" CACHE STRING "The public key that signs the Launcher's catalogue")
	target_compile_definitions(affrescoui_launcher PRIVATE AFFRESCOUI_CATALOGUE_KEY="${AFFRESCOUI_CATALOGUE_KEY}")
	if(WIN32) # the program's icon in Explorer and the taskbar: the AffrescoUI app icon (brand/)
		file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/affrescoui_launcher.rc"
			CONTENT "1 ICON \"${CMAKE_CURRENT_SOURCE_DIR}/brand/affrescoui.ico\"\n")
		target_sources(affrescoui_launcher PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/affrescoui_launcher.rc")
	endif()
	if(APPLE) # who the program is and why it wants the microphone, in the program itself: it isn't a bundle
		configure_file(apps/ui/launcher/Info.plist.in "${CMAKE_CURRENT_BINARY_DIR}/affrescoui_launcher.plist" @ONLY)
		target_link_options(affrescoui_launcher PRIVATE
			"SHELL:-Wl,-sectcreate,__TEXT,__info_plist,\"${CMAKE_CURRENT_BINARY_DIR}/affrescoui_launcher.plist\"")
		set_property(TARGET affrescoui_launcher APPEND PROPERTY LINK_DEPENDS
			"${CMAKE_CURRENT_BINARY_DIR}/affrescoui_launcher.plist")
		# Signed with no identity, as the linker's own signature leaves the plist out: macOS then knows the program by
		# the plist's identifier. A distributed program is signed again, with an identity
		add_custom_command(TARGET affrescoui_launcher POST_BUILD
			COMMAND codesign --force --sign - "$<TARGET_FILE:affrescoui_launcher>" VERBATIM)
	endif()
	# GPU surfaces: native OpenGL drawing in "surface" nodes, a shader, a cube and a blur (tests/render/surfaces)
	add_executable(affrescoui_surfaces tests/render/surfaces/main.cpp tests/render/surfaces/Surfaces.cpp)
	target_include_directories(affrescoui_surfaces SYSTEM PRIVATE external/glad/include)
	target_link_libraries(affrescoui_surfaces PRIVATE affrescoui)
	target_compile_options(affrescoui_surfaces PRIVATE ${AFFRESCOUI_WARNINGS})
	target_compile_definitions(affrescoui_surfaces PRIVATE
		AFFRESCOUI_SURFACES_SCREEN="${CMAKE_CURRENT_SOURCE_DIR}/tests/render/surfaces/surfaces.screen.json")
	# The document server, headless: documents and their history on disk, shared with people (apps/server/README.md);
	# and an app over the web
	if(AFFRESCOUI_BOTH_SIDES)
		add_executable(affrescoui_server apps/server/main.cpp)
		target_link_libraries(affrescoui_server PRIVATE affrescoui_app_server affrescoui::documents affrescoui::themes)
		target_compile_options(affrescoui_server PRIVATE ${AFFRESCOUI_WARNINGS})
	endif()
	# A host's own GLFW and OpenGL app, with a screen over its scene or on a turning quad (modules/ui/capi/example/README.md). Its
	# scene is OpenGL 4.1 core, with that backend's glad: not built with gles3, whose render module has the other loader
	if(AFFRESCOUI_BUILD_CAPI AND AFFRESCOUI_GL_BACKEND STREQUAL "gl41")
		add_executable(affrescoui_embed modules/ui/capi/example/main.cpp)
		target_link_libraries(affrescoui_embed PRIVATE affrescoui::capi) # GLFW and glad come with it
		target_include_directories(affrescoui_embed SYSTEM PRIVATE external/glad/include
			$<TARGET_PROPERTY:glfw,INTERFACE_INCLUDE_DIRECTORIES>)
		target_compile_options(affrescoui_embed PRIVATE ${AFFRESCOUI_WARNINGS})
		target_compile_definitions(affrescoui_embed PRIVATE AFFRESCOUI_EMBED_DIR="${CMAKE_CURRENT_SOURCE_DIR}/modules/ui/capi/example")
	endif()
endif()

if(AFFRESCOUI_BUILD_TESTS)
	find_package(Python3 COMPONENTS Interpreter)
	if(Python3_FOUND) # which module may reach which: no include or link crosses the groups (tools/quality/README.md)
		add_test(NAME directions COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/quality/directions.py)
	endif()
	if(AFFRESCOUI_WHOLE_SERVER)
		add_subdirectory(tests/server) # the server side's tests: no window, no renderer
	endif()
endif()
if(AFFRESCOUI_BUILD_TESTS AND AFFRESCOUI_BOTH_SIDES) # today's tests use all of both sides
	add_subdirectory(tests/render) # the rendering check
	add_subdirectory(tests/toolbox) # the Toolbox sweep: every tool in every example app
	add_subdirectory(tests/unit)   # the unit tests and the window tests
	if(Python3_FOUND AND NOT WIN32 AND NOT AFFRESCOUI_PLATFORM STREQUAL "sdl")
		add_subdirectory(tests/clients) # Osteria's clients in hidden windows, against affrescoui serve
	endif()
	add_subdirectory(tests/document) # the document on its own, with nothing that draws
	add_subdirectory(tests/conformance) # the language against the Clojure test suite, and the everyday probes
	target_link_libraries(affrescoui_unit_tests PRIVATE affrescoui::imaging) # tests/unit/imaging_*.cpp
	if(AFFRESCOUI_BUILD_CAPI)
		add_subdirectory(tests/capi) # the C API's test, compiled as C
	endif()
	# What affrescoui mcp tells an agent, with the test as the running app; it starts the program itself
	if(Python3_FOUND)
		add_test(NAME mcp COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp/test_affrescoui_mcp.py)
		set_tests_properties(mcp PROPERTIES ENVIRONMENT "AFFRESCOUI_PROGRAM=$<TARGET_FILE:affrescoui_cli>")
		# tests/perf/tokens.py reads a screen's includes as the host merges them
		# examples/shared/languages/ is what tools/notation/lisp_examples.py writes from its JSON; every app's lisp/ is
		# written by hand
		add_test(NAME cli_lisp_examples COMMAND Python3::Interpreter
			${CMAKE_CURRENT_SOURCE_DIR}/tools/notation/lisp_examples.py --check --cli $<TARGET_FILE:affrescoui_cli>)
		# The examples' Lisp code writes no old spelling: each place kept has its reason and is counted in its app's
		# tools/notation/idioms/ file, and every example's code has one (the counter's own tests and the lock's first)
		add_test(NAME cli_lisp_idioms COMMAND Python3::Interpreter
			${CMAKE_CURRENT_SOURCE_DIR}/tools/notation/lisp_idioms.py --check --self-test)
		add_test(NAME perf_tokens COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tests/perf/test_tokens.py)
		add_test(NAME perf_harness COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tests/perf/test_harness.py)
		# The end-to-end tests of the apps written both as JSON and as a Lisp program: each version has its own
		# (<name> for the JSON, <name>_lisp for the program)
		foreach(notation json lisp)
			set(suffix "")
			if(notation STREQUAL "lisp")
				set(suffix _lisp)
			endif()
			# The game launcher example, end to end: host, MCP server, a proposal, an approval, a picture
			add_test(NAME mcp_game_launcher${suffix} COMMAND Python3::Interpreter
				${CMAKE_CURRENT_SOURCE_DIR}/examples/arcadia/${notation}/e2e_test.py ${CMAKE_BINARY_DIR})
			# Sinopia's slide sorter installed into Tempera by an agent, reviewed, docked and undone
			# (examples/tempera/<notation>/sorter)
			add_test(NAME tempera_sorter_e2e${suffix} COMMAND Python3::Interpreter
				${CMAKE_CURRENT_SOURCE_DIR}/examples/tempera/${notation}/sorter/e2e_test.py ${CMAKE_BINARY_DIR})
			# Orrery end to end on affrescoui_launcher: MCP server, a revision, an approval, a picture (examples/orrery)
			add_test(NAME mcp_orrery${suffix} COMMAND Python3::Interpreter
				${CMAKE_CURRENT_SOURCE_DIR}/examples/orrery/${notation}/e2e_test.py ${CMAKE_BINARY_DIR})
		endforeach()
		# The assistant add-on end to end: a request from inside the app, the agent's proposal, accepted and rejected
		add_test(NAME assistant_e2e COMMAND Python3::Interpreter
			${CMAKE_CURRENT_SOURCE_DIR}/examples/shared/addons/assistant/e2e_test.py ${CMAKE_BINARY_DIR})
		# The editor server end to end: run --nrepl, the port file, describe, clone and a client's own form
		add_test(NAME nrepl_smoke COMMAND Python3::Interpreter
			${CMAKE_CURRENT_SOURCE_DIR}/tests/nrepl/smoke_test.py ${CMAKE_BINARY_DIR})
		# The host's own agent end to end, no MCP: an openai-compatible fake server on the loopback, --ask, a proposal
		add_test(NAME intelligence_e2e COMMAND Python3::Interpreter
			${CMAKE_CURRENT_SOURCE_DIR}/tests/intelligence/e2e_test.py ${CMAKE_BINARY_DIR})
	endif()
endif()

if(AFFRESCOUI_BUILD_TOOLS)
	add_subdirectory(tools/affrescoui) # the affrescoui command-line tool
	if(TARGET affrescoui_unit_tests) # tests/unit/catalogue.cpp runs `affrescoui catalogue check`
		target_compile_definitions(affrescoui_unit_tests PRIVATE AFFRESCOUI_CLI="$<TARGET_FILE:affrescoui_cli>")
		add_dependencies(affrescoui_unit_tests affrescoui_cli)
	endif()
endif()

if(AFFRESCOUI_BUILD_FUZZERS OR AFFRESCOUI_COMPILE_FUZZ_SOURCES)
	add_subdirectory(tests/fuzz)
endif()

if(AFFRESCOUI_BUILD_BENCHMARKS)
	# Speed, allocations and memory of the workloads in tests/perf (its README); CI counts instructions with callgrind,
	# using valgrind's header when it is installed
	add_executable(affrescoui_bench tests/perf/bench.cpp tests/perf/allocations.cpp tests/perf/screens.cpp
		tests/perf/engine.cpp tests/perf/history.cpp tests/perf/views.cpp tests/perf/scaling_screens.cpp
		tests/perf/scaling_engine.cpp tests/perf/watch.cpp tests/perf/editor.cpp
		tests/perf/search.cpp tests/perf/forge.cpp tests/perf/canvas.cpp tests/perf/graph.cpp tests/perf/budgets.cpp
		tests/perf/syntax.cpp
		tests/perf/data.cpp
		tests/perf/lisp.cpp
		tests/perf/tempera.cpp
		tests/perf/commands.cpp
		tests/perf/tracking.cpp
		tests/perf/media.cpp
		tests/perf/morph.cpp
		tests/perf/lenses.cpp
		tests/perf/filter.cpp
		tests/perf/forms.cpp
		tests/perf/portals.cpp
		tests/perf/style.cpp
		tests/perf/sketch.cpp)
	# Expression.hpp and render's Headless.hpp (a frame drawn without presenting it) stay private
	target_include_directories(affrescoui_bench PRIVATE examples/shared apps/ui/shared
		$<TARGET_PROPERTY:affrescoui_view,INCLUDE_DIRECTORIES> modules/ui/render/src)
	target_include_directories(affrescoui_bench SYSTEM PRIVATE $<TARGET_PROPERTY:glfw,INTERFACE_INCLUDE_DIRECTORIES>)
	target_include_directories(affrescoui_bench SYSTEM PRIVATE ${AFFRESCOUI_GLAD_INCLUDE_DIRS}) # style.cpp's timer query
	target_sources(affrescoui_bench PRIVATE tests/perf/net.cpp) # its WebSocketFrames.hpp is in modules/shared/net/src
	target_include_directories(affrescoui_bench PRIVATE modules/shared/net/src)
	target_link_libraries(affrescoui_bench PRIVATE affrescoui)
	target_link_libraries(affrescoui_bench PRIVATE affrescoui::lisp)
	target_link_libraries(affrescoui_bench PRIVATE affrescoui::imaging)
	# media.cpp: scene3d's workloads, and audio's when the audio module is built
	target_link_libraries(affrescoui_bench PRIVATE affrescoui::scene3d $<$<BOOL:${AFFRESCOUI_AUDIO}>:affrescoui::audio>)
	target_compile_definitions(affrescoui_bench PRIVATE $<$<BOOL:${AFFRESCOUI_AUDIO}>:AFFRESCOUI_BENCH_AUDIO>)
	target_compile_definitions(affrescoui_bench PRIVATE
		AFFRESCOUI_EXAMPLES_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/examples"
		AFFRESCOUI_PERF_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/perf"
		AFFRESCOUI_FORGE_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/tests/render/forge/folder")
	set_target_properties(affrescoui_bench PROPERTIES CXX_EXTENSIONS OFF)
	target_compile_options(affrescoui_bench PRIVATE ${AFFRESCOUI_WARNINGS})
	# Modello's budgets (examples/modello): 200k triangles orbited and a pick, its own executable
	add_executable(affrescoui_perf_modello tests/perf/modello.cpp)
	target_include_directories(affrescoui_perf_modello PRIVATE modules/ui/render/src) # Headless.hpp
	target_include_directories(affrescoui_perf_modello SYSTEM PRIVATE $<TARGET_PROPERTY:glfw,INTERFACE_INCLUDE_DIRECTORIES>)
	target_link_libraries(affrescoui_perf_modello PRIVATE affrescoui affrescoui::scene3d)
	set_target_properties(affrescoui_perf_modello PROPERTIES CXX_EXTENSIONS OFF)
	target_compile_options(affrescoui_perf_modello PRIVATE ${AFFRESCOUI_WARNINGS})
endif()
