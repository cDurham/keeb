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
TABLES = ("layer 0", "layer 1", "held")
ROWS, COLS = 5, 14
CHUNKS = 15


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


def collect_counts(fd):
    first = read_chunk(fd, 0)
    if first is None:
        return
    rest = [read_chunk(fd, chunk) or bytes(28) for chunk in range(1, CHUNKS)]
    values = struct.unpack("<210H", first + b"".join(rest))
    if COUNTS.exists():
        totals = json.loads(COUNTS.read_text())
    else:
        totals = {"since": time.strftime("%Y-%m-%d")} | {table: {} for table in TABLES}
    for i, value in enumerate(values):
        if value:
            table = totals[TABLES[i // (ROWS * COLS)]]
            key = f"{i // COLS % ROWS},{i % COLS}"
            table[key] = table.get(key, 0) + value
    COUNTS.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    temp = COUNTS.with_suffix(".tmp")
    temp.write_text(json.dumps(totals, indent=1))
    temp.replace(COUNTS)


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
