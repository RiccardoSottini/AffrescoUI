#pragma once

/// @file
/// The runners of the steps whose words are in InterfaceSteps.cpp, given to the document's modules by
/// InterfaceWork.cpp.

#include "StepRegistry.hpp"

namespace affresco {
class Panel;
} // namespace affresco

namespace affresco::format {

/// The runner of the steps focus, scrollTo, navigate, dismiss (steps/NavigationSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner navigationSteps() noexcept;

/// The runner of the steps edit (steps/EditorSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner editorSteps() noexcept;

/// The runner of the steps press (steps/KeySteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner keySteps() noexcept;

/// The runner of the steps chooseFolder (steps/FolderSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner folderSteps() noexcept;

/// The runner of the steps saveFile, openFile (steps/FileSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner fileSteps() noexcept;

/// The runner of the steps export (steps/ExportSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner exportSteps() noexcept;

/// The runner of the steps camera, transform (steps/SceneSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner sceneSteps() noexcept;

/// The runner of the steps pick, unpick (pick/PickSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner pickSteps() noexcept;

/// The runner of the steps listen (speech/SpeechSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner speechSteps() noexcept;

/// The runner of the steps portal (portals/PortalSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner portalSteps() noexcept;

/// The runner of the steps form (forms/FormSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner formSteps() noexcept;

/// The runner of the steps openWindow, closeWindow, fullscreen, openUrl (windows/WindowSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner windowSteps() noexcept;

/// The runner of the steps runInTerminal, clearTerminal, closeTerminal (terminal/TerminalSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner terminalSteps() noexcept;

/// The runner of the steps image (imaging/ImageSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner imageSteps() noexcept;

/// The runner of the steps audio (audio/AudioSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner audioSteps() noexcept;

/// The runner of the steps attach (assistant/AttachSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner attachSteps() noexcept;

/// The runner of the steps copy, paste, copyImage (steps/ClipboardSteps.cpp).
/// @return It.
[[nodiscard]] StepGroupRunner clipboardSteps() noexcept;

/// The node a step acts on: the one "in" names ("#id"), or else the focused one (KeySteps.cpp).
/// @param s The step.
/// @return It, or nullptr without a window or when there is none.
[[nodiscard]] Panel* stepTarget(const Running& s);

} // namespace affresco::format
