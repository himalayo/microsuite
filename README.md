# ESP32 WebSocket and session-token proof of concept

A C++ ESP-IDF app: a small REST API issues session tokens, and a WebSocket endpoint accepts only clients holding a valid one.

**Not for use outside a trusted network.** Traffic is plain HTTP / `ws://`, so passwords and tokens can be read by anyone on the same
network. Real use needs TLS (`esp_https_server`), and per-client rather than global login lockout.

## REST API

| Method and path | Auth | Body | Result |
|---|---|---|---|
| `GET /api/health` | none | | `{"status":"ok","uptime_s":n}` |
| `POST /api/login` | none | `{"username":"...","password":"...","ttl_s":60}` (`ttl_s` optional, 5 to 900) | `{"token":"...","token_type":"Bearer","expires_in":900}` |
| `GET /api/session` | Bearer | | `{"user":"...","session_id":n,"expires_in":n}` |
| `POST /api/logout` | Bearer | | `{"ok":true}`; revokes the token and closes its WebSockets |

Errors are `{"error":"..."}` with status 400, 401, 404, 413, 429 (repeated failed logins, see `Retry-After`) or 503 (8 live sessions).

    curl -X POST http://BOARD_IP/api/login -H 'Content-Type: application/json' -d '{"username":"admin","password":"..."}'
    curl http://BOARD_IP/api/session -H 'Authorization: Bearer TOKEN'

## WebSocket: `ws://BOARD_IP/ws`

Text frames of JSON, 512 bytes at most. The first message must authenticate, within 5 seconds.

| Direction | Message |
|---|---|
| client to server | `{"type":"auth","token":"..."}`, answered by `{"type":"auth_ok","user":"...","expires_in":n}` |
| client to server | `{"type":"echo","data":"..."}`, answered by the same message |
| client to server | `{"type":"broadcast","data":"..."}`, sent to every authenticated client with `from` and `user` added |
| server to client | `{"type":"tick","uptime_s":n,"clients":n,"free_heap":n}` every 5 s |
| server to client | `{"type":"session_ended","reason":"logout"}` or `"expired"`, then the connection closes |
| server to client | `{"type":"error","error":"..."}` |

`http://BOARD_IP/` is a small test page for all of this.

## Binary WebSocket: `ws://BOARD_IP/hotel`

One packet per binary frame, big-endian: `[int32 length of the rest][int16 header][body]`. Strings are `[int16 length][UTF-8]`.
The first packet must be `SECURE_LOGIN` (2419) with the token from `POST /api/login` as a string, within 5 seconds; the server answers
`SECURE_LOGIN_OK`. A bad ticket, a malformed packet, or a text frame closes the connection without a message. Unknown packets are ignored.

`/hotel` clients are separate from `/ws` clients: they get none of the JSON messages. Logout or expiry of their session closes them.

## RCON on the USB serial port

Admin commands, modelled on Arcturus's RCON: one JSON request per line on the board's serial port (115200 baud, the same port as
the log), answered by one line starting with `RCON `, so replies can be told apart from log lines. Wi-Fi driver messages can still cut
into a line, so look for `RCON {` anywhere in it.

    {"key":"giveeffect","data":{"username":"admin","effect_id":7,"duration":3600}}
    RCON {"status":0,"message":""}

`status` is 0 ok, 1 error, 2 user not found, 4 system error. Lines are at most 256 bytes.

| key | data | Effect |
|---|---|---|
| `giveeffect` | `user_id` or `username`, `effect_id`, `duration` (seconds, optional, default 86400; 0 or less is permanent) | one more of the effect, as if bought; an online user gets `EffectsListAdd` |

A user exists once they have logged in on `/hotel`. There is no authentication: anyone with the USB cable controls every user.

## Activity LED

The LED pulses for each `/hotel` packet sent; a burst keeps it lit. `sdkconfig.defaults` puts it on GPIO2, the blue LED of many
ESP32 DevKit clones. For a board without an LED there, set `CONFIG_ACTIVITY_LED_GPIO=-1` (leaves the code out) or its own pin, and
`CONFIG_ACTIVITY_LED_ACTIVE_LOW=y` if it lights when the pin is low. Addressable RGB LEDs are not supported.

## Code layout

| Folder | Contents |
|---|---|
| `main/main.cpp` | Wi-Fi, server start-up, the once-a-second housekeeping |
| `main/core/` | sessions and tokens, WebSocket client tables, shared server helpers; knows nothing about the protocols |
| `main/rest/` | `/api/*` |
| `main/ws/` | `/ws`, JSON |
| `main/hotel/` | `/hotel`: `hotel.cpp` framing and connections, `codec.hpp` reader and writer, `packets.hpp` header IDs, `composers.hpp` outgoing packets, `handlers.cpp` incoming packets |
| `main/web/` | the test page |
| `main/rcon/` | RCON on the serial port |

A protocol module registers its own endpoint in `start()`, keeps its own `core::ClientTable`, and hears about ended sessions through
`core::g_sessions.add_end_listener`. To add a `/hotel` packet: its ID in `packets.hpp`, a composer in `composers.hpp` for a reply, and
a `case` in `handlers.cpp`.

## Build, flash, test

Needs Docker (image `espressif/idf:v5.5.1`) and `pip install esptool`.

    python3 scripts/setup_secrets.py         # Wi-Fi details, and a generated API password, in main/secrets.h
    scripts/build.sh
    scripts/flash.sh /dev/ttyUSB0            # erases the whole board first
    python3 scripts/test_poc.py BOARD_IP [/dev/ttyUSB0]   # with the serial port, RCON is tested too
    scripts/host_test.sh                     # unit tests in test/host, on this PC with g++, no board needed

For clangd (Emacs, VS Code, ...), run `scripts/lsp_setup.sh` once, and again after adding a component to `main/CMakeLists.txt`. It copies
the ESP-IDF and toolchain headers out of docker and writes `compile_commands.json` and `.clangd`, which are not committed.

The board prints `READY http://BOARD_IP/` on its serial port (115200 baud) once it is on the network.

`main/secrets.h` and `firmware/` contain the passwords. Both are in `.gitignore`; do not share them.

## How it works

- Tokens are 256 random bits from the hardware RNG. The board stores only their SHA-256 hashes, in RAM, so a reboot ends every session.
- All session and client state is used only on the HTTP server's task, so there are no locks.
- The token travels in the first WebSocket message because browsers cannot set headers on a WebSocket, and URLs tend to end up in logs.
