// REST API: /api/login, /api/session, /api/logout, /api/health, and the JSON 404 for every unknown path.
#pragma once

namespace rest {

void start();   // registers the endpoints on core::g_server

}  // namespace rest
