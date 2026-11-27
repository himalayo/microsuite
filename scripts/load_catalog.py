#!/usr/bin/env python3
"""Loads the catalog (catalog_pages, catalog_items, catalog_featured_pages and gift_wrappers) from a MySQL dump into the board's
Redis, replacing what was there:

    python3 scripts/load_catalog.py path/to/base_database.sql

The board cannot hold the catalog: Arcturus keeps it all in RAM, about 770 pages and 11,000 offers. Here it stays in Redis, worked
into the shapes the hotel sends (hotel/catalog/catalog.hpp), so that showing the index or a page is one round trip and no more than
that page in RAM:

    catalog:index         list: the page tree in the order the client is sent it (each page, then its children, by order_num),
                          one page a line, in chunks of whole lines of at most CHUNK bytes
    catalog:page:<id>     hash: what CatalogPage needs of the page: its layout, rank, texts and images
    catalog:offers:<id>   list: the page's offers, one a line, sorted as Arcturus sorts them, in chunks; with those of the pages it
                          includes
    catalog:offer         hash: "<page>:<offer>" -> what buying it from that page needs: the page's rank and layout, then the offer;
                          "-1:<offer>" for those with an offer_id, which the client may buy without saying from where
    catalog:featured      the front page's featured slots, one a line
    catalog:gifts         hash: wrappers and boxes, the sprite ids of gift_wrappers, comma-separated; and each sprite id, the
                          item (items_base id) a gift wrapped in it is
    catalog:club_gifts    list: the offers of the club_gift page Arcturus's getCatalogPageByLayout finds (visible, enabled, rank
                          below 2; the lowest id of several), as catalog:offers:<id> has them
    catalog:offer_ids     hash: offer_id -> the id of the offer that has it (the last loaded, as Arcturus's offerDefs), for those
                          above 0: what catalog:offer has under "-1:<id>"
    catalog:club_offers   list: the enabled catalog_club_offers, by id, one a line: id, name, days, credits, points, points_type,
                          vip (1 for type VIP), deal (0 or 1)
    catalog:recycler      list: the recycler's prizes (recycler_prizes whose furniture there is), by rarity then furniture, one a
                          line: rarity, definition (items_base id), item_name, type (s or i), sprite_id
    catalog:sold          hash: offer id -> limited editions sold; set from limited_sells only where it has no count yet, so the
                          hotel's sales survive loading the catalog again. Never deleted here.

Lines are fields separated by tabs (FORMAT below); a row with a tab or newline in a field that goes in a line is left out, and named,
as is one Arcturus could not load. Offers are worked out as Arcturus works them out when it loads them (CatalogItem): which furniture
each gives and how many (from items_base, read by load_furniture.py's rules), whether it may be bought many at once (haveOffer) and
given as a gift. Everything is written in one MULTI, so the board never sees half a catalog. Redis's address and password come from
main/secrets.h. Standard library only."""
import re
import sys

import hotel_secrets
from load_clothing import Redis
from load_furniture import DECIMAL, problem as furniture_problem, read_dump

CHUNK = 8000  # bytes in a chunk of a list: well under the board's longest Redis string (HOTEL_RESP_MAX_BULK)
FORMAT = {
    "index": ("depth", "id", "visible", "enabled", "min_rank", "club_only", "icon_image", "caption_save", "caption", "offer_ids"),
    # then 8 fields per product: definition, amount, type, sprite_id, item_name, interaction_type, effect_id_male, effect_id_female
    "offer": ("id", "page_id", "catalog_name", "cost_credits", "cost_points", "points_type", "amount", "limited_stack", "club_only",
              "bulk", "allow_gift", "offer_id", "extradata"),
}
PAGE_FIELDS = {"layout": "page_layout", "min_rank": "min_rank", "visible": "visible", "enabled": "enabled",
               "club_only": "club_only", "header": "page_headline", "teaser": "page_teaser", "special": "page_special",
               "text1": "page_text1", "text2": "page_text2", "details": "page_text_details", "text_teaser": "page_text_teaser"}
FEATURED_TYPES = {"page_name": 0, "page_id": 1, "product_name": 2}
# CatalogManager.pageDefinitions: the layouts Arcturus has a class for. It leaves out a page with any other.
LAYOUTS = {"default_3x3", "frontpage", "badge_display", "spaces_new", "trophies", "bots", "club_buy", "club_gift", "sold_ltd_items",
           "single_bundle", "roomads", "recycler", "recycler_info", "recycler_prizes", "marketplace", "marketplace_own_items",
           "info_duckets", "info_pets", "info_rentables", "info_loyalty", "loyalty_vip_buy", "guilds", "guild_furni", "guild_forum",
           "pets", "pets2", "pets3", "soundmachine", "default_3x3_color_grouping", "recent_purchases", "room_bundle",
           "petcustomization", "vip_buy", "frontpage_featured", "builders_club_addons", "builders_club_frontpage",
           "builders_club_loyalty", "monkey", "niko", "mad_money"}


