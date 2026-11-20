"""Reads main/secrets.h for the scripts on this computer."""
import json, os, re

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "main", "secrets.h")


def read():
    """The #defines as a dict: strings decoded, numbers as ints"""
    out = {}
    with open(PATH, encoding="utf-8") as f:
        for name, value in re.findall(r"(?m)^#define (\w+) (.+)$", f.read()):
            out[name] = json.loads(value)
    return out
