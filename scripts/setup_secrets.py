#!/usr/bin/env python3
"""Creates main/secrets.h: asks for the Wi-Fi details without echoing the password, and generates a random API password."""
import getpass, json, os, secrets, sys

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "main", "secrets.h")


def c_string(s):
    return json.dumps(s, ensure_ascii=False)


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
