#!/usr/bin/env python3
"""The hotel core's layers, checked: no #include points up a layer.

  infrastructure  core/, platform/, hotel/protocol/, hotel/api/ (the API's transport and typed layer), hotel/common/, events.hpp
  domain          hotel/users/, hotel/rooms/, hotel/items/, hotel/inventory/: the hotel's users, rooms and furniture
  features        every other module under hotel/ (catalog, groups, navigator, moderation, wired, ...): they use the domain, and
                  the domain hears of them only through the hotel's events (hotel/events.hpp) and what it declares for them to fill
                  in (User::state<T>(), GroupView, set_wired_boxes)
  composition     what puts the hotel together and so knows every module: hotel.cpp, login, handshake, hotel/persist/ (the saver,
                  which knows every kind it saves), the API's router (api.cpp, services.hpp) and its all-module client (client.*)

Two exceptions: hotel/hotel.hpp, the Hotel that holds every module's state, which anything may include, for now; and the API's
wire envelope (hotel/api/api.pb.h, from api.proto), a oneof of every module's requests, answers and events, which names every
module's messages by design.

A module's generated files (.pb.h, .api.hpp, ...) are in its layer. Standard library only.
  scripts/check_layers.py           exit 1 and list each include that points up
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "components", "hotel_core")
LAYERS = ["infrastructure", "domain", "features", "composition"]
DOMAIN = {"users", "rooms", "items", "inventory"}
INFRASTRUCTURE = {"protocol", "api", "common"}
COMPOSITION_FILES = {"hotel/hotel.cpp", "hotel/login.cpp", "hotel/login.hpp", "hotel/handshake.cpp", "hotel/handshake.hpp",
                     "hotel/api/api.cpp", "hotel/api/services.hpp", "hotel/api/client.cpp", "hotel/api/client.hpp", "app.cpp",
                     "app.hpp"}
EXCEPTIONS = {"hotel/hotel.hpp", "hotel/api/api.pb.h", "hotel/api/api.pb.cpp"}


def layer(path):
    """The layer of a file, by its path under components/hotel_core; None for one not checked."""
    if path in EXCEPTIONS:
        return None
    if path in COMPOSITION_FILES or path.startswith("hotel/persist/") or path.startswith("rcon/"):
        return "composition"
    parts = path.split("/")
    if parts[0] in ("core", "platform") or path == "hotel/events.hpp":
        return "infrastructure"
    if parts[0] != "hotel" or len(parts) < 3:
        return None
    module = parts[1]
    if module in INFRASTRUCTURE:
        return "infrastructure"
    if module in DOMAIN:
        return "domain"
    return "features"


def main():
    bad = []
    for dirpath, _, files in os.walk(ROOT):
        for name in sorted(files):
            if not name.endswith((".cpp", ".hpp", ".h")):
                continue
            full = os.path.join(dirpath, name)
            path = os.path.relpath(full, ROOT)
            mine = layer(path)
            if mine is None:
                continue
            with open(full, encoding="utf-8") as f:
                for n, line in enumerate(f, 1):
                    m = re.match(r'\s*#include "([^"]+)"', line)
                    if not m:
                        continue
                    theirs = layer(m.group(1))
                    if theirs and LAYERS.index(theirs) > LAYERS.index(mine):
                        bad.append(f"components/hotel_core/{path}:{n}: {mine} includes {theirs}: {m.group(1)}")
    for b in bad:
        print(b)
    if bad:
        print(f"{len(bad)} include(s) point up a layer (scripts/check_layers.py)")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
