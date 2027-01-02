# document: a built document with no window: its rules, the checker, expressions and their functions, sections, features,
# app manifests, and the runtime that runs it: state, data, commands, steps and programs (README.md). It links no renderer, no window library and no font engine (tests/document checks it)
affrescoui_module(document
	${AFFRESCOUI_MONOCYPHER_SOURCES}
	src/InterfaceParts.cpp)
target_link_libraries(affrescoui_document PUBLIC affrescoui::core nlohmann_json::nlohmann_json)
target_link_libraries(affrescoui_document PRIVATE affrescoui::data affrescoui::lisp affrescoui::notation
	affrescoui::regex) # lisp: programs (RFC 0005)
if(APPLE)
	target_link_libraries(affrescoui_document PRIVATE "-framework CoreFoundation") # systemLocale()
endif()
target_include_directories(affrescoui_document SYSTEM PRIVATE ${AFFRESCOUI_MONOCYPHER_DIR} ${AFFRESCOUI_MONOCYPHER_DIR}/optional)
# Monocypher's warnings are not ours to fix. Source properties are per directory, so they are set here, where the
# target is (cmake/AffrescoUISignatures.cmake runs in the top directory, where they wouldn't reach this target)
set_source_files_properties(${AFFRESCOUI_MONOCYPHER_SOURCES} PROPERTIES COMPILE_OPTIONS $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>
	SKIP_LINTING ON)

# src/expression/: the expression language: parser, lowering to typed nodes, the machine, its values, and expressions
# evaluated on their own
target_sources(affrescoui_document PRIVATE
	src/expression/Evaluate.cpp
	src/expression/Expression.cpp
	src/expression/ExpressionLower.cpp
	src/expression/ExpressionMachine.cpp
	src/expression/ExpressionParser.cpp
	src/expression/MarkedParts.cpp
	src/expression/Value.cpp)
target_include_directories(affrescoui_document PRIVATE src/expression)
# src/functions/: the expression functions, by family; those that need the interface name its work
# (InterfaceParts.hpp)
target_sources(affrescoui_document PRIVATE
	src/functions/ExpressionFunctions.cpp
	src/functions/ExpressionFunctionsColor.cpp
	src/functions/ExpressionFunctionsDates.cpp
	src/functions/ExpressionFunctionsDiff.cpp
	src/functions/ExpressionFunctionsFold.cpp
	src/functions/ExpressionFunctionsForm.cpp
	src/functions/ExpressionFunctionsForms.cpp
	src/functions/ExpressionFunctionsFuzzy.cpp
	src/functions/ExpressionFunctionsGit.cpp
	src/functions/ExpressionFunctionsItems.cpp
	src/functions/ExpressionFunctionsKeyframes.cpp
	src/functions/ExpressionFunctionsKeys.cpp
	src/functions/ExpressionFunctionsLists.cpp
	src/functions/ExpressionFunctionsLocale.cpp
	src/functions/ExpressionFunctionsLogic.cpp
	src/functions/ExpressionFunctionsMaths.cpp
	src/functions/ExpressionFunctionsMesh.cpp
	src/functions/ExpressionFunctionsNumbers.cpp
	src/functions/ExpressionFunctionsPaths.cpp
	src/functions/ExpressionFunctionsQr.cpp
	src/functions/ExpressionFunctionsText.cpp
	src/functions/ExpressionFunctionsTime.cpp
	src/functions/QrCode.cpp)
target_include_directories(affrescoui_document PRIVATE src/functions)
# src/locale/: locale data (CLDR subset), number, date and plural formatting, and the strings tables
target_sources(affrescoui_document PRIVATE
	src/locale/Literals.cpp
	src/locale/LocaleData.cpp
	src/locale/LocaleDates.cpp
	src/locale/LocaleNumbers.cpp
	src/locale/LocalePlurals.cpp
	src/locale/LocaleSystem.cpp
	src/locale/Strings.cpp
	src/locale/StringsMessage.cpp)
