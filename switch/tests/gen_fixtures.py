#!/usr/bin/env python3
"""Builds tests/fixtures/events.json from the notes captured by the TypeScript app.

Every event is a real note from movie-archive/raw_contents.json, wrapped into a
Nostr event with no tags, plus a few hand written events that cover the tag
rules. The npub vectors come from an independent bech32 decoder below.
"""
import hashlib
import json
import pathlib

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
CAPTURE = ROOT / "movie-archive" / "raw_contents.json"
OUT = HERE / "fixtures" / "events.json"

PUBKEY = "5f1a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d5e6f708192a3b4c5d6e7f8"

CURATED = [
    {
        "content": "The General (1926)\nhttps://image.tmdb.org/t/p/original/general.jpg\n"
        "https://archive.org/download/the-general-1926/The.General.1926.mp4\n#comedy #silent #kinostr",
        "tags": [["t", "comedy"], ["t", "silent"], ["t", "720p"], ["t", "kinostr"], ["p", PUBKEY]],
    },
    {
        "content": "Metropolis (1927)\nhttps://archive.org/download/metropolis-1927/metropolis.mp4",
        "tags": [["t", "Sci-Fi"], ["t", "1080p"], ["title", "Metropolis: Restored Cut"]],
    },
    {
        "content": "A reply that links a film (1999)\nhttps://archive.org/download/x/y.mp4",
        "tags": [["e", "aa" * 32, "wss://relay.example", "reply"]],
    },
    {
        "content": "A mention that still links a film (2001)\nhttps://archive.org/download/m/m.mp4",
        "tags": [["e", "bb" * 32, "wss://relay.example", "mention"]],
    },
    {
        "content": "Nosferatu (1922)\nhttps://www.youtube.com/watch?v=FC6jFoYm3xs",
        "tags": [["t", "horror"]],
    },
    {
        "content": "Short film (2015)\nhttps://youtu.be/dQw4w9WgXcQ",
        "tags": [],
    },
    {
        "content": "Only text, no link at all",
        "tags": [["t", "comedy"]],
    },
    {
        "content": "Title: The Cabinet of Dr. Caligari (1920)\nhttps://archive.org/download/caligari/caligari.mp4",
        "tags": [],
    },
    {
        "content": "Battleship Potemkin (1925)\nhttps://ia800300.us.archive.org/1/items/potemkin/potemkin.mp4",
        "tags": [["t", "drama"], ["t", "Untitled Curation"]],
    },
    {
        "content": "Poster with a query string (1931)\nhttps://image.tmdb.org/t/p/original/p.jpg?k=abc\n"
        "https://archive.org/download/p/p.mp4",
        "tags": [],
    },
    {
        "content": "Movie With No Space (1984)\nhttps://archive.org/download/m/ m.mp4",
        "tags": [],
    },
    {
        "content": "Sherlock Jr. (1924)\nhttps://archive.org/download/sherlock-jr/sherlock.mp4\n"
        "#Comedy #Comedy #FILM #tvstr #cinema archive",
        "tags": [],
    },
]

NPUB_VECTORS = [
    "npub1tn2lspfvv7g7fpulpexmjy6xt4c36h6lurq2hxgyn3sxf3drjk3qrchmc3",
    "npub1ajm4luujv3r9xskgd9dy9gjeefvydph4ujhzlluz7c5eztdzshjs6vsnez",
    "npub1nmq83muu5v0phkaew96amcwtqzle7u39ummz9nxg6dnnqt3zqjtse7vt4s",
    "npub1v8w2ghcq9pmd6mzs09qcp6sdfn4860cuvvydkauagh7trva0gt9qkxdeu2",
]

CHARSET = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"


def bech32_polymod(values):
    gen = [0x3B6A57B2, 0x26508E6D, 0x1EA119FA, 0x3D4233DD, 0x2A1462B3]
    chk = 1
    for v in values:
        b = chk >> 25
        chk = ((chk & 0x1FFFFFF) << 5) ^ v
        for i in range(5):
            chk ^= gen[i] if ((b >> i) & 1) else 0
    return chk


