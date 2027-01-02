# signin: who a connection speaks for: codes, devices' tokens and sessions, kept hashed (README.md, RFC 0009 section 9)
affrescoui_module(signin
	src/Book.cpp
	src/Grant.cpp
	src/HandingOn.cpp
	src/Routes.cpp
	src/SignIn.cpp
	src/SqliteVault.cpp)
target_link_libraries(affrescoui_signin PUBLIC affrescoui::core affrescoui::server_core affrescoui::http affrescoui::net
	PRIVATE affrescoui::data)
