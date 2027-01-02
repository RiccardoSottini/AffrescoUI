# The player for iOS and Android

One application, "AffrescoUI", for iPhones and iPads (iOS 16.3 or later) and Android phones and tablets (Android 9 or
later). It opens the example apps on the phone alone, drawn natively and with no network, and joins an app that is open
on a computer, from the code the computer shows.

| Folder | What it is |
|---|---|
| `src/` | The program, the same on both systems: what is shown (`Player`), what each app keeps (`AppData`), joining (`Joining`), the first screen's natives (`ShelfCalls`), and what it needs of the system (`Phone`) |
| `ios/` | iOS's part: the Keychain, the camera, the bar over an open app, the bundle |
| `android/` | Android's part, a Gradle project: SDL's activity, the Keystore, the unpacking of the apps, the manifest |
| `cmake/` | Packs the apps the first screen lists |

The first screen is itself an app, [`examples/player`](../../../examples/player/README.md): its list says which apps come
with the program.

## Build and run

```sh
tools/mobile/build.sh ios --run        # a Mac with Xcode: builds, then starts it in a simulator
tools/mobile/build.sh android --run    # ANDROID_HOME and JAVA_HOME (JDK 17 or later): on a phone plugged in, or an emulator
```

Neither opens a window. To see what it draws:

```sh
xcrun simctl io booted screenshot phone.png
$ANDROID_HOME/platform-tools/adb exec-out screencap -p > phone.png
```

Android needs the SDK's `platforms;android-36`, `build-tools;36.1.0` and `ndk;29.0.14206865` (`sdkmanager`), and an
emulator for `--run` without a phone:

```sh
sdkmanager "emulator" "system-images;android-36;default;arm64-v8a"    # x86_64 on an Intel or AMD computer
avdmanager create avd --name affrescoui --package "system-images;android-36;default;arm64-v8a" --device pixel_8
```

## On your own phone

**Android.** Switch on the phone's developer options and USB debugging, plug it in, and run
`tools/mobile/build.sh android --run`. The package is signed with your debug key: it is for you, not for a store.

**iPhone or iPad.** Apple installs only signed apps, so it takes an Apple account in Xcode (Settings, Accounts) and an
identifier of your own:

```sh
cmake --preset ios -G Xcode -B build-ios/xcode -DAFFRESCOUI_IOS_BUNDLE_ID=com.example.affrescoui -DAFFRESCOUI_IOS_TEAM=<team id>
open build-ios/xcode/AffrescoUI.xcodeproj    # choose the scheme affrescoui_player and your phone, then Run
```

## What it asks for, and when

| | iOS | Android |
|---|---|---|
| The camera | The first time you press "Scan the code", never before | Never: open the code with the phone's own camera, then "Open in AffrescoUI", or paste the link |
| The local network | The first time you join a computer | No question; the only permission is `INTERNET` |
| The clipboard | iOS may ask when you press "Paste the link" | No question |

Nothing is sent anywhere but to the computer you join, and only while its app is open here.

## What it keeps

- **Each app's data** is one folder in the program's private storage: its state, its records and its history. They are
  written as you change them, so an app the system ends while it is in the background comes back as you left it. "Delete
  its data", in the app's sheet, deletes the folder. iOS puts it in the phone's own backup, if you have one; Android
  doesn't.
- **The computer joined last**, so that you can connect again without a code: its address, the app's name and a ticket the
  computer gave. It is kept in the Keychain on iOS (on this device only, readable while it is unlocked), and encrypted
  with a key of the Android Keystore on Android. "Forget that computer" deletes it. It is a secret, as a code's link is:
  neither is written to a log or given to the first screen's document.
- On Android, the apps' own files are unpacked from the package at the first start and after an update.

Removing the application removes all of it, except the Keychain's item on iOS, which the system may keep.

## What an app may do here

An app gets its window, its own storage and, if it says it plays some, sound: no file dialog, no second window, no
channel to other programs, no assistant and no microphone. An app joined from a computer has nothing of the phone's
either: what it keeps is on its computer.

On iOS a bar over an open app leads back to the first screen; Android's own back does, once nothing inside the app takes
it. Over an app joined the bar also offers to go on at the computer, or to show the whole app again when only a part of it
was sent.

## What isn't there yet

- **A camera on Android.** It takes a link: from the page the code opens in the browser, or pasted.
- **Simplified Chinese on iOS 27.** Letters the examples' fonts don't have come from the system's; that system has no
  font for them a program may read.
- **Screen readers.** An app is drawn, and says nothing to VoiceOver or TalkBack (the bar over it does).
