# Install rules and the AffrescoUI CMake package, included by CMakeLists.txt when AFFRESCOUI_INSTALL is on.
#
#   cmake --install build --prefix <prefix>
#
# installs the module libraries, their public headers (affresco/...), the license files and the package
# <prefix>/lib/cmake/AffrescoUI, so an application can write
#
#   find_package(AffrescoUI 2.0 CONFIG REQUIRED)
#   target_link_libraries(app PRIVATE affrescoui::affrescoui)
#
# or, for some of the modules and only what they need,
#
#   find_package(AffrescoUI 2.0 CONFIG REQUIRED COMPONENTS vcs)
#   target_link_libraries(app PRIVATE affrescoui::vcs)
#
# The dependencies are installed into the same prefix: the exact nlohmann/json, GLFW and FreeType this build pinned. The public
# header core/Json.hpp includes nlohmann/json, whose types carry its version in their names (json_abi_v3_11_3), so
# another version wouldn't link; and the static render library leaves GLFW to the application's link, which should be
# the GLFW it was tested with. AffrescoUIConfig.cmake finds them with find_dependency, so each is still one package an
# application that uses it too shares.
#
# Only static libraries are supported. The log sink (core/Log.hpp) is a static inside an inline function: with
# shared libraries each one could get its own copy (hidden visibility, Windows DLLs), and setLogSink() wouldn't reach
# them all. Making shared libraries work needs a compiled home for the sink and exported symbols.

if(BUILD_SHARED_LIBS)
	message(FATAL_ERROR "AFFRESCOUI_INSTALL needs static libraries (BUILD_SHARED_LIBS=OFF): "
		"cmake/AffrescoUIInstall.cmake explains why")
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# AffrescoUIConfig.cmake asks for AFFRESCOUI_JSON_VERSION and AFFRESCOUI_GLFW_VERSION, which CMakeLists.txt pins
set(AFFRESCOUI_PACKAGE_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/AffrescoUI)

# Each module is a component of the package, with an export file of its own (AffrescoUI_<module>Targets.cmake), so
# that a program that asks for version control alone is never asked for GLFW. They are exported as affrescoui::<module>,
# the same names as the aliases add_subdirectory users link to; the screen module's is affrescoui::affrescoui, and the
# server module's affrescoui::server_core.

# The libraries built here for a module (HarfBuzz as one static library, the regular expressions, tree-sitter), installed
# as ours: "<module it is exported with>:<its name>". FreeType installs its own package, found by AffrescoUIConfig.cmake.
# render, services and document use regex, so it is a part of its own
set(AFFRESCOUI_PACKAGE_LIBRARIES regex:regex render:harfbuzz export:harfbuzz_subset services:syntax)

set(AFFRESCOUI_PACKAGE_PARTS core regex ${AFFRESCOUI_BUILT_MODULES})
list(REMOVE_DUPLICATES AFFRESCOUI_PACKAGE_PARTS) # what the package can hold, each part after those it needs
if("postgres" IN_LIST AFFRESCOUI_PACKAGE_PARTS) # its client library isn't ours to install: only programs here link them
	list(REMOVE_ITEM AFFRESCOUI_PACKAGE_PARTS postgres infrastructure)
endif()
if(NOT TARGET affrescoui_regex)
	list(REMOVE_ITEM AFFRESCOUI_PACKAGE_PARTS regex)
endif()
set(AFFRESCOUI_PACKAGE_NEEDS) # what each needs, as the lines of AffrescoUIConfig.cmake that say so
foreach(part IN LISTS AFFRESCOUI_PACKAGE_PARTS)
	set(targets)
	set(needs ${AFFRESCOUI_NEEDS_${part}})
	if(part STREQUAL "regex")
		set(needs core)
	else()
		set(target ${AFFRESCOUI_TARGET_${part}})
		string(REGEX REPLACE "^affrescoui_" "" exported ${target})
		set_target_properties(${target} PROPERTIES EXPORT_NAME ${exported})
		get_target_property(folder ${target} SOURCE_DIR)
		install(DIRECTORY ${folder}/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
		list(APPEND targets ${target})
		foreach(optional IN LISTS AFFRESCOUI_USES_${part})
			if(optional IN_LIST AFFRESCOUI_BUILT_MODULES)
				list(APPEND needs ${optional})
			endif()
		endforeach()
		if(part MATCHES "^(render|services|document)$")
			list(APPEND needs regex)
		endif()
	endif()
	foreach(library IN LISTS AFFRESCOUI_PACKAGE_LIBRARIES)
		if(library MATCHES "^${part}:(.+)$")
			list(APPEND targets affrescoui_${CMAKE_MATCH_1})
		endif()
	endforeach()
	if(part STREQUAL "view") # affrescoui::format, which links it and document, with no files of its own
		set_target_properties(affrescoui_format PROPERTIES EXPORT_NAME format)
		list(APPEND targets affrescoui_format)
	endif()
	if(part STREQUAL "render" AND TARGET affrescoui_accesskit) # cmake/AffrescoUIAccessibility.cmake installs its files
		list(APPEND targets affrescoui_accesskit)
	endif()
	install(TARGETS ${targets} EXPORT AffrescoUI_${part}Targets
		ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
		INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
	install(EXPORT AffrescoUI_${part}Targets NAMESPACE affrescoui:: DESTINATION ${AFFRESCOUI_PACKAGE_DIR})
	string(APPEND AFFRESCOUI_PACKAGE_NEEDS "set(AffrescoUI_NEEDS_${part} ${needs})\n")
endforeach()
string(REPLACE ";" " " AFFRESCOUI_PACKAGE_NEEDS "${AFFRESCOUI_PACKAGE_NEEDS}")
# What find_package gives when it names no component: the interface's modules and what they need, else the shared ones
set(AFFRESCOUI_PACKAGE_DEFAULT)
foreach(group ui shared)
	foreach(module IN LISTS AFFRESCOUI_BUILT_MODULES)
		if(AFFRESCOUI_GROUP_${module} STREQUAL group)
			list(APPEND AFFRESCOUI_PACKAGE_DEFAULT ${module})
		endif()
	endforeach()
	if(AFFRESCOUI_PACKAGE_DEFAULT)
		break()
	endif()
endforeach()
list(JOIN AFFRESCOUI_PACKAGE_DEFAULT " " AFFRESCOUI_PACKAGE_DEFAULT)
list(JOIN AFFRESCOUI_PACKAGE_PARTS " " AFFRESCOUI_PACKAGE_PARTS)

configure_package_config_file(${PROJECT_SOURCE_DIR}/cmake/AffrescoUIConfig.cmake.in
	${PROJECT_BINARY_DIR}/AffrescoUIConfig.cmake INSTALL_DESTINATION ${AFFRESCOUI_PACKAGE_DIR})
# Semantic Versioning: only a major version may break the API, so find_package(AffrescoUI 2.0) accepts 2.* only
write_basic_package_version_file(${PROJECT_BINARY_DIR}/AffrescoUIConfigVersion.cmake
	COMPATIBILITY SameMajorVersion)
install(FILES ${PROJECT_BINARY_DIR}/AffrescoUIConfig.cmake ${PROJECT_BINARY_DIR}/AffrescoUIConfigVersion.cmake
	DESTINATION ${AFFRESCOUI_PACKAGE_DIR})

# Apache-2.0 asks redistributors to pass on the NOTICE file
install(FILES LICENSE NOTICE THIRD_PARTY_NOTICES.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
