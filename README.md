# Microsuite

An experimental high-performance game server in C++, on Linux and on an ESP32 board. It began as a WebSocket and session-token proof of concept:
a C++ ESP-IDF app where a small REST API issues session tokens, and a WebSocket endpoint accepts only clients holding a valid one.

**The board is not for use outside a trusted network.** Its traffic is plain HTTP / `ws://`, so passwords and tokens can be read by
anyone on the same network; real use would need TLS (`esp_https_server`, which its memory allows for only a few clients). The
Linux server can serve TLS itself (see below).

## Quickstart (Linux server)

Needs CMake 3.24 or newer, Ninja, g++ with C++20 and `libssl-dev`; `scripts/linux.sh` shares the board's Redis ("The Linux server" below).

    python3 scripts/setup_secrets.py         # Wi-Fi details, and a generated API password, in main/secrets.h
    scripts/linux.sh 8080                    # builds into build-linux/ and runs
    curl http://localhost:8080/api/health    # {"status":"ok","uptime_s":n}
    python3 scripts/test_poc.py localhost:8080 unix:build-linux/rcon.sock

The board is built and flashed with `scripts/build.sh` and `scripts/flash.sh` ("Build, flash, test" below); the whole test suite
runs in containers with `scripts/docker_check.sh`.

## REST API

| Method and path | Auth | Body | Result |
|---|---|---|---|
| `GET /api/health` | none | | `{"status":"ok","uptime_s":n}` |
| `POST /api/register` | none | as `/api/login` | 201, as `/api/login`: a new account, logged in |
| `POST /api/login` | none | `{"username":"...","password":"...","ttl_s":60}` (`ttl_s` optional, 5 to 900) | `{"token":"...","token_type":"Bearer","expires_in":900}` |
| `GET /api/session` | Bearer | | `{"user":"...","session_id":n,"expires_in":n}` |
| `POST /api/logout` | Bearer | | `{"ok":true}`; revokes the token and closes its WebSockets |

Errors are `{"error":"..."}` with status 400, 401, 404, 409 (`username_taken`), 413, 429 (repeated failed logins, see `Retry-After`)
or 503 (8 live sessions, or 8 accounts).

A failed login locks out logins from the same client address for 1 s, then 2, 4 ... up to 30 s with each failure in a row; a login
that succeeds, or 15 minutes without a failure, starts the count again. Other clients are not held up. The board counts 16 addresses
at once, the Linux server 65,536; past that, the one whose lock ends soonest is forgotten.

On the board, accounts live in RAM until reboot, like everything else (`core/accounts.hpp`); the Linux server saves them (see below).
The one in `main/secrets.h` exists from the start;
`/api/register` adds more. Usernames follow Arcturus's rules: 3 to 15 characters out of letters, digits and `-=!?@:,.`, unique ignoring
case. Passwords are 8 to 64 bytes, kept only as salted PBKDF2-HMAC-SHA256. Hashing takes about 150 ms on the ESP32, so it runs on a
thread of its own (`core/hasher.*`), and login and register answer once it is done; meanwhile the hotel carries on. Logins are hashed
one at a time, so a failed one locks out those waiting behind it; when 4 hashes are already waiting (256 on Linux), the answer is 503
`busy` with `Retry-After`.

    curl -X POST http://BOARD_IP/api/login -H 'Content-Type: application/json' -d '{"username":"admin","password":"..."}'
    curl http://BOARD_IP/api/session -H 'Authorization: Bearer TOKEN'

## WebSocket: `ws://BOARD_IP/ws`

Text frames of JSON, 512 bytes at most. The first message must authenticate, within 5 seconds.

| Direction | Message |
|---|---|
| client to server | `{"type":"auth","token":"..."}`, answered by `{"type":"auth_ok","user":"...","expires_in":n}` |
| client to server | `{"type":"echo","data":"..."}`, answered by the same message |
| client to server | `{"type":"broadcast","data":"..."}`, sent to every authenticated client with `from` and `user` added |
| server to client | `{"type":"tick","uptime_s":n,"clients":n,"free_heap":n,"min_free_heap":n,"largest_block":n}` every 5 s; `largest_block` bounds the biggest packet that can be sent |
| server to client | `{"type":"session_ended","reason":"logout"}` or `"expired"`, then the connection closes |
| server to client | `{"type":"error","error":"..."}` |

`http://BOARD_IP/` is a small test page for all of this.

## Binary WebSocket: `ws://BOARD_IP/hotel`

One packet per binary frame, big-endian: `[int32 length of the rest][int16 header][body]`. Packets from the client are at most
512 bytes; packets to it at most 48 KB on the board and 1 MB on Linux (`HOTEL_MAX_OUT_PACKET`), allocated at their exact size. Strings are `[int16 length][UTF-8]`.
The first packet must be `SECURE_LOGIN` (2419) with the token from `POST /api/login` as a string, within 5 seconds; the server answers
`SECURE_LOGIN_OK`. A bad ticket, a malformed packet, or a text frame closes the connection without a message. Unknown packets are ignored.

`/hotel` clients are separate from `/ws` clients: they get none of the JSON messages. Logout or expiry of their session closes them.

