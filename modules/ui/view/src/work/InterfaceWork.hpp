#pragma once

/// @file
/// The work of the expression functions whose rows the document's modules hold, and useInterface(), which gives it to
/// them with the interface's other parts (InterfaceParts.hpp).

#include "InterfaceParts.hpp"

#include "affresco/format/Interface.hpp"

#include <span>

namespace affresco::format::detail {

/// curve and gradientColor (CurveWork.cpp).
/// @return Their work.
[[nodiscard]] std::span<const FunctionWork> curveWork() noexcept;
/// keyframeValue (KeyframeWork.cpp).
/// @return Its work.
[[nodiscard]] std::span<const FunctionWork> keyframeWork() noexcept;
/// gitStatus and gitBranches (GitWork.cpp).
/// @return Their work.
[[nodiscard]] std::span<const FunctionWork> gitWork() noexcept;
/// The functions of meshes and transforms (MeshWork.cpp).
/// @return Their work.
[[nodiscard]] std::span<const FunctionWork> meshWork() noexcept;

} // namespace affresco::format::detail

namespace affresco::format {

/// The check of the "images" section (imaging/ImagesSection.cpp).
/// @return It.
[[nodiscard]] SectionValidator imagesValidator() noexcept;

} // namespace affresco::format
