# libFuzzer targets for what comes from outside the app (README.md). Added by the top-level CMakeLists.txt when
# AFFRESCOUI_BUILD_FUZZERS is on, which also instruments the whole build.

# Themes.cpp, which every target links: built once
if(AFFRESCOUI_BUILD_FUZZERS OR AFFRESCOUI_COMPILE_FUZZ_SOURCES)
	add_library(affrescoui_fuzz_themes OBJECT Themes.cpp)
	target_link_libraries(affrescoui_fuzz_themes PUBLIC affrescoui::themes) # installed by Themes.cpp
	target_compile_features(affrescoui_fuzz_themes PRIVATE cxx_std_23)
	set_target_properties(affrescoui_fuzz_themes PROPERTIES CXX_EXTENSIONS OFF)
	target_compile_options(affrescoui_fuzz_themes PRIVATE ${AFFRESCOUI_WARNINGS})
endif()

# One target: tests/fuzz/<name>.cpp, linked with libFuzzer's main, Themes.cpp, nlohmann_json (Fuzz.hpp reads JSON) and
# the given libraries. A target given affrescoui::format also sees its private headers (Expression.hpp, ...). With only
# AFFRESCOUI_COMPILE_FUZZ_SOURCES on, an object library instead: compiled, so tools that read the build see it, never
# linked
function(affrescoui_fuzzer name)
	if(AFFRESCOUI_BUILD_FUZZERS)
		add_executable(affrescoui_fuzz_${name} ${name}.cpp)
		target_link_options(affrescoui_fuzz_${name} PRIVATE -fsanitize=fuzzer)
	else()
		add_library(affrescoui_fuzz_${name} OBJECT ${name}.cpp)
	endif()
	target_link_libraries(affrescoui_fuzz_${name} PRIVATE ${ARGN} affrescoui_fuzz_themes nlohmann_json::nlohmann_json)
	if(affrescoui::format IN_LIST ARGN)
		target_include_directories(affrescoui_fuzz_${name} PRIVATE
			$<TARGET_PROPERTY:affrescoui_view,INCLUDE_DIRECTORIES>)
	endif()
	target_compile_features(affrescoui_fuzz_${name} PRIVATE cxx_std_23)
	set_target_properties(affrescoui_fuzz_${name} PROPERTIES CXX_EXTENSIONS OFF)
	target_compile_options(affrescoui_fuzz_${name} PRIVATE ${AFFRESCOUI_WARNINGS})
	# The template the targets load (jsonTemplate() in Fuzz.hpp), and the checkout, for the fonts: not from __FILE__,
	# which a compiler cache (CCACHE_BASEDIR in CI) makes relative to the build
	target_compile_definitions(affrescoui_fuzz_${name} PRIVATE
		AFFRESCOUI_FUZZ_TEMPLATE="${CMAKE_CURRENT_SOURCE_DIR}/template.screen.json"
		AFFRESCOUI_FUZZ_CHECKOUT="${PROJECT_SOURCE_DIR}")
endfunction()