To log in with Nitro, point its `socket.url` at `ws://BOARD_IP/hotel` (Nitro served over plain http) and give it a ticket:

    xdg-open "http://localhost:3000/?sso=$(python3 scripts/sso.py)"

`scripts/sso.py` prints a ticket and nothing else, logging in with the credentials in `main/secrets.h`. It finds the board on the
local network by itself: the address that worked last time (kept in `~/.cache/esp32-hotel/board_ip`), else a scan of the /24 for
a host whose `/api/health` answers like the hotel's. The password only goes to such a host. `scripts/sso.py localhost:8080` asks a
given server instead, such as the Linux one; `--ttl SECONDS` asks for a shorter session than the 15 minute maximum.

## Secure WebSocket: `wss://HOST/hotel`

Only the Linux server speaks `wss://` (and `https://`): set both `HOTEL_TLS_CERT` and `HOTEL_TLS_KEY`, or neither, and the same port
serves `/ws`, `/hotel` and the REST API over TLS ("The Linux server" below). The board's build is `ws://` only,
since it does not use `esp_https_server`. For `wss://` on a Linux hotel behind Caddy or nginx instead, see `DEPLOY.md`.

    HOTEL_TLS_CERT=cert.pem HOTEL_TLS_KEY=key.pem build-linux/hotel_server
    # Nitro: "socket.url": "wss://hotel.example/hotel"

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
| `giveclothing` | `user_id` or `username`, `clothing_id` (a `catalog_clothing` id) | adds it to the user's wardrobe (status 1 `already owned` if they have it); an online user gets `UserClothes` |
| `giveitem` | `user_id` or `username`, `item_id` (an `items_base` id), `extradata` (optional) | one of that furniture in the user's inventory, as a purchase would put it there; not an Arcturus command (its `sendgift` wraps the item in a gift, and there are no gifts yet). Replies after a Redis round trip: status 1 `item not found` when Redis has no such definition, `inventory full` past the limit (50 on the board, 10,000 on Linux); an online user gets `AddHabboItem` and `InventoryRefresh` |
| `modifysubscription` | `user_id` or `username`, `type` (`HABBO_CLUB`), `action` (`add`/`+`/`a` or `remove`/`-`/`r`), `duration` (seconds; for remove, optional, -1 or left out removes all of it) | extends the current Habbo Club period or starts one, or shortens it; an online user gets `UserClub` and `UserPermissions` |
| `setuser` | `user_id` or `username`; any of `credits`, `motto`, `look`, `currencies` (`[[type, amount], ...]`, an amount of `null` removes that currency) | sets what is given outright, not by adding; an online user gets `UserCredits`, `UserPoints` and their room's `RoomUserData`; message `offline` when they are not on. What the conformance driver changes users with |
| `progressachievement` | `user_id` or `username` (online only, as in Arcturus), `achievement_id`, `progress` (amount to add) | adds progress; the client gets `AchievementProgress`, and on a new level `AchievementUnlocked`, the level's badge, score and reward. Replies after a Redis round trip: message `level up`, or `already at the last level` |
| `alertuser` | `user_id`, `message` | an alert to the user, online (status 2 when they are not) |
| `hotelalert` | `message`, `url` (optional) | to everyone online: a plain alert, or with a `url` a staff alert that links it |
| `disconnect` | `user_id` or `username` | the user's connection closed: message `NAME disconnected`, or status 1 `user offline` |
| `muteuser` | `user_id`, `duration` (seconds; 0 unmutes) | muted hotel-wide, and told for how long; online only (status 2 otherwise), and not a rank that may not be muted (status 1 `refused`) |
| `givebadge` | `user_id`, `badge` (codes separated by `;`) | each badge the user lacks, online or not; one online gets it shown as new. Status 1 `already owned: CODES` for those they had |
| `givecredits`, `givepixels`, `givepoints` | `user_id`, and `credits`; `pixels`; `points` and `type` | added (or taken, when negative), online or not; one online is sent the new balance |

The last six go through the hotel's API (`hotel/api/`) as a client of their own (`rcon::Client`), with only what they need granted,
as the chat commands do; the others still change the hotel directly.

A user exists once they have logged in on `/hotel`. There is no authentication: anyone with the USB cable controls every user.

## Redis: data from outside the board

Data the board does not own, so far the clothing definitions (`catalog_clothing`), the furniture definitions (`items_base`), the
catalog (`catalog_pages`, `catalog_items` and the rest), the achievements (`achievements`), the room categories, the room models,
the group badge editor's parts (`guilds_elements`) and the pet types (`pet_actions`, `pet_commands`, `pet_vocals` and the rest), comes from a Redis on this computer. Scripts load it there
from a MySQL dump; the board only reads it.

    python3 scripts/setup_secrets.py --redis 192.168.1.10     # this computer's address on the board's network; port 6380, new password
    scripts/redis.sh                                          # (re)starts Redis in docker with that password
    python3 scripts/load_clothing.py path/to/base_database.sql
    python3 scripts/load_achievements.py path/to/base_database.sql
    python3 scripts/load_furniture.py path/to/base_database.sql
    python3 scripts/load_catalog.py path/to/base_database.sql
    python3 scripts/load_group_parts.py path/to/base_database.sql
    python3 scripts/load_pets.py path/to/base_database.sql
    python3 scripts/load_settings.py path/to/base_database.sql
    python3 scripts/load_crafting.py path/to/base_database.sql
    scripts/build.sh && scripts/flash.sh /dev/ttyUSB0          # the board needs the new secrets.h

