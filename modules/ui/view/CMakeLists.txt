# view: the nodes of a screen: their types, properties, layout, styling and events, the updates to panels, and the runtime
# that builds a document (modules/shared/document) in a window (README.md). affrescoui::format is both
affrescoui_module(view)
target_link_libraries(affrescoui_view PUBLIC affrescoui::core affrescoui::document affrescoui::render
	nlohmann_json::nlohmann_json)
target_link_libraries(affrescoui_view PRIVATE affrescoui::services affrescoui::lisp affrescoui::notation) # lisp: programs (RFC 0005)
# The document's private headers: the runtime is built from its parts
target_include_directories(affrescoui_view PRIVATE $<TARGET_PROPERTY:affrescoui_document,INCLUDE_DIRECTORIES>)

# src/runtime/: the runtime with a window: its engine (ViewEngine.hpp, the document's with panels), fonts and images,
# animations, and going on in another device
target_sources(affrescoui_view PRIVATE
	src/runtime/Runtime.cpp
	src/runtime/ViewEngine.cpp
	src/runtime/Looks.cpp
	src/runtime/Motion.cpp
	src/runtime/Handover.cpp
	src/runtime/RuntimeShapes.cpp)
target_include_directories(affrescoui_view PRIVATE src/runtime)
# src/nodes/: compiled nodes: the builder, bindings, node keys and records
target_sources(affrescoui_view PRIVATE
	src/nodes/Builder.cpp
	src/nodes/CompiledCache.cpp)
target_include_directories(affrescoui_view PRIVATE src/nodes)
# src/shapes/: what a collection holds (Shapes.hpp): the roles registry, the check of the node key "shape", and the
# inference behind Runtime::collections(): the collections found, their fields' types and roles, groups and records
target_sources(affrescoui_view PRIVATE src/shapes/Collections.cpp)
target_include_directories(affrescoui_view PRIVATE src/shapes)
# src/styling/: a node's "backdrop" and "elevation", and the momentum of its "drag" (Styling.hpp)
target_sources(affrescoui_view PRIVATE src/styling/Styling.cpp)
target_include_directories(affrescoui_view PRIVATE src/styling)
# src/sculpt/: the edits a person's Sculpt and Style gestures make, in a JSON document or a program
target_sources(affrescoui_view PRIVATE src/sculpt/SculptRows.cpp)
# src/lenses/: the lens layer: collections shown through a lens, the person's own view (LensLayer.hpp)
target_sources(affrescoui_view PRIVATE
	src/lenses/LensLayer.cpp
	src/lenses/LensItems.cpp
	src/lenses/RuntimeLenses.cpp)
target_include_directories(affrescoui_view PRIVATE src/lenses)
# src/forms/: other roots of the same screen (FormSection.hpp): the "forms" section, the choice of the form shown and the
# switch (FormLayer.hpp)
target_sources(affrescoui_view PRIVATE
	src/forms/FormLayer.cpp
	src/forms/RuntimeForms.cpp
	src/forms/FormSteps.cpp)
target_include_directories(affrescoui_view PRIVATE src/forms)
# src/portals/: parts of the screen built live in windows of their own (Runtime.hpp, "Portals"), and the portal step
target_sources(affrescoui_view PRIVATE
	src/portals/Portals.cpp
	src/portals/PortalParts.cpp
	src/portals/PortalRoots.cpp
	src/portals/PortalSteps.cpp)
target_include_directories(affrescoui_view PRIVATE src/portals)
# src/updates/: the reconciler, its children lists and list items, the update's frame, scope layers and the check of
# partial updates (Verify)
target_sources(affrescoui_view PRIVATE
	src/updates/Reconciler.cpp
	src/updates/Drawers.cpp
	src/updates/ChildList.cpp
	src/updates/UpdateFrame.cpp
	src/updates/ScopeLayers.cpp
	src/updates/Verify.cpp
	src/updates/ListItems.cpp)
target_include_directories(affrescoui_view PRIVATE src/updates)
# src/events/: pointer, keys, focus and shortcuts
target_sources(affrescoui_view PRIVATE
	src/events/Events.cpp
	src/events/EventMarks.cpp
	src/events/EventsPointer.cpp
	src/events/EventsKeys.cpp
	src/events/EventsFocus.cpp
	src/events/Shortcuts.cpp)
