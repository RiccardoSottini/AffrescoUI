# libFuzzer targets for what comes from outside the app (README.md). Added by the top-level CMakeLists.txt when
# AFFRESCOUI_BUILD_FUZZERS is on, which also instruments the whole build.

# One target: tests/fuzz/<name>.cpp, linked with libFuzzer's main and the given libraries. With only
# AFFRESCOUI_COMPILE_FUZZ_SOURCES on, an object library instead: compiled, so tools that read the build see it, never
# linked
function(affrescoui_fuzzer name)
	if(AFFRESCOUI_BUILD_FUZZERS)
		add_executable(affrescoui_fuzz_${name} ${name}.cpp Themes.cpp)
		target_link_options(affrescoui_fuzz_${name} PRIVATE -fsanitize=fuzzer)
	else()
		add_library(affrescoui_fuzz_${name} OBJECT ${name}.cpp Themes.cpp)
	endif()
	target_link_libraries(affrescoui_fuzz_${name} PRIVATE ${ARGN} affrescoui::themes) # installed by Themes.cpp
	target_compile_features(affrescoui_fuzz_${name} PRIVATE cxx_std_23)
	set_target_properties(affrescoui_fuzz_${name} PROPERTIES CXX_EXTENSIONS OFF)
	target_compile_options(affrescoui_fuzz_${name} PRIVATE ${AFFRESCOUI_WARNINGS})
	# The template the targets load (jsonTemplate() in Fuzz.hpp)
	target_compile_definitions(affrescoui_fuzz_${name} PRIVATE
		AFFRESCOUI_FUZZ_TEMPLATE="${PROJECT_SOURCE_DIR}/examples/sign-in/json/index.screen.json")
endfunction()

affrescoui_fuzzer(json affrescoui::core nlohmann_json::nlohmann_json)
affrescoui_fuzzer(notation affrescoui::notation) # the Lisp notation: reading any text, writing any value
affrescoui_fuzzer(lisp affrescoui::lisp) # the Lisp language: reader, evaluator, macro expansion, limits
affrescoui_fuzzer(expression affrescoui::format)
target_include_directories(affrescoui_fuzz_expression PRIVATE
	$<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>) # Expression.hpp
affrescoui_fuzzer(diff_functions affrescoui::format) # diffLines, atPointer, applyPatch, formatJson
target_include_directories(affrescoui_fuzz_diff_functions PRIVATE
	$<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>) # Expression.hpp
