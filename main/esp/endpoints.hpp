// hotel_core's endpoints on the ESP32's HTTP server: the REST API and test page, /ws and /hotel.
#pragma once

namespace esp {

void start_endpoints();  // registers every URI on g_server
void start_heap_probes();  // GET /debug/heap, on a build with HOTEL_HEAP_PROBES (heap_probes.cpp); nothing otherwise

}  // namespace esp
