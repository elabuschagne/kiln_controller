"""Daily kiln metrics for the tuning job.

Reads the kiln's 3-day history (10-minute rows), its saved log, status and
parameters, and prints one JSON object: the current tuned settings and, for
each complete local day in the history (plus today so far), the numbers the
daily evaluation judges by.

    python tuning/analyze.py            # kiln.local
    python tuning/analyze.py --host kiln-bench.local

History row layout (API.md): outside t, rh, kiln t, rh, hotbox t, rh,
bus V, left %, right %, mix %, A (negative = drawn). On the mains build the
battery columns read the 12 V supply bus.
"""
import argparse
import datetime as dt
import json
import math
import re
import sys
import urllib.request

# Mains build (0.37.x-mains): the settings the daily job tunes.
TUNED = ["wet_stop_gap", "cold_stop_dt", "fan_off_gap", "fan_min_run", "fan_min_rest"]
HOTBOX_WET = 0.4  # g/m3 over the drier of outside and kiln air counts as a wet hotbox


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

    for i, r in enumerate(rows):
        if r[0] is None or r[2] is None:
            continue
        ts = end - (len(rows) - 1 - i) * hist["interval"]
        d = days.setdefault(day_of(ts), dict(
            rows=0, ventH=0.0, mixH=0.0, ventGapH=0.0, ventWetGapH=0.0, idleDryH=0.0,
            rh80H=0.0, rh85H=0.0, rh90H=0.0, hotWetH=0.0, gaps=[], kilnG=[], kilnRH=[], outT=[], kilnT=[],
            outRH=[], hotLead=[], hotLeadVent=[], hotExtraVent=[], woodGapVent=[], busV=[], busVFans=[], amps=[]))
        vent = max(r[7] or 0, r[8] or 0)
        kg, og = water(r[2], r[3]), water(r[0], r[1])
        gap = kg - og
        d["rows"] += 1
        if vent > 0:
            d["ventH"] += step_h
            d["ventGapH"] += max(gap, 0) * step_h
            d["ventWetGapH"] += max(-gap, 0) * step_h
        elif gap > 0:
            d["idleDryH"] += step_h
        if (r[9] or 0) > 0:
            d["mixH"] += step_h
        for lim, k in ((80, "rh80H"), (85, "rh85H"), (90, "rh90H")):
            if r[3] >= lim:
                d[k] += step_h
        if r[4] is not None and r[5] is not None:
            d["hotLead"].append(r[4] - r[2])
            if vent > 0:
                d["hotLeadVent"].append(r[4] - r[2])
                d["hotExtraVent"].append(water(r[4], r[5]) - og)
                d["woodGapVent"].append(kg - water(r[4], r[5]))
            if water(r[4], r[5]) - min(kg, og) >= HOTBOX_WET:
                d["hotWetH"] += step_h
        if r[6] is not None:
            d["busV"].append(r[6])
            if vent > 0 and (r[9] or 0) > 0:
                d["busVFans"].append(r[6])
        if r[10] is not None:
            d["amps"].append(-r[10])
        d["gaps"].append(gap)
        d["kilnG"].append(kg)
        d["kilnRH"].append(r[3])
        d["outRH"].append(r[1])
        d["outT"].append(r[0])
        d["kilnT"].append(r[2])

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
            "ventH": round(d["ventH"], 1), "mixH": round(d["mixH"], 1),
            "ventGapH": round(d["ventGapH"], 2), "ventWetGapH": round(d["ventWetGapH"], 2),
            "idleDryH": round(d["idleDryH"], 1),
            "rh80H": round(d["rh80H"], 1), "rh85H": round(d["rh85H"], 1), "rh90H": round(d["rh90H"], 1),
            "hotWetH": round(d["hotWetH"], 1),
            "gapAvg": avg("gaps"), "kilnG": avg("kilnG"),
            "kilnGFirst": round(d["kilnG"][0], 2) if d["kilnG"] else None,
            "kilnGLast": round(d["kilnG"][-1], 2) if d["kilnG"] else None,
            "kilnRH": avg("kilnRH"), "outRH": avg("outRH"), "kilnT": avg("kilnT"), "outT": avg("outT"),
            "kilnTMin": min(d["kilnT"]) if d["kilnT"] else None,
            "kilnTMax": max(d["kilnT"]) if d["kilnT"] else None,
            "kilnOverOutT": round(sum(k - o for k, o in zip(d["kilnT"], d["outT"])) / len(d["kilnT"]), 2) if d["kilnT"] else None,
            "kilnTFirst": d["kilnT"][0] if d["kilnT"] else None, "kilnTLast": d["kilnT"][-1] if d["kilnT"] else None,
            "hotLeadAvg": avg("hotLead"), "hotLeadVentAvg": avg("hotLeadVent"),
            "hotExtraVentAvg": avg("hotExtraVent"), "woodGapVentAvg": avg("woodGapVent"),
            "woodGapVentH": round(sum(max(g, 0) for g in d["woodGapVent"]) * step_h, 2), "busVMin": min(d["busV"]) if d["busV"] else None,
            "busVAllFans": avg("busVFans"), "ampsAvg": avg("amps"),
            "events": d.get("events", {}),
        })

    json.dump({
        "now": dt.datetime.now().isoformat(timespec="minutes"),
        "fw": status.get("fw"),
        "battery": status.get("battery"),
        "control": {k: status["control"].get(k) for k in ("auto", "want", "why", "waterGap", "heatDt")},
        "tuned": {k: params.get(k) for k in TUNED},
        "notes": {
            "ventGapH": "g/m3 x hours of water gap (kiln over outside) while the vent fans ran: water removed, higher is better",
            "ventWetGapH": "g/m3 x hours the vent fans ran while the outside air was wetter than the kiln: water added",
            "idleDryH": "hours the vent fans were off while the outside air was drier than the kiln: drying missed",
            "rh85H": "hours the kiln air was at 85 % RH or more (mould risk); rh80H, rh90H likewise",
            "hotWetH": "hours the hotbox air held 0.4 g/m3 more water than the drier of outside and kiln air",
            "kilnGFirst/kilnGLast": "kiln water content at the day's first and last reading, g/m3",
            "busV": "the INA226 now reads the 12 V mains bus, not a battery; busVAllFans is the average with every fan on",
            "ampsAvg": "average current drawn from the supply",
            "kilnOverOutT": "average kiln temperature over outside, C; kilnTFirst/kilnTLast show the pile's temperature trend",
            "hotLeadVentAvg": "hotbox over kiln while venting, C: the hotbox is the heater, as its air is what flows into the kiln",
            "woodGapVentAvg": "kiln water over hotbox water while venting, g/m3: the hotbox air is what flows in, so this is the water the wood gives off; the direct drying signal. woodGapVentH = that x hours (only positive gaps)",
            "hotExtraVentAvg": "hotbox water over outside water while venting, g/m3: condensate drying out of the hotbox; near 0 once it is dry",
        },
        "days": out_days,
    }, sys.stdout, indent=1)


if __name__ == "__main__":
    main()
