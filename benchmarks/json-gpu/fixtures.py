"""Generate JSON and a typed reference digest without loading the sweep into RAM."""
from __future__ import annotations

import hashlib
import json
import math
import struct
from pathlib import Path

CASES = ("geojson", "simulation", "market", "logs", "ml", "pairs")
LINES = {"market", "logs", "ml"}
CANADA_SHA = "bfbc12b8b6da35cdcc15046304be1739a82a335de17ef9959ea3dd75225467a4"


def packed_text(text):
    data = text.encode("utf-8")
    return struct.pack("<Q", len(data)) + data


def encode(obj):
    return json.dumps(obj, ensure_ascii=False, separators=(",", ":"), allow_nan=False).encode()


def records(case, n):
    """Yield a JSON record alongside its expected typed bytes."""
    for i in range(n):
        k = (i * 2654435761 + 1013904223) & 0xFFFFFFFF
        if case == "pairs":
            x = -100000000 - k % 40000000
            y = 40000000 + (k * 17) % 40000000
            yield ("[%.6f,%.6f]" % (x / 1e6, y / 1e6)).encode(), struct.pack("<dd", x / 1e6, y / 1e6)
        elif case == "simulation":
            xyz = [k * 1e-6, -i / 1024, i % 997 * 0.125]
            velocity = [1e-12 * (i + 1), -0.0, -k * 1e-17]
            mass = (k + 1) * 1e21
            row = dict(id=i, position=xyz, velocity=velocity, mass=mass)
            yield encode(row), struct.pack("<Q7d", i, *xyz, *velocity, mass)
        elif case == "market":
            ts = 1770000000000000000 + i * 139
            symbol = ("ABC", "X.Y", "DEF", "INDEX-1")[k % 4]
            ticks, qty, buy = 180000 + k % 5000, k % 999 + 1, bool(k & 8)
            row = dict(ts_ns=ts, symbol=symbol, price_ticks=ticks, quantity=qty, buy=buy)
            yield encode(row), struct.pack("<Q", ts) + packed_text(symbol) + struct.pack("<QQ?", ticks, qty, buy)
        elif case == "logs":
            service = ("api", "worker", "db")[i % 3]
            message = ('queued "job"', "status=✓ 水", "a\tb\nc", "{}", "C:\\tmp", "x" * 512)[i % 6]
            ok = k % 19 != 0
            row = dict(id=i, service=service, message=message, ok=ok)
            yield encode(row), struct.pack("<Q", i) + packed_text(service) + packed_text(message) + bytes([ok])
        elif case == "ml":
            tokens = [1] + [(k + j * 997) % 50000 + 3 for j in range(8 + k % 64)] + [2]
            label = (k >> 15) % 8
            row = dict(id=i, tokens=tokens, label=label)
            yield encode(row), struct.pack(f"<{len(tokens)+3}Q", i, len(tokens), *tokens, label)
        else:
            raise ValueError(f"unknown record type {case}")


def geojson(path, n):
    # Tile the original feature, preserving its original decimal lexemes.
    src = path.read_bytes()
    if hashlib.sha256(src).hexdigest() != CANADA_SHA:
        raise ValueError("unexpected canada.json, check --canada and its revision")
    feature, = json.loads(src)["features"]
    rings = feature["geometry"]["coordinates"]
    points = sum(map(len, rings))
    copies = math.ceil(n / points)
    prefix, feature_bytes, suffix = src.partition(b"[")
    body, last, tail = suffix.rpartition(b"]")
    wire = prefix + feature_bytes, body, last + tail
    typed = bytearray(packed_text(feature["type"]) + packed_text(feature["properties"]["name"]))
    typed.extend(packed_text(feature["geometry"]["type"]) + struct.pack("<Q", len(rings)))
    for ring in rings:
        typed.extend(struct.pack("<Q", len(ring)))
        for x, y in ring:
            typed.extend(struct.pack("<2d", x, y))
    yield wire[0], packed_text("FeatureCollection") + struct.pack("<Q", copies), 0
    for i in range(copies):
        if i:
            yield b",", b"", 0
        yield wire[1], typed, points
    yield wire[2], b"", 0


def chunks(case, n, canada):
    if case == "geojson":
        yield from geojson(canada, n)
    elif case in LINES:
        for record, typed in records(case, n):
            yield record + b"\n", typed, 1
    else:
        yield b"[", b"", 0
        for i, (record, typed) in enumerate(records(case, n)):
            yield (b"," if i else b"") + record, typed, 1
        yield b"]", b"", 0


def generate(path: Path, case: str, n: int, canada: Path):
    if n < 1 or case not in CASES:
        raise ValueError("expected a known case and a positive row count")
    digest = 14695981039346656037
    sha = hashlib.sha256()
    rows = 0
    with path.open("xb") as out:
        for wire, typed, count in chunks(case, n, canada):
            out.write(wire)
            sha.update(wire)
            rows += count
            for b in typed:
                digest = ((digest ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return dict(case=case, requested_rows=n, rows=rows, bytes=path.stat().st_size,
                sha256=sha.hexdigest(), digest=f"{digest:016x}", path=str(path))
