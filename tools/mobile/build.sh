#!/bin/sh
# Builds the player for phones (apps/mobile), and with --run installs and starts it in a simulator or an emulator, with
# no window of its own: `xcrun simctl io booted screenshot` and `adb exec-out screencap -p` show what it draws.
#
#   tools/mobile/build.sh ios [--run] [--device "iPhone 17"]    a Mac with Xcode
#   tools/mobile/build.sh android [--run] [--avd <name>]        ANDROID_HOME and a JDK 17 or later (JAVA_HOME)
#
# `ios` builds for the simulator. apps/mobile/README.md says how to put it on a phone of yours.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
jobs=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}

usage() {
	sed -n '5,6s/^# *//p' "$0" >&2
	exit 2
}

fail() {
	echo "tools/mobile/build.sh: $*" >&2
	exit 1
}

build_ios() {
	[ "$(uname)" = Darwin ] || fail "iOS apps are built on a Mac with Xcode"
	[ -f build-ios/simulator/build.ninja ] || cmake --preset ios-simulator
	cmake --build --preset ios-simulator -j "$jobs" --target affrescoui_player
	bundle=build-ios/simulator/apps/mobile/AffrescoUI.app
	echo "built: $bundle"
	[ "$run" = yes ] || return 0
	xcrun simctl boot "$device" 2>/dev/null || true # already booted
	xcrun simctl bootstatus "$device" >/dev/null
	xcrun simctl install "$device" "$bundle"
	xcrun simctl launch "$device" "$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$bundle/Info.plist")"
	echo "stop it with: xcrun simctl shutdown \"$device\""
}

build_android() {
	[ -n "${ANDROID_HOME:-}" ] || fail "set ANDROID_HOME to the Android SDK's folder"
	case $(uname -m) in
	arm64 | aarch64) preset=android abi=arm64-v8a ;;
	*) preset=android-x86_64 abi=x86_64 ;;
	esac
	[ -f "build-android/$abi/build.ninja" ] || cmake --preset "$preset"
	cmake --build --preset "$preset" -j "$jobs" --target affrescoui_player
	(cd apps/mobile/android && ./gradlew --console=plain -Ppackage="$root/build-android/$abi/apps/mobile/package" assembleDebug)
	apk=build-android/gradle/app/outputs/apk/debug/app-debug.apk
	echo "built: $apk"
	[ "$run" = yes ] || return 0
	adb=$ANDROID_HOME/platform-tools/adb
	if ! "$adb" get-state >/dev/null 2>&1; then
		[ -n "$avd" ] || avd=$("$ANDROID_HOME/emulator/emulator" -list-avds | head -1)
		[ -n "$avd" ] || fail "there is no phone and no emulator: make one with avdmanager (apps/mobile/README.md)"
		"$ANDROID_HOME/emulator/emulator" -avd "$avd" -no-window -no-audio -no-boot-anim >build-android/emulator.log 2>&1 &
		"$adb" wait-for-device
		until [ "$("$adb" shell getprop sys.boot_completed | tr -d '\r')" = 1 ]; do sleep 2; done
	fi
	"$adb" install -r "$apk"
	"$adb" shell am start -W -n "$("$adb" shell cmd package resolve-activity --brief affrescoui.player | tail -1 | tr -d '\r')"
	echo "stop the emulator with: $adb emu kill"
}

[ $# -gt 0 ] || usage
system=$1
shift
run=no device="iPhone 17" avd=
while [ $# -gt 0 ]; do
	case $1 in
	--run) run=yes ;;
	--device) [ $# -gt 1 ] || usage; device=$2; shift ;;
	--avd) [ $# -gt 1 ] || usage; avd=$2; shift ;;
	*) usage ;;
	esac
	shift
done
case $system in
ios) build_ios ;;
android) build_android ;;
*) usage ;;
esac