affrescoui_fuzzer(json affrescoui::core)
affrescoui_fuzzer(notation affrescoui::notation) # the Lisp notation: reading any text, writing any value
affrescoui_fuzzer(lisp affrescoui::lisp) # the Lisp language: reader, evaluator, macro expansion, limits
affrescoui_fuzzer(expression affrescoui::format) # Expression.hpp
affrescoui_fuzzer(diff_functions affrescoui::format) # diffLines, atPointer, applyPatch, formatJson
affrescoui_fuzzer(revision affrescoui::format affrescoui::vcs affrescoui::lisp)
affrescoui_fuzzer(undo affrescoui::format affrescoui::vcs affrescoui::lisp)
affrescoui_fuzzer(sculpt affrescoui::format affrescoui::vcs affrescoui::lisp) # Sculpt's planners, both notations
affrescoui_fuzzer(judge affrescoui::format affrescoui::vcs affrescoui::lisp) # the rules' shortcuts against the full judge
affrescoui_fuzzer(migrate affrescoui::format) # version 1 files (SCREEN_FORMAT.md, "Migrating from version 1")
affrescoui_fuzzer(session affrescoui::format affrescoui::vcs affrescoui::channel)
# The command messages (getCommands, runCommand, ...), over a service that keeps runs waiting
affrescoui_fuzzer(commands affrescoui::format affrescoui::vcs affrescoui::channel)
affrescoui_fuzzer(delta affrescoui::vcs)
affrescoui_fuzzer(merge affrescoui::vcs) # the three-way merge of documents (vcs/Merge.hpp)
affrescoui_fuzzer(policy affrescoui::format affrescoui::vcs)
affrescoui_fuzzer(text affrescoui::render)
target_include_directories(affrescoui_fuzz_text PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src) # PaintRecorder.hpp
affrescoui_fuzzer(richtext affrescoui::render)
affrescoui_fuzzer(layout affrescoui)
target_include_directories(affrescoui_fuzz_layout PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src) # Headless.hpp
# Partial updates in verify mode: any screen and steps give the panels a full pass gives (format::Verify)
affrescoui_fuzzer(updates affrescoui)
target_include_directories(affrescoui_fuzz_updates PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src) # Headless.hpp
# Morph: scripts of changes, time and scrubbing on two windows, Morph on and off; settled, they show the same panels
affrescoui_fuzzer(morph affrescoui)
target_include_directories(affrescoui_fuzz_morph PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src # Headless.hpp
	${PROJECT_SOURCE_DIR}/tests/unit ${PROJECT_SOURCE_DIR}/apps/ui/shared) # MorphTwins.hpp, and the Templates.hpp it uses
# Lenses: scripts of changes, lens switches and edits through a lens, beside a twin never lensed; cleared, the same
affrescoui_fuzzer(lenses affrescoui)
target_include_directories(affrescoui_fuzz_lenses PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src # Headless.hpp
	${PROJECT_SOURCE_DIR}/tests/unit ${PROJECT_SOURCE_DIR}/apps/ui/shared) # MorphTwins.hpp, and the Templates.hpp it uses
# Portals: scripts of portals opened and closed, revisions, Sculpt gestures and list changes, beside a twin with none;
# each portal shows what a fresh one of its part shows, and closed, none leaves a reader behind
affrescoui_fuzzer(places affrescoui affrescoui::format) # where a drawn region lands (format/src/draw/Places.hpp)
target_include_directories(affrescoui_fuzz_places PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src) # Headless.hpp
affrescoui_fuzzer(portals affrescoui)
target_include_directories(affrescoui_fuzz_portals PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src # Headless.hpp
	${PROJECT_SOURCE_DIR}/tests/unit ${PROJECT_SOURCE_DIR}/apps/ui/shared) # MorphTwins.hpp, and the Templates.hpp it uses
# Forms: scripts of widths, forms added, changed and removed by revisions, pins and actions, beside a twin kept at
# its size; the choice stable for a size, and settled at the twin's size, the same panels
affrescoui_fuzzer(forms affrescoui)
target_include_directories(affrescoui_fuzz_forms PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src # Headless.hpp
	${PROJECT_SOURCE_DIR}/tests/unit ${PROJECT_SOURCE_DIR}/apps/ui/shared) # MorphTwins.hpp, and the Templates.hpp it uses
# An app open on several devices: what a device sends its home (DeviceSync.hpp), as anyone's program could
affrescoui_fuzzer(device_sync affrescoui)
target_include_directories(affrescoui_fuzz_device_sync PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src) # Headless.hpp
# Style: backdrop, elevation and drag values, backdrops and springs set on parts, and pointer streams over nested,
# turned, cached and translucent blurred parts; within the ranges, at most eight blurs a frame, region frames equal
# fresh ones, idle once settled
affrescoui_fuzzer(style affrescoui)
target_include_directories(affrescoui_fuzz_style PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src) # Headless.hpp
# What the affrescoui tool reads (tools/affrescoui): its own sources, linked only into the fuzzer (the tool's target
# compiles them otherwise)
affrescoui_fuzzer(cli affrescoui::format affrescoui::vcs)
if(AFFRESCOUI_BUILD_FUZZERS)
	target_sources(affrescoui_fuzz_cli PRIVATE ${PROJECT_SOURCE_DIR}/tools/affrescoui/JsonText.cpp
		${PROJECT_SOURCE_DIR}/tools/affrescoui/Schema.cpp)