Each script replaces its keys in one transaction, so run it again whenever the database changes; the board needs no
rebuild for that. `scripts/redis.sh` starts an empty Redis, so load again after it.

| Key | Type | Contents |
|---|---|---|
| `clothing:<id>` | hash | `name`, `setid` (figure set ids, comma-separated, as in the database) |
| `clothing:by_name` | hash | name to id |
| `furni:<id>` | hash | an `items_base` row, a field per column but `id`, as the database has it; read as Arcturus reads the row (`hotel/items/definitions.hpp`), and kept only while something holds it. Rows Arcturus could not load are left out |
| `furni:by_name` | hash | `item_name` to id, the lower id where a name is used twice |
| `catalog:index` | list | the page tree in the order the client is sent it, one page a tab-separated line, in chunks of at most 8000 bytes |
| `catalog:page:<id>` | hash | a page's layout, rank, flags, images and texts |
| `catalog:offers:<id>` | list | a page's offers (with those of the pages it includes), one a line, in Arcturus's order, with the furniture each gives |
| `catalog:offer` | hash | `<page>:<offer>` to what buying it needs: the page's rank and layout, then the offer; `-1:<offer>` for those with an `offer_id` |
| `catalog:featured`, `catalog:gifts` | string, hash | the front page's featured slots; the gift wrappers' and boxes' sprite ids |
| `catalog:sold` | hash | limited editions sold, by offer id: counted by the hotel as it sells them, and kept when the catalog is loaded again |
| `catalog:recycler` | list | the recycler's prizes, by rarity then furniture, one a tab-separated line: rarity, `items_base` id, `item_name`, type, sprite id |
| `settings`, `texts` | hash | Arcturus's `emulator_settings` and `emulator_texts`, key to value, every row; read a few keys at a time when a packet needs them (`hotel/common/settings.hpp`), each read naming the base data's value as its fallback |
| `group_parts:<type>` | hash | the badge editor's parts by type (`base`, `symbol`, `base_color`, `symbol_color`, `background_color`): id to `first\|second`, every row, as Arcturus loads them; read whole for the editor, and the symbol and background colours kept once there is a group, for the list of one's groups |
| `pet_type:<type>` | hash | a pet type: its name, offspring, actions (random, happy, tired), what it can be taught (`commands`, `id:level,...`), its races (`races`, for the catalog's palettes and a new pet's race), breeding, and what it says (`vocal:<KIND>`, one a line: its own, then those for every type, as Arcturus's `generalPetVocals`); a type is kept only while a pet in a room holds it |
| `pet_commands`, `pet_types` | hash, set | the commands' texts and costs; every type loaded |
| `achievements` | hash | name to `id\|category\|level:progress_needed:reward_amount:reward_type:points,...`, levels in ascending order; sent whole as `InventoryAchievements` at login, and as `AchievementList`, with the user's progress, when the client asks |

The catalog is too big for the board's RAM (Arcturus holds all of it: about 770 pages and 11,000 offers), so `load_catalog.py`
works it into these shapes ahead of time, as Arcturus works its rows out when it loads them, and the hotel reads only what one
request needs: the tree for the index, one page's offers to show that page, one offer to buy it. Opening the catalog is one Redis
round trip, a page one more (two when it has limited editions), a purchase one (two for a limited edition, whose number Redis
gives). A list is read up to what fits a packet (`HOTEL_MAX_OUT_PACKET`, 48 KB on the board, 1 MB on Linux): the base database's
page 698 ("All In One (LAGGY)", 1,216 offers once its includes are merged) is shown cut on the board, and logged. Not sold yet,
as the hotel has nothing to give for them: club and VIP, room bundles, bots, pets (which are kept, but not bought yet), music discs and group furniture (a
SERVER_ERROR, logged), and gifts. A group is bought through its own packets, not the catalog.

The board talks to Redis from its own thread (`core/redis` in hotel_core), so a slow or missing Redis never stalls the server. Login sends
`UserClothes` after one Redis round trip, unless the user owns no clothing; when Redis cannot be reached it is left out (logged).
Without `REDIS_HOST` in `secrets.h`, every query fails straight away.

Redis listens on every interface of this computer, so the board can reach it: anyone on the network with the password can use it,
and the traffic (password included) is not encrypted, as with the rest of this PoC.

## Activity LED

The LED pulses for each `/hotel` packet sent; a burst keeps it lit. `sdkconfig.defaults` puts it on GPIO2, the blue LED of many
ESP32 DevKit clones. For a board without an LED there, set `CONFIG_ACTIVITY_LED_GPIO=-1` (leaves the code out) or its own pin, and
`CONFIG_ACTIVITY_LED_ACTIVE_LOW=y` if it lights when the pin is low. Addressable RGB LEDs are not supported.

## Code layout

The server is `components/hotel_core`: plain C++20 that needs only the C++ standard library, POSIX sockets, cJSON, and an
implementation of its platform interface (`platform/platform.hpp`: time, randomness, SHA-256, logging, running work on the game
thread, starting threads, sending and closing WebSocket connections). Two platforms implement it: `main/` on the ESP32, and `linux/`
as an ordinary Linux server on uWebSockets. Both serve the same endpoints and pass the same `test_poc.py`.

| Folder | Contents |
|---|---|
| `components/hotel_core/app.*` | starts every module; housekeeping and closed connections, for the platform to call |
| `components/hotel_core/platform/` | the platform interface |
| `components/hotel_core/api/` | `http.*` the REST API and test page as plain request and response, `json_ws.*` `/ws` |
| `components/hotel_core/core/` | accounts and the password hashing thread, sessions and tokens, connection tables, table sizes (`config.hpp`), the Redis clients (`redis.*`, `resp.hpp`), the packet arena (`packets.*`) |
| `components/hotel_core/hotel/` | the `/hotel` protocol: `hotel.*` the `Hotel` that holds all of the hotel's state, connections and sending, and registers every module's listeners and packets; `login.*` logging in and out; `events.hpp` its events (a room's are in `rooms/events.hpp`); `persist/` saving it where the platform does (Linux), `common/record.hpp` the helpers each module's part of a record uses; every feature folder has its own `composers.hpp` for its outgoing packets and, where it takes packets, a `routes.cpp` naming its handlers |
| `hotel/protocol/` | `codec.hpp` reader and writer, `packets.hpp` every packet's ID (its Nitro v1 header), `composer.hpp` the outgoing packets' base, `connection.hpp`, `router.*` which handler each incoming packet goes to; `revision.*` the two protocols the hotel speaks, each connection the one its `ClientHello` names: Nitro v1 (Arcturus's, StormRenderer's), or Habbo's WIN63-2026 (turbo-cloud's, nitro-next's) for a `WIN63-` one, whose headers are translated both ways by `revision_win63.cpp` (generated by `scripts/gen_revisions.py` from hotel-conformance's `tools/revisions`), and whose changed layouts a composer or handler writes by asking its `Writer` or `Reader` for the revision |
| `hotel/common/` | text helpers, ranks and permissions |
| `hotel/users/` | users and their changes, appearance, names, settings, profiles, ignoring, the tour, clothing, club, achievements, call-for-help topics; the client's side of the inventory (effects, badges, wardrobe, the furniture list in `furniture.*`) |
| `hotel/inventory/` | what a user owns, as data: badges, effects, wardrobe, club periods, furniture (`items.*`) |
| `hotel/items/` | furniture definitions, from Redis (`definitions.*`); what kinds of furniture do (`interaction.*`, and `interactions/`: dice, gifts, the jukebox, vending machines, video TVs and the rest) |
| `hotel/catalog/` | the catalog, from Redis: reading what `load_catalog.py` writes and the layouts' and offers' serialization (`catalog.*`), the index and pages (`pages.*`), buying (`purchase.*`), the recycler's prizes and recycling's checks (`recycler.*`; no prize box is given yet) |
| `hotel/messenger/` | the friend graph and the friend list's packets |
| `hotel/navigator/` | the navigator: its per-user state, searches, creating and deleting rooms |
| `hotel/groups/` | groups: the data rooms and users see (`group.hpp`), the store (`groups.*`), who is in one (`membership.*`), its saved record (`record.*`), the badge editor's parts from Redis (`parts.*`), the packets (`handlers.*`), and what groups do about rights, profiles, entering rooms and removed users and rooms (`listeners.cpp`) |
| `hotel/forums/` | group forums: threads and posts with the views of each forum (`forum.*`, saved, each post its own record), the packets (`handlers.cpp`, `composers.hpp`), their saved records (`record.*`), and a removed group's forum going with it (`listeners.cpp`). Who may read, post and moderate is the group's own setting; reporting a thread or a post is moderation's |
| `hotel/moderation/` | the mod tool and calls for help: the fixed data (`support.hpp`: presets, issue categories, the sanctions ladder), what is kept of a user (`user.hpp`), tickets (`tickets.*`, saved), room chat logs from `UserChatted` (`chatlog.*`, RAM only), sanctions and bans (`sanctions.cpp`), the mod tool's lookups and actions (`tool.cpp`), working through tickets (`issues.cpp`), reporting (`reports.cpp`), and what moderation does at login, on removals and on housekeeping (`listeners.cpp`) |
| `hotel/pets/` | pets: the pet and its store (`pet.*`, saved), what horses, monster plants and gnomes are besides (`kinds.*`), the types from Redis (`types.*`), the packets (`handlers.cpp`, `composers.hpp`), their life in a room (`rooms.cpp`: loaded with it, shown after the furniture, Arcturus's `Pet.cycle` on each tick, respected), riding and dressing horses (`horses.cpp`), monster plants growing, dying, bred and composted (`plants.cpp`), and pet packages and breeding nests (`packages.cpp`). Not kept yet: buying pets, food, drinks and toys, pets walking into a nest and their offspring, and chat commands |
| `hotel/wired/` | wired: each box's saved settings (with the room), stacks going off, and the kinds that do something so far (`wf_trg_says_something`, `wf_cnd_has_furni_on`, `wf_act_show_message`); every other kind opens its dialog and saves |
| `hotel/api/` | the hotel's API, as clusterfuck's: each module exposes its own protobuf service (`<module>/<module>.proto`, its `service Api` listing each call with what it answers, its handler in `<module>/api.cpp`), and the API module (`api.*`) routes a client's `Request` to it, its `Answer` back and the modules' `Event`s out. The hotel and a client never call each other: each client has a `Link` (`link.*`), two bounded queues of encoded messages. The hotel puts answers and events on it without waiting, and takes a client's requests on the game thread a few at a time; a client that lets its queue fill is disconnected. A built-in client runs on a thread of its own (`local.*`), on the board and on Linux alike. `rooms.Intercept` holds what is said starting with a prefix for the client that asked, with the user's later lines behind it, until it answers whether it took it, or for 2 s at most. The hotel itself knows none of its clients: a platform connects them (`app::Config::clients`). `scripts/gen_protos.sh` writes, from the `.proto` files, nanopb's code (the wire format) and the typed API over it: each module's plain C++ types and calls in `<module>/<module>.api.hpp`, and `client.hpp`, a client with them all (`api.users.get_user({.username = "ann", .online = true}, then)`, its answer a `Result` with a status). A client's grants name calls by their requests (`Grants().allow<rooms::Whisper>().module<users::Api>()`). The modules serve with the same types: each call's handler, declared by the generator and written in `<module>/api.cpp`, is given its request and an `Answer` to give it, now or later (`void get_user(Hotel&, const api::users::GetUser&, api::Answer<api::users::User>)`); the generated `serve()` decodes a request and hands it over, and events go out typed (`api::rooms::send(h.api, client, Intercepted{...})`). nanopb is left to the transport: the routing, the links and the typed layer |
| `hotel/games/` | the game center's answers, Arcturus's fixed ones; no game is played |
| `hotel/rooms/` | the room store, models, entering and leaving, pathfinding and walking, the 500 ms room tick (`cycle.*`), chat, expressions, hand items (`hand_items.*`: held, handed over, dropped, gone after 100 s); `listeners.*` what rooms do about users' logins, clothes, effects and badges |
| `components/hotel_core/rcon/` | the RCON commands; those of Arcturus's that alert, disconnect, mute and give badges and currencies go through the API, as a client of its own with what RCON may do granted |
| `components/hotel_commands/` | the chat commands, Arcturus-Community's `CommandHandler`, outside hotel_core: a client of its API, which includes nothing of it but the typed API (`hotel/api/client.hpp` and the modules' `.api.hpp`; no nanopb: `scripts/host_test.sh` checks). A line said starting with `:` whose first word is a command's key, by a rank its permission lets use it, runs instead of being said (never a whisper). A command is a row (its permission, who may use it by rank, its keys, a handler) added to the `Commands` table; everything a handler asks or does goes through the API's typed client (`c->hotel.rooms.get_unit(...)`), and what it says to the user who said it through the `Call` (`c->whisper`, `c->alert`, `c->texts`). `arcturus.cpp` holds Arcturus's member commands (`:sit`, `:lay`, `:coords`, `:diagonal`, `:enable`, `:speed`, `:tradelock`, `:hidewired`, `:pickall`, `:empty`, `:reload` and the rest), with their texts read through the API from Redis's `texts` |
| `components/hotel_staff/` | the staff's chat commands (`:alert`, `:ha`, `:credits`, `:badge`, `:mute`, `:kickall`, `:summon`, `:freeze`, `:say`, `:mimic`, `:userinfo` and the rest of Arcturus's Administrator ones), on `hotel_commands`' table but a client of the API of their own, with what staff may do granted: currencies and badges given, alerts to the whole hotel, users kicked, muted and disconnected. `:userinfo` leaves out the email, the addresses and the other accounts, which the hotel does not keep; `:transform` lists no pets yet |
| `components/nanopb/` | nanopb 0.4.9.1's runtime, for the API's messages |
| `main/main.cpp` | ESP32: Wi-Fi, server start-up, the once-a-second housekeeping timer and the room tick's timer |
| `main/esp/` | ESP32: the platform (`platform_esp.cpp`), the endpoints on esp_http_server (`endpoints.cpp`), RCON on the serial port, the LED |
| `linux/` | Linux: the platform (`platform_linux.cpp`), the endpoints on uWebSockets (`main.cpp`), RCON on stdin, a Unix socket and TCP (`rcon.cpp`), TLS (`tls.cpp`) |

