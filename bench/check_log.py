import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "color-sync"))
import color_sync

data = bytes.fromhex(re.search(r"^log ([0-9a-f]+)$", sys.stdin.read(), re.M)[1])
timing = color_sync.decode_timing(data[color_sync.COUNT_BYTES :])
for name, row in timing["buckets are 32 ms"].items():
    print(name, row)
print(timing["corrected"], "dropped", timing["misfires dropped"])
for misfire in timing["misfires"]:
    print(misfire)

got = [(m["wanted"], m["key"], m["other"], m["corrections"]) for m in timing["misfires"]]
want = [("hold", "s", "1,3", 2), ("tap", "d", "1,9", 1), ("hold", "caps", "1,2", 1), ("tap", "f", "3,5", 1)]
gaps = [round(m["gap ms"] / 20) * 20 for m in timing["misfires"]]
if len(data) != 784 or got != want or gaps != [60, 220, 120, 60] or timing["corrected"] != {"tap then corrected: s": 1, "tap then corrected: d": 1}:
    print("FAIL misfire log")
    print("want", want)
    sys.exit(1)
