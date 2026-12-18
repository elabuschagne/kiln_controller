"""Change one tuned kiln setting, within the limits the daily job may use.

    python tuning/apply.py <name> <value> "<reason>"
    python tuning/apply.py --check <name> <value>    # say whether it would be allowed, change nothing

Refuses anything outside these rules, so the unattended job cannot step past them:
  - only the settings in LIMITS, within [lo, hi], moving at most one step from
    the current value (a revert to the value before the last change counts as one step);
  - at most 2 changes per local day;
  - the same setting not again within 3 days of its last change;
  - fan_on_gap stays at least 0.2 above fan_off_gap.
Every applied change is read back from the board and appended to tuning/history.jsonl.
"""
import datetime as dt
import json
import os
import sys
import urllib.parse
import urllib.request

HOST = os.environ.get("KILN_HOST", "kiln.local")
HERE = os.path.dirname(os.path.abspath(__file__))
HISTORY = os.path.join(HERE, "history.jsonl")

# name: (lo, hi, step)
LIMITS = {
    "fan_on_gap": (0.6, 2.0, 0.2),
    "fan_off_gap": (0.3, 1.2, 0.1),
    "hot_on_dt": (2, 10, 1),
    "hot_off_bat_dt": (3, 8, 1),
    "out_close_dt": (0, 5, 1),
    "mix_rest": (300, 1800, 300),
    "mix_alone_dt": (3, 10, 1),
    "mix_on_v": (13.9, 14.5, 0.1),
    "spd_v": (14.2, 14.6, 0.1),
}
MAX_PER_DAY = 2
SPACING_DAYS = 3


def http(path, data=None):
    req = urllib.request.Request(f"http://{HOST}{path}",
                                 data=urllib.parse.urlencode(data).encode() if data else None)
    with urllib.request.urlopen(req, timeout=20) as r:
        return r.read().decode("utf-8", "replace")


def params():
    p = json.loads(http("/api/params"))
    p = p if isinstance(p, list) else p.get("params", p)
    return {x["name"]: x["value"] for x in p}


def history():
    if not os.path.exists(HISTORY):
        return []
    with open(HISTORY, encoding="utf-8") as f:
        return [json.loads(l) for l in f if l.strip()]


def check(name, value, cur):
    if name not in LIMITS:
        return f"{name} is not a setting the daily job may change"
    lo, hi, step = LIMITS[name]
    if not lo - 1e-9 <= value <= hi + 1e-9:
        return f"{name} {value} is outside {lo}..{hi}"
    old = cur[name]
    hist = history()
    mine = [h for h in hist if h["p"] == name]
    revert = bool(mine) and abs(value - mine[-1]["from"]) < 1e-6
    if abs(value - old) > step + 1e-6 and not revert:
        return f"{name}: {old} -> {value} is more than one step ({step})"
    if abs(value - old) < 1e-9:
        return f"{name} is already {value}"
    today = dt.date.today()
    if sum(1 for h in hist if h["date"] == today.isoformat()) >= MAX_PER_DAY:
        return f"already {MAX_PER_DAY} changes today"
    if mine:
        last = dt.date.fromisoformat(mine[-1]["date"])
        if (today - last).days < SPACING_DAYS:
            return f"{name} last changed {last}, less than {SPACING_DAYS} days ago"
    if name == "fan_on_gap" and value < cur["fan_off_gap"] + 0.2 - 1e-6:
        return "fan_on_gap must stay at least 0.2 above fan_off_gap"
    if name == "fan_off_gap" and value > cur["fan_on_gap"] - 0.2 + 1e-6:
        return "fan_off_gap must stay at least 0.2 below fan_on_gap"
    return None


def main():
    args = sys.argv[1:]
    dry = args[:1] == ["--check"]
    if dry:
        args = args[1:]
    if len(args) < (2 if dry else 3):
        raise SystemExit(__doc__)
    name, value = args[0], float(args[1])
    cur = params()
    err = check(name, value, cur)
    if err:
        print(json.dumps({"ok": False, "refused": err}))
        sys.exit(1)
    if dry:
        print(json.dumps({"ok": True, "would": f"{name} {cur[name]} -> {value}"}))
        return
    why = args[2]
    http("/api/cmd", {"cmd": f"set {name} {value:g}"})
    now = params()
    if abs(now[name] - value) > 1e-6:
        print(json.dumps({"ok": False, "refused": f"board reads {name} = {now[name]} after the set"}))
        sys.exit(1)
    rec = {"date": dt.date.today().isoformat(), "time": dt.datetime.now().strftime("%H:%M"),
           "p": name, "from": cur[name], "to": value, "why": why}
    with open(HISTORY, "a", encoding="utf-8") as f:
        f.write(json.dumps(rec) + "\n")
    print(json.dumps({"ok": True, **rec}))


if __name__ == "__main__":
    main()