def as_int(v, bits=31):
    """The value as Java's getInt reads a column: None for anything else."""
    if v is None or not DECIMAL.fullmatch(v) or not -(1 << bits) <= int(v) < 1 << bits:
        return None
    return int(v)


def flag(v):
    """JDBC's getBoolean: true for any number but 0."""
    return as_int(v) not in (None, 0)


def clean(*fields):
    return all(f is not None and not any(c in f for c in "\t\n\r") for f in fields)


def sorted_lines(page_offers):
    """A page's offer lines, {offer id: (order_number, line)}: by order_number as Arcturus sorts them, ties by id."""
    return [line for _, (_, line) in sorted(page_offers.items(), key=lambda kv: (kv[1][0], kv[0]))]


def chunks(lines):
    out, cur = [], ""
    for line in lines:
        if cur and len(cur) + len(line) + 1 > CHUNK:
            out.append(cur)
            cur = ""
        cur += line + "\n"
    if cur:
        out.append(cur)
    return out


def products(item, furniture):
    """CatalogItem's base items, with their amounts (getItemAmount) and whether it is a bundle of more than one (bundle.size() > 1),
    or None when Arcturus could not read item_ids."""
    ids, bundle = [], {}
    parts = item["item_ids"].split(";")
    for part in parts:
        head = part.split(":")[0]
        if part and as_int(head) is None:
            return None
        if part and as_int(head) > 0 and as_int(head) in furniture and as_int(head) not in ids:
            ids.append(as_int(head))
    if ";" in item["item_ids"]:  # loadBundle
        for part in parts:
            if ":" in part:
                data = part.split(":")
                if len(data) > 1 and as_int(data[0]) and as_int(data[1]) and as_int(data[0]) > 0 and as_int(data[1]) > 0:
                    bundle[as_int(data[0])] = as_int(data[1])
            elif part:
                bundle[as_int(part)] = 1
    return [(i, bundle.get(i, as_int(item["amount"]))) for i in ids], len(bundle)