target_include_directories(affrescoui_document PRIVATE src/locale)
# src/rules/: limits, node ids, behaviour lines, service rules and migrations
target_sources(affrescoui_document PRIVATE
	src/rules/AssetRules.cpp
	src/rules/BehaviourLines.cpp
	src/rules/BrokenLines.cpp
	src/rules/Limits.cpp
	src/rules/Migrate.cpp
	src/rules/NodeIds.cpp
	src/rules/ProgramRules.cpp
	src/rules/Rules.cpp
	src/rules/RulesControl.cpp
	src/rules/RulesMemo.cpp
	src/rules/RulesNodes.cpp
	src/rules/ServiceRules.cpp)
target_include_directories(affrescoui_document PRIVATE src/rules)
# src/checker/: shapes, state types, and the node, value and type checks
target_sources(affrescoui_document PRIVATE
	src/checker/Checker.cpp
	src/checker/CheckerAudio.cpp
	src/checker/CheckerData.cpp
	src/checker/CheckerImages.cpp
	src/checker/CheckerNodes.cpp
	src/checker/CheckerPlaces.cpp
	src/checker/CheckerPortals.cpp
	src/checker/CheckerStyling.cpp
	src/checker/CheckerTypes.cpp
	src/checker/CheckerValues.cpp
	src/checker/StateTypes.cpp)
target_include_directories(affrescoui_document PRIVATE src/checker)
# src/adapters/: other UI formats (A2UI, Adaptive Cards) read into screens, and a feature's needs bound to an app
target_sources(affrescoui_document PRIVATE
	src/adapters/A2ui.cpp
	src/adapters/A2uiComponents.cpp
	src/adapters/AdapterMapping.cpp
	src/adapters/Adapters.cpp
	src/adapters/AdaptiveCardActions.cpp
	src/adapters/AdaptiveCards.cpp
	src/adapters/Layout.cpp)
target_include_directories(affrescoui_document PRIVATE src/adapters)
# src/app/: apps' manifests (app.lisp) and the capabilities a screen uses
target_sources(affrescoui_document PRIVATE
	src/app/App.cpp)
# src/assistant/: what the person sends the app's agents ("ask"), their replies, and the records of drawings they carry
target_sources(affrescoui_document PRIVATE
	src/assistant/AskSteps.cpp
	src/assistant/Asks.cpp
	src/assistant/SketchRecords.cpp)
target_include_directories(affrescoui_document PRIVATE src/assistant)
# src/calls/: asynchronous and service calls
target_sources(affrescoui_document PRIVATE
	src/calls/AsyncCalls.cpp
	src/calls/ServiceCalls.cpp)
target_include_directories(affrescoui_document PRIVATE src/calls)
# src/audio/: the "audio" section and the operations of its step
target_sources(affrescoui_document PRIVATE
	src/audio/AudioSection.cpp)
target_include_directories(affrescoui_document PRIVATE src/audio)
# src/commands/: the app's commands as tools for peers: their catalogue, arguments, reach and runs, and undoing a run
target_sources(affrescoui_document PRIVATE
	src/commands/CommandArguments.cpp
	src/commands/CommandCatalog.cpp
	src/commands/CommandReach.cpp
	src/commands/CommandRuns.cpp
	src/commands/RunPatch.cpp
	src/commands/RunUndo.cpp)
target_include_directories(affrescoui_document PRIVATE src/commands)
# src/components/: the lookup of the components and tokens a document uses without defining them, in the installed
# ComponentLibrary (core)
target_sources(affrescoui_document PRIVATE
	src/components/Library.cpp)
target_include_directories(affrescoui_document PRIVATE src/components)
# src/composition/: features merged into a screen and proven, contribution points and what they give a running app,
# versions, and the words of commands
target_sources(affrescoui_document PRIVATE
	src/composition/CommandWords.cpp
	src/composition/ComposedVersions.cpp
	src/composition/Composition.cpp
	src/composition/CompositionProof.cpp
	src/composition/CompositionValues.cpp
	src/composition/ContributionPoints.cpp
	src/composition/Contributions.cpp)
target_include_directories(affrescoui_document PRIVATE src/composition)
# src/connections/: connections (RFC 0003): their specs, signing in, and their life (README.md)
target_sources(affrescoui_document PRIVATE
	src/connections/AuthSteps.cpp
	src/connections/ConnectionAuth.cpp
	src/connections/ConnectionSpec.cpp
	src/connections/Connections.cpp)
