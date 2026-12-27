# format: the JSON screen format (rules, the checker, expressions, and the runtime: its engine, subsystems and
# registries; README.md)
affrescoui_module(format
	${AFFRESCOUI_MONOCYPHER_SOURCES})
target_link_libraries(affrescoui_format PUBLIC affrescoui::core affrescoui::render nlohmann_json::nlohmann_json)
if(APPLE)
	target_link_libraries(affrescoui_format PRIVATE "-framework CoreFoundation") # systemLocale()
endif()
target_link_libraries(affrescoui_format PRIVATE affrescoui::services affrescoui::lisp) # lisp: programs (RFC 0005)
target_include_directories(affrescoui_format SYSTEM PRIVATE ${AFFRESCOUI_MONOCYPHER_DIR} ${AFFRESCOUI_MONOCYPHER_DIR}/optional)
# Monocypher's warnings are not ours to fix. Source properties are per directory, so they are set here, where the
# target is (cmake/AffrescoUISignatures.cmake runs in the top directory, where they wouldn't reach this target)
set_source_files_properties(${AFFRESCOUI_MONOCYPHER_SOURCES} PROPERTIES COMPILE_OPTIONS $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>
	SKIP_LINTING ON)

# src/expression/: the expression language: parser, lowering to typed nodes, the machine, and its values
target_sources(affrescoui_format PRIVATE
	src/expression/Expression.cpp
	src/expression/ExpressionParser.cpp
	src/expression/ExpressionLower.cpp
	src/expression/ExpressionMachine.cpp
	src/expression/MarkedParts.cpp
	src/expression/Value.cpp)
target_include_directories(affrescoui_format PRIVATE src/expression)
# src/functions/: the expression functions, by family
target_sources(affrescoui_format PRIVATE
	src/functions/ExpressionFunctions.cpp
	src/functions/ExpressionFunctionsColor.cpp
	src/functions/ExpressionFunctionsDates.cpp
	src/functions/ExpressionFunctionsDiff.cpp
	src/functions/ExpressionFunctionsForm.cpp
	src/functions/ExpressionFunctionsPaths.cpp
	src/functions/ExpressionFunctionsFuzzy.cpp
	src/functions/ExpressionFunctionsGit.cpp
	src/functions/ExpressionFunctionsItems.cpp
	src/functions/ExpressionFunctionsFold.cpp
	src/functions/ExpressionFunctionsForms.cpp
	src/functions/ExpressionFunctionsKeys.cpp
	src/functions/ExpressionFunctionsKeyframes.cpp
	src/functions/ExpressionFunctionsMesh.cpp
	src/functions/ExpressionFunctionsLists.cpp
	src/functions/ExpressionFunctionsLocale.cpp
	src/functions/ExpressionFunctionsLogic.cpp
	src/functions/ExpressionFunctionsMaths.cpp
	src/functions/ExpressionFunctionsNumbers.cpp
	src/functions/ExpressionFunctionsQr.cpp
	src/functions/ExpressionFunctionsText.cpp
	src/functions/ExpressionFunctionsTime.cpp
	src/functions/QrCode.cpp)
target_include_directories(affrescoui_format PRIVATE src/functions)
# src/locale/: locale data (CLDR subset), number, date and plural formatting, and the strings tables
target_sources(affrescoui_format PRIVATE
	src/locale/LocaleData.cpp
	src/locale/LocaleDates.cpp
	src/locale/LocaleNumbers.cpp
	src/locale/LocalePlurals.cpp
	src/locale/LocaleSystem.cpp
	src/locale/Literals.cpp
	src/locale/Strings.cpp
	src/locale/StringsMessage.cpp)
