#!/usr/bin/env python3
"""Loads Arcturus's settings and hotel view news from a MySQL dump into the board's Redis, replacing what was there:

    python3 scripts/load_settings.py path/to/base_database.sql

Writes, in one MULTI, so the board never sees half of them:
  settings          hash, emulator_settings: key -> value, every row, as the database has it; the hotel reads the few it uses
                    when it needs them (hotel/common/settings.hpp)
  texts             hash, emulator_texts: key -> value, every row, as the database has it (Emulator.getTexts())
  hotel_view:news   list, hotelview_news, newest first and at most 10 (Arcturus's NewsList): one widget an entry, its fields
                    "id, title, text, button text, button type (1 for the client's, 0 for the web's), link, image" joined by the
                    unit separator (0x1f), which no field has
Redis's address and password come from main/secrets.h. Standard library only."""
import sys

import hotel_secrets
from load_clothing import Redis
from load_pets import NUM, STR, rows

NEWS_SHOWN = 10  # Arcturus's SELECT * FROM hotelview_news ORDER BY id DESC LIMIT 10
SEP = "\x1f"


def read_dump(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    settings = dict(rows(text, "emulator_settings", STR, STR))
    texts = dict(rows(text, "emulator_texts", STR, STR))
    news = {}
    for i, title, body, button, kind, link, image in rows(text, "hotelview_news", NUM, STR, STR, STR, STR, STR, STR):
        if any(SEP in f for f in (title, body, button, link, image)):
            sys.exit(f"news {i} holds the unit separator")
        news[int(i)] = SEP.join([i, title, body, button, "1" if kind == "client" else "0", link, image])
    return settings, texts, [news[i] for i in sorted(news, reverse=True)[:NEWS_SHOWN]]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    settings, texts, news = read_dump(sys.argv[1])
    if not settings:
        sys.exit("no emulator_settings rows in that file")
    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])
    batch = [("MULTI",), ("DEL", "settings", "texts", "hotel_view:news")]
    batch.append(("HSET", "settings", *[x for pair in sorted(settings.items()) for x in pair]))
    if texts:
        batch.append(("HSET", "texts", *[x for pair in sorted(texts.items()) for x in pair]))
    if news:
        batch.append(("RPUSH", "hotel_view:news", *news))
    batch.append(("EXEC",))
    if r.pipeline(batch)[-1] is None:
        sys.exit("the transaction was aborted")
    print(f"loaded {len(settings)} settings, {len(texts)} texts and {len(news)} news into Redis at "
          f"{cfg['REDIS_HOST']}:{cfg['REDIS_PORT']}")


if __name__ == "__main__":
    main()