def bech32_decode(bech):
    pos = bech.rfind("1")
    hrp, data = bech[:pos], bech[pos + 1:]
    values = [ord(c) >> 5 for c in hrp] + [0] + [ord(c) & 31 for c in hrp]
    values += [CHARSET.index(c) for c in data]
    assert bech32_polymod(values) == 1, "checksum"
    bits = 0
    acc = 0
    out = []
    for v in [CHARSET.index(c) for c in data[:-6]]:
        acc = (acc << 5) | v
        bits += 5
        if bits >= 8:
            bits -= 8
            out.append((acc >> bits) & 0xFF)
    return hrp, bytes(out)


INVOICES = [
    "lnbc2500u1pvjluezpp5qqqsyqcyq5rqwzqfqqqsyqcyq5rqwzqfqqqsyqcyq5rqwzqfqypq",
    "lnbc10m1pvjluezpp5qqqsyqcyq5rqwzqfqqqsyqcyq5rqwzqfqqqsyqcyq5rqwzqfqypq",
    "lnbc1000m1pvjluez",
    "lnbc100n1pvjluez",
    "lnbc1n1pvjluez",
    "lnbc10p1pvjluez",
    "lnbc10001pvjluez",
    "lnbc1pvjluez",
    "lnbcnotanumber1pvjluez",
    "LNBC10U1PVJLUEZ",
    "lnbc",
    "",
]

SOCIAL = [
    {"id": "s1", "pubkey": "aa", "created_at": 1, "kind": 7, "tags": [["e", "movie1"]], "content": "\U0001F37F"},
    {"id": "s2", "pubkey": "bb", "created_at": 2, "kind": 7, "tags": [["e", "movie1"]], "content": "+"},
    {"id": "s3", "pubkey": "cc", "created_at": 3, "kind": 9735,
     "tags": [["e", "movie1"], ["description", json.dumps({"tags": [["amount", "21000"]]})]], "content": ""},
    {"id": "s4", "pubkey": "cc", "created_at": 4, "kind": 9735,
     "tags": [["e", "movie1"], ["bolt11", "lnbc100n1pvjluez"]], "content": ""},
    {"id": "s5", "pubkey": "cc", "created_at": 5, "kind": 9735,
     "tags": [["e", "movie2"], ["description", json.dumps({"tags": [["amount", "1000000"]]})]], "content": ""},
    {"id": "s6", "pubkey": "cc", "created_at": 6, "kind": 9735,
     "tags": [["e", "movie2"], ["description", "not json"], ["bolt11", "lnbc10u1pvjluez"]], "content": ""},
    {"id": "s7", "pubkey": "bb", "created_at": 7, "kind": 7, "tags": [["p", "aa"]], "content": "+"},
    {"id": "s8", "pubkey": "bb", "created_at": 8, "kind": 1, "tags": [["e", "movie3"]], "content": "not an interaction"},
]


def main():
    contents = json.loads(CAPTURE.read_text())
    events = []

    for i, content in enumerate(contents):
        events.append({
            "id": hashlib.sha256(content.encode()).hexdigest(),
            "pubkey": PUBKEY,
            "created_at": 1700000000 + i,
            "kind": 1,
            "tags": [],
            "content": content,
            "sig": "00" * 64,
        })

    for i, item in enumerate(CURATED):
        events.append({
            "id": hashlib.sha256(item["content"].encode()).hexdigest(),
            "pubkey": PUBKEY,
            "created_at": 1600000000 + i,
            "kind": 1,
            "tags": item["tags"],
            "content": item["content"],
            "sig": "11" * 64,
        })

    npubs = []
    for npub in NPUB_VECTORS:
        hrp, raw = bech32_decode(npub)
        assert hrp == "npub"
        npubs.append({"npub": npub, "hex": raw.hex()})

    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps({"events": events, "npubs": npubs}, indent=1))

    social_path = HERE / "fixtures" / "social.json"
    social_path.write_text(json.dumps({"invoices": INVOICES, "events": SOCIAL}, indent=1))
    print(f"events: {len(events)}  npubs: {len(npubs)}  -> {OUT.relative_to(ROOT)}")
    print(f"invoices: {len(INVOICES)}  social events: {len(SOCIAL)}  -> {social_path.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
