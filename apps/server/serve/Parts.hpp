#pragma once

/// @file
/// What the parts of a served program share (Serving.hpp).

#include "Serving.hpp"

#include <affresco/api/Api.hpp>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <variant>

namespace affresco::serving {

/// Whether the process this is answers a binding. @param infrastructure Where it runs. @param name The binding.
/// @return true if so.
[[nodiscard]] bool answers(const Infrastructure& infrastructure, const std::string& name);
/// Where `:serve` puts a binding. @param infrastructure Where it runs. @param program The program.
/// @param name The binding. @return Its path, or "" if it isn't served, or other processes answer it.
[[nodiscard]] std::string pathOf(const Infrastructure& infrastructure, const server::Program& program,
                                 const std::string& name);

/// Finds out who sent a request, on the listener's threads. @param home Where the server is. @param signIn Who is who.
/// @param links Told of what they ask for. @param call The request.
/// @return Them; nobody if it shows nothing.
[[nodiscard]] std::variant<api::Caller, server::Refusal> callerOf(server::Home& home, signin::SignIn& signIn,
                                                                  const Links& links, const http::Call& call);

/// Reads a trace as sentences, by its id, from the table that telemetry is written to. @param running What is there.
/// @return What reads one, or gives nothing if there is no such trace. It may be called from any thread.
[[nodiscard]] std::function<std::optional<std::string>(const std::string& trace)> tracesOf(const Running& running);

/// Gives what the engine knows to whoever keeps the program (Links::own): before the parts join. @param running What is
/// there.
void addOwnQueries(Running& running);

/// Reads a small file. @param file It. @return Its text. @throws std::runtime_error If it can't be read.
[[nodiscard]] std::string textOf(const std::filesystem::path& file);

/// Reads the clients an app's file names, those that are written: each one's programs, texts, connections and queries,
/// as its files hold them. @param app The app's file, read. @param folder Its folder.
/// @return `{name: document}`. @throws std::exception If one can't be read, or is outside the folder.
[[nodiscard]] json readClients(const json& app, const std::filesystem::path& folder);

} // namespace affresco::serving
