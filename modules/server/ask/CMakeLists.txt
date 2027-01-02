# ask: a server asked in words, and what reads a program cheaply for whoever answers (README.md, RFC 0009 section 8)
affrescoui_module(ask
	src/Asking.cpp
	src/Definitions.cpp
	src/Dialogue.cpp
	src/Ledger.cpp
	src/Model.cpp
	src/Talk.cpp)
target_link_libraries(affrescoui_ask PUBLIC affrescoui::core affrescoui::server_core affrescoui::server_work affrescoui::telemetry
	affrescoui::data PRIVATE affrescoui::contract)
