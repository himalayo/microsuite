#!/bin/bash
# Runs Arcturus Morningstar for bench/, with its NitroWebsockets plugin and a MariaDB of its own, all on 127.0.0.1:
#   ARCTURUS_DIR=path/to/Arcturus-Community bench/arcturus.sh start N   starts both (MariaDB only if not running), with bench1 ... benchN
#                                                                       ready to log in with the tickets bench-ticket-1 ... N
#   bench/arcturus.sh tickets N                                         the tickets again, for another run
#   bench/arcturus.sh stop                                              stops both
# Uses ARCTURUS_DIR/release: the jar, plugins/NitroWebsockets-*.jar and "base database"/*.sql. Arcturus's config.ini and log go
# in build-bench/arcturus. MariaDB's data directory, made and loaded from the base database on the first start, goes in
# BENCH_DB_DIR, by default /tmp/hotel-bench-mariadb-UID: Ubuntu's AppArmor profile for mariadbd lets it write only there and in
# /var/lib/mysql. MariaDB listens on 127.0.0.1:3307 and Arcturus's WebSocket on 127.0.0.1:2096. Prints the pids as
# "arcturus=PID mariadb=PID", for bench's -pid.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
STATE="$ROOT/build-bench/arcturus"
DB_PORT=3307
WS_PORT=2096
DB_DIR=${BENCH_DB_DIR:-/tmp/hotel-bench-mariadb-$(id -u)}
SOCK="$DB_DIR/mariadb.sock"
mkdir -p "$STATE" "$DB_DIR"
chmod 700 "$DB_DIR"

sql() { mariadb --no-defaults -S "$SOCK" -u"$(id -un)" "$@"; }  # mariadb-install-db lets this user in by its socket

start_mariadb() {
    if [ -S "$SOCK" ] && sql -e "SELECT 1" >/dev/null 2>&1; then return; fi
    local fresh=0
    if [ ! -d "$DB_DIR/data/mysql" ]; then
        mariadb-install-db --no-defaults --datadir="$DB_DIR/data" --auth-root-authentication-method=socket --skip-test-db \
            >"$DB_DIR/install.log" 2>&1
        fresh=1
    fi
    mariadbd --no-defaults --datadir="$DB_DIR/data" --socket="$SOCK" --bind-address=127.0.0.1 --port=$DB_PORT \
        --pid-file="$DB_DIR/mariadb.pid" --log-error="$DB_DIR/mariadb.err" --innodb-buffer-pool-size=512M \
        --max-connections=300 --sql-mode="" >/dev/null 2>&1 &
    for _ in $(seq 60); do
        sql -e "SELECT 1" >/dev/null 2>&1 && break
        sleep 0.5
    done
    if [ $fresh = 1 ]; then
        local dump=("$ARCTURUS_DIR/release/base database/"*.sql)
        echo "loading ${dump[0]##*/} (once)" >&2
        sql -e "CREATE DATABASE arcturus CHARACTER SET utf8mb4"
        sql arcturus <"${dump[0]}"
        # A password made here, for this database only.
        head -c 18 /dev/urandom | base64 | tr -d '/+=' >"$DB_DIR/db_password"
        chmod 600 "$DB_DIR/db_password"
        sql -e "CREATE USER 'arcturus'@'127.0.0.1' IDENTIFIED BY '$(cat "$DB_DIR/db_password")';
                GRANT ALL ON arcturus.* TO 'arcturus'@'127.0.0.1';"
        sql arcturus -e "
            REPLACE INTO emulator_settings VALUES ('ws.nitro.host', '127.0.0.1'), ('ws.nitro.port', '$WS_PORT'),
                ('websockets.whitelist', 'localhost');"
    fi
}

