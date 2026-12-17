#!/usr/bin/env python3
"""Voltage-to-% table for the battery icon (T011), from a T026 discharge log.

Usage: battery_pct_table.py <log.csv from battery_log.py>

Takes the last discharge run in the log (the one that ends with the box dying), and:
  - 0% = the last sample before the box died. That is the very end, after the power sink
    switched off at the 3.00 V cutoff and the box ran on its own idle draw.
  - 100% = the pack just off the charger (Vbat and VSYS of the last charging sample, with
    VSYS taken from the first no-load sample after unplugging when there is one).
  - % = charge left, not time left. The sink phase and the idle phase draw very different
    currents, so time is weighted by an assumed current for each (I_SINK, I_IDLE below).
    These are estimates: the sink current was never measured (Q29).
  - Sink-phase voltages are under load; the box itself draws far less. Each sink sample is
    raised by the load drop, interpolated over the run from the drop at the start (no load
    vs first loaded samples) to the drop at the cutoff (rebound when the sink switched off).
    Without this the table would not even be monotonic across the cutoff.
Prints the table as C++ rows {pct, vbat_mv, vsys_mv}.
"""
import csv
import statistics as st
import sys

I_SINK = 200.0  # mA, estimate: 6 x 100 ohm on 3V3 plus both cores busy
I_IDLE = 25.0   # mA, estimate: the battery page open, load off (ui-spec awake draw)


def main(path):
    rows = list(csv.DictReader(open(path)))
    end = len(rows) - 1
    while end > 0 and rows[end]["state"] != "discharging":
        end -= 1  # skip the plug-in row(s) after the box died
    start = end
    while start > 0 and rows[start - 1]["state"] == "discharging":
        start -= 1
    full = rows[start - 1]  # last charging sample: the pack at full
    seg = [r for r in rows[start:end + 1] if float(r["run_hours"]) >= 0.1]  # boot jitter
    cut = next(k for k, r in enumerate(seg) if int(r["flags"]) & 64)
    t = [float(r["run_hours"]) for r in seg]
    tc = t[cut]

    vb_full, vs_full = int(full["vbat_mv"]), 4259  # VSYS at full, no load (T026, 2026-12-10)
    head = seg[:15]
    db_top = vb_full - st.median(int(r["vbat_mv"]) for r in head)
    ds_top = vs_full - st.median(int(r["vsys_mv"]) for r in head)
    db_bot = int(seg[cut + 1]["vbat_mv"]) - int(seg[cut - 1]["vbat_mv"])
    ds_bot = int(seg[cut + 1]["vsys_mv"]) - int(seg[cut - 1]["vsys_mv"])

    q_sink = tc * I_SINK
    q_all = q_sink + (t[-1] - tc) * I_IDLE
    pts = []
    for k, r in enumerate(seg):
        used = t[k] * I_SINK if k < cut else q_sink + (t[k] - tc) * I_IDLE
        vb, vs = int(r["vbat_mv"]), int(r["vsys_mv"])
        if k < cut:
            f = t[k] / tc
            vb += db_top + (db_bot - db_top) * f
            vs += ds_top + (ds_bot - ds_top) * f
        pts.append((100 * (1 - used / q_all), vb, vs))

    def smooth(i, k):
        return st.median(p[i] for p in pts[max(0, k - 5):k + 6])

    table = [(100, vb_full, vs_full)]
    for pct in range(95, 0, -5):
        k = min(range(len(pts)), key=lambda k: abs(pts[k][0] - pct))
        vb = min(round(smooth(1, k)), table[-1][1])
        vs = min(round(smooth(2, k)), table[-1][2])
        table.append((pct, vb, vs))
    table.append((0, int(seg[-1]["vbat_mv"]), int(seg[-1]["vsys_mv"])))

    print(f"// sink {tc:.2f} h at ~{I_SINK:.0f} mA, then idle {t[-1] - tc:.2f} h at ~{I_IDLE:.0f} mA "
          f"(idle = {100 * (q_all - q_sink) / q_all:.1f}% of the charge)")
    print(f"// load drop added to sink samples: Vbat {db_top:.0f} -> {db_bot} mV, VSYS {ds_top:.0f} -> {ds_bot} mV")
    for pct, vb, vs in table:
        print(f"  {{{pct}, {vb}, {vs}}},")


if __name__ == "__main__":
    main(sys.argv[1])