hotel_core runs everything on one "game thread" (the HTTP server's task on the ESP32, the main thread on Linux), so it needs
no locks; other threads, such as the Redis client's, hand work to it with `platform::post`. On Linux the sockets are not on the
game thread: network threads (`HOTEL_THREADS`, default one fewer than the CPUs, at most 4) each run uWebSockets on the shared port,
hand every message and HTTP request to the game thread, and write what it sends back, one corked write per connection per batch.
Outgoing packets are cut from 64 KiB chunks of a packet arena (4 KiB on the board), recycled once sent, rather than malloc'd one
by one; what the game thread sends is handed to each network thread once per loop iteration. To add a `/hotel` packet: its ID in
`hotel/protocol/packets.hpp`, a composer for a reply in its feature's `composers.hpp`, a handler
`bool (Hotel&, Connection&, Reader&)`, and a line in its feature's `routes.cpp` (a handler that needs a login, as most do, is only
called with one: `c.user` is set). What other modules should do about it is an event they listen to, not a call into them. The
tests in `test/host/`, one per feature sharing `helpers.hpp`, show how a platform drives the core.

Sessions and connections are fixed-size tables; accounts, users and rooms grow as needed up to a limit, and users and rooms can be
removed. The ESP32 keeps the defaults in `core/config.hpp`: 8 sessions, 7 sockets, 8 accounts and 32 rooms. The Linux build raises
them in `linux/CMakeLists.txt`, to 4096 sessions, sockets and rooms, and a million accounts.

