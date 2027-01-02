# telemetry: what a program says about itself: spans, trace ids, measurements, log lines and where they go (README.md)
affrescoui_module(telemetry
	src/Call.cpp
	src/Histogram.cpp
	src/LineSink.cpp
	src/Log.cpp
	src/Measure.cpp
	src/MemorySink.cpp
	src/Meter.cpp
	src/OtlpJson.cpp
	src/OtlpSink.cpp
	src/Stretches.cpp
	src/TableReader.cpp
	src/TableSink.cpp
	src/Telemetry.cpp
	src/Trace.cpp
	src/TraceContext.cpp
	src/TraceText.cpp
	src/Vocabulary.cpp
	src/Words.cpp)
# Its own folders, whichever group's folder it is in
target_include_directories(affrescoui_telemetry PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(affrescoui_telemetry PUBLIC affrescoui::core nlohmann_json::nlohmann_json)
