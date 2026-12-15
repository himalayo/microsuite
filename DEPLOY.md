# Running the Linux server for the public

One machine runs the hotel (`hotel_server`), the Redis it keeps everything in, and a web server in front of both. The web server
holds the certificate, serves Nitro's files, and passes the hotel's paths on to `hotel_server`, which listens on 127.0.0.1 only.

    browser ──https/wss──▶ Caddy or nginx ──http/ws──▶ hotel_server (127.0.0.1:8080) ──▶ Redis (127.0.0.1:6379)
                           ├─ /          Nitro's files
                           ├─ /api/      login, registration, sessions
                           └─ /hotel     the game's WebSocket

What follows uses `hotel.example` for the site, a `hotel` user and group for the server, and `/opt/hotel` for the binary. Two web
servers are shown, [Caddy](#caddy), which gets and renews its certificate by itself, and [nginx](#nginx), with certbot; pick one.
Without either, the server can hold the certificate itself ([without a proxy](#without-a-proxy)).

## The server

Build it (README.md, "The Linux server") and copy `build-linux/hotel_server` to `/opt/hotel/`. Then a user for it, and its settings,
readable by that user alone, since they hold passwords:

    sudo useradd --system --home /nonexistent --shell /usr/sbin/nologin hotel
    sudo install -d -m 0750 -o root -g hotel /etc/hotel
    sudo install -m 0640 -o root -g hotel /dev/null /etc/hotel/hotel.env

`/etc/hotel/hotel.env`, every setting being described at the top of `linux/main.cpp`:

    HOTEL_API_USERNAME=admin
    HOTEL_API_PASSWORD=a long password of your own
    HOTEL_BIND=127.0.0.1
    HOTEL_PORT=8080
    # The web server in front is on this machine: the client is whom its X-Forwarded-For names.
    HOTEL_TRUSTED_PROXIES=127.0.0.1,::1
    REDIS_HOST=127.0.0.1
    REDIS_PORT=6379
    REDIS_PASSWORD=Redis's requirepass
    HOTEL_RCON_SOCKET=/run/hotel/rcon.sock

`HOTEL_BIND=127.0.0.1` matters: without it the server also answers on every interface, in plain http, past the web server.
`HOTEL_TRUSTED_PROXIES` matters too: without it every login comes from 127.0.0.1, and one failed login locks everyone out.

`/etc/systemd/system/hotel.service`:

    [Unit]
    Description=Hotel server
    After=network-online.target redis-server.service
    Wants=network-online.target
    Requires=redis-server.service

    [Service]
    User=hotel
    Group=hotel
    EnvironmentFile=/etc/hotel/hotel.env
    ExecStart=/opt/hotel/hotel_server
    # /run/hotel, for the RCON socket; the group may enter it, for an admin panel (see RCON below)
    RuntimeDirectory=hotel
    RuntimeDirectoryMode=0750
    StandardInput=null
    Restart=on-failure
    NoNewPrivileges=yes
    ProtectSystem=strict
    ProtectHome=yes
    PrivateTmp=yes

    [Install]
    WantedBy=multi-user.target

    sudo systemctl daemon-reload && sudo systemctl enable --now hotel
    journalctl -u hotel -f          # the log: READY once the saved hotel is loaded and it listens

## Redis

Redis holds both what the hotel reads (the catalog, furniture, room models...) and the hotel itself (users, rooms, inventories). In
`/etc/redis/redis.conf`:

    bind 127.0.0.1 ::1
    requirepass Redis's requirepass
    appendonly yes
    appendfsync everysec

With `appendfsync everysec` a crash loses at most about a second, and never half of a trade (README.md, "The Linux server"). Back up
Redis's directory (`/var/lib/redis`): `redis-cli BGSAVE`, then copy `dump.rdb` and the `appendonlydir`.

The data the hotel reads comes from an Arcturus database dump, through `scripts/load_*.py` (README.md, "Redis: data from outside the
board"). They read Redis's address from a file in `main/secrets.h`'s form, which `HOTEL_SECRETS_FILE` names:

    #define REDIS_HOST "127.0.0.1"
    #define REDIS_PORT 6379
    #define REDIS_PASSWORD "Redis's requirepass"

    for l in achievements catalog clothing crafting furniture group_parts navigator pets room_models settings; do
        HOTEL_SECRETS_FILE=/etc/hotel/loaders.h python3 scripts/load_$l.py base_database.sql
    done

## Caddy

Caddy gets a certificate for the site from Let's Encrypt and renews it by itself, passes WebSockets on without being told, and adds
`X-Forwarded-For`. `/etc/caddy/Caddyfile`:

    hotel.example {
        handle /api/* {
            reverse_proxy 127.0.0.1:8080
        }
        handle /hotel {
            reverse_proxy 127.0.0.1:8080
        }
        handle {
            root * /var/www/nitro
            file_server
        }
    }

    sudo systemctl reload caddy

The `handle` blocks keep each path to its own: Nitro's files are only looked for outside `/api/` and `/hotel`.

## nginx

nginx, with a certificate from certbot (`sudo certbot certonly --nginx -d hotel.example`, which also renews it).
`/etc/nginx/sites-available/hotel` (linked into `sites-enabled/`):

    # Upgrade and Connection are hop-by-hop: nginx drops them unless told to pass a WebSocket's on.
    map $http_upgrade $connection_upgrade {
        default upgrade;
        ''      close;
    }

    server {
        listen 80;
        listen [::]:80;
        server_name hotel.example;
        return 301 https://$host$request_uri;
    }

    server {
        listen 443 ssl;
        listen [::]:443 ssl;
        http2 on;
        server_name hotel.example;

        ssl_certificate     /etc/letsencrypt/live/hotel.example/fullchain.pem;
        ssl_certificate_key /etc/letsencrypt/live/hotel.example/privkey.pem;
        ssl_protocols       TLSv1.2 TLSv1.3;

        root /var/www/nitro;

        location /api/ {
            proxy_pass http://127.0.0.1:8080;
            proxy_set_header Host $host;
            proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
            proxy_set_header X-Forwarded-Proto $scheme;
        }

        location = /hotel {
            proxy_pass http://127.0.0.1:8080;
            proxy_http_version 1.1;
            proxy_set_header Upgrade $http_upgrade;
            proxy_set_header Connection $connection_upgrade;
            proxy_set_header Host $host;
            proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
            # nginx closes a connection it has heard nothing on for 60 s by default; the server pings one that has been silent
            # for nearly 120 s, and closes it if the ping goes unanswered. Longer than that, then.
            proxy_read_timeout 300s;
            proxy_send_timeout 300s;
        }

        location / {
            try_files $uri $uri/ =404;
        }
    }

    sudo nginx -t && sudo systemctl reload nginx

`$proxy_add_x_forwarded_for` appends the address nginx heard from to whatever the client sent; the server reads the list from the
right and stops at the first address that is not a trusted proxy, so what a client writes there itself is never believed. Behind
Cloudflare as well, add Cloudflare's published ranges to `HOTEL_TRUSTED_PROXIES` (and nginx's `set_real_ip_from` is not needed for
the hotel).

## Nitro

Nitro's files go in `/var/www/nitro`. In its `renderer-config.json`, the socket is the site itself:

    "socket.url": "wss://hotel.example/hotel",

and its asset URLs point at wherever the assets are served from. A player gets a ticket from the API, over https from the site's
own pages, and Nitro is opened with it:

    POST https://hotel.example/api/login   {"username":"...","password":"..."}  ->  {"token":"..."}
    https://hotel.example/?sso=TOKEN

New players register with `POST /api/register` the same way (README.md, "REST API").

## RCON

The server's RCON socket, `/run/hotel/rcon.sock`, is made with mode 0600: only the `hotel` user may use it. As root, or a user
allowed to `sudo -u hotel`:

    echo '{"key":"giveeffect","data":{"username":"admin","effect_id":7}}' | sudo -u hotel socat -t 5 - UNIX-CONNECT:/run/hotel/rcon.sock
    RCON {"status":0,"message":""}

(`-t 5` waits for the reply after sending; some commands answer only after a Redis round trip.) For an admin panel running as its
own user, say `www-data`, let the `hotel` group in, and put the panel's user in it:

    HOTEL_RCON_SOCKET_MODE=0660          # in hotel.env
    sudo usermod -aG hotel www-data

A panel on another machine needs RCON over TCP, which the server only offers on 127.0.0.1 and with a secret
(`HOTEL_RCON_PORT`, `HOTEL_RCON_SECRET`, README.md "The Linux server"); reach it over SSH, never by opening the port.

## Without a proxy

The server can hold the certificate itself: in `hotel.env`, drop `HOTEL_BIND` and `HOTEL_TRUSTED_PROXIES`, set `HOTEL_PORT=443`, and

    HOTEL_TLS_CERT=/etc/letsencrypt/live/hotel.example/fullchain.pem
    HOTEL_TLS_KEY=/etc/letsencrypt/live/hotel.example/privkey.pem

with the `hotel` user allowed to read them (certbot keeps the key root's: a `--deploy-hook` that copies both into `/etc/hotel` with
group `hotel` is the usual way), and `AmbientCapabilities=CAP_NET_BIND_SERVICE` in the unit, for port 443. A renewed certificate is
loaded within a second, without a restart. Nitro's files are then served from elsewhere, since the hotel serves only its own paths.
