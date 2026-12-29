import colorsys
import json
import os
import select
import struct
import time
from pathlib import Path

STATE = Path(os.environ.get("XDG_STATE_HOME", Path.home() / ".local/state"))
SCHEME = STATE / "caelestia/scheme.json"
HIDRAW = Path("/sys/class/hidraw")
COUNTS = STATE / "zeal60/key-counts.json"
TIMING = STATE / "zeal60/timing"
TABLES = ("layer 0", "layer 1", "held")
ROWS, COLS = 5, 14
COUNT_BYTES = 420
CHUNKS = 28
HOLD_KEYS = ("caps", "a", "s", "d", "f", "j", "k", "l", ";", "left shift")
SPREADS = ("tap length", "tap overlap with next key", "hold until next key")
SINCE = ("tap after previous key", "hold after previous key")
CORRECTED = ("tap then corrected", "hold then corrected")
MISFIRES, MISFIRE_BYTES = 14, 6


def find_board():
    for node in HIDRAW.glob("hidraw*"):
        try:
            uevent = (node / "device/uevent").read_text().upper()
            descriptor = (node / "device/report_descriptor").read_bytes()
        except OSError:
            continue
        if "00005A45:00000060" in uevent and descriptor.startswith(b"\x06\x60\xff"):
            return f"/dev/{node.name}"
    return None


def hue_sat(color):
    r, g, b = (int(color[i : i + 2], 16) / 255 for i in (0, 2, 4))
    h, s, _ = colorsys.rgb_to_hsv(r, g, b)
    return round(h * 255), round(min(1, s * 2) * 255)


def packets(scheme):
    colours = scheme["colours"]
    base = hue_sat(colours["primary_paletteKeyColor"])
    ring = hue_sat(colours["tertiary_paletteKeyColor"])
    clash = hue_sat(colours["term2"])
    for head, color in (((7, 3, 4), base), ((7, 0, 1), ring), ((7, 0, 2), clash)):
        yield bytes((0, *head, *color)).ljust(33, b"\0")


def read_chunk(fd, chunk):
    os.write(fd, bytes((0, 8, 0, 3, chunk)).ljust(33, b"\0"))
    deadline = time.monotonic() + 1
    while (left := deadline - time.monotonic()) > 0:
        if select.select([fd], [], [], left)[0]:
            reply = os.read(fd, 32)
            if reply[:3] == b"\x08\0\x03" and reply[3] in (chunk, 255):
                return reply[4:32] if reply[3] == chunk else None
    return None


def decode_timing(data):
    buckets = [list(data[i : i + 8]) for i in range(0, 256, 8)]
    corrected = data[256:276]
    size = MISFIRES * MISFIRE_BYTES
    misfires = data[276 : 276 + size]
    seen = data[276 + size]
    timing = {"buckets are 32 ms": {}, "corrected": {}, "misfires": []}
    names = [f"{spread}: {key}" for spread in SPREADS for key in HOLD_KEYS] + list(SINCE)
    for name, row in zip(names, buckets):
        if any(row):
            timing["buckets are 32 ms"][name] = row
    for i, count in enumerate(corrected):
        if count:
            timing["corrected"][f"{CORRECTED[i // 10]}: {HOLD_KEYS[i % 10]}"] = count
    for i in range(0, size, MISFIRE_BYTES):
        info, other, gap, held, since, retry = misfires[i : i + MISFIRE_BYTES]
        if any(misfires[i : i + MISFIRE_BYTES]) and info & 15 < len(HOLD_KEYS):
            timing["misfires"].append(
                {
                    "wanted": "tap" if info & 128 else "hold",
                    "key": HOLD_KEYS[info & 15],
                    "other": f"{other // COLS},{other % COLS}",
                    "corrections": info >> 4 & 7,
                    "gap ms": gap * 4,
                    "held ms": held * 4,
                    "since previous ms": since * 4,
                    "retry ms": retry * 16,
                }
            )
    timing["misfires dropped"] = max(0, seen - MISFIRES)
    return timing


def add_timing(day, new):
    rows = day.setdefault("buckets are 32 ms", {})
    for name, row in new["buckets are 32 ms"].items():
        rows[name] = [a + b for a, b in zip(rows.get(name, [0] * 8), row)]
    corrected = day.setdefault("corrected", {})
    for name, count in new["corrected"].items():
        corrected[name] = corrected.get(name, 0) + count
    day.setdefault("misfires", []).extend(new["misfires"])
    day["misfires dropped"] = day.get("misfires dropped", 0) + new["misfires dropped"]
    return day


def write_json(path, value):
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    temp = path.with_suffix(".tmp")
    temp.write_text(json.dumps(value))
    temp.replace(path)


def collect_timing(data):
    if not any(data):
        return
    path = TIMING / time.strftime("%Y-%m-%d.json")
    day = json.loads(path.read_text()) if path.exists() else {}
    write_json(path, add_timing(day, decode_timing(data)))


def collect_counts(fd):
    first = read_chunk(fd, 0)
    if first is None:
        return
    rest = [read_chunk(fd, chunk) or bytes(28) for chunk in range(1, CHUNKS)]
    data = first + b"".join(rest)
    collect_timing(data[COUNT_BYTES:])
    values = struct.unpack("<210H", data[:COUNT_BYTES])
    if COUNTS.exists():
        totals = json.loads(COUNTS.read_text())
    else:
        totals = {"since": time.strftime("%Y-%m-%d")} | {table: {} for table in TABLES}
    for i, value in enumerate(values):
        if value:
            table = totals[TABLES[i // (ROWS * COLS)]]
            key = f"{i // COLS % ROWS},{i % COLS}"
            table[key] = table.get(key, 0) + value
    write_json(COUNTS, totals)


def main():
    fd, sent, next_count = None, None, 0
    while True:
        try:
            if fd is None and (path := find_board()):
                fd, sent = os.open(path, os.O_RDWR | os.O_NONBLOCK), None
            if fd is not None:
                try:
                    while os.read(fd, 32):
                        pass
                except BlockingIOError:
                    pass
                if time.monotonic() >= next_count:
                    next_count = time.monotonic() + 60
                    collect_counts(fd)
                mtime = SCHEME.stat().st_mtime_ns
                if mtime != sent:
                    for packet in packets(json.loads(SCHEME.read_text())):
                        os.write(fd, packet)
                    sent = mtime
        except (FileNotFoundError, PermissionError, json.JSONDecodeError, KeyError) as error:
            print(f"waiting: {error!r}", flush=True)
            time.sleep(10)
        except OSError:
            os.close(fd)
            fd = None
        time.sleep(1)


if __name__ == "__main__":
    main()
