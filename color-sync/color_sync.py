import colorsys
import json
import os
import time
from pathlib import Path

STATE = Path(os.environ.get("XDG_STATE_HOME", Path.home() / ".local/state"))
SCHEME = STATE / "caelestia/scheme.json"
HIDRAW = Path("/sys/class/hidraw")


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


def main():
    fd, sent = None, None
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
