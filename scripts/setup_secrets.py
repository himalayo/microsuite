#!/usr/bin/env python3
"""Creates main/secrets.h: asks for the Wi-Fi details without echoing the password, and generates a random API password.

    python3 scripts/setup_secrets.py --redis HOST[:PORT]
adds or replaces only the Redis settings in an existing main/secrets.h, with a new random password: HOST is this computer's address
on the board's network. Then run scripts/redis.sh to (re)start Redis with that password."""
import getpass, json, os, re, secrets, sys

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "main", "secrets.h")


def c_string(s):
    return json.dumps(s, ensure_ascii=False)


def set_redis(arg):
    host, _, port = arg.partition(":")
    port = int(port or 6380)
    with open(PATH, encoding="utf-8") as f:
        text = re.sub(r"(?m)^#define REDIS_(HOST|PORT|PASSWORD) .*\n", "", f.read())
    text += f"#define REDIS_HOST {c_string(host)}\n#define REDIS_PORT {port}\n#define REDIS_PASSWORD {c_string(secrets.token_urlsafe(24))}\n"
    fd = os.open(PATH, os.O_WRONLY | os.O_TRUNC)
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        f.write(text)
    print(f"Redis set to {host}:{port} in main/secrets.h, with a new password. Now run scripts/redis.sh and rebuild.")


if len(sys.argv) == 3 and sys.argv[1] == "--redis":
    if not os.path.exists(PATH):
        sys.exit("main/secrets.h is missing: run this script without arguments first")
    set_redis(sys.argv[2])
    sys.exit()

if os.path.exists(PATH) and input("main/secrets.h already exists. Replace it? [y/N] ").strip().lower() != "y":
    sys.exit("kept the existing file")
ssid = input("Wi-Fi network name: ").strip()
wifi_password = getpass.getpass("Wi-Fi password (hidden): ")
if not ssid or len(ssid.encode()) > 32:
    sys.exit("the network name must be 1 to 32 bytes")
if not 8 <= len(wifi_password.encode()) <= 63:
    sys.exit("a WPA2 password must be 8 to 63 characters")

api_password = secrets.token_urlsafe(18)
fd = os.open(PATH, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
with os.fdopen(fd, "w", encoding="utf-8") as f:
    f.write("#pragma once\n")
    f.write(f"#define WIFI_SSID {c_string(ssid)}\n")
    f.write(f"#define WIFI_PASSWORD {c_string(wifi_password)}\n")
    f.write('#define API_USERNAME "admin"\n')
    f.write(f"#define API_PASSWORD {c_string(api_password)}\n")
print("Saved main/secrets.h. The web page login is in that file (API_USERNAME and API_PASSWORD).")
