// win_net.h - the real network on Windows (WinHTTP). Only the factory is public; nothing here pulls in
// windows.h.
#pragma once
#include <memory>
#include "../core/net.h"

namespace vg {

/// web requests and the Discord gateway (WebSocket) through the standard Windows networking, which also
/// follows the PC's proxy settings
std::unique_ptr<Net> makeWinNet();

// namespace vg
}  // namespace vg