endif()
affrescoui_fuzzer(actions affrescoui::format affrescoui::vcs) # Expression.hpp
# The replies peers send to the screen's own requests ("ask" steps)
affrescoui_fuzzer(ask_reply affrescoui::format affrescoui::vcs)
affrescoui_fuzzer(lookups affrescoui::render)
target_include_directories(affrescoui_fuzz_lookups PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src) # LookupSpans.hpp
affrescoui_fuzzer(image affrescoui::render)
affrescoui_fuzzer(data_uri affrescoui::render)
affrescoui_fuzzer(path affrescoui::render)
affrescoui_fuzzer(sketch affrescoui::render) # strokes recognised as marks, tidied, written as ink
affrescoui_fuzzer(text_model affrescoui::render)
affrescoui_fuzzer(terminal affrescoui::format) # what a terminal's program writes
affrescoui_fuzzer(find_pattern affrescoui::regex affrescoui::core)
affrescoui_fuzzer(search_glob affrescoui::services)
target_include_directories(affrescoui_fuzz_search_glob PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/services/src) # SearchGlob.hpp
affrescoui_fuzzer(scenarios affrescoui::automation)
affrescoui_fuzzer(path_tree affrescoui::format) # a folder's names, nested for a file explorer
affrescoui_fuzzer(git_policy affrescoui::services) # the git grant's commands, as a screen asks for them
affrescoui_fuzzer(git_output affrescoui::services) # what the git grant's commands print, and a line diff
affrescoui_fuzzer(png affrescoui::automation)
target_include_directories(affrescoui_fuzz_png PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/automation/src) # PngReader.hpp
affrescoui_fuzzer(http_response affrescoui::net)
target_include_directories(affrescoui_fuzz_http_response PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/net/src) # Http.hpp
affrescoui_fuzzer(sse affrescoui::net)
target_include_directories(affrescoui_fuzz_sse PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/net/src) # Streams.hpp
affrescoui_fuzzer(mcp affrescoui::mcp) # a Model Context Protocol client's messages
affrescoui_fuzzer(websocket affrescoui::net)
target_include_directories(affrescoui_fuzz_websocket PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/net/src) # WebSocketFrames.hpp
if(TARGET affrescoui_http) # the listener's requests; its WebSockets' frames are the server side of `websocket`
	affrescoui_fuzzer(http_request affrescoui::http)
