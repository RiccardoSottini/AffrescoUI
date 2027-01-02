#pragma once

/// @file
/// The natives of the voice part of the settings: the speech-to-text server on the person's own computer
/// (Settings::speech).

#include "affresco/intelligence/Http.hpp"

#include <affresco/affresco.hpp>

#include <filesystem>
#include <functional>

namespace affresco::intelligence {

/// Registers `intelligence.speech`, `intelligence.saveSpeech` and `intelligence.testSpeech` on a screen, with
/// registerCalls(), which documents them.
/// @param screen The screen.
/// @param dataDir The data folder of intelligence.json.
/// @param network Makes the HTTP client of a test.
/// @param changed Called on the main thread after the server changed; may be empty.
void registerSpeechCalls(affresco::Screen& screen, const std::filesystem::path& dataDir, NetworkFactory network,
                         std::function<void()> changed);

} // namespace affresco::intelligence
