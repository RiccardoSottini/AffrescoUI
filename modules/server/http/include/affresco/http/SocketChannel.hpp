#pragma once

/// @file
/// A WebSocket as a core Channel, for what lives on one thread: messages and the close reach it through an Executor.

#include "affresco/http/Socket.hpp"

#include <affresco/core/Channel.hpp>
#include <affresco/core/Executor.hpp>

#include <cstddef>
#include <functional>
#include <memory>

namespace affresco::http {

/// Receives a socket as a channel, on the executor's thread. Messages are told from the next turn of the executor on,
/// so it has the time to listen. Destroying the channel, on that thread, closes the socket.
using ChannelOpened = std::function<void(std::unique_ptr<Channel> channel)>;

/// What Admission::open is for a socket that becomes a channel.
/// @param executor Runs what the channel tells; outlives the server.
/// @param opened Receives the channel.
/// @param waiting Messages that may wait for the executor; with more the socket is closed (1008).
/// @return It.
[[nodiscard]] std::function<SocketEvents(std::shared_ptr<Socket>)> openChannel(Executor& executor, ChannelOpened opened,
                                                                               std::size_t waiting = 512);

} // namespace affresco::http