target_include_directories(affrescoui_format PRIVATE src/locale)
# src/checker/: shapes, state types, and the node, value and type checks
target_sources(affrescoui_format PRIVATE
	src/checker/Checker.cpp
	src/checker/CheckerNodes.cpp
	src/checker/CheckerPlaces.cpp
	src/checker/CheckerImages.cpp
	src/checker/CheckerAudio.cpp
	src/checker/CheckerPortals.cpp
	src/checker/CheckerStyling.cpp
	src/checker/CheckerTypes.cpp
	src/checker/CheckerData.cpp
	src/checker/CheckerValues.cpp
	src/checker/StateTypes.cpp)
target_include_directories(affrescoui_format PRIVATE src/checker)
# src/rules/: limits, node ids, behaviour lines, service rules and migrations
target_sources(affrescoui_format PRIVATE
	src/rules/Rules.cpp
	src/rules/RulesNodes.cpp
	src/rules/RulesControl.cpp
	src/rules/RulesMemo.cpp
	src/rules/BehaviourLines.cpp
	src/rules/NodeIds.cpp
	src/rules/Limits.cpp
	src/rules/Migrate.cpp
	src/rules/ServiceRules.cpp
	src/rules/AssetRules.cpp
	src/rules/ProgramRules.cpp
	src/rules/BrokenLines.cpp)
target_include_directories(affrescoui_format PRIVATE src/rules)
# src/runtime/: the engine, its document context, settings, scheduler and usage
target_sources(affrescoui_format PRIVATE
	src/runtime/Runtime.cpp
	src/runtime/Engine.cpp
	src/runtime/DocumentContext.cpp
	src/runtime/HostVariables.cpp
	src/runtime/ComputedValues.cpp
	src/runtime/EngineVersions.cpp
	src/runtime/Settings.cpp
	src/runtime/Scheduler.cpp
	src/runtime/DeviceWrites.cpp
	src/runtime/Handover.cpp
	src/runtime/DeviceMarks.cpp
	src/runtime/Mirror.cpp
	src/runtime/Usage.cpp
	src/runtime/RuntimeShapes.cpp)
target_include_directories(affrescoui_format PRIVATE src/runtime)
# src/nodes/: compiled nodes: the builder, bindings, node keys and records
target_sources(affrescoui_format PRIVATE
	src/nodes/Builder.cpp
	src/nodes/CompiledCache.cpp
	src/nodes/CompiledNode.cpp
	src/nodes/Binding.cpp)
target_include_directories(affrescoui_format PRIVATE src/nodes)
# src/shapes/: what a collection holds (Shapes.hpp): the roles registry, the check of the node key "shape", and the
# inference behind Runtime::collections(): the collections found, their fields' types and roles, groups and records
target_sources(affrescoui_format PRIVATE src/shapes/Shapes.cpp src/shapes/Infer.cpp src/shapes/Roles.cpp
	src/shapes/Groups.cpp src/shapes/Records.cpp src/shapes/Collections.cpp)
target_include_directories(affrescoui_format PRIVATE src/shapes)
# src/filter/: what a collection's "filter" narrows its items to (ItemFilter.hpp)
target_sources(affrescoui_format PRIVATE src/filter/ItemFilter.cpp)
target_include_directories(affrescoui_format PRIVATE src/filter)
# src/forms/TileForm.cpp: the `tile` form, written or derived from the shapes (TileForm.hpp)
target_sources(affrescoui_format PRIVATE src/forms/TileForm.cpp)
target_include_directories(affrescoui_format PRIVATE src/forms)
# src/styling/: a node's "backdrop" and "elevation", and the momentum of its "drag" (Styling.hpp)
target_sources(affrescoui_format PRIVATE src/styling/Styling.cpp)
target_include_directories(affrescoui_format PRIVATE src/styling)
# src/sculpt/: the edits a person's Sculpt and Style gestures make, in a JSON document or a program
target_sources(affrescoui_format PRIVATE src/sculpt/SculptEdits.cpp src/sculpt/SculptStyle.cpp
                                           src/sculpt/SculptProgram.cpp src/sculpt/SculptRows.cpp)
