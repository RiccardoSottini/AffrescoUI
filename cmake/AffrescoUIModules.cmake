# The modules, and which of them this build has; included by CMakeLists.txt before the dependencies, so that a library
# is downloaded only when a module that is built needs it.
#
#   cmake --preset server                             a preset of CMakePresets.json: ui, server or everything
#   cmake -B build -DAFFRESCOUI_MODULES="render;audio"   by name: each brings what it needs, and nothing else
#
# AFFRESCOUI_MODULES holds names of modules, or of a group:
#   shared      what both sides are made of: no window, no fonts
#   ui          the interface's modules
#   server      the server's, and all the shared ones
#   everything  all of them (the default)
#
# A new module is one line below, after those it needs, and its folder modules/<group>/<name>. OPTIONAL names what it
# uses when it is there and works without. A module that links another without naming it here fails to configure when it
# is built alone.

set(AFFRESCOUI_MODULES everything CACHE STRING "The modules to build: names, or shared, ui, server, everything")
option(AFFRESCOUI_AUDIO "Build the audio module (modules/ui/audio) and play screens' sounds, through miniaudio" ON)
option(AFFRESCOUI_POSTGRES "Build the postgres module (modules/server/postgres): a server's records in PostgreSQL" OFF)

set(AFFRESCOUI_ALL_MODULES)

# Declares a module: its group (shared, ui or server), its name, and after NEEDS and OPTIONAL the modules it links.
# CROSSES names one of the other side that it still links (tools/quality/directions-allow.json says why): the module is then
# in no build of its own side alone. TARGET is its CMake target when that isn't affrescoui_<name>. Sets AFFRESCOUI_GROUP_<name>, AFFRESCOUI_NEEDS_<name>,
# AFFRESCOUI_USES_<name> and AFFRESCOUI_TARGET_<name>, and adds it to AFFRESCOUI_ALL_MODULES, whose order is the one the
# modules are built in.
macro(affrescoui_declare_module group name)
	cmake_parse_arguments(module "" "TARGET" "NEEDS;OPTIONAL;CROSSES" ${ARGN})
	foreach(needed IN LISTS module_NEEDS module_OPTIONAL module_CROSSES)
		if(NOT needed IN_LIST AFFRESCOUI_ALL_MODULES)
			message(FATAL_ERROR "The module ${name} needs ${needed}, which must be declared before it")
		endif()
		if(NOT AFFRESCOUI_GROUP_${needed} MATCHES "^(shared|${group})$" AND NOT needed IN_LIST module_CROSSES)
			message(FATAL_ERROR "The module ${name} (${group}) must not reach ${needed} (${AFFRESCOUI_GROUP_${needed}})")
		endif()
	endforeach()
	set(AFFRESCOUI_GROUP_${name} ${group})
	set(AFFRESCOUI_NEEDS_${name} ${module_NEEDS} ${module_CROSSES})
	set(AFFRESCOUI_CROSSES_${name} ${module_CROSSES})
	set(AFFRESCOUI_USES_${name} ${module_OPTIONAL})
	set(AFFRESCOUI_TARGET_${name} affrescoui_${name})
	if(module_TARGET)
		set(AFFRESCOUI_TARGET_${name} ${module_TARGET})
	endif()
	list(APPEND AFFRESCOUI_ALL_MODULES ${name})
endmacro()

affrescoui_declare_module(shared core)
affrescoui_declare_module(shared notation NEEDS core)
affrescoui_declare_module(shared lisp NEEDS core notation)
affrescoui_declare_module(shared data NEEDS core)
affrescoui_declare_module(shared vcs NEEDS core)
affrescoui_declare_module(shared channel NEEDS core notation)
affrescoui_declare_module(shared net NEEDS core)
affrescoui_declare_module(shared telemetry NEEDS core)
affrescoui_declare_module(shared mcp NEEDS core channel)
affrescoui_declare_module(shared remote NEEDS core) # a server, from its client's side: its contract, the live connection
affrescoui_declare_module(shared document NEEDS core data lisp notation remote) # a built document, with no window

affrescoui_declare_module(ui audio NEEDS core)
affrescoui_declare_module(ui render NEEDS core)
affrescoui_declare_module(ui export NEEDS render)
affrescoui_declare_module(ui html NEEDS render export) # export: the font subsets
affrescoui_declare_module(ui scene3d NEEDS core render)
affrescoui_declare_module(ui imaging NEEDS core render)
affrescoui_declare_module(ui services NEEDS core)
affrescoui_declare_module(ui themes NEEDS core lisp)
# view also makes affrescoui::format, which links it and document: what an application that shows screens names
affrescoui_declare_module(ui view NEEDS core document render services lisp notation export scene3d imaging OPTIONAL audio)
affrescoui_declare_module(ui speech NEEDS core net OPTIONAL audio)
affrescoui_declare_module(ui screen TARGET affrescoui NEEDS core render document view vcs channel net services data themes notation lisp
	OPTIONAL audio)
