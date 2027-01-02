# documents: the document server (RFC 0003): documents and their history on disk, shared live with the people its
# tokens name
affrescoui_module(documents src/DocumentServer.cpp src/TokenFile.cpp src/UserInfoVerifier.cpp)
target_link_libraries(affrescoui_documents PUBLIC affrescoui::core affrescoui::document affrescoui::vcs
	affrescoui::channel affrescoui::net)
target_link_libraries(affrescoui_documents PRIVATE affrescoui::lisp affrescoui::notation)
