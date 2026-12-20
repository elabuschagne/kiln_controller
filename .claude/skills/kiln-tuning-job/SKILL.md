---
name: kiln-tuning-job
description: The unattended daily kiln evaluation that tunes settings and keeps the "Kiln tuning log" doc. Use when changing a tuned setting by hand, looking at or fixing the daily job or its log, pausing or re-enabling it, changing what it may tune, or when the user asks about convergence, the tuning log or this morning's run.
---

# Daily tuning job

Each morning at 08:10 an unattended Claude run judges the kiln's previous
day, may change up to two settings, and logs it. The user asked for it on
2026-12-18 to see whether settings converge, and on mains asked Claude to
keep a daily eye on it and fine-tune as it sees fit.

## Parts (all in `tuning/`, branch `elabuschagne/kiln-mains`)

| File | Role |
|---|---|
| `daily_eval.md` | The procedure and rules the run follows. Edit this to change its behaviour. |
| `run_daily.ps1` | Runs `claude -p` with only: Read, Edit of `tuning/days.jsonl`, `python tuning/analyze.py`, `python tuning/apply.py:*`, and the Claude Docs tools. Output to `tuning/runs/<date>.log` (gitignored). |
| `analyze.py` | Metrics per local day from the board's history, log, status and params (also used by `kiln-status`). |
| `apply.py` | The only way the job changes a setting: allowed names and ranges in `LIMITS`, one step per change, at most 2 changes a day, 3 days between changes to one setting; reads the value back and appends to `history.jsonl`. `--check` tests without changing. |
| `history.jsonl` | Every change, the source of truth (date, time, p, from, to, why). |
| `days.jsonl` | One evaluation per judged day. If yesterday is already there, the run only checks the doc and stops. |

- Windows Task Scheduler task **"Kiln daily evaluation"**, daily 08:10, runs
  when available after a missed start, 30 min limit. The PC must be on and
  the user logged in. Pause: `schtasks /Change /TN "Kiln daily evaluation"
  /DISABLE` (`/ENABLE` to resume).
- It runs on this PC because the kiln is LAN-only (cloud schedules can't
  reach it) and headless runs get only claude.ai connectors (Claude Docs
  works; the artifacts connector does not).

## The log

Claude Doc **"Kiln tuning log"**: https://claude.ai/artifact/KKMKnBF1PxBadXWZ3anuRN
(doc id `945468a1-43c6-4dc3-9743-2b609a0466ad`, Status dropdown enum
`c9339a44-f9f8`: 0 Testing, 1 Steady, 2 Converged, 3 Oscillating). Sections:
How it works, Where the settings stand, Daily evaluations (mains), Daily
evaluations (solar, history). Made 2026-12-20 under the current claude.ai
account; an earlier log under a previous account became unreachable after a
sign-in change. If a run reports "access refused" to the doc, the signed-in
account changed again: the doc must be shared with it, or a new one made and
the ids above and in `daily_eval.md` updated.

## Mains rules in force (from 2026-12-19)

- Tunable: `wet_stop_gap`, `cold_stop_dt`, `fan_off_gap`, `fan_min_run`,
  `fan_min_rest` (ranges in `apply.py`).
- Goal order: fewer kiln hours at 85 % RH or more, then water removed (the
  drying signal: kiln water over hotbox water while venting), then no
  flapping.
- No changes on runs before 2026-12-22 (airflow settling).
- `cold_stop_dt` and `fan_off_gap` stay put until the user decides how to
  weigh pile heat against humidity; the run reports that trade-off daily.
- Never: `fan_auto`, `mix_auto`, firmware, `/api/cmd` directly, source edits,
  the bench board, sharing.

## When you change a tuned setting by hand

Append it to `tuning/history.jsonl` (`{"date","time","p","from","to","why"}`,
why starting "by hand:") and note it in the doc, so the job's spacing rule
and convergence tracking stay right. Commit `tuning/` changes on
`elabuschagne/kiln-mains`; the job itself never commits.