endif()
target_include_directories(affrescoui_fuzz_websocket PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/net/src) # WebSocketFrames.hpp
affrescoui_fuzzer(peer_handshake affrescoui::net)
target_include_directories(affrescoui_fuzz_peer_handshake PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/net/src) # PeerHandshake.hpp
affrescoui_fuzzer(device_link affrescoui::net) # what a stranger sends to a device server, or to a device
target_include_directories(affrescoui_fuzz_device_link PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/net/src) # devices/*.hpp
affrescoui_fuzzer(html_view affrescoui::html) # what a page sends to the app it shows
target_include_directories(affrescoui_fuzz_html_view PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/render/src) # Headless.hpp
affrescoui_fuzzer(bencode affrescoui::net) # an editor's bytes, to the editor server's bencode reader
target_include_directories(affrescoui_fuzz_bencode PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/net/src) # nrepl/Bencode.hpp
affrescoui_fuzzer(nrepl affrescoui::net) # an editor's messages, to a connection's nREPL protocol
target_include_directories(affrescoui_fuzz_nrepl PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/net/src) # nrepl/EditorLink.hpp
affrescoui_fuzzer(frames affrescoui::services)
target_include_directories(affrescoui_fuzz_frames PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/services/src) # Framing.hpp
affrescoui_fuzzer(dap affrescoui::services)
target_include_directories(affrescoui_fuzz_dap PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/services/src) # DapProtocol.hpp
affrescoui_fuzzer(lsp affrescoui::services)
target_include_directories(affrescoui_fuzz_lsp PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/services/src) # LspProtocol.hpp
# Feature packages and catalogues (RFC 0004): FeatureManifest.hpp, FeatureCatalog.hpp and FeatureSignatures.hpp
affrescoui_fuzzer(feature_manifest affrescoui::format)
# Apps' manifests (app.lisp, format/App.hpp), and the capabilities a screen uses
affrescoui_fuzzer(app_manifest affrescoui::format)
affrescoui_fuzzer(package affrescoui) # a version of an app as one file, and installing it (Screen::proposePackage)
affrescoui_fuzzer(catalog_index affrescoui::format)
affrescoui_fuzzer(signature affrescoui::format)
# Composition across apps: a feature's needs, its adapter and the host's points (CompositionProof.hpp)
affrescoui_fuzzer(composition affrescoui::format)
# The qrCode expression function's encoder and path data (QrCode.hpp)
affrescoui_fuzzer(qr_code affrescoui::format)
# The 1.0 security audit (SECURITY.md, README.md "Inventory of untrusted inputs"): URLs, sign-in responses, the token
# file, what git prints, imported colour themes and history files on disk
affrescoui_fuzzer(url affrescoui::net)
affrescoui_fuzzer(oauth affrescoui::net)
target_include_directories(affrescoui_fuzz_oauth PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/net/src) # OAuth.hpp
affrescoui_fuzzer(history affrescoui::format affrescoui::vcs)
affrescoui_fuzzer(token_file affrescoui::documents)
affrescoui_fuzzer(web_request affrescoui affrescoui::html) # what a browser sends to an app's pages (PageRequest.hpp, PageMessage.hpp)
target_include_directories(affrescoui_fuzz_web_request PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/pages/include)
if(AFFRESCOUI_BUILD_FUZZERS)
	target_link_libraries(affrescoui_fuzz_web_request PRIVATE affrescoui::pages)
endif()
# Other formats (SCREEN_FORMAT.md): the A2UI and Adaptive Cards adapters
affrescoui_fuzzer(adapters affrescoui::format affrescoui::vcs)
affrescoui_fuzzer(syntax affrescoui::services)
# Code languages declared in JSON (the "languages" section) and the tokenizer, on examples/shared/languages
affrescoui_fuzzer(language_grammar affrescoui::format) # Language.hpp
affrescoui_fuzzer(language_tokenizer affrescoui::format) # LanguageTokenizer.hpp
# Modello imports glTF files (examples/modello)
affrescoui_fuzzer(gltf affrescoui::scene3d)
# The scene node's scene, animations and placed models (modules/ui/view, creative/SceneType.cpp)
affrescoui_fuzzer(scene affrescoui::scene3d)
# The image editor's inputs (examples/tempera): ICC profiles and project files
affrescoui_fuzzer(icc affrescoui::imaging)
affrescoui_fuzzer(tempera_project affrescoui::imaging)
# The PNG and JPEG files the image editor and the "image" step open
affrescoui_fuzzer(image_file affrescoui::imaging)
# The images a screen edits: the "images" section's entries and the "image" step (format/src/imaging)
affrescoui_fuzzer(images affrescoui::format)
if(AFFRESCOUI_AUDIO)
	# The audio module's decoders on untrusted bytes
	affrescoui_fuzzer(audio affrescoui::audio)
	# Sound descriptions an agent writes (audio/Sound.hpp), read and rendered
	affrescoui_fuzzer(sound affrescoui::audio)
