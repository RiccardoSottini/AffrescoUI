# screen: affresco::Screen, which puts the other modules together. Its target, affrescoui, is the whole library.
add_library(affrescoui
	# The screen itself (its modules and peers, its channels, its version control), and the PNG encoder other modules
	# share
	src/Screen.cpp
	src/ScreenContracts.cpp
	src/ScreenIncludes.cpp
	src/ScreenImpl.cpp
	src/ScreenChannels.cpp
	src/ScreenEditor.cpp
	src/ScreenVersions.cpp
	src/ScreenData.cpp
	src/ScreenApp.cpp
	src/ScreenChanges.cpp
	src/ScreenSources.cpp
	src/ScreenLenses.cpp
	src/ScreenForms.cpp
	src/ScreenPortals.cpp
	src/ScreenPicks.cpp # drawings and kept picks
	src/ScreenLanguage.cpp # the language an app starts in
	src/ScreenTile.cpp # the `tile` form, for launchers
	src/ScreenSculpt.cpp
	src/ScreenCollections.cpp # what each list holds, for peers
	src/DataBinding.cpp # whose data a name in the data folder is
	src/Png.cpp
	# pictures: drawing off screen, the evidence a proposal carries, and the inspector's picture of a screen
	src/pictures/OffscreenImages.cpp
	src/pictures/ProposalEvidence.cpp
	src/pictures/Inspector.cpp
	# commands: the app's commands as tools for peers
	src/commands/ScreenCommands.cpp
	# windows: a screen inside another, and a screen's second window
	src/windows/EmbeddedScreen.cpp
	src/windows/SecondWindow.cpp
	# features: the service that proves and installs compositions across apps
	src/features/FeaturesService.cpp)
add_library(affrescoui::affrescoui ALIAS affrescoui)
# packages: a screen's packages and the service that exports and installs them
target_sources(affrescoui PRIVATE src/ScreenPackages.cpp src/packages/PackagesService.cpp
	src/packages/PackagesVersions.cpp src/packages/PackagesFolders.cpp src/packages/PackagesCatalogue.cpp)
# devices: one app on several devices (affresco/DeviceSync.hpp)
target_sources(affrescoui PRIVATE src/devices/Places.cpp src/devices/ChangeLog.cpp src/devices/Messages.cpp
	src/devices/AppFiles.cpp src/devices/DeviceHome.cpp src/devices/Home.cpp src/devices/HomeMessages.cpp
	src/devices/HomeReadable.cpp src/devices/HomeViews.cpp src/devices/MirrorViews.cpp src/devices/OwnState.cpp
	src/devices/HomeRules.cpp src/devices/DeviceMirror.cpp src/devices/MirrorChanges.cpp)
target_include_directories(affrescoui PUBLIC $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/modules/ui/screen/include>)
set_target_properties(affrescoui PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(affrescoui PRIVATE ${AFFRESCOUI_WARNINGS})
# The version an editor's `describe` reports (Screen::listenEditor())
set_source_files_properties(src/ScreenEditor.cpp src/packages/PackagesVersions.cpp PROPERTIES COMPILE_DEFINITIONS AFFRESCOUI_VERSION="${PROJECT_VERSION}")
# The features service proves compositions across apps (CompositionProof.hpp) and submits their install revisions
target_include_directories(affrescoui PRIVATE $<TARGET_PROPERTY:affrescoui_view,INCLUDE_DIRECTORIES>
	${PROJECT_SOURCE_DIR}/modules/shared/vcs/src
	${PROJECT_SOURCE_DIR}/modules/ui/screen/src) # its own private headers, from every sub-folder
target_link_libraries(affrescoui PUBLIC affrescoui::core affrescoui::render affrescoui::format affrescoui::vcs
	affrescoui::channel affrescoui::net affrescoui::services affrescoui::data affrescoui::themes
	affrescoui::notation # its files in JSON or Lisp (notation::readDocument())
	affrescoui::lisp) # and programs (lisp::readDocument())
# The audio engine screens play on (Screen::audio()), when the audio module is built
if(AFFRESCOUI_AUDIO)
	target_sources(affrescoui PRIVATE src/ScreenAudio.cpp)
	target_link_libraries(affrescoui PUBLIC affrescoui::audio)
else()
	target_sources(affrescoui PRIVATE src/ScreenAudioNone.cpp)
endif()