target_include_directories(affrescoui_format PRIVATE src/sculpt)
# src/lenses/: the lens layer: collections shown through a lens, the person's own view (LensLayer.hpp)
target_sources(affrescoui_format PRIVATE
	src/lenses/LensLayer.cpp
	src/lenses/LensItems.cpp
	src/lenses/LensNodes.cpp
	src/lenses/RuntimeLenses.cpp)
target_include_directories(affrescoui_format PRIVATE src/lenses)
# src/forms/: other roots of the same screen (FormSection.hpp): the "forms" section, the choice of the form shown and the
# switch (FormLayer.hpp)
target_sources(affrescoui_format PRIVATE
	src/forms/FormSection.cpp
	src/forms/FormLayer.cpp
	src/forms/RuntimeForms.cpp
	src/forms/FormSteps.cpp)
target_include_directories(affrescoui_format PRIVATE src/forms)
# src/portals/: parts of the screen built live in windows of their own (Runtime.hpp, "Portals"), and the portal step
target_sources(affrescoui_format PRIVATE
	src/portals/Portals.cpp
	src/portals/PortalParts.cpp
	src/portals/PortalRoots.cpp
	src/portals/PortalSteps.cpp)
target_include_directories(affrescoui_format PRIVATE src/portals)
# src/morph/: the morph key of every panel built, the label Morph matches parts by across a change
target_sources(affrescoui_format PRIVATE src/morph/MorphKeys.cpp)
target_include_directories(affrescoui_format PRIVATE src/morph)
# src/updates/: reads, models, list items, the reconciler and its children lists, the update's frame,
# watches, the tracker of readers, the place index, scope layers and the check of partial updates (Verify)
target_sources(affrescoui_format PRIVATE
	src/updates/Reconciler.cpp
	src/updates/Drawers.cpp
	src/updates/ChildList.cpp
	src/updates/UpdateFrame.cpp
	src/updates/Watches.cpp
	src/updates/Tracker.cpp
	src/updates/PlaceIndex.cpp
	src/updates/ScopeLayers.cpp
	src/updates/Verify.cpp
	src/updates/Reads.cpp
	src/updates/Models.cpp
	src/updates/ListItems.cpp)
target_include_directories(affrescoui_format PRIVATE src/updates)
# src/events/: pointer, keys, focus and shortcuts
target_sources(affrescoui_format PRIVATE
	src/events/Events.cpp
	src/events/EventMarks.cpp
	src/events/EventsPointer.cpp
	src/events/EventsKeys.cpp
	src/events/EventsFocus.cpp
	src/events/Shortcuts.cpp
	src/events/KeyNotation.cpp)
target_include_directories(affrescoui_format PRIVATE src/events)
# src/steps/: the registry and the step groups
target_sources(affrescoui_format PRIVATE
	src/steps/Steps.cpp
	src/steps/StepRegistry.cpp
	src/steps/StateSteps.cpp
	src/steps/FlowSteps.cpp
	src/steps/OutsideSteps.cpp
	src/steps/ReviewSteps.cpp
	src/steps/RunSteps.cpp
	src/steps/EditorSteps.cpp
	src/steps/NavigationSteps.cpp
	src/steps/KeySteps.cpp
	src/steps/TimeSteps.cpp
	src/steps/OtherSteps.cpp
	src/steps/ServiceSteps.cpp
	src/steps/SceneSteps.cpp
	src/steps/FolderSteps.cpp
	src/steps/FileSteps.cpp
	src/steps/ExportSteps.cpp)
