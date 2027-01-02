# libpq 18.7, PostgreSQL's own client library, for the postgres module (modules/server/postgres), included by
# CMakeLists.txt when AFFRESCOUI_POSTGRES is on.
#
# An installed libpq is used where CMake finds one of 16 or later (`libpq-dev`): `sslrootcert=system`, which the module
# asks for, came with 16. Else PostgreSQL's release archive is downloaded, pinned by its hash like the other
# dependencies, and libpq alone is built out of it, by its own configure and make, as a static library: with OpenSSL 3
# (the system's, `libssl-dev`; on macOS Homebrew's `openssl@3`), and without anything else it can use. Windows has no
# such build here: there it must be found. AFFRESCOUI_SYSTEM_LIBPQ=OFF builds the pinned one in any case.

option(AFFRESCOUI_SYSTEM_LIBPQ "Use an installed libpq if there is one, instead of building the pinned one" ON)

set(AFFRESCOUI_LIBPQ_VERSION 18.7)
add_library(affrescoui_libpq INTERFACE)

if(AFFRESCOUI_SYSTEM_LIBPQ OR WIN32)
	find_package(PostgreSQL 16 QUIET)
endif()
if(PostgreSQL_FOUND)
	message(STATUS "libpq: ${PostgreSQL_VERSION_STRING}, installed")
	target_include_directories(affrescoui_libpq SYSTEM INTERFACE ${PostgreSQL_INCLUDE_DIRS})
	target_link_libraries(affrescoui_libpq INTERFACE ${PostgreSQL_LIBRARIES})
elseif(WIN32)
	message(FATAL_ERROR "AFFRESCOUI_POSTGRES needs libpq 16 or later, which wasn't found: PostgreSQL_ROOT says where it is")
else()
	if(APPLE AND NOT OPENSSL_ROOT_DIR AND NOT DEFINED ENV{OPENSSL_ROOT_DIR})
		foreach(folder /opt/homebrew/opt/openssl@3 /usr/local/opt/openssl@3) # macOS has no OpenSSL of its own
			if(EXISTS ${folder}/include/openssl/ssl.h)
				set(OPENSSL_ROOT_DIR ${folder})
			endif()
		endforeach()
	endif()
	find_package(OpenSSL 3 REQUIRED)
	find_program(AFFRESCOUI_MAKE NAMES gmake make REQUIRED)
	FetchContent_Declare(postgresql
		URL https://ftp.postgresql.org/pub/source/v${AFFRESCOUI_LIBPQ_VERSION}/postgresql-${AFFRESCOUI_LIBPQ_VERSION}.tar.bz2
		URL_HASH SHA256=441dfae4280cae3e0425e5f876f80559fb0731c140f1aae22b3e5a54d0411bfd
		SOURCE_SUBDIR affrescoui-builds-its-client-only SYSTEM) # a folder it doesn't have: nothing of it is configured
	FetchContent_MakeAvailable(postgresql)
	set(folder ${CMAKE_BINARY_DIR}/libpq)
	set(libraries ${folder}/src/interfaces/libpq/libpq.a ${folder}/src/common/libpgcommon_shlib.a
		${folder}/src/port/libpgport_shlib.a)
	get_filename_component(openssl_libraries ${OPENSSL_SSL_LIBRARY} DIRECTORY)
	set(flags "-O2 -fPIC -w")
	if(APPLE AND CMAKE_OSX_DEPLOYMENT_TARGET)
		string(APPEND flags " -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
	endif()
	file(MAKE_DIRECTORY ${folder} ${folder}/src/include)
	add_custom_command(OUTPUT ${libraries}
		COMMAND ${CMAKE_COMMAND} -E env --unset=MAKEFLAGS --unset=MAKELEVEL "CC=${CMAKE_C_COMPILER}" "CFLAGS=${flags}"
			${postgresql_SOURCE_DIR}/configure --quiet --with-ssl=openssl --with-includes=${OPENSSL_INCLUDE_DIR}
			--with-libraries=${openssl_libraries} --without-readline --without-icu --without-zlib --disable-rpath
			> configure.log
		COMMAND ${CMAKE_COMMAND} -E env --unset=MAKEFLAGS --unset=MAKELEVEL ${AFFRESCOUI_MAKE} -s
			-C src/interfaces/libpq libpq.a > make.log
		COMMAND ${CMAKE_COMMAND} -E env --unset=MAKEFLAGS --unset=MAKELEVEL ${AFFRESCOUI_MAKE} -s
			-C src/common libpgcommon_shlib.a >> make.log
		COMMAND ${CMAKE_COMMAND} -E env --unset=MAKEFLAGS --unset=MAKELEVEL ${AFFRESCOUI_MAKE} -s
			-C src/port libpgport_shlib.a >> make.log
		WORKING_DIRECTORY ${folder} COMMENT "Building libpq ${AFFRESCOUI_LIBPQ_VERSION}" VERBATIM)
	add_custom_target(affrescoui_libpq_build DEPENDS ${libraries})
	add_dependencies(affrescoui_libpq affrescoui_libpq_build)
	target_include_directories(affrescoui_libpq SYSTEM INTERFACE ${postgresql_SOURCE_DIR}/src/interfaces/libpq
		${postgresql_SOURCE_DIR}/src/include ${folder}/src/include)
	target_link_libraries(affrescoui_libpq INTERFACE ${libraries} OpenSSL::SSL OpenSSL::Crypto m)
endif()