target_include_directories(affrescoui_view PRIVATE src/events)
# src/steps/: the steps that need the interface
target_sources(affrescoui_view PRIVATE
	src/steps/EditorSteps.cpp
	src/steps/NavigationSteps.cpp
	src/steps/KeySteps.cpp
	src/steps/SceneSteps.cpp
	src/steps/FolderSteps.cpp
	src/steps/FileSteps.cpp
	src/steps/ExportSteps.cpp
	src/steps/ClipboardSteps.cpp)
target_link_libraries(affrescoui_view PRIVATE affrescoui::export) # the export step's PDF
target_include_directories(affrescoui_view PRIVATE src/steps)
# src/work/: what the interface's modules give the rules, the checker, the functions and the steps (InterfaceParts.hpp)
target_sources(affrescoui_view PRIVATE
	src/work/CurveWork.cpp
	src/work/GitWork.cpp
	src/work/InterfaceWork.cpp
	src/work/KeyframeWork.cpp
	src/work/MeshWork.cpp)
target_include_directories(affrescoui_view PRIVATE src/work)
# src/assistant/: the pictures a request carries ("attach")
target_sources(affrescoui_view PRIVATE src/assistant/AttachSteps.cpp)
# src/pick/: the person pointing at an element ("pick"), the engine's records of it, and where a node is written
target_sources(affrescoui_view PRIVATE src/pick/Picks.cpp src/pick/PickSteps.cpp src/pick/NodeSource.cpp)
target_include_directories(affrescoui_view PRIVATE src/pick)
# src/speech/: the microphone from the person's own press, the words written where the caret is ("listen")
target_sources(affrescoui_view PRIVATE src/speech/Listening.cpp
               src/speech/SpeechSteps.cpp)
target_include_directories(affrescoui_view PRIVATE src/speech)
# src/draw/: the person drawing on the app ("pick": "sketch"): what the marks mean in the tree, and the record
target_sources(affrescoui_view PRIVATE src/draw/Places.cpp src/draw/SketchPreviews.cpp src/draw/Sketches.cpp)
target_include_directories(affrescoui_view PRIVATE src/draw)
# widgets: the node types and their properties, the reference, sections, connections, features, composition
# and adapters, a folder each (src/<folder>/README.md)
# types: the type registry and the node types: panels, surfaces, split, tabs, lists, diff, editor, image
target_sources(affrescoui_view PRIVATE src/types/TypeRegistry.cpp src/types/Types.cpp src/types/ImageType.cpp
	src/types/SurfaceType.cpp src/types/SplitType.cpp src/types/TabsType.cpp src/types/ListType.cpp src/types/DiffType.cpp
	src/types/EditorType.cpp src/types/SyntaxHighlighter.cpp)
# languages: code languages declared in a document's "languages" section, their tokenizer and editing rules
target_sources(affrescoui_view PRIVATE src/languages/LanguageHighlighter.cpp src/languages/LanguageEditor.cpp
	src/languages/LanguageEditorCommands.cpp src/languages/LanguageKeys.cpp)
target_include_directories(affrescoui_view PRIVATE src/languages)
# controls: the form controls: toggle, slider, calendar, code input, carousel
target_sources(affrescoui_view PRIVATE src/controls/ToggleType.cpp src/controls/SliderType.cpp
	src/controls/CalendarType.cpp src/controls/CodeInputType.cpp src/controls/CarouselType.cpp)
# creative: the creative types (colour picker, gradient, curves, canvas, graph, timeline, path) and their values
target_sources(affrescoui_view PRIVATE src/creative/ColorPickerType.cpp src/creative/GradientType.cpp
	src/creative/CurvesType.cpp src/creative/CreativeValues.cpp src/creative/CanvasType.cpp src/creative/GraphType.cpp
	src/creative/TimelineType.cpp src/creative/PathType.cpp src/creative/SceneType.cpp)
# terminal: the `terminal` node and steps: VT terminals (libvterm, compiled in, two of its sources fixed:
# cmake/AffrescoUITerminal.cmake) whose programs run on a pty service
target_sources(affrescoui_view PRIVATE src/terminal/TerminalModel.cpp src/terminal/TerminalSessions.cpp
	src/terminal/TerminalView.cpp src/terminal/TerminalType.cpp src/terminal/TerminalSteps.cpp
	${AFFRESCOUI_VTERM_SOURCES})