affrescoui_declare_module(ui automation NEEDS screen)
affrescoui_declare_module(ui intelligence NEEDS screen speech mcp)
affrescoui_declare_module(ui pages NEEDS screen html net imaging)
affrescoui_declare_module(ui capi NEEDS screen)

affrescoui_declare_module(server http NEEDS core net)
affrescoui_declare_module(server postgres NEEDS core data) # AFFRESCOUI_POSTGRES
affrescoui_declare_module(server documents NEEDS core vcs channel net document lisp notation)
# affrescoui_server is the program (apps/server)
affrescoui_declare_module(server server TARGET affrescoui_server_core NEEDS core notation lisp data telemetry)
affrescoui_declare_module(server contract NEEDS core notation server) # what a server offers one role: derived, compared
affrescoui_declare_module(server conform NEEDS core)                  # recorded exchanges, played against a server
affrescoui_declare_module(server api NEEDS core http server contract telemetry) # a server program over HTTP
# a server's work that waits: queues, jobs, workflows, calls to other systems
affrescoui_declare_module(server work TARGET affrescoui_server_work NEEDS server data telemetry net notation)
affrescoui_declare_module(server change NEEDS core remote lisp data vcs server contract) # a program changed while it runs
# What a review is shown of a server program: its cases, its states, recorded calls, its work done twice
affrescoui_declare_module(server evidence NEEDS core server data work notation)
affrescoui_declare_module(server graphql NEEDS core data http server contract api) # a server program in GraphQL
affrescoui_declare_module(server signin NEEDS core net data http server) # codes, tokens and sessions
# People's own programs beside a server's, which run as them and never as more
affrescoui_declare_module(server spaces NEEDS core data server work)
affrescoui_declare_module(server live NEEDS core telemetry http server signin) # every verb over one WebSocket
affrescoui_declare_module(server ask NEEDS core data telemetry server contract work) # asked in words, answered by a model
affrescoui_declare_module(server agents NEEDS core net mcp http server contract ask) # a server program for agents, over MCP
# where a server runs: its document, what it gives here, and a provider's files
affrescoui_declare_module(server infrastructure NEEDS core net notation lisp data telemetry server)

# The names asked for, the groups spelled out. A group leaves out what an option of its own turned off
set(AFFRESCOUI_BUILT_MODULES core)
foreach(asked IN LISTS AFFRESCOUI_MODULES)
	if(asked MATCHES "^(shared|ui|server|everything)$")
		foreach(name IN LISTS AFFRESCOUI_ALL_MODULES)
			if((name STREQUAL "audio" AND NOT AFFRESCOUI_AUDIO) OR (name STREQUAL "capi" AND NOT AFFRESCOUI_BUILD_CAPI))
				continue()
			endif()
			if(name STREQUAL "postgres" AND NOT AFFRESCOUI_POSTGRES)
				continue()
			endif()
			if(AFFRESCOUI_CROSSES_${name} AND NOT asked STREQUAL "everything")
				continue()
			endif()
			if(asked STREQUAL "everything" OR AFFRESCOUI_GROUP_${name} STREQUAL asked
					OR (asked STREQUAL "server" AND AFFRESCOUI_GROUP_${name} STREQUAL "shared"))
				list(APPEND AFFRESCOUI_BUILT_MODULES ${name})
			endif()
		endforeach()
	elseif(asked IN_LIST AFFRESCOUI_ALL_MODULES)
		list(APPEND AFFRESCOUI_BUILT_MODULES ${asked})
	else()
		list(JOIN AFFRESCOUI_ALL_MODULES ", " known)
		message(FATAL_ERROR "AFFRESCOUI_MODULES names '${asked}', which is neither a group (shared, ui, server, "
			"everything) nor a module: ${known}")
	endif()
endforeach()
if(EMSCRIPTEN) # a browser has no threads, which the audio module's events and stream decoder need
	list(REMOVE_ITEM AFFRESCOUI_BUILT_MODULES audio)
endif()
if(EMSCRIPTEN OR IOS OR ANDROID) # a browser tab and a phone serve nobody
	list(REMOVE_ITEM AFFRESCOUI_BUILT_MODULES pages http postgres documents server contract conform api graphql work evidence change
		signin live ask agents infrastructure)
