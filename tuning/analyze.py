"""Daily kiln metrics for the tuning job.

Reads the kiln's 3-day history (10-minute rows), its saved log, status and
parameters, and prints one JSON object: the current tuned settings and, for
each complete local day in the history (plus today so far), the numbers the
daily evaluation judges by.

    python tuning/analyze.py            # kiln.local
    python tuning/analyze.py --host kiln-bench.local

History row layout (API.md): outside t, rh, kiln t, rh, hotbox t, rh,
battery V, left %, right %, mix %, battery A.
"""
import argparse
import datetime as dt
import json
import math
import re
import sys
import urllib.request

TUNED = ["fan_on_gap", "fan_off_gap", "hot_on_dt", "hot_off_bat_dt", "out_close_dt",
         "mix_rest", "mix_alone_dt", "mix_on_v", "spd_v"]
CHARGING_V = 13.0


def get(host, path, timeout=20):
    for _ in range(3):
        try:
            with urllib.request.urlopen(f"http://{host}{path}", timeout=timeout) as r:
                body = r.read().decode("utf-8", "replace")
                if body:
                    return body
        except Exception:
            pass
    raise SystemExit(f"no answer from http://{host}{path}")


def water(t, rh):
    """Absolute humidity in g/m3 (Magnus)."""
    return 216.7 * (rh / 100 * 6.112 * math.exp(17.62 * t / (243.12 + t))) / (273.15 + t)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="kiln.local")
    a = ap.parse_args()

    status = json.loads(get(a.host, "/api/status"))
    plist = json.loads(get(a.host, "/api/params"))
    plist = plist if isinstance(plist, list) else plist.get("params", plist)
    params = {p["name"]: p["value"] for p in plist}
    hist = json.loads(get(a.host, "/api/history?range=3d"))
    log = get(a.host, "/api/saved-log?old=1") + "\n" + get(a.host, "/api/saved-log")

    step_h = hist["interval"] / 3600
    end = dt.datetime.now().timestamp() - hist["age"]
    rows = hist["data"]
    days = {}

    def day_of(ts):
        return dt.datetime.fromtimestamp(ts).strftime("%Y-%m-%d")

    on_gap, off_gap = params["fan_on_gap"], params["fan_off_gap"]
    for i, r in enumerate(rows):
        if r[0] is None or r[2] is None or r[6] is None:
            continue
        ts = end - (len(rows) - 1 - i) * hist["interval"]
        d = days.setdefault(day_of(ts), dict(
            rows=0, netAh=0.0, chargeAh=0.0, ventH=0.0, mixH=0.0, ventGapH=0.0, ventOnBatAh=0.0,
            idleGapH=0.0, idleHeatH=0.0, chargingH=0.0, gaps=[], kilnG=[], kilnRH=[], outT=[], kilnT=[],
            hotLeadMax=-99.0, vMin=99.0, vMax=0.0))
        amps = r[10] or 0.0
        vent = max(r[7] or 0, r[8] or 0)
        gap = water(r[2], r[3]) - water(r[0], r[1])
        lead = (r[4] - r[2]) if r[4] is not None else None
        charging = r[6] >= CHARGING_V or amps > 0.05
        d["rows"] += 1
        d["netAh"] += amps * step_h
        d["chargeAh"] += max(amps, 0) * step_h
        if charging:
            d["chargingH"] += step_h
        if vent > 0:
            d["ventH"] += step_h
            d["ventGapH"] += max(gap, 0) * step_h
            if amps < 0:
                d["ventOnBatAh"] += -amps * step_h
        elif charging:
            heat_ok = lead is not None and lead >= params["hot_on_dt"]
            mild_ok = params.get("out_close_dt", -1) >= 0 and r[2] - r[0] <= params["out_close_dt"]
            if off_gap <= gap < on_gap:
                d["idleGapH"] += step_h
            elif gap >= on_gap and not (heat_ok or mild_ok):
                d["idleHeatH"] += step_h
        if (r[9] or 0) > 0:
            d["mixH"] += step_h
        d["gaps"].append(gap)
        d["kilnG"].append(water(r[2], r[3]))
        d["kilnRH"].append(r[3])
        d["outT"].append(r[0])
        d["kilnT"].append(r[2])
        if lead is not None:
            d["hotLeadMax"] = max(d["hotLeadMax"], lead)
        d["vMin"] = min(d["vMin"], r[6])
        d["vMax"] = max(d["vMax"], r[6])

    # Events from the saved log (lines: <unix clock> <uptime> <text>; clock 0 = unknown).
    for line in log.splitlines():
        m = re.match(r"(\d+) [\d.]+ (.*)", line)
        if not m or int(m.group(1)) == 0:
            continue
        day = day_of(int(m.group(1)))
        if day not in days:
            continue
        d = days[day]
        text = m.group(2)
        ev = d.setdefault("events", {"ventStarts": 0, "mixStarts": 0, "restarts": 0,
                                     "startWhy": {}, "stopWhy": {}, "batteryLines": []})
        if text.startswith("[ctl] fans start:") or text.startswith("[ctl] fans stop:"):
            kind = "startWhy" if " start:" in text else "stopWhy"
            why = text.split(":", 1)[1].split(" (")[0].strip()
            ev[kind][why] = ev[kind].get(why, 0) + 1
            if kind == "startWhy":
                ev["ventStarts"] += 1
        elif text.startswith("[ctl] mixing fans start"):
            ev["mixStarts"] += 1
        elif text.startswith("[kiln] firmware"):
            ev["restarts"] += 1
        elif re.search(r"\[ctl\].*(cutoff|battery low|critical|hard limit)", text, re.I):
            ev["batteryLines"].append(text[:140])

    out_days = []
    for day, d in sorted(days.items()):
        avg = lambda k: round(sum(d[k]) / len(d[k]), 2) if d[k] else None
        out_days.append({
            "date": day,
            "complete": d["rows"] >= 0.9 * 24 / step_h,
            "netAh": round(d["netAh"], 2), "chargeAh": round(d["chargeAh"], 2),
            "chargingH": round(d["chargingH"], 1),
            "ventH": round(d["ventH"], 1), "mixH": round(d["mixH"], 1),
            "ventGapH": round(d["ventGapH"], 2),
            "ventOnBatAh": round(d["ventOnBatAh"], 2),
            "idleGapH": round(d["idleGapH"], 1), "idleHeatH": round(d["idleHeatH"], 1),
            "gapAvg": avg("gaps"), "kilnG": avg("kilnG"), "kilnRH": avg("kilnRH"),
            "kilnT": avg("kilnT"), "outT": avg("outT"),
            "hotLeadMax": round(d["hotLeadMax"], 1), "vMin": d["vMin"], "vMax": d["vMax"],
            "events": d.get("events", {}),
        })

    json.dump({
        "now": dt.datetime.now().isoformat(timespec="minutes"),
        "fw": status.get("fw"),
        "battery": status.get("battery"),
        "control": {k: status["control"].get(k) for k in ("auto", "want", "why", "batteryLow", "batteryCritical")},
        "tuned": {k: params.get(k) for k in TUNED},
        "notes": {
            "ventGapH": "g/m3 x hours of water gap while the vent fans ran: the water-removal proxy, higher is better",
            "idleGapH": "hours charging, vent fans off, gap between fan_off_gap and fan_on_gap",
            "idleHeatH": "hours charging, vent fans off, gap >= fan_on_gap but too little heat (hot_on_dt / out_close_dt)",
            "ventOnBatAh": "Ah the battery gave while the vent fans ran",
        },
        "days": out_days,
    }, sys.stdout, indent=1)


if __name__ == "__main__":
    main()
