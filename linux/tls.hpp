// TLS for the Linux server: https and wss on the server's port, when HOTEL_TLS_CERT and HOTEL_TLS_KEY name a PEM certificate chain
// and its private key. Each network thread's App has its own SSL_CTX (uSockets loads the files into it at start); the game thread
// looks at the files once a second and, when they have changed and make a valid pair, every network thread loads them into its own
// SSL_CTX, so a renewed certificate is used from the next handshake on, without a restart. A pair that does not load (a key written
// after its certificate, say) is refused with a warning and the old one kept; it is tried again until it loads or changes.
#pragma once

#include <string>

namespace tls {

struct Files {
    std::string cert, key;  // paths; both empty: no TLS
};

// Main thread, before any network thread starts: takes note of the files as they are now, and logs what the certificate is for and
// until when. False, with a message on stderr, if they cannot be read or do not make a valid pair.
bool start(const Files& files, int network_threads);
// On a network thread, once its App exists: the SSL_CTX reloads go into (the App's native handle).
void attach(void* ssl_ctx);
// Game thread, once a second: reloads the files if they have changed.
void watch();

}  // namespace tls
