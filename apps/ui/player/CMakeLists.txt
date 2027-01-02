# The player for iOS and Android (README.md here): one program that opens the example apps on the phone, and joins an app
# that runs on a computer. Added by the root CMakeLists.txt on a phone's system only; tests/unit/mobile_player.cpp tests
# its logic on a desktop, and tools/mobile/build.sh builds, installs and starts it.
set(player_sources src/main.cpp src/Player.cpp src/AppData.cpp src/Joining.cpp src/ShelfCalls.cpp
	${PROJECT_SOURCE_DIR}/apps/ui/shared/MirrorLink.cpp ${PROJECT_SOURCE_DIR}/apps/ui/shared/MirroredApp.cpp)
if(ANDROID)
	add_library(affrescoui_player SHARED ${player_sources} android/AndroidPhone.cpp) # SDL's activity loads it
else()
	add_executable(affrescoui_player ${player_sources} ios/IosPhone.mm ios/AppBar.mm ios/CodeScanner.mm)
endif()
target_include_directories(affrescoui_player PRIVATE ${PROJECT_SOURCE_DIR}/apps/ui/shared)
target_link_libraries(affrescoui_player PRIVATE affrescoui::affrescoui affrescoui::net SDL3::SDL3)
target_compile_features(affrescoui_player PRIVATE cxx_std_23)
target_compile_options(affrescoui_player PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${AFFRESCOUI_WARNINGS}>)
set_target_properties(affrescoui_player PROPERTIES CXX_EXTENSIONS OFF)

# The apps it opens, their shared files and the licences (cmake/PackageExamples.cmake), into a folder
function(player_package folder)
	add_custom_command(TARGET affrescoui_player POST_BUILD
		COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR} -DOUT=${folder}
			-P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/PackageExamples.cmake VERBATIM)
endfunction()

if(ANDROID)
	# What Gradle packs (android/app/build.gradle.kts), named in one file: the libraries, the apps and SDL's activity
	set(out ${CMAKE_CURRENT_BINARY_DIR}/package)
	set_target_properties(affrescoui_player PROPERTIES OUTPUT_NAME affrescoui)
	add_custom_command(TARGET affrescoui_player POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E make_directory ${out}/libraries/${ANDROID_ABI}
		# Without what a debugger reads, which is fifteen times the program: that stays in the build folder
		COMMAND ${CMAKE_STRIP} --strip-unneeded -o ${out}/libraries/${ANDROID_ABI}/$<TARGET_FILE_NAME:affrescoui_player>
			$<TARGET_FILE:affrescoui_player>
		COMMAND ${CMAKE_STRIP} --strip-unneeded -o ${out}/libraries/${ANDROID_ABI}/$<TARGET_FILE_NAME:SDL3::SDL3>
			$<TARGET_FILE:SDL3::SDL3> VERBATIM)
	player_package(${out}/assets/examples)
	file(GENERATE OUTPUT ${out}/package.properties CONTENT
"libraries=${out}/libraries
assets=${out}/assets
sdl=${AFFRESCOUI_SDL_SOURCE_DIR}/android-project/app/src/main/java
version=${PROJECT_VERSION}
abi=${ANDROID_ABI}
")
	return()
endif()

set(AFFRESCOUI_IOS_BUNDLE_ID "affrescoui.player" CACHE STRING "The iOS app's bundle identifier: your own, to install it on your phone")
set(AFFRESCOUI_IOS_TEAM "" CACHE STRING "The Apple developer team that signs the iOS app, for the Xcode generator")
target_link_libraries(affrescoui_player PRIVATE "-framework UIKit" "-framework AVFoundation" "-framework Security")
set_source_files_properties(ios/IosPhone.mm ios/AppBar.mm ios/CodeScanner.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
set_target_properties(affrescoui_player PROPERTIES OUTPUT_NAME AffrescoUI MACOSX_BUNDLE ON
	MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist.in
	XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER ${AFFRESCOUI_IOS_BUNDLE_ID}
	XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${AFFRESCOUI_IOS_TEAM}"
	XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic
	XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2")
player_package($<TARGET_BUNDLE_CONTENT_DIR:affrescoui_player>/examples)
foreach(language es fr) # what the system says when it asks for the camera or the network
	add_custom_command(TARGET affrescoui_player POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/ios/${language}.lproj
			$<TARGET_BUNDLE_CONTENT_DIR:affrescoui_player>/${language}.lproj VERBATIM)
endforeach()
# The icon and the launch screen's picture and colour, compiled into the bundle, and the icon's names into its Info.plist
if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
	set(platform iphonesimulator)
else()
	set(platform iphoneos)
endif()
add_custom_command(TARGET affrescoui_player POST_BUILD
	COMMAND xcrun actool ${CMAKE_CURRENT_SOURCE_DIR}/ios/Assets.xcassets --compile $<TARGET_BUNDLE_CONTENT_DIR:affrescoui_player>
		--platform ${platform} --minimum-deployment-target ${CMAKE_OSX_DEPLOYMENT_TARGET} --app-icon AppIcon
		--target-device iphone --target-device ipad --output-partial-info-plist ${CMAKE_CURRENT_BINARY_DIR}/icon.plist
		--output-format human-readable-text --errors --warnings > ${CMAKE_CURRENT_BINARY_DIR}/actool.log
	COMMAND /usr/libexec/PlistBuddy -x -c "Merge ${CMAKE_CURRENT_BINARY_DIR}/icon.plist"
		$<TARGET_BUNDLE_CONTENT_DIR:affrescoui_player>/Info.plist > ${CMAKE_CURRENT_BINARY_DIR}/plist.log
	VERBATIM)
