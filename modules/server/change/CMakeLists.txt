# change: a server's program changed while it runs: proposals, decisions, impact, access (README.md, RFC 0009 section 10)
affrescoui_module(change
	src/Access.cpp
	src/AccessLines.cpp
	src/AccessRecords.cpp
	src/AccessServer.cpp
	src/App.cpp
	src/Changes.cpp
	src/Clients.cpp
	src/Compared.cpp
	src/Deciding.cpp
	src/Impact.cpp
	src/Keys.cpp
	src/Reach.cpp
	src/Served.cpp
	src/Told.cpp
	src/Uses.cpp)
target_link_libraries(affrescoui_change PUBLIC affrescoui::core affrescoui::data affrescoui::vcs affrescoui::server_core
	affrescoui::contract affrescoui::remote PRIVATE affrescoui::lisp affrescoui::notation)
# Monocypher (cmake/AffrescoUISignatures.cmake), for the signature of a decision. Whoever else compiles its own copy: a static
# archive's object is taken once, whichever module needs it first
target_sources(affrescoui_change PRIVATE ${AFFRESCOUI_MONOCYPHER_SOURCES})
target_include_directories(affrescoui_change SYSTEM PRIVATE ${AFFRESCOUI_MONOCYPHER_DIR}
	${AFFRESCOUI_MONOCYPHER_DIR}/optional)
set_source_files_properties(${AFFRESCOUI_MONOCYPHER_SOURCES} PROPERTIES
	COMPILE_OPTIONS $<IF:$<C_COMPILER_ID:MSVC>,/w,-w> SKIP_LINTING ON)
