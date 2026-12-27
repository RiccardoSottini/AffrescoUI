#pragma once

/// @file
/// The files of web/ a served page needs, built into the server (tools/affrescoui/Embed.cmake).

#include <string_view>

namespace affresco::server::assets {

/// web/view.css: how an app's elements look.
/// @return It.
[[nodiscard]] std::string_view viewSheet();
/// web/view.js: applies changes to the elements and hears what the person does.
/// @return It.
[[nodiscard]] std::string_view viewScript();
/// web/live.js: joins the elements to the server.
/// @return It.
[[nodiscard]] std::string_view liveScript();
/// web/live.css: the page around the elements, and the server's own pages.
/// @return It.
[[nodiscard]] std::string_view liveSheet();

} // namespace affresco::server::assets