target_link_libraries(affrescoui_format PRIVATE affrescoui::export) # the export step's PDF
target_include_directories(affrescoui_format PRIVATE src/steps)
# src/programs/: a document's live Lisp program: calling its functions, and the checks by author (RFC 0005)
target_sources(affrescoui_format PRIVATE
	src/programs/Programs.cpp
	src/programs/ProgramSteps.cpp
	src/programs/ProgramEvaluate.cpp
	src/programs/ProgramDescribe.cpp
	src/programs/ProgramCharacters.cpp
	src/programs/ProgramExtensions.cpp
	src/programs/ProgramConsole.cpp
	src/programs/ProgramFeatures.cpp
	src/programs/TypedText.cpp)
target_include_directories(affrescoui_format PRIVATE src/programs)
# src/calls/: asynchronous and service calls
target_sources(affrescoui_format PRIVATE
	src/calls/AsyncCalls.cpp
	src/calls/ServiceCalls.cpp)
target_include_directories(affrescoui_format PRIVATE src/calls)
# src/assistant/: the requests the screen's own person sends its agents ("ask"), and their replies
target_sources(affrescoui_format PRIVATE src/assistant/Asks.cpp src/assistant/AskSteps.cpp src/assistant/AttachSteps.cpp)
target_include_directories(affrescoui_format PRIVATE src/assistant)
# src/pick/: the person pointing at an element ("pick"), the engine's records of it, and where a node is written
target_sources(affrescoui_format PRIVATE src/pick/Picks.cpp src/pick/PickSteps.cpp src/pick/NodeSource.cpp)
target_include_directories(affrescoui_format PRIVATE src/pick)
# src/speech/: the microphone from the person's own press, the words written where the caret is ("listen")
target_sources(affrescoui_format PRIVATE src/speech/HeldPlace.cpp src/speech/Listening.cpp
               src/speech/SpeechSteps.cpp)
target_include_directories(affrescoui_format PRIVATE src/speech)
# src/draw/: the person drawing on the app ("pick": "sketch"): what the marks mean in the tree, and the record
target_sources(affrescoui_format PRIVATE src/draw/Places.cpp src/draw/SketchPreviews.cpp src/draw/Sketches.cpp)
target_include_directories(affrescoui_format PRIVATE src/draw)
# src/commands/: the app's commands as tools for peers
target_sources(affrescoui_format PRIVATE
	src/commands/CommandCatalog.cpp
	src/commands/CommandArguments.cpp
	src/commands/CommandReach.cpp
	src/commands/CommandRuns.cpp
	src/commands/RunUndo.cpp
	src/commands/RunPatch.cpp
	src/commands/RuntimeCommands.cpp)
target_include_directories(affrescoui_format PRIVATE src/commands)
# widgets: the node types and their properties, the reference, sections, connections, features, composition
# and adapters, a folder each (src/<folder>/README.md)
# types: the type registry and the node types: panels, surfaces, split, tabs, lists, diff, editor, image
target_sources(affrescoui_format PRIVATE src/types/TypeRegistry.cpp src/types/Types.cpp src/types/ImageType.cpp
	src/types/SurfaceType.cpp src/types/SplitType.cpp src/types/TabsType.cpp src/types/ListType.cpp src/types/DiffType.cpp
	src/types/EditorType.cpp src/types/SyntaxHighlighter.cpp)
# languages: code languages declared in a document's "languages" section, their tokenizer and editing rules
target_sources(affrescoui_format PRIVATE src/languages/Language.cpp src/languages/LanguageRules.cpp
	src/languages/LanguageTokenizer.cpp src/languages/LanguageHighlighter.cpp src/languages/LanguageEditor.cpp
	src/languages/LanguageEditorCommands.cpp src/languages/LanguageKeys.cpp)
target_include_directories(affrescoui_format PRIVATE src/languages)
# controls: the form controls: toggle, slider, calendar, code input, carousel
target_sources(affrescoui_format PRIVATE src/controls/ToggleType.cpp src/controls/SliderType.cpp
	src/controls/CalendarType.cpp src/controls/CodeInputType.cpp src/controls/CarouselType.cpp)
