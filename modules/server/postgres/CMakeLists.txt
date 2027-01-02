# postgres: PostgreSQL under a data::Store (README.md, RFC 0009 sections 12.2 and 15); built with AFFRESCOUI_POSTGRES
affrescoui_module(postgres
	src/Connection.cpp
	src/Cursor.cpp
	src/Postgres.cpp
	src/PostgresDialect.cpp
	src/Settings.cpp
	src/PostgresWords.cpp)
target_link_libraries(affrescoui_postgres PUBLIC affrescoui::data PRIVATE affrescoui_libpq)
if(WIN32)
	target_link_libraries(affrescoui_postgres PRIVATE ws2_32)
endif()
