#pragma once

/// @file
/// html::PageView: in a browser, the elements of the page an app runs in, in place of a canvas (web/view.js).

#include "affresco/render/Application.hpp"

#include <memory>

namespace affresco::html {

struct ShownPage;

/// What a program for the browser makes its Application with: one that draws nothing when the page asked for elements
/// (its Module has a `page`, web/site.js), and the usual one otherwise. No graphics context is made for a page of
/// elements.
/// @return The options.
[[nodiscard]] ApplicationOptions applicationOptions();

/// Shows the first window an Application opens as elements of the page, if the page asked for them: it gives the page
/// the changes after each frame, its fonts and its pictures, and the window what the person does. Does nothing in a
/// page with a canvas. Only for the browser build; main thread only; the Application must outlive it.
class PageView {
public:
	/// Waits for the first window.
	/// @param application The application, made with applicationOptions().
	explicit PageView(Application& application);
	/// Takes the page's elements away.
	~PageView();
	PageView(const PageView&) = delete;            ///< The page is one.
	PageView& operator=(const PageView&) = delete; ///< The page is one.

private:
	std::unique_ptr<ShownPage>
	    shown_; ///< The window and its page, defined in PageView.cpp; null in a page with a canvas.
};

} // namespace affresco::html