# components: the lookup of the components and tokens a document uses without defining them, in the installed
# ComponentLibrary (core); the kits and themes themselves are modules/themes, which the format never links
target_sources(affrescoui_format PRIVATE src/components/Library.cpp)
# creative: the creative types (colour picker, gradient, curves, canvas, graph, timeline, path) and their values
target_sources(affrescoui_format PRIVATE src/creative/ColorPickerType.cpp src/creative/GradientType.cpp
	src/creative/CurvesType.cpp src/creative/CreativeValues.cpp src/creative/CanvasType.cpp src/creative/GraphType.cpp
	src/creative/TimelineType.cpp src/creative/PathType.cpp src/creative/SceneType.cpp)
# terminal: the `terminal` node and steps: VT terminals (libvterm, compiled in, two of its sources fixed:
# cmake/AffrescoUITerminal.cmake) whose programs run on a pty service
target_sources(affrescoui_format PRIVATE src/terminal/TerminalModel.cpp src/terminal/TerminalSessions.cpp
	src/terminal/TerminalView.cpp src/terminal/TerminalType.cpp src/terminal/TerminalSteps.cpp
	${AFFRESCOUI_VTERM_SOURCES})
target_include_directories(affrescoui_format PRIVATE src/terminal)
target_include_directories(affrescoui_format SYSTEM PRIVATE ${AFFRESCOUI_VTERM_DIR}/include)
# libvterm's warnings are not ours to fix; the fixed copies include its internal header
set_source_files_properties(${AFFRESCOUI_VTERM_SOURCES} PROPERTIES COMPILE_OPTIONS $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>
	SKIP_LINTING ON INCLUDE_DIRECTORIES ${AFFRESCOUI_VTERM_DIR}/src)
# scene: the 3D scene node and its camera step
target_link_libraries(affrescoui_format PRIVATE affrescoui::scene3d)
# imaging: the images a screen edits ("images" section, "image" step, "raster" node): the store, the tools, the
# operations, the publisher and the view
target_sources(affrescoui_format PRIVATE src/imaging/ImageDocuments.cpp src/imaging/ImageOptions.cpp
	src/imaging/ImagesSection.cpp src/imaging/ImageGestures.cpp src/imaging/ImageOperations.cpp
	src/imaging/ImageFiles.cpp src/imaging/ImageLayers.cpp src/imaging/ImageEdits.cpp src/imaging/ImageTransforms.cpp
	src/imaging/ImageSampling.cpp src/imaging/ImageMerges.cpp src/imaging/ImageClipboard.cpp
	src/imaging/ImageVectors.cpp src/imaging/ImagePens.cpp src/imaging/ImageMoves.cpp
	src/imaging/ImageView.cpp src/imaging/ImageSteps.cpp src/imaging/ImagePublishing.cpp src/imaging/RasterView.cpp
	src/imaging/RasterOverlays.cpp src/imaging/RasterType.cpp)
target_link_libraries(affrescoui_format PRIVATE affrescoui::imaging)
# audio: the sounds a screen plays ("audio" section, "audio" step), on the audio module if it is built
# src/data/: the data layer: the store following the "models", the `data` variable, the write steps (modules/data)
target_sources(affrescoui_format PRIVATE src/data/DataLayer.cpp src/data/DataSteps.cpp src/data/DataRules.cpp
	src/expression/Evaluate.cpp)
target_include_directories(affrescoui_format PRIVATE src/data)
target_link_libraries(affrescoui_format PRIVATE affrescoui::data)
target_sources(affrescoui_format PRIVATE src/audio/AudioSection.cpp src/audio/AudioSteps.cpp)
if(AFFRESCOUI_AUDIO)
	target_sources(affrescoui_format PRIVATE src/audio/AudioPlayers.cpp)
	target_link_libraries(affrescoui_format PRIVATE affrescoui::audio)
else()
	target_sources(affrescoui_format PRIVATE src/audio/AudioPlayersNone.cpp)
