#pragma once

/// @file
/// The real link of the "Open on another device" panel (Devices.hpp): the server that gives a device the browser build
/// and takes the devices that come with its code (net::DeviceServer), and the home that shares the app's running screen
/// with them (DeviceHome).

#include "Devices.hpp"

#include <affresco/affresco.hpp>

#include <filesystem>

namespace host {

/// The link of one app's screen. Nothing exists until DeviceShareLink::start runs; DeviceShareLink::stop ends the
/// server first, so that no device comes any more, then the home, which closes the devices' channels.
/// @param executor Delivers what the devices send on the main thread; outlives the link.
/// @param screen The app's screen, with its window; outlives the link.
/// @param site The folder of the browser build (deviceSite()); empty: start says ShareProblem::NoSite.
/// @param loopbackOnly Whether only this computer can reach it (tests).
/// @return It.
[[nodiscard]] DeviceShareLink deviceShareLink(affresco::Executor& executor, affresco::Screen& screen,
                                              std::filesystem::path site, bool loopbackOnly = false);

/// The browser build this run gives a phone (deviceSite()): the folder named on the command line, else the one beside
/// the program, else the one of the source tree the program runs from.
/// @param given The folder named (--device-site); empty for none.
/// @return The folder; empty if there is none.
[[nodiscard]] std::filesystem::path deviceSiteOfRun(const std::filesystem::path& given);

} // namespace host
