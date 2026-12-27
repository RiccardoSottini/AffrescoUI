#pragma once

/// @file
/// The launcher in a page of a browser: what it tells the page (web/site.js), opening another app at its own address,
/// and asking the person for a server when an app first reaches for it. Only in the browser build, from a page that
/// gives `Module.site`; without one it does nothing.

#include "FirstUse.hpp"

#include <affresco/affresco.hpp>

#include <filesystem>
#include <string>

namespace host {

/// Tells the page that its app is open: it takes its cover away once the first frame is drawn.
void pageOpened();
/// Tells the page that its app can't open: it says so in the app's place.
/// @param why Why, as text.
void pageFailed(const std::string& why);
/// Tells the page that the person closed its app: it goes back to the Launcher.
void pageClosed();

/// Gives the Launcher `page.open`, with `app` (an example's id), `notation` ("lisp" or "json") and `tab` (whether in a
/// new tab): the page goes to that app's own address. The page only knows the apps it was built with, by their names:
/// no address or path goes through here. Only the person's own press may call it.
/// @param screen The Launcher's screen.
void givePageOpen(affresco::Screen& screen);

/// Asks the person, in a question the window itself draws over the app, for each server the app declares when it first
/// reaches for it. A yes lets it connect from then on and is kept with the app's other permissions; a no holds until
/// the app is opened again. Nothing for an app that declares none.
/// @param screen The app's screen.
/// @param window Its window.
/// @param app The app's manifest.
/// @param grants Where the person's decisions are kept (grantsFile()).
void askOnFirstUse(affresco::Screen& screen, affresco::Window& window, const affresco::format::AppManifest& app,
                   const std::filesystem::path& grants);

} // namespace host
