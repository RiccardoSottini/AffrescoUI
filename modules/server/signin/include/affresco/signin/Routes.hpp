#pragma once

/// @file
/// Signing in over HTTP: a browser is given its session as a cookie that no script can read, a device as a text it
/// keeps in its keychain.

#include <affresco/http/Router.hpp>
#include <affresco/server/Home.hpp>
#include <affresco/signin/SignIn.hpp>

#include <memory>
#include <string_view>

namespace affresco::signin {

/// The name of the session's cookie (http::ServerOptions::sessionCookie).
inline constexpr std::string_view sessionCookie = "affrescoui_session";

/// What a request shows of who sends it: `Authorization: Bearer <a device's token or its session>`, else the session's
/// cookie. Its route is the engine's (http::Route::engine) and declares both.
/// @param call The request.
/// @return It; an empty secret if it shows nothing.
[[nodiscard]] Proof proofOf(const http::Call& call);

/// The cookie of a session. @param secret The session; empty takes the cookie away. @param until When it ends, in ms
/// since 1970. @param now The time, as `until`. @return It.
[[nodiscard]] http::Cookie cookieOf(const std::string& secret, std::int64_t until, std::int64_t now);

/// Adds `POST /sign-in` and `POST /sign-out`.
///
/// `/sign-in` takes `{"code": ...}` or `{"token": ...}` and answers `{"viewer", "until"}` with the session's cookie;
/// with
/// `"device": true`, the session is in the answer instead, as `session`. It answers a page of the server's own, or
/// something that isn't a page.
/// @param router Gets them. @param home Where the server is; outlives them. @param signIn Who is who.
void addRoutes(http::Router& router, server::Home& home, std::shared_ptr<SignIn> signIn);

} // namespace affresco::signin