endif()
# windows: the screen's other windows (the "windows" section) and the steps that open, close and fill them
target_sources(affrescoui_format PRIVATE src/windows/SecondWindows.cpp src/windows/WindowSteps.cpp)
# properties: the properties node types share: look, layout, accessibility, transform, text fields, icons, runs
target_sources(affrescoui_format PRIVATE src/properties/Properties.cpp src/properties/CommonProperties.cpp
	src/properties/PropertyValues.cpp src/properties/LayoutProperties.cpp src/properties/AccessibilityProperties.cpp
	src/properties/TransformProperties.cpp src/properties/TextFieldProperties.cpp src/properties/IconProperty.cpp
	src/properties/RunsProperty.cpp src/properties/GradientProperty.cpp)
# reference: the reference of nodes, sections and tables (the schema, SCREEN_FORMAT.md) and the catalog
target_sources(affrescoui_format PRIVATE src/reference/Reference.cpp src/reference/ReferenceNodes.cpp
	src/reference/ReferenceNodeTypes.cpp src/reference/ReferenceSceneKeys.cpp src/reference/ReferenceNodeEvents.cpp
	src/reference/ReferenceSections.cpp src/reference/ReferenceSteps.cpp src/reference/ReferenceTables.cpp
	src/reference/ReferenceImages.cpp
	src/reference/Catalog.cpp)
# sections: the section registry, the sections, the capability sections and the design tokens
target_sources(affrescoui_format PRIVATE src/sections/Sections.cpp src/sections/CapabilitySections.cpp
	src/sections/DesignTokens.cpp src/sections/DevicesSection.cpp)
# connections: connections (RFC 0003): their specs, their HTTP and socket calls, signing in and its steps
target_sources(affrescoui_format PRIVATE src/connections/ConnectionSpec.cpp src/connections/Connections.cpp
	src/connections/ConnectionAuth.cpp src/connections/AuthSteps.cpp)
# app: apps' manifests (app.json) and the capabilities a screen uses
target_sources(affrescoui_format PRIVATE src/app/App.cpp)
# features: features (RFC 0004): manifests, catalogues, signatures, trusted publishers
target_sources(affrescoui_format PRIVATE src/features/FeatureManifest.cpp src/features/FeatureCatalog.cpp
	src/features/FeatureSignatures.cpp src/features/Features.cpp)
# features that hold Lisp, and upgrading an installed version to a later release
target_sources(affrescoui_format PRIVATE src/features/FeaturePrograms.cpp src/features/FeatureReach.cpp
	src/features/FeatureExtensions.cpp src/features/FeatureUpgrade.cpp)
# packages: a shared version of an app in one file (Package.hpp): its format, writing one, and installing one
target_sources(affrescoui_format PRIVATE src/packages/Package.cpp src/packages/PackageExport.cpp
	src/packages/PackageInstall.cpp)
# composition: features merged into a screen and proven, contribution points, contributions (RFC 0001), versions
target_sources(affrescoui_format PRIVATE src/composition/Composition.cpp src/composition/CompositionValues.cpp
	src/composition/ComposedVersions.cpp
	src/composition/CompositionProof.cpp src/composition/ContributionPoints.cpp src/composition/Contributions.cpp)
# adapters: other UI formats (A2UI, Adaptive Cards) read into screens, and a feature's needs bound to an app
target_sources(affrescoui_format PRIVATE src/adapters/Layout.cpp src/adapters/A2ui.cpp src/adapters/A2uiComponents.cpp
	src/adapters/AdaptiveCards.cpp src/adapters/AdaptiveCardActions.cpp src/adapters/Adapters.cpp
	src/adapters/AdapterMapping.cpp)
target_include_directories(affrescoui_format PRIVATE src/types src/controls src/components src/creative src/properties
	src/reference src/sections src/connections src/features src/composition src/adapters src/imaging src/audio
	src/windows)