endif()

# ... and what they need: from the last module to the first, since each is declared after those it needs
set(modules ${AFFRESCOUI_ALL_MODULES})
list(REVERSE modules)
foreach(name IN LISTS modules)
	if(name IN_LIST AFFRESCOUI_BUILT_MODULES)
		list(APPEND AFFRESCOUI_BUILT_MODULES ${AFFRESCOUI_NEEDS_${name}})
	endif()
endforeach()
set(modules)
foreach(name IN LISTS AFFRESCOUI_ALL_MODULES)
	if(name IN_LIST AFFRESCOUI_BUILT_MODULES)
		list(APPEND modules ${name})
	endif()
endforeach()
set(AFFRESCOUI_BUILT_MODULES ${modules}) # each once, in the order they are built
unset(modules)

# The switches beside AFFRESCOUI_MODULES say what is built, for the modules and programs that read them. A
# variable hides the cached one of the same name, so each is set only where they differ
if("audio" IN_LIST AFFRESCOUI_BUILT_MODULES AND NOT AFFRESCOUI_AUDIO)
	set(AFFRESCOUI_AUDIO ON)
elseif(NOT "audio" IN_LIST AFFRESCOUI_BUILT_MODULES)
	set(AFFRESCOUI_AUDIO OFF)
endif()
if("capi" IN_LIST AFFRESCOUI_BUILT_MODULES AND NOT AFFRESCOUI_BUILD_CAPI)
	set(AFFRESCOUI_BUILD_CAPI ON)
elseif(NOT "capi" IN_LIST AFFRESCOUI_BUILT_MODULES)
	set(AFFRESCOUI_BUILD_CAPI OFF)
endif()
if("postgres" IN_LIST AFFRESCOUI_BUILT_MODULES AND NOT AFFRESCOUI_POSTGRES)
	set(AFFRESCOUI_POSTGRES ON)
elseif(NOT "postgres" IN_LIST AFFRESCOUI_BUILT_MODULES AND AFFRESCOUI_POSTGRES)
	set(AFFRESCOUI_POSTGRES OFF)
endif()

list(JOIN AFFRESCOUI_BUILT_MODULES " " built)
message(STATUS "AffrescoUI modules: ${built}")

# The programs, the command-line tool and the benchmarks use the whole interface: without it they aren't built.
# AFFRESCOUI_WHOLE_INTERFACE says whether it is there
set(AFFRESCOUI_WHOLE_INTERFACE ON)
foreach(name automation intelligence html)
	if(NOT name IN_LIST AFFRESCOUI_BUILT_MODULES)
		set(AFFRESCOUI_WHOLE_INTERFACE OFF)
	endif()
endforeach()
# ... and the server's tests use every shared module and every one of the server's, postgres when it is there:
# AFFRESCOUI_WHOLE_SERVER
set(AFFRESCOUI_WHOLE_SERVER ON)
foreach(name IN LISTS AFFRESCOUI_ALL_MODULES)
	if(NOT AFFRESCOUI_GROUP_${name} STREQUAL "ui" AND NOT AFFRESCOUI_CROSSES_${name}
			AND NOT name STREQUAL "postgres" AND NOT name IN_LIST AFFRESCOUI_BUILT_MODULES)
		set(AFFRESCOUI_WHOLE_SERVER OFF)
	endif()
endforeach()
if(NOT AFFRESCOUI_WHOLE_INTERFACE)
	foreach(program BUILD_EXAMPLES BUILD_TOOLS BUILD_BENCHMARKS BUILD_FUZZERS COMPILE_FUZZ_SOURCES)
		if(AFFRESCOUI_${program})
			message(STATUS "AFFRESCOUI_${program} is off in this build: it needs the whole interface")
		endif()
		set(AFFRESCOUI_${program} OFF)
	endforeach()
endif()
# The server program, and today's tests and fuzz targets, use both sides: AFFRESCOUI_BOTH_SIDES
set(AFFRESCOUI_BOTH_SIDES ${AFFRESCOUI_WHOLE_INTERFACE})
foreach(name pages http documents server contract conform api graphql work evidence change
		signin live ask agents infrastructure)
	if(NOT name IN_LIST AFFRESCOUI_BUILT_MODULES)
		set(AFFRESCOUI_BOTH_SIDES OFF)
	endif()
endforeach()
if(AFFRESCOUI_WHOLE_INTERFACE AND NOT AFFRESCOUI_BOTH_SIDES)
	set(AFFRESCOUI_BUILD_FUZZERS OFF)
	set(AFFRESCOUI_COMPILE_FUZZ_SOURCES OFF)
endif()
