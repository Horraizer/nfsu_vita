"""Draw original indexed LiveArea PNGs without external image dependencies."""

from pathlib import Path
import struct
import zlib


SIZES = {"icon0.png": (128, 128), "startup.png": (280, 158), "bg0.png": (840, 500)}
SIGNATURE = b"\x89PNG\r\n\x1a\n"


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


def sunset(w, h):
    # A night road, with a striped sun on the horizon and reflective shoulders.
    # Reserve the first palette entries for the road, edge, lines and sky disc.
    palette = bytearray.fromhex("0b1023 203051 2ad9da fff4c0 ffb75e f66858")
    for i in range(192):
        palette.extend((17 + i * 107 // 191, 25 + i * 38 // 191, 64 + i * 63 // 191))
    rows = bytearray()
    horizon = h * 57 // 100
    radius = h * 24 // 100
    for y in range(h):
        rows.append(0)
        if y < horizon:
            sky = 6 + 191 * y // horizon
            row = bytearray([sky]) * w
            dy = y - horizon + radius // 2
            if abs(dy) <= radius and (dy < 0 or dy % max(4, h // 24) < h // 36):
                dx = int((radius * radius - dy * dy) ** 0.5)
                color = 4 if dy < 0 else 5
                row[w // 2 - dx:w // 2 + dx] = bytes([color]) * (2 * dx)
        else:
            t = (y - horizon) / (h - horizon)
            edge = int(w * (0.018 + 0.38 * t))
            stripe = max(1, int(edge * 0.12))
            row = bytearray(w)
            row[w // 2 - edge:w // 2 + edge] = b"\x01" * (edge * 2)
            for x in (w // 2 - edge, w // 2 + edge - stripe):
                row[x:x + stripe] = b"\x02" * stripe
            if t and int(4 / t) % 4 in (0, 1):
                dx = max(1, int(edge * 0.06))
                row[w // 2 - dx:w // 2 + dx] = b"\x03" * (2 * dx)
        rows.extend(row)
    header = struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0)
    return (SIGNATURE + chunk(b"IHDR", header) + chunk(b"PLTE", palette)
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def prepare(stage, local):
    for name, (w, h) in SIZES.items():
        data = (Path(local) / name).read_bytes() if local else sunset(w, h)
        expected = SIGNATURE + struct.pack(">I4sIIBB", 13, b"IHDR", w, h, 8, 3)
        if not data.startswith(expected):
            raise ValueError(f"{name} must be a {w}x{h} indexed 8-bit PNG.")
        (stage / name).write_bytes(data)
