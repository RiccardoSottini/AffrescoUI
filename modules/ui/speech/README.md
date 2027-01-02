# speech: what the person says, as text

`speech` gives a host the recogniser it hands to its screens (`Screen::setSpeech`), behind core's `speech::Recogniser`:
start, the words so far, the last words, a level, an error, stop. The format's `listen` step uses it and knows no more
(SCREEN_FORMAT.md, "Speaking into a field"). Everything is recognised on the person's own computer: no audio is written
to disk, kept, logged or sent to another one (SECURITY.md, "The microphone").

Target: `affrescoui::speech` (uses `core`, `net` and `audio`). The library works without it: a host with another engine
implements `speech::Recogniser` itself.

## Which engine

| System | Without a server set | With a server set |
|---|---|---|
| macOS | The system's recogniser (Speech framework), on the device only | The server |
| Windows, Linux | None: `problem()` is `setup` | The server |
| The browser, or a build with `AFFRESCOUI_AUDIO=OFF` | None: `problem()` is `none` | None |

A **server** is one the person runs, at a loopback address, that speaks OpenAI's `POST /v1/audio/transcriptions`:
whisper.cpp's `whisper-server --inference-path /v1/audio/transcriptions`, for example, whose base URL is then
`http://127.0.0.1:8080/v1`. The microphone's samples (16 kHz, mono, 16 bits) are kept in memory, 65 seconds at most, and
sent as a WAV file each time a second and a half more was said, so the words show as they come, and once more at the
end. One request is under way at a time. Nothing is sent while nobody spoke: a model given silence makes words up.

**macOS** answers for a program by the one that started it, and ends a program that asks for the microphone when the
one answerable gives no reason for it (`NSMicrophoneUsageDescription`), as a terminal doesn't. So the microphone and the
recogniser run in a second process, the host's own program started again as its **helper**, answerable for itself: if
the system ends it, the listening fails with an error and the host goes on. What a host does for it:

1. calls `speech::runHelper(argc, argv)` first in `main()`, and returns its value if there is one;
2. embeds an `Info.plist` in the program with both reasons (`apps/ui/launcher/Info.plist.in` and `CMakeLists.txt` do), or is a
   bundle with them; without them `problem()` is `none` and nothing is asked;
3. gives its own path as `RecogniserOptions::helper`;
4. is signed. The build signs the Launcher with no identity, which binds the `Info.plist` to it; a program that is
   distributed needs a real one, with the hardened runtime and the entitlement
   `com.apple.security.device.audio-input` (SECURITY.md, "The microphone", says what each protects).

The helper gets the person's folders and language of the host's environment and nothing else, no open file of the
host's, and `/dev/null` for its errors. It says when the microphone is off (`Handlers::off`), and a session that doesn't
hear so within a second is destroyed, which ends the process. It ends by itself 75 seconds after the microphone went on,
should the host hang. Only a pause ("no speech") makes it start the recogniser again: any other error of macOS's is told.

## Public headers (`include/affresco/speech/`)

| Header | Offers |
|---|---|
| `Speech.hpp` | `createRecogniser(executor, options)`: the host's recogniser; `RecogniserOptions` (`server`, asked again as the person may set one, and `helper`); `runHelper(argc, argv)` |
| `Server.hpp` | `Server` (`baseUrl`, `model`), `cleanServerUrl` (the loopback only), `wavOf`, `transcriptionRequest`, `transcriptOf`, and their limits |

## Threads

Everything is on the main thread but the samples, which come from the microphone's thread (miniaudio's, or the one that
reads the helper's pipe) into a buffer under a lock. Handlers run on the `Executor`, never inside `listen()` or
`stop()`. A `Session` destroyed waits for that thread, and no handler runs afterwards.

## Files

```
src/
  Speech.cpp            the host's recogniser: the server if one is set, else the system's
  SpeechNone.cpp        the same in a build without audio: none
  Server.cpp            what a server is sent and what it answers
  ServerRecogniser.*    the samples gathered and sent, the words given
  Microphone.hpp        where the samples come from: the audio module, the helper, or a test
  Transcript.*          results that start again after each pause, as one text
  Frames.*              what the helper writes to the host: a kind, a length, bytes
  mac/Helper.*          the host's side of the helper: starts it, reads it, ends it
  mac/HelperMain.mm     the helper's side: the permissions, the microphone, the recogniser
```

Tests: `tests/unit/speech_server.cpp` (a stub server on the loopback and a microphone the test speaks into),
`tests/unit/listen_step.cpp` (the step, with a recogniser the test drives). The macOS recogniser and a real microphone
have no automatic test: they need a person's permission and voice.
