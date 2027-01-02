#pragma once

/// @file
/// The screen as an agent reads it, for the assistant inside the host: the same queries an agent outside it gets over
/// the Model Context Protocol (affresco/mcp/ScreenQueries.hpp).

#include <affresco/mcp/ScreenQueries.hpp>

namespace affresco::intelligence {

using mcp::compact;
using mcp::findNodes;
using mcp::formatGuide;
using mcp::nodeAt;
using mcp::outline;
using mcp::outlineMap;
using mcp::readFormatGuide;

} // namespace affresco::intelligence