endif()
# The data layer on untrusted documents: models, migrations, seeds, queries and CSV text (modules/shared/data)
affrescoui_fuzzer(data_models affrescoui::data)
# A server's callers: requests against its rules, and its document (modules/server/server)
affrescoui_fuzzer(server affrescoui::server_core)
target_include_directories(affrescoui_fuzz_server PRIVATE ${PROJECT_SOURCE_DIR}/modules/server/server/src) # Zones.hpp
affrescoui_fuzzer(live_message affrescoui::live) # what a client of the live binding sends (modules/server/live)
affrescoui_fuzzer(asking affrescoui::ask) # what a caller asks and what a model says (modules/server/ask)
affrescoui_fuzzer(agents affrescoui::agents) # what an agent sends over MCP (modules/server/agents)
affrescoui_fuzzer(grant affrescoui::signin) # a grant: its record, what is asked for, and its written form
affrescoui_fuzzer(space affrescoui::spaces) # the program somebody writes for their own space on a server
target_include_directories(affrescoui_fuzz_space PRIVATE ${PROJECT_SOURCE_DIR}/modules/server/spaces/src) # Text.hpp
affrescoui_fuzzer(remote_message affrescoui::remote) # what a server sends its client (modules/shared/remote)
affrescoui_fuzzer(contract affrescoui::contract) # a contract's file, from a server its reader doesn't know
affrescoui_fuzzer(graphql affrescoui::graphql) # a GraphQL document and its variables, against a small server
target_include_directories(affrescoui_fuzz_graphql PRIVATE ${PROJECT_SOURCE_DIR}/modules/server/graphql/src) # Wire.hpp
if(TARGET affrescoui_api)
	affrescoui_fuzzer(api_request affrescoui::api) # a query, a command and a route's call, read
endif()
if(TARGET affrescoui_change)
	affrescoui_fuzzer(change_message affrescoui::change) # what is proposed and decided of a running app
endif()
# What other systems send a server: events, answers, and values that go into its calls (modules/server/work)
affrescoui_fuzzer(server_work affrescoui::server_work affrescoui::net)
# Where a server runs, as an agent may write it, and a repository's index (modules/server/infrastructure)
affrescoui_fuzzer(infrastructure affrescoui::infrastructure)
target_include_directories(affrescoui_fuzz_infrastructure PRIVATE ${PROJECT_SOURCE_DIR}/modules/server/infrastructure/src) # GitIndex.hpp
affrescoui_fuzzer(data_refresh affrescoui::data) # refresh() against a full read, over writes the bytes choose
affrescoui_fuzzer(telemetry affrescoui::telemetry) # a traceparent, a measurement's name and the records of its tables
affrescoui_fuzzer(key_press affrescoui::format)
target_include_directories(affrescoui_fuzz_key_press PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/view/src/events ${PROJECT_SOURCE_DIR}/modules/shared/document/src/events) # Shortcuts.hpp
affrescoui_fuzzer(strings_message affrescoui::format) # translations and the locale's formats, as revisions give them
target_include_directories(affrescoui_fuzz_strings_message PRIVATE ${PROJECT_SOURCE_DIR}/modules/shared/document/src/locale
                           ${PROJECT_SOURCE_DIR}/modules/shared/document/src/expression) # Strings.hpp, Value.hpp
affrescoui_fuzzer(picks affrescoui::intelligence) # what the person pointed at, as the in-process agent reads it
target_include_directories(affrescoui_fuzz_picks PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/intelligence/src) # Picks.hpp
affrescoui_fuzzer(provider_answer affrescoui::intelligence) # what a provider answers (Providers.hpp, Answers.hpp)
target_include_directories(affrescoui_fuzz_provider_answer PRIVATE ${PROJECT_SOURCE_DIR}/modules/ui/intelligence/src) # Answers.hpp

# One test per folder of regressions/ whose target is built: the target runs once on each input that found a bug, given
# as files (a folder would be fuzzed). AFFRESCOUI_BUILD_TESTS is off in the fuzz builds, so testing is enabled here:
# ctest --test-dir <build>/tests/fuzz -R fuzz/regressions
if(AFFRESCOUI_BUILD_FUZZERS)
	enable_testing()
	file(GLOB folders LIST_DIRECTORIES true CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/regressions/*)
	foreach(folder IN LISTS folders)
		get_filename_component(target ${folder} NAME)
		file(GLOB inputs CONFIGURE_DEPENDS ${folder}/*)
		if(IS_DIRECTORY ${folder} AND TARGET affrescoui_fuzz_${target} AND inputs)
			add_test(NAME fuzz/regressions/${target} COMMAND affrescoui_fuzz_${target} ${inputs})
		endif()
	endforeach()
endif()
