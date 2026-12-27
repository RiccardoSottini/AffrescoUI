# speech: the recogniser a host gives its screens for the "listen" step (README.md here): a speech-to-text server on the
# person's own computer, or macOS's recogniser on the device. Uses core (the Recogniser interface), net (the server) and
# audio (the microphone); without the audio module it says that there is none.
affrescoui_module(speech
	src/Server.cpp           # what a local server is sent, and what it answers
	src/ServerRecogniser.cpp # the samples gathered and sent to it
	src/Transcript.cpp       # a recogniser's results as one text
	src/Frames.cpp)          # what the macOS helper writes to the host
if(NOT AFFRESCOUI_AUDIO OR AFFRESCOUI_PHONE) # a phone reaches no server (net) and its recogniser isn't connected yet
	target_sources(affrescoui_speech PRIVATE src/SpeechNone.cpp)
else()
	target_sources(affrescoui_speech PRIVATE src/Speech.cpp)
	target_link_libraries(affrescoui_speech PRIVATE affrescoui::audio)
	if(APPLE)
		# The microphone and the system's recogniser, in a process apart (runHelper())
		target_sources(affrescoui_speech PRIVATE src/mac/Helper.mm src/mac/HelperMain.mm)
		set_source_files_properties(src/mac/Helper.mm src/mac/HelperMain.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
		target_link_libraries(affrescoui_speech PRIVATE "-framework Foundation" "-framework AVFoundation" "-framework Speech")
	endif()
endif()
target_link_libraries(affrescoui_speech PUBLIC affrescoui::core affrescoui::net PRIVATE nlohmann_json::nlohmann_json)