The hotel's state (users, rooms, friendships, connections) is one `hotel::Hotel`, owned by `app.cpp` and passed to whatever reads
it, so a function's signature shows what it depends on. Anything held across a Redis round trip holds a `UserRef`, a user's id,
and looks the user up again when the answer comes (`hotel::query_for`), so a user can be removed at any time. Modules hear of each
other through typed event buses (`core/events.hpp`) rather than calling each other. There are two: the hotel's (`Hotel::events`,
`hotel/events.hpp`), about users and what the stores keep: user changes, batched per event; logging in and out; what a user changes
that their room shows; a user about to be removed, which each module lets go of in turn; and saving and loading a user, where each
module writes and reads its own part of the record. And the rooms' (`h.rooms.events`, `hotel/rooms/events.hpp`), about what happens
in a room: started, ticking and unloaded; entered and left; furniture shown, clicked, placed and picked up; units walking onto
furniture; chat; and saving and loading a room. A lower module that needs an answer from a higher one asks with an event that carries what to fill in: rooms
publish `RightsFiguring` with the level they worked out, which groups change in a group's room, and the profile publishes
`ProfileShowing` for the groups to list, so rooms and users never include groups' code. Moderation hears of chat (`UserChatted`), logins (`LoginChecking`, which a ban refuses, and `UserLoggedIn`) and the clock (`Housekeeping`) the same way. The forums hear of a group removed (`GroupChanged`) and take its forum with it. Pets live in rooms through the rooms' events: a room started (`RoomStarted`) loads its pets' units first, one entered shows them after its furniture (`OtherUnitsShowing`), each tick's steps (`UnitsStepped`) carry riders' horses and the pets' own doings into its status packet, what follows it (`StepsShown`) has those walking up to a pet respect or ride it, and a room unloaded (`RoomDisposed`) or removed (`RoomChanged`) puts its pets away. The commands hear the lines said aloud before anyone else (`CommandOffered`), wired hears a room's wired hidden or shown (`RoomWiredHidden`), the messenger fills in a profile's friends (`ProfileShowing`), and moderation a user's bans when the staff ask (`UserDescribing`).