target_include_directories(affrescoui_document PRIVATE src/connections)
# src/data/: the data layer: models, queries, impact and review lines, the store that follows the "models", and the
# write steps (modules/shared/data)
target_sources(affrescoui_document PRIVATE
	src/data/DataLayer.cpp
	src/data/DataRules.cpp
	src/data/DataSteps.cpp)
target_include_directories(affrescoui_document PRIVATE src/data)
# src/events/: shortcuts as documents write them, and their labels
target_sources(affrescoui_document PRIVATE
	src/events/Chords.cpp
	src/events/KeyNotation.cpp)
target_include_directories(affrescoui_document PRIVATE src/events)
# src/features/: features (RFC 0004): manifests, catalogues, signatures, trusted publishers, those that hold Lisp,
# upgrades
target_sources(affrescoui_document PRIVATE
	src/features/FeatureCatalog.cpp
	src/features/FeatureExtensions.cpp
	src/features/FeatureManifest.cpp
	src/features/FeaturePrograms.cpp
	src/features/FeatureReach.cpp
	src/features/FeatureSignatures.cpp
	src/features/FeatureUpgrade.cpp
	src/features/Features.cpp)
target_include_directories(affrescoui_document PRIVATE src/features)
# src/filter/: what a collection's "filter" narrows its items to (ItemFilter.hpp)
target_sources(affrescoui_document PRIVATE
	src/filter/ItemFilter.cpp)
target_include_directories(affrescoui_document PRIVATE src/filter)
# src/forms/: the "forms" section (FormSection.hpp) and the `tile` form, written or derived (TileForm.hpp)
target_sources(affrescoui_document PRIVATE
	src/forms/FormSection.cpp
	src/forms/TileForm.cpp)
target_include_directories(affrescoui_document PRIVATE src/forms)
# src/languages/: code languages declared in a document's "languages" section, and their tokenizer
target_sources(affrescoui_document PRIVATE
	src/languages/Language.cpp
	src/languages/LanguageRules.cpp
	src/languages/LanguageTokenizer.cpp)
target_include_directories(affrescoui_document PRIVATE src/languages)
# src/lenses/: the nodes a lens shows a collection with
target_sources(affrescoui_document PRIVATE
	src/lenses/LensNodes.cpp)
target_include_directories(affrescoui_document PRIVATE src/lenses)
# src/morph/: the morph key, the label Morph matches parts by across a change
target_sources(affrescoui_document PRIVATE
	src/morph/MorphKeys.cpp)
target_include_directories(affrescoui_document PRIVATE src/morph)
# src/nodes/: compiled nodes, bindings, node keys and the limits of a build
target_sources(affrescoui_document PRIVATE
	src/nodes/Binding.cpp
	src/nodes/CompiledNode.cpp)
target_include_directories(affrescoui_document PRIVATE src/nodes)
# src/packages/: a shared version of an app in one file (Package.hpp): its format, writing one, and installing one
target_sources(affrescoui_document PRIVATE
	src/packages/Package.cpp
	src/packages/PackageExport.cpp
	src/packages/PackageInstall.cpp)
target_include_directories(affrescoui_document PRIVATE src/packages)
# src/programs/: a document's live Lisp program: calling its functions, the checks by author (RFC 0005), and typed text
target_sources(affrescoui_document PRIVATE
	src/programs/ProgramCharacters.cpp
	src/programs/ProgramConsole.cpp
	src/programs/ProgramDescribe.cpp
	src/programs/ProgramEvaluate.cpp
	src/programs/ProgramExtensions.cpp
	src/programs/ProgramFeatures.cpp
	src/programs/ProgramSteps.cpp
	src/programs/Programs.cpp
	src/programs/StepKinds.cpp
	src/programs/TypedText.cpp)