affrescoui_fuzzer(revision affrescoui::format affrescoui::vcs affrescoui::lisp)
affrescoui_fuzzer(undo affrescoui::format affrescoui::vcs affrescoui::lisp)
affrescoui_fuzzer(migrate affrescoui::format) # version 1 files (SCREEN_FORMAT.md, "Migrating from version 1")
affrescoui_fuzzer(session affrescoui::format affrescoui::vcs affrescoui::channel)
# The command messages (getCommands, runCommand, ...), over a service that keeps runs waiting
affrescoui_fuzzer(commands affrescoui::format affrescoui::vcs affrescoui::channel)
affrescoui_fuzzer(delta affrescoui::vcs)
affrescoui_fuzzer(merge affrescoui::vcs) # the three-way merge of documents (vcs/Merge.hpp)
affrescoui_fuzzer(policy affrescoui::format affrescoui::vcs)
affrescoui_fuzzer(text affrescoui::render nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_include_directories(affrescoui_fuzz_text PRIVATE ${PROJECT_SOURCE_DIR}/modules/render/src) # detail/Utf8.hpp
# Where its fonts are: not from __FILE__, which a compiler cache (CCACHE_BASEDIR in CI) makes relative to the build
target_compile_definitions(affrescoui_fuzz_text PRIVATE AFFRESCOUI_FUZZ_CHECKOUT="${PROJECT_SOURCE_DIR}")
affrescoui_fuzzer(richtext affrescoui::render nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_compile_definitions(affrescoui_fuzz_richtext PRIVATE AFFRESCOUI_FUZZ_CHECKOUT="${PROJECT_SOURCE_DIR}")
affrescoui_fuzzer(layout affrescoui)
target_include_directories(affrescoui_fuzz_layout PRIVATE ${PROJECT_SOURCE_DIR}/modules/render/src) # Headless.hpp
# Partial updates in verify mode: any screen and steps give the panels a full pass gives (format::Verify)
affrescoui_fuzzer(updates affrescoui)
target_include_directories(affrescoui_fuzz_updates PRIVATE ${PROJECT_SOURCE_DIR}/modules/render/src) # Headless.hpp
# What the affrescoui tool reads (tools/affrescoui): its own sources, linked only into the fuzzer (the tool's target
# compiles them otherwise), and the schema it builds in
affrescoui_fuzzer(cli affrescoui::format)
if(AFFRESCOUI_BUILD_FUZZERS)
	target_sources(affrescoui_fuzz_cli PRIVATE ${PROJECT_SOURCE_DIR}/tools/affrescoui/JsonText.cpp
		${PROJECT_SOURCE_DIR}/tools/affrescoui/Schema.cpp)
endif()
target_compile_definitions(affrescoui_fuzz_cli PRIVATE
	AFFRESCOUI_FUZZ_SCHEMA="${PROJECT_SOURCE_DIR}/schema/affrescoui-screen.schema.json")
affrescoui_fuzzer(actions affrescoui::format affrescoui::vcs)
target_include_directories(affrescoui_fuzz_actions PRIVATE
	$<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>) # Expression.hpp
# The replies peers send to the screen's own requests ("ask" steps)
affrescoui_fuzzer(ask_reply affrescoui::format affrescoui::vcs)
affrescoui_fuzzer(lookups affrescoui::render nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_include_directories(affrescoui_fuzz_lookups PRIVATE ${PROJECT_SOURCE_DIR}/modules/render/src) # LookupSpans.hpp
affrescoui_fuzzer(image affrescoui::render nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
affrescoui_fuzzer(data_uri affrescoui::render nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
affrescoui_fuzzer(path affrescoui::render nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
affrescoui_fuzzer(text_model affrescoui::render nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
affrescoui_fuzzer(terminal affrescoui::format) # what a terminal's program writes
target_include_directories(affrescoui_fuzz_terminal PRIVATE
	$<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>) # TerminalModel.hpp
affrescoui_fuzzer(find_pattern affrescoui::regex affrescoui::core nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
affrescoui_fuzzer(search_glob affrescoui::services nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_include_directories(affrescoui_fuzz_search_glob PRIVATE ${PROJECT_SOURCE_DIR}/modules/services/src) # SearchGlob.hpp
affrescoui_fuzzer(scenarios affrescoui::automation)
affrescoui_fuzzer(path_tree affrescoui::format) # a folder's names, nested for a file explorer
target_include_directories(affrescoui_fuzz_path_tree PRIVATE
	$<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>) # Expression.hpp
affrescoui_fuzzer(git_policy affrescoui::services) # the git grant's commands, as a screen asks for them
affrescoui_fuzzer(git_output affrescoui::services) # what the git grant's commands print, and a line diff
affrescoui_fuzzer(png affrescoui::automation)
target_include_directories(affrescoui_fuzz_png PRIVATE ${PROJECT_SOURCE_DIR}/modules/automation/src) # PngReader.hpp
affrescoui_fuzzer(http_response affrescoui::net nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_include_directories(affrescoui_fuzz_http_response PRIVATE ${PROJECT_SOURCE_DIR}/modules/net/src) # Http.hpp
affrescoui_fuzzer(sse affrescoui::net nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_include_directories(affrescoui_fuzz_sse PRIVATE ${PROJECT_SOURCE_DIR}/modules/net/src) # Streams.hpp
affrescoui_fuzzer(websocket affrescoui::net nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_include_directories(affrescoui_fuzz_websocket PRIVATE ${PROJECT_SOURCE_DIR}/modules/net/src) # WebSocketFrames.hpp
affrescoui_fuzzer(peer_handshake affrescoui::net nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_include_directories(affrescoui_fuzz_peer_handshake PRIVATE ${PROJECT_SOURCE_DIR}/modules/net/src) # PeerHandshake.hpp
affrescoui_fuzzer(bencode affrescoui::net) # an editor's bytes, to the editor server's bencode reader
target_include_directories(affrescoui_fuzz_bencode PRIVATE ${PROJECT_SOURCE_DIR}/modules/net/src) # nrepl/Bencode.hpp
affrescoui_fuzzer(nrepl affrescoui::net) # an editor's messages, to a connection's nREPL protocol
target_include_directories(affrescoui_fuzz_nrepl PRIVATE ${PROJECT_SOURCE_DIR}/modules/net/src) # nrepl/EditorLink.hpp
affrescoui_fuzzer(frames affrescoui::services nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_include_directories(affrescoui_fuzz_frames PRIVATE ${PROJECT_SOURCE_DIR}/modules/services/src) # Framing.hpp
affrescoui_fuzzer(dap affrescoui::services nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_include_directories(affrescoui_fuzz_dap PRIVATE ${PROJECT_SOURCE_DIR}/modules/services/src) # DapProtocol.hpp
affrescoui_fuzzer(lsp affrescoui::services nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
target_include_directories(affrescoui_fuzz_lsp PRIVATE ${PROJECT_SOURCE_DIR}/modules/services/src) # LspProtocol.hpp
# Feature packages and catalogues (RFC 0004): FeatureManifest.hpp, FeatureCatalog.hpp and FeatureSignatures.hpp
affrescoui_fuzzer(feature_manifest affrescoui::format)
target_include_directories(affrescoui_fuzz_feature_manifest PRIVATE
	$<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>)
# Apps' manifests (app.json, format/App.hpp), and the capabilities a screen uses
affrescoui_fuzzer(app_manifest affrescoui::format)
affrescoui_fuzzer(package affrescoui) # a version of an app as one file, and installing it (Screen::proposePackage)
affrescoui_fuzzer(catalog_index affrescoui::format)
target_include_directories(affrescoui_fuzz_catalog_index PRIVATE
	$<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>)
affrescoui_fuzzer(signature affrescoui::format)
target_include_directories(affrescoui_fuzz_signature PRIVATE $<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>)
# Composition across apps: a feature's needs, its adapter and the host's points (CompositionProof.hpp)
affrescoui_fuzzer(composition affrescoui::format)
target_include_directories(affrescoui_fuzz_composition PRIVATE $<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>)
# The qrCode expression function's encoder and path data (QrCode.hpp)
affrescoui_fuzzer(qr_code affrescoui::format)
target_include_directories(affrescoui_fuzz_qr_code PRIVATE $<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>)
# The 1.0 security audit (SECURITY.md, README.md "Inventory of untrusted inputs"): URLs, sign-in responses, the token
# file, what git prints, imported colour themes and history files on disk
affrescoui_fuzzer(url affrescoui::net nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
affrescoui_fuzzer(oauth affrescoui::net nlohmann_json::nlohmann_json)
target_include_directories(affrescoui_fuzz_oauth PRIVATE ${PROJECT_SOURCE_DIR}/modules/net/src) # OAuth.hpp
affrescoui_fuzzer(history affrescoui::format affrescoui::vcs)
# The apps' readers (apps/server): their own sources, linked only into the fuzzer (the apps' targets
# compile them otherwise)
affrescoui_fuzzer(token_file affrescoui::net nlohmann_json::nlohmann_json)
target_include_directories(affrescoui_fuzz_token_file PRIVATE ${PROJECT_SOURCE_DIR}/apps/server) # TokenFile.hpp
if(AFFRESCOUI_BUILD_FUZZERS)
	target_sources(affrescoui_fuzz_token_file PRIVATE ${PROJECT_SOURCE_DIR}/apps/server/TokenFile.cpp)
endif()
# Other formats (SCREEN_FORMAT.md): the A2UI and Adaptive Cards adapters
affrescoui_fuzzer(adapters affrescoui::format affrescoui::vcs)
affrescoui_fuzzer(syntax affrescoui::services nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
# Code languages declared in JSON (the "languages" section) and the tokenizer, on examples/shared/languages
affrescoui_fuzzer(language_grammar affrescoui::format)
target_include_directories(affrescoui_fuzz_language_grammar PRIVATE
	$<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>) # Language.hpp
affrescoui_fuzzer(language_tokenizer affrescoui::format)
target_include_directories(affrescoui_fuzz_language_tokenizer PRIVATE
	$<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>) # LanguageTokenizer.hpp
# Modello imports glTF files (examples/modello)
affrescoui_fuzzer(gltf affrescoui::scene3d nlohmann_json::nlohmann_json) # Fuzz.hpp reads JSON
# The scene node's scene, animations and placed models (modules/format, creative/SceneType.cpp)
affrescoui_fuzzer(scene affrescoui::scene3d nlohmann_json::nlohmann_json)
# The image editor's inputs (examples/tempera): ICC profiles and project files
affrescoui_fuzzer(icc affrescoui::imaging)
affrescoui_fuzzer(tempera_project affrescoui::imaging)
# The PNG and JPEG files the image editor and the "image" step open
affrescoui_fuzzer(image_file affrescoui::imaging)
# The images a screen edits: the "images" section's entries and the "image" step (format/src/imaging)
affrescoui_fuzzer(images affrescoui::format)
target_include_directories(affrescoui_fuzz_images PRIVATE $<TARGET_PROPERTY:affrescoui_format,INCLUDE_DIRECTORIES>)
if(AFFRESCOUI_AUDIO)
	# The audio module's decoders on untrusted bytes (Fuzz.hpp reads JSON)
	affrescoui_fuzzer(audio affrescoui::audio nlohmann_json::nlohmann_json)
	# Sound descriptions an agent writes (audio/Sound.hpp), read and rendered
	affrescoui_fuzzer(sound affrescoui::audio nlohmann_json::nlohmann_json)
endif()
# The data layer on untrusted documents: models, migrations, seeds, queries and CSV text (modules/data)
affrescoui_fuzzer(data_models affrescoui::data)
affrescoui_fuzzer(key_press affrescoui::format)
target_include_directories(affrescoui_fuzz_key_press PRIVATE ${PROJECT_SOURCE_DIR}/modules/format/src/events) # Shortcuts.hpp
affrescoui_fuzzer(strings_message affrescoui::format) # translations and the locale's formats, as revisions give them
target_include_directories(affrescoui_fuzz_strings_message PRIVATE ${PROJECT_SOURCE_DIR}/modules/format/src/locale
                           ${PROJECT_SOURCE_DIR}/modules/format/src/expression) # Strings.hpp, Value.hpp
affrescoui_fuzzer(picks affrescoui::intelligence) # what the person pointed at, as the in-process agent reads it
target_include_directories(affrescoui_fuzz_picks PRIVATE ${PROJECT_SOURCE_DIR}/modules/intelligence/src) # Picks.hpp