The core is in layers, and no include points up one (`scripts/check_layers.py`, run by `scripts/host_test.sh`): infrastructure (`core/`, `platform/`, `hotel/protocol/`, `hotel/api/`, `hotel/common/`, `events.hpp`); the domain (`users/`, `rooms/`, `items/`, `inventory/`); the features (every other module); and what puts the hotel together (`hotel.cpp`, `login`, `persist/`, the API's router). The domain declares what the features fill in, and never names them: each module keeps what it needs of a user or a room in a struct of its own, made the first time it is asked for and gone with its owner (`navigator_of(u)`, `catalog_of(u)`, `moderation_of(u)`, `forums_of(u)`, `groups_of(u)`, `wired_of(room)`: `User::module_state<T>()` and `Room::module_state<T>()`, `common/states.hpp`); a room's group and the one a user wears are `GroupView`s (`rooms/group_view.hpp`), which groups' `Group` is; and the wired module tells the rooms which furniture a room that hides its wired leaves out (`set_wired_boxes`). Two exceptions remain: `hotel.hpp`, whose `Hotel` holds every module's state and which anything may include, and the API's wire envelope (`api.pb.h`), a oneof of every module's messages.

## Build, flash, test

Needs Docker (image `espressif/idf:v5.5.1`) and `pip install esptool`.

    python3 scripts/setup_secrets.py         # Wi-Fi details, and a generated API password, in main/secrets.h
    # then Redis, as in "Redis: data from outside the board" above
    scripts/build.sh
    scripts/flash.sh /dev/ttyUSB0            # erases the whole board first
    python3 scripts/test_poc.py BOARD_IP [/dev/ttyUSB0]   # with the serial port, RCON is tested too
    scripts/host_test.sh                     # unit tests in test/host, on this PC with g++ and libssl-dev, no board needed
    scripts/fuzz.sh [TARGET [SECONDS]]       # fuzz what a client can send, with clang's libFuzzer: 60 s per target by default
    scripts/fuzz_coverage.sh [TARGET]        # what the fuzz targets' seeds and corpus reach, by source file, least first

The fuzz targets in `test/fuzz/` feed hotel_core what strangers and a damaged Redis could: `/hotel` packets from three logged-in
users (a member who owns the room, a member, an Administrator), with room ticks between them, in a world loaded each run as a saved
hotel is (`test/fuzz/world.hpp`: furniture of every kind and wired in the room, pets, bots, a group and its forum, a ticket, a
marketplace offer), and a fake Redis that answers each query when the input says, down, with the catalog or with fuzzed replies;
every user and room must then read back as it saves (`hotel_fuzz`); REST requests and `/ws` messages (`api_fuzz`); saved users, rooms and
whole hotels for the loader (`persist_fuzz`); furniture definitions, fetched while their holders come and go, and made up
field by field (`items_fuzz`); and the catalog's index, offer and page lines as Redis could hold them (`catalog_fuzz`). They run with ASan and UBSan, start from the seeds `test/fuzz/make_seeds.py` writes,
and keep their corpus in `build-fuzz/`; `hotel_fuzz` also has a dictionary of the hotel's headers (`test/fuzz/dicts/`). The world, the
seeds and the dictionary are written by `make_seeds.py`: run it again after changing one. Built with `_GLIBCXX_ASSERTIONS`, as
the host tests are, so an index past a vector's size is caught even within its capacity, where ASan sees nothing. A crash is saved in `test/fuzz/crashes/TARGET/`; commit it with the fix, and
`scripts/host_test.sh` replays it, with the seeds, on every run. `FUZZ_JOBS=N` runs N fuzzers per target, each allowed
`FUZZ_RSS_MB` (1024), and fewer if together they would take more than half the free memory.

`scripts/docker_check.sh [host|linux|e2e|tsan|fuzz|firmware|all]` runs the whole suite but the board's own test_poc run in containers,
so it does not depend on what this machine has installed (`docker/ci.Dockerfile`: Ubuntu 26.04, GCC 15, clang 21, Redis): the host
tests; the Linux server, which must start and answer `/api/health`; `test_poc.py`, RCON included, against the Linux server on a
Redis of its own loaded with `test/fixtures/catalog.sql` (four tables of clusterfuck's `base_database.sql`), twice with a restart
between, so the second run is on the hotel the first one saved; test_poc again against the server built with ThreadSanitizer
(`-DHOTEL_SANITIZE=thread`), where any race reported fails; `FUZZ_SECONDS` (60) of fuzzing in all, split between the targets;
and the firmware. It uses throwaway secrets, never `main/secrets.h` or this machine's Redis (`HOTEL_SECRETS_FILE`, which the scripts
read instead when it is set), and builds in `build-docker/`, within `DOCKER_MEMORY` (4g), leaving `firmware/` as it was.

`git config core.hooksPath scripts/hooks` turns on a pre-push hook that runs it on every commit pushed, checked out in
`.git/ci-worktree` (so uncommitted changes do not count), and refuses the push when it fails; `git push --no-verify` skips it.

Under load, the bench can run against that build too: `HOTEL_SERVER_BIN=build-docker/linux-tsan/hotel_server
TSAN_OPTIONS="log_path=$PWD/build-docker/linux-tsan/bench-reports/tsan" bench/run.sh --only hotel 200`, then look for reports
there. TSan makes the server several times slower, so a few hundred users, not thousands.

For clangd (Emacs, VS Code, ...), run `scripts/lsp_setup.sh` once, and again after adding or moving a source file. It copies the
ESP-IDF and toolchain headers out of docker and writes `compile_commands.json` and `.clangd`, which are not committed. It covers
`linux/` too once `scripts/linux.sh` has built it; those files need a clangd recent enough for the system's C++ library (clangd 15
cannot read GCC 15's headers).

The board prints `READY http://BOARD_IP/` on its serial port (115200 baud) once it is on the network.

`main/secrets.h` and `firmware/` contain the passwords. Both are in `.gitignore`; do not share them.

## The Linux server

The same server without the board. Needs CMake 3.24 or newer, Ninja, g++ with C++20, and OpenSSL's headers (`libssl-dev`); the
build fetches uWebSockets and cJSON.

    scripts/linux.sh [PORT [RCON_SOCKET]]    # builds into build-linux/ and runs; defaults 8080 and build-linux/rcon.sock
    python3 scripts/test_poc.py localhost:8080 unix:build-linux/rcon.sock

`scripts/linux.sh` takes the API account and the Redis settings from `main/secrets.h`, so it shares the board's Redis. Started any
other way, `linux/hotel_server` reads them from environment variables, listed at the top of `linux/main.cpp`.

With `HOTEL_TLS_CERT` and `HOTEL_TLS_KEY` (a PEM certificate chain, the server's certificate first, and its unencrypted private key),
the port serves `https://` and `wss://` instead, TLS 1.2 or later; plain http on it is refused. Nitro served over https can only
open `wss://`, so a hotel with a public site needs this, or a TLS proxy in front. The files are looked at once a second: replaced
ones (a renewal by certbot, say) are used from the next connection on, without a restart, once they load as a matching pair; until
then the server keeps the certificate it has and logs why. The log says, at start and on each reload, what the certificate is for
and until when.

    HOTEL_TLS_CERT=/etc/letsencrypt/live/hotel.example/fullchain.pem HOTEL_TLS_KEY=/etc/letsencrypt/live/hotel.example/privkey.pem \
      build-linux/hotel_server

Behind a reverse proxy (nginx, Caddy, Cloudflare...) every connection comes from the proxy, so the login lockout would hold up
everyone at once. List the proxies in `HOTEL_TRUSTED_PROXIES` (addresses or ranges, separated by commas: `127.0.0.1, ::1`, or
Cloudflare's published ranges) and the server takes the client from the `X-Forwarded-For` header they add: read from the right, the
first address that is not a trusted proxy. The header is ignored from anyone else, since a client can write what it likes in it.
Caddy adds it by itself; nginx needs `proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;`. The log names the client
address on every session created and every failed login.

RCON takes the same JSON lines as on the board: from stdin, and from a Unix socket at `HOTEL_RCON_SOCKET` (`scripts/linux.sh` puts
it at `build-linux/rcon.sock`). The socket is made with mode 0600, so only the server's own user can connect; `HOTEL_RCON_SOCKET_MODE`
(`0660`, say) lets its group in too, for an admin panel running as another user. RCON over TCP on 127.0.0.1 (`HOTEL_RCON_PORT`) is
only offered with a secret, `HOTEL_RCON_SECRET`, of at least 16 characters, since anyone on the machine can connect to it. With a
secret set, every connection, on either socket, must give it in its first line, and gets its own line back:

    {"key":"auth","data":{"secret":"..."}}
    RCON {"status":0,"message":"authenticated"}

A wrong secret, or any other line first, is answered `not authenticated` after a second and the connection closed; so is a client
that says nothing for 10 s. At most 4 clients are connected at once. The log names each one, and for the Unix socket its uid and
pid. [DEPLOY.md](DEPLOY.md) has the Linux server behind Caddy or nginx, as a systemd service, with RCON for its operators.

Unlike the board, the Linux server keeps the hotel across restarts: accounts, users (profile, credits and currencies, rank,
achievements and their badges, furniture), friendships, friend requests and rooms. Effects, clothing, club and the navigator's settings are not
saved yet. `hotel/persist` saves them in Redis, by default the catalog's (`PERSIST_REDIS_*` for another), under keys prefixed
`hotel:` (`HOTEL_PERSIST_PREFIX`); the keys are described at the top of `persist.hpp`. The hotel still runs on what is in RAM:
every change to a saved field goes through a setter, or a store, that raises an event, and once the event is done the saver writes
what changed, as it then is, in one `MULTI`/`EXEC`, one transaction at a time. A crash loses whole events and never half of one,
so an item or credits moved between two users are saved on both sides or on neither. How much a crash can lose depends on Redis's
persistence settings: with `appendonly yes` and `appendfsync everysec`, about a second. At start the server loads everything before
it listens, and waits, trying every second, while Redis cannot be read. `HOTEL_PERSIST=0` saves nothing and starts empty, as
`bench/run.sh` does.

## Benchmarks

`bench/` load-tests the Linux server and, for comparison, Arcturus Morningstar with its NitroWebsockets plugin, the same way:
logins, rooms, chat fan-out, and walking with chat, while sampling each server's CPU and memory. Needs Go, Java and MariaDB's
`mariadbd`; the Arcturus side uses an Arcturus-Community checkout's `release/` folder and a MariaDB of its own on 127.0.0.1.

    ARCTURUS_DIR=path/to/Arcturus-Community bench/run.sh [N ...]   # each user count on both servers; tables at the end
    bench/run.sh --only hotel 50 100                                # this server only

The load client is `bench/main.go`, standard library only; its header says what each phase measures. Results go to
`build-bench/results`, and `python3 bench/compare.py build-bench/results` prints them again.

## How it works

- Tokens are 256 random bits from the hardware RNG. The board stores only their SHA-256 hashes, in RAM, so a reboot ends every session.
- All session and client state is used only on the HTTP server's task, so there are no locks.
- The token travels in the first WebSocket message because browsers cannot set headers on a WebSocket, and URLs tend to end up in logs.

## Licence

Copyright (C) 2026 himalayo.

This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation, version 3 of the License, or (at your option) any later version. It is distributed in the
hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See [LICENSE](LICENSE) for the full text.

Programs that only talk to the hotel over its API socket, or over its WebSocket and HTTP endpoints, are separate works and not
covered by this licence.

`components/nanopb` is nanopb, under its own zlib licence (`components/nanopb/LICENSE.txt`). Dependencies fetched at build time
(uWebSockets, cJSON, ESP-IDF) keep their own licences.