target_include_directories(affrescoui_view PRIVATE src/terminal)
target_include_directories(affrescoui_view SYSTEM PRIVATE ${AFFRESCOUI_VTERM_DIR}/include)
# libvterm's warnings are not ours to fix; the fixed copies include its internal header
set_source_files_properties(${AFFRESCOUI_VTERM_SOURCES} PROPERTIES COMPILE_OPTIONS $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>
	SKIP_LINTING ON INCLUDE_DIRECTORIES ${AFFRESCOUI_VTERM_DIR}/src)
# scene: the 3D scene node and its camera step
target_link_libraries(affrescoui_view PRIVATE affrescoui::scene3d)
# imaging: the images a screen edits ("images" section, "image" step, "raster" node): the store, the tools, the
# operations, the publisher and the view
target_sources(affrescoui_view PRIVATE src/imaging/ImageDocuments.cpp src/imaging/ImageOptions.cpp
	src/imaging/ImagesSection.cpp src/imaging/ImageGestures.cpp src/imaging/ImageOperations.cpp
	src/imaging/ImageFiles.cpp src/imaging/ImageLayers.cpp src/imaging/ImageEdits.cpp src/imaging/ImageTransforms.cpp
	src/imaging/ImageSampling.cpp src/imaging/ImageMerges.cpp src/imaging/ImageClipboard.cpp
	src/imaging/ImageVectors.cpp src/imaging/ImagePens.cpp src/imaging/ImageMoves.cpp
	src/imaging/ImageView.cpp src/imaging/ImageSteps.cpp src/imaging/ImagePublishing.cpp src/imaging/RasterView.cpp
	src/imaging/RasterOverlays.cpp src/imaging/RasterType.cpp)
target_link_libraries(affrescoui_view PRIVATE affrescoui::imaging)
# audio: the sounds a screen plays ("audio" section, "audio" step), on the audio module if it is built
target_sources(affrescoui_view PRIVATE src/audio/AudioSteps.cpp)
if(AFFRESCOUI_AUDIO)
	target_sources(affrescoui_view PRIVATE src/audio/AudioPlayers.cpp)
	target_link_libraries(affrescoui_view PRIVATE affrescoui::audio)
else()
	target_sources(affrescoui_view PRIVATE src/audio/AudioPlayersNone.cpp)
endif()
# windows: the screen's other windows (the "windows" section) and the steps that open, close and fill them
target_sources(affrescoui_view PRIVATE src/windows/SecondWindows.cpp src/windows/WindowSteps.cpp)
# properties: the properties node types share: look, layout, accessibility, transform, text fields, icons, runs
target_sources(affrescoui_view PRIVATE src/properties/Properties.cpp src/properties/CommonProperties.cpp
	src/properties/PropertyValues.cpp src/properties/LayoutProperties.cpp src/properties/AccessibilityProperties.cpp
	src/properties/TransformProperties.cpp src/properties/TextFieldProperties.cpp src/properties/IconProperty.cpp
	src/properties/RunsProperty.cpp src/properties/GradientProperty.cpp)
# reference: the reference of nodes, sections and tables (the schema, SCREEN_FORMAT.md) and the catalog
target_sources(affrescoui_view PRIVATE src/reference/Reference.cpp src/reference/ReferenceNodes.cpp
	src/reference/ReferenceNodeTypes.cpp src/reference/ReferenceSceneKeys.cpp src/reference/ReferenceNodeEvents.cpp
	src/reference/ReferenceSections.cpp src/reference/ReferenceSteps.cpp src/reference/ReferenceTables.cpp
	src/reference/ReferenceImages.cpp
	src/reference/Catalog.cpp)
# composition: the contributions a window shows (RFC 0001): its title, its menu bar and the context keys are judged by
target_sources(affrescoui_view PRIVATE src/composition/WindowContributions.cpp)
target_include_directories(affrescoui_view PRIVATE src/types src/creative src/properties src/reference src/composition src/imaging src/audio src/windows)

# affrescoui::format: the whole screen format, what an application that shows screens links
add_library(affrescoui_format INTERFACE)
add_library(affrescoui::format ALIAS affrescoui_format)
target_link_libraries(affrescoui_format INTERFACE affrescoui::view affrescoui::document)
