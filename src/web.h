#pragma once

// HTTP server: admin pages, JSON API and captive-portal redirects.
namespace web {

void begin();

// True once a restart requested from the web UI is due. Checked from the main
// loop so the reply gets out before the board restarts.
bool restartDue();

}  // namespace web