target_include_directories(affrescoui_document PRIVATE src/programs)
# src/runtime/: the runtime (DocumentRuntime.hpp): its engine and what an interface adds to it (Engine.hpp), the values
# of a document, settings, the scheduler, other devices, and usage
target_sources(affrescoui_document PRIVATE
	src/runtime/ComputedValues.cpp
	src/runtime/DeviceMarks.cpp
	src/runtime/DeviceWrites.cpp
	src/runtime/DocumentContext.cpp
	src/runtime/DocumentRuntime.cpp
	src/runtime/Engine.cpp
	src/runtime/EngineVersions.cpp
	src/runtime/HostVariables.cpp
	src/runtime/Mirror.cpp
	src/runtime/Scheduler.cpp
	src/runtime/Settings.cpp
	src/runtime/Usage.cpp)
target_include_directories(affrescoui_document PRIVATE src/runtime)
# src/sculpt/: the edits a person's Sculpt and Style gestures make, in a JSON document or a program
target_sources(affrescoui_document PRIVATE
	src/sculpt/SculptEdits.cpp
	src/sculpt/SculptProgram.cpp
	src/sculpt/SculptStyle.cpp)
target_include_directories(affrescoui_document PRIVATE src/sculpt)
# src/sections/: the section registry, the sections, the capability sections and the design tokens
target_sources(affrescoui_document PRIVATE
	src/sections/CapabilitySections.cpp
	src/sections/DesignTokens.cpp
	src/sections/DevicesSection.cpp
	src/sections/Sections.cpp
	src/sections/SettingsSection.cpp)
target_include_directories(affrescoui_document PRIVATE src/sections)
# src/servers/: a client of a server (RFC 0009): its contract, the queries, topics and commands it uses, and the live
# connection (README.md)
target_sources(affrescoui_document PRIVATE
	src/servers/Requests.cpp
	src/servers/ServerCalls.cpp
	src/servers/ServerChanges.cpp
	src/servers/ServerSpec.cpp
	src/servers/Servers.cpp)
target_include_directories(affrescoui_document PRIVATE src/servers)
target_link_libraries(affrescoui_document PRIVATE affrescoui::remote)
# src/shapes/: what a collection holds (Shapes.hpp): the roles registry, the check of the node key "shape", fields,
# groups, and the data record behind an item
target_sources(affrescoui_document PRIVATE
	src/shapes/Groups.cpp
	src/shapes/Identity.cpp
	src/shapes/Infer.cpp
	src/shapes/Records.cpp
	src/shapes/Roles.cpp
	src/shapes/Shapes.cpp)
target_include_directories(affrescoui_document PRIVATE src/shapes)
# src/speech/: where the words the person says are written
target_sources(affrescoui_document PRIVATE
	src/speech/HeldPlace.cpp)
target_include_directories(affrescoui_document PRIVATE src/speech)
# src/steps/: running steps: the registry, the words of every built-in step, and the steps that need no interface
target_sources(affrescoui_document PRIVATE
	src/steps/FlowSteps.cpp
	src/steps/InterfaceSteps.cpp
	src/steps/OtherSteps.cpp
	src/steps/OutsideSteps.cpp
	src/steps/ReviewSteps.cpp
	src/steps/RunSteps.cpp
	src/steps/ServiceSteps.cpp
	src/steps/StateSteps.cpp
	src/steps/StepRegistry.cpp
	src/steps/Steps.cpp
	src/steps/TimeSteps.cpp)
target_include_directories(affrescoui_document PRIVATE src/steps)
# src/styling/: the rules of "backdrop", "elevation" and "drag" (StylingRules.hpp)
target_sources(affrescoui_document PRIVATE
	src/styling/StylingRules.cpp)
target_include_directories(affrescoui_document PRIVATE src/styling)
# src/updates/: the places values read, who reads them, watches, and the records the models give
target_sources(affrescoui_document PRIVATE
	src/updates/Models.cpp
	src/updates/PlaceIndex.cpp
	src/updates/Reads.cpp
	src/updates/Tracker.cpp
	src/updates/Watches.cpp)
target_include_directories(affrescoui_document PRIVATE src/updates)
# src/windows/: the "windows" section
target_sources(affrescoui_document PRIVATE
	src/windows/WindowsSection.cpp)
target_include_directories(affrescoui_document PRIVATE src/windows)