def offer_line(item, furniture):
    """The offer's line (FORMAT["offer"], then its products), or why it cannot have one."""
    numbers = [as_int(item[f]) for f in ("id", "page_id", "cost_credits", "cost_points", "amount", "limited_stack", "offer_id",
                                          "order_number")]
    if None in numbers or as_int(item["points_type"], 15) is None:
        return None, "a number that does not parse"
    if not clean(item["catalog_name"], item["extradata"] or ""):
        return None, "a tab or newline in catalog_name or extradata"
    got = products(item, furniture)
    if got is None:
        return None, f"item_ids {item['item_ids']!r}"
    base, bundle_size = got
    name = item["catalog_name"].lower()
    limited = as_int(item["limited_stack"]) > 0
    bulk = (flag(item["have_offer"]) and as_int(item["amount"]) == 1 and not limited and bundle_size <= 1
            and not name.startswith(("cf_", "cfc_", "rentable_bot_"))
            and not any(furniture[i]["item_name"].lower().startswith(("cf_", "cfc_", "rentable_bot")) for i, _ in base))
    allow_gift = False
    if ";" not in item["item_ids"] and as_int(item["item_ids"]) in furniture:
        allow_gift = flag(furniture[as_int(item["item_ids"])]["allow_gift"])
    fields = [item["id"], item["page_id"], item["catalog_name"], item["cost_credits"], item["cost_points"], item["points_type"],
              item["amount"], item["limited_stack"], "1" if flag(item["club_only"]) else "0", "1" if bulk else "0",
              "1" if allow_gift else "0", item["offer_id"], item["extradata"] or ""]
    for i, amount in base:
        f = furniture[i]
        fields += [str(i), str(amount), f["type"], f["sprite_id"], f["item_name"], f["interaction_type"].lower(),
                   f["effect_id_male"], f["effect_id_female"]]
    return "\t".join(str(x) for x in fields), None


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(sys.argv[1], encoding="utf-8", errors="replace") as f:
        text = f.read()
    pages_rows = read_dump(None, "catalog_pages", text)
    items_rows = read_dump(None, "catalog_items", text)
    if not pages_rows:
        sys.exit("no catalog_pages rows in that file")
    furniture = {int(r["id"]): r for r in read_dump(None, "items_base", text)
                 if DECIMAL.fullmatch(r.get("id") or "") and not furniture_problem(r)}
    skipped = []

    pages = {}
    for p in pages_rows:
        if None in (as_int(p["id"]), as_int(p["parent_id"]), as_int(p["min_rank"]), as_int(p["order_num"]), as_int(p["icon_image"])):
            skipped.append(f"catalog_pages row {p['id']} (a number that does not parse)")
        elif p["page_layout"] not in LAYOUTS:
            skipped.append(f"catalog_pages row {p['id']} (layout {p['page_layout']!r}, which Arcturus does not know)")
        elif not clean(p["caption"], p["caption_save"], p["page_layout"]):
            skipped.append(f"catalog_pages row {p['id']} (a tab or newline in its caption or layout)")
        else:
            pages[int(p["id"])] = p  # a repeated id keeps its last row
    # By order_num, as Arcturus's getCatalogPages sorts them; ties by id (Arcturus leaves them in its hash map's order, which means
    # nothing to the client).
    children = {}
    for i, p in pages.items():
        if int(p["parent_id"]) != i:
            children.setdefault(int(p["parent_id"]), []).append(i)
    for kids in children.values():
        kids.sort(key=lambda i: (int(pages[i]["order_num"]), i))

    offers = {}  # page id -> {offer id: (order_number, line)}
    offer_ids = {}  # page id -> its offers' offer_ids, as page.addOfferId
    offer_defs = {}  # offer_id -> offer id, as Arcturus's offerDefs
    for item in sorted(items_rows, key=lambda r: as_int(r["id"]) or 0):
        if item["item_ids"] == "0" or "HABBO_CLUB_" in (item["catalog_name"] or ""):
            continue  # Arcturus's club offers are its club_buy page's, which the hotel does not sell
        line, why = offer_line(item, furniture)
        if why:
            skipped.append(f"catalog_items row {item['id']} ({why})")
            continue
        page = int(item["page_id"])
        if page not in pages:
            continue
        if int(item["id"]) not in offers.get(page, {}) and int(item["offer_id"]) != -1:
            offer_ids.setdefault(page, []).append(item["offer_id"])
            if int(item["offer_id"]) > 0:
                offer_defs[int(item["offer_id"])] = int(item["id"])
        offers.setdefault(page, {})[int(item["id"])] = (int(item["order_number"]), line)  # a repeated id: its last row
    own = {i: dict(o) for i, o in offers.items()}
    for i, p in pages.items():  # includes: the other pages' offers too, as Arcturus's putAll
        for inc in (p["includes"] or "").split(";"):
            if as_int(inc) is not None and as_int(inc) in own:
                offers.setdefault(i, {}).update(own[as_int(inc)])

    index = []

    def walk(parent, depth):
        for i in children.get(parent, []):
            p = pages[i]
            index.append("\t".join([str(depth), str(i), "1" if flag(p["visible"]) else "0", "1" if flag(p["enabled"]) else "0",
                                    p["min_rank"], "1" if flag(p["club_only"]) else "0", p["icon_image"], p["caption_save"],
                                    p["caption"], ",".join(offer_ids.get(i, []))]))
            walk(i, depth + 1)

    walk(-1, 0)

    featured = []
    for row in sorted(read_dump(None, "catalog_featured_pages", text), key=lambda r: as_int(r["slot_id"]) or 0):
        if not clean(row["caption"], row["image"], row["page_name"], row["product_name"]) or row["type"] not in FEATURED_TYPES:
            skipped.append(f"catalog_featured_pages row {row['slot_id']} (a tab or newline, or an unknown type)")
            continue
        value = {"page_name": row["page_name"], "page_id": row["page_id"], "product_name": row["product_name"]}[row["type"]]
        featured.append("\t".join([row["slot_id"], row["caption"], row["image"], str(FEATURED_TYPES[row["type"]]), value,
                                   row["expire_timestamp"]]))
    # As Arcturus's loadGiftWrappers reads them: rows of another type, and ids that are not ints, are left out. By sprite id.
    gifts = {"wrappers": [], "boxes": []}
    gift_items = {}  # giftWrappers and giftFurnis by sprite: a wrapper's wins, as Arcturus looks there first
    for row in sorted(read_dump(None, "gift_wrappers", text), key=lambda r: as_int(r["sprite_id"]) or 0):
        kind = {"wrapper": "wrappers", "gift": "boxes"}.get(row["type"])
        sprite, item = as_int(row["sprite_id"]), as_int(row["item_id"])
        if kind and sprite is not None:
            gifts[kind].append(str(sprite))
            if item is not None and (kind == "wrappers" or str(sprite) not in gift_items):
                gift_items[str(sprite)] = str(item)

    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])
    old, cursor = [], "0"
    while True:
        cursor, keys = r.call("SCAN", cursor, "MATCH", "catalog:*", "COUNT", 1000)
        old += [k for k in keys if k != b"catalog:sold" and not k.startswith(b"catalog:sale:")]
        cursor = cursor.decode()
        if cursor == "0":
            break

    commands = [("MULTI",)]
    commands += [("DEL", k) for k in old]
    if index:
        commands.append(("RPUSH", "catalog:index", *chunks(index)))
    for i, p in sorted(pages.items()):
        commands.append(("HSET", f"catalog:page:{i}", *[x for k, col in PAGE_FIELDS.items() for x in (k, p[col] or "")]))
    purchase = {}
    for i, page_offers in sorted(offers.items()):
        commands.append(("RPUSH", f"catalog:offers:{i}", *chunks(sorted_lines(page_offers))))
        for oid, (_, line) in page_offers.items():
            purchase[f"{i}:{oid}"] = f"{pages[i]['min_rank']}\t{pages[i]['page_layout']}\t{line}"
    for i, page_offers in own.items():
        for oid, (_, line) in page_offers.items():
            if int(line.split("\t")[11]) > 0:
                purchase[f"-1:{oid}"] = f"{pages[i]['min_rank']}\t{pages[i]['page_layout']}\t{line}"
    fields = sorted(purchase.items())
    for k in range(0, len(fields), 500):
        commands.append(("HSET", "catalog:offer", *[x for pair in fields[k:k + 500] for x in pair]))
    club_gift = [i for i, p in sorted(pages.items()) if p["page_layout"] == "club_gift" and flag(p["visible"]) and
                 flag(p["enabled"]) and int(p["min_rank"]) < 2]
    if club_gift and club_gift[0] in offers:
        commands.append(("RPUSH", "catalog:club_gifts", *chunks(sorted_lines(offers[club_gift[0]]))))
    if featured:
        commands.append(("SET", "catalog:featured", "\n".join(featured) + "\n"))
    # The marketplace lists only furniture the catalog sells, by its catalog_items rows (Arcturus joins catalog_items.item_ids to the
    # definition's id as MySQL compares a string to a number: by its leading digits), each row once: their catalog names.
    market = {}
    for item in items_rows:
        m = re.match(r"\s*[+-]?\d+", item["item_ids"] or "")
        if m and int(m.group()) > 0:
            market.setdefault(int(m.group()), []).append((item["catalog_name"] or "").replace("\t", " ").replace("\n", " "))
    fields = sorted(market.items())
    for k in range(0, len(fields), 500):
        commands.append(("HSET", "catalog:market", *[x for d, names in fields[k:k + 500] for x in (str(d), "\t".join(names))]))
    if offer_defs:
        commands.append(("HSET", "catalog:offer_ids", *[str(x) for pair in sorted(offer_defs.items()) for x in pair]))
    club = []
    for row in sorted(read_dump(None, "catalog_club_offers", text), key=lambda r: as_int(r["id"]) or 0):
        numbers = [as_int(row[k]) for k in ("id", "days", "credits", "points", "points_type")]
        if None in numbers or not clean(row["name"]):
            skipped.append(f"catalog_club_offers row {row['id']} (a number that does not parse, or a tab or newline in its name)")
        elif flag(row["enabled"]):
            i, days, credits, points, points_type = numbers
            club.append("\t".join(map(str, [i, row["name"], days, credits, points, points_type,
                                             1 if row["type"].upper() == "VIP" else 0, 1 if flag(row["deal"]) else 0])))
    if club:
        commands.append(("RPUSH", "catalog:club_offers", *club))
    prizes = set()
    for row in read_dump(None, "recycler_prizes", text):
        rarity, definition = as_int(row.get("rarity")), as_int(row.get("item_id"))
        if rarity is None or definition is None or definition not in furniture:
            skipped.append(f"recycler_prizes row {row.get('id')} (a number that does not parse, or no such furniture)")
            continue
        prizes.add((rarity, definition))  # each once in its rarity, as Arcturus's sets hold them
    if prizes:
        commands.append(("RPUSH", "catalog:recycler", *["\t".join(map(str, [rarity, d, furniture[d]["item_name"], furniture[d]["type"].lower(),
                                                                          furniture[d]["sprite_id"]])) for rarity, d in sorted(prizes)]))
    commands.append(("HSET", "catalog:gifts", "wrappers", ",".join(gifts["wrappers"]), "boxes", ",".join(gifts["boxes"]),
                     *[x for kv in gift_items.items() for x in kv]))
    for item in items_rows:
        if as_int(item["limited_stack"]) and as_int(item["limited_stack"]) > 0 and as_int(item["limited_sells"]) is not None:
            commands.append(("HSETNX", "catalog:sold", item["id"], item["limited_sells"]))
    commands.append(("EXEC",))
    if r.pipeline(commands)[-1] is None:
        sys.exit("the transaction was aborted")
    for s in skipped:
        print(f"left out {s}")
    print(f"loaded {len(pages)} catalog pages ({len(index)} in the index), {sum(map(len, own.values()))} offers, "
          f"{len(featured)} featured slots, {len(club)} club offers into Redis at {cfg['REDIS_HOST']}:{cfg['REDIS_PORT']} (replaced {len(old)} keys)")


if __name__ == "__main__":
    main()
