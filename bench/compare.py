#!/usr/bin/env python3
"""Prints bench results side by side, as Markdown tables:  python3 bench/compare.py build-bench/results

Reads every SERVER-N.json there (bench -json). Standard library only."""
import glob, json, os, re, sys

runs = {}
for path in glob.glob(os.path.join(sys.argv[1] if len(sys.argv) > 1 else "build-bench/results", "*-*.json")):
    m = re.fullmatch(r"(.+)-(\d+)\.json", os.path.basename(path))
    if m:
        runs[(m[1], int(m[2]))] = json.load(open(path))
servers = sorted({s for s, _ in runs}, key=lambda s: (s != "hotel", s))
counts = sorted({n for _, n in runs})


def phase(run, name):
    return next((p for p in run["phases"] if p["name"] == name), None)


def cpu(p, names):
    return " + ".join(f"{q['cpu_percent']:.0f}%" for q in p.get("procs") or [] if q["name"] in names) or "-"


def rss(p):
    return " + ".join(f"{q['peak_rss_mb']:.0f}" for q in p.get("procs") or []) or "-"


def lat(s, key="p50"):
    return "-" if not s or not s.get("n") else f"{s[key]:.2f}" if s[key] < 10 else f"{s[key]:.0f}"


ROWS = [
    ("login: SecureLoginOK p50 / p99 ms", lambda r: f"{lat(phase(r, 'login')['latency_ms'].get('secure_login_ok'))} / "
                                                   f"{lat(phase(r, 'login')['latency_ms'].get('secure_login_ok'), 'p99')}"),
    ("login: fully answered p50 / p99 ms", lambda r: f"{lat(phase(r, 'login')['latency_ms'].get('credits_answered'))} / "
                                                    f"{lat(phase(r, 'login')['latency_ms'].get('credits_answered'), 'p99')}"),
    ("login: failed", lambda r: str(phase(r, "login").get("failed", 0))),
    ("enter room p50 / p99 ms", lambda r: f"{lat(phase(r, 'rooms')['latency_ms'].get('enter_room'))} / "
                                         f"{lat(phase(r, 'rooms')['latency_ms'].get('enter_room'), 'p99')}"),
    ("enter room: failed", lambda r: str(phase(r, "rooms").get("failed", 0))),
    ("idle: CPU (server + db)", lambda r: cpu(phase(r, "idle"), ("hotel", "arcturus", "mariadb"))),
    ("chat: delivery p50 / p99 / max ms", lambda r: f"{lat(phase(r, 'chat')['chat']['latency_ms'])} / "
                                                   f"{lat(phase(r, 'chat')['chat']['latency_ms'], 'p99')} / "
                                                   f"{lat(phase(r, 'chat')['chat']['latency_ms'], 'max')}"),
    ("chat: lost %", lambda r: f"{phase(r, 'chat')['chat']['lost_percent']:.2f}"),
    ("chat: CPU", lambda r: cpu(phase(r, "chat"), ("hotel", "arcturus", "mariadb"))),
    ("walk+chat: delivery p50 / p99 / max ms", lambda r: f"{lat(phase(r, 'walk+chat')['chat']['latency_ms'])} / "
                                                        f"{lat(phase(r, 'walk+chat')['chat']['latency_ms'], 'p99')} / "
                                                        f"{lat(phase(r, 'walk+chat')['chat']['latency_ms'], 'max')}"),
    ("walk+chat: tick gap p50 / p99 / max ms", lambda r: f"{lat(phase(r, 'walk+chat')['status_gap_ms'])} / "
                                                        f"{lat(phase(r, 'walk+chat')['status_gap_ms'], 'p99')} / "
                                                        f"{lat(phase(r, 'walk+chat')['status_gap_ms'], 'max')}"),
    ("walk+chat: lost %", lambda r: f"{phase(r, 'walk+chat')['chat']['lost_percent']:.2f}"),
    ("walk+chat: CPU", lambda r: cpu(phase(r, "walk+chat"), ("hotel", "arcturus", "mariadb"))),
    ("walk+chat: KiB/s sent to clients", lambda r: f"{phase(r, 'walk+chat')['kb_in_per_s']:.0f}"),
    ("peak RSS MiB (server + db)", lambda r: rss(phase(r, "walk+chat"))),
    ("unexpected disconnects", lambda r: str(r["unexpected_disconnects"])),
]

for n in counts:
    have = [s for s in servers if (s, n) in runs]
    print(f"\n### {n} users, {runs[(have[0], n)]['room_size']} per room\n")
    print("| | " + " | ".join(have) + " |")
    print("|---|" + "---|" * len(have))
    for label, fn in ROWS:
        cells = []
        for s in have:
            try:
                cells.append(fn(runs[(s, n)]))
            except (KeyError, TypeError):
                cells.append("-")
        print(f"| {label} | " + " | ".join(cells) + " |")