seed_users() {
    local n=$1 values="" now
    now=$(date +%s)
    for i in $(seq 1 "$n"); do
        values+="${values:+,}('bench$i', '', $now, '127.0.0.1', '127.0.0.1', 'bench-ticket-$i')"
    done
    # Its worker threads: Arcturus warns at startup when this is below the machine's cores.
    sql arcturus -e "REPLACE INTO emulator_settings VALUES ('runtime.threads', '$(nproc)');"
    # Arcturus empties a ticket once used (when debug.mode is off), so every start sets them again.
    # On stdin: thousands of rows are more than one command-line argument may hold (128 KiB).
    sql arcturus <<<"INSERT INTO users (username, password, account_created, ip_register, ip_current, auth_ticket) VALUES $values
                     ON DUPLICATE KEY UPDATE auth_ticket = VALUES(auth_ticket), online = '0';"
}

start_arcturus() {
    if [ -f "$STATE/arcturus.pid" ] && kill -0 "$(cat "$STATE/arcturus.pid")" 2>/dev/null; then
        echo "Arcturus is already running (pid $(cat "$STATE/arcturus.pid")): $0 stop" >&2
        exit 1
    fi
    local jar=("$ARCTURUS_DIR/release/"Habbo-*-jar-with-dependencies.jar)
    mkdir -p "$STATE/plugins"
    cp "$ARCTURUS_DIR/release/plugins/"NitroWebsockets-*.jar "$STATE/plugins/"
    umask 077
    cat >"$STATE/config.ini" <<EOF
console.mode=false
debug.mode=false
db.hostname=127.0.0.1
db.port=$DB_PORT
db.database=arcturus
db.username=arcturus
db.password=$(cat "$DB_DIR/db_password")
db.params=
db.pool.minsize=25
db.pool.maxsize=100
game.host=127.0.0.1
game.port=30001
rcon.host=127.0.0.1
rcon.port=3002
rcon.allowed=127.0.0.1
enc.enabled=false
encryption.forced=false
EOF
    # Its console reads stdin even with console.mode off, and spins on an EOF: give it a stdin that stays open and silent.
    (cd "$STATE" && exec java -jar "${jar[0]}" < <(exec sleep 2147483647) >"$STATE/arcturus.log" 2>&1) &
    echo $! >"$STATE/arcturus.pid"
    for _ in $(seq 240); do
        if (exec 3<>/dev/tcp/127.0.0.1/$WS_PORT) 2>/dev/null; then return; fi
        if ! kill -0 "$(cat "$STATE/arcturus.pid")" 2>/dev/null; then
            echo "Arcturus exited; see $STATE/arcturus.log" >&2
            exit 1
        fi
        sleep 0.5
    done
    echo "Arcturus did not open port $WS_PORT; see $STATE/arcturus.log" >&2
    exit 1
}

case "${1:-}" in
    start)
        : "${ARCTURUS_DIR:?set ARCTURUS_DIR to an Arcturus-Community checkout}"
        start_mariadb
        seed_users "${2:?how many bench users}"
        start_arcturus
        echo "arcturus=$(cat "$STATE/arcturus.pid") mariadb=$(cat "$DB_DIR/mariadb.pid")"
        ;;
    stop)
        # Arcturus first, while its database is still there for its shutdown; then MariaDB.
        if [ -f "$STATE/arcturus.pid" ] && kill "$(cat "$STATE/arcturus.pid")" 2>/dev/null; then
            for _ in $(seq 60); do kill -0 "$(cat "$STATE/arcturus.pid")" 2>/dev/null || break; sleep 0.5; done
            kill -9 "$(cat "$STATE/arcturus.pid")" 2>/dev/null || true
        fi
        [ -f "$DB_DIR/mariadb.pid" ] && kill "$(cat "$DB_DIR/mariadb.pid")" 2>/dev/null || true
        ;;
    tickets)  # sets the tickets again for another run on the same Arcturus
        seed_users "${2:?how many bench users}"
        ;;
    *)
        echo "usage: $0 start N | tickets N | stop" >&2
        exit 2
        ;;
esac
