#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy>=1.26"]
# ///
"""Calibrate the temperature inputs. Without --apply, the result is only printed.

1. Portafilter probe: its reading in ice water (0 °C) and in boiling water (100 °C at sea level,
   0.33 K less per 100 m). If the input saturates in ice water, use a warmer second point.

    tools/cal_ntc.py probe 0.6=0 97.5=98.4 --apply

2. NTC1 to puck temperature, from logs in which NTC1 and the probe are steady at 2 or 3
   temperatures between 85 and 100 °C (tools/fetch_logs.py --idle). Steady sections are found
   automatically, --window selects them by hand.

    tools/cal_ntc.py map logs/idle-*.csv --apply
    tools/cal_ntc.py map --window logs/brew-12.csv:20:28 --window logs/brew-13.csv:22:30
"""

import argparse
import http.client
import json
import math
import sys
from pathlib import Path

import numpy as np

import sage_api
import sage_log

KELVIN = 273.15
T25 = 298.15

# As in components/sigproc/include/ntc_map.hpp
REF_C, MIN_C, MAX_C = 93.0, 80.0, 105.0
MIN_SPAN_K = 3.0


# --- probe ---

def resistance(temp_c, beta, r25):
    return r25 * math.exp(beta * (1 / (temp_c + KELVIN) - 1 / T25))


def fit_probe(points, beta, r25):
    """New beta and R25 from two (reading, true temperature) pairs taken with the old ones."""
    (r1, t1), (r2, t2) = [(resistance(reading, beta, r25), 1 / (true + KELVIN)) for reading, true in points]
    if r1 == r2 or t1 == t2:
        sys.exit("the two points must have different temperatures")
    new_beta = math.log(r1 / r2) / (t1 - t2)
    return new_beta, r1 / math.exp(new_beta * (t1 - 1 / T25))


# --- NTC1 map ---

def steady_sections(log, window_s, max_slope):
    """Boolean masks of the sections in which both temperatures are steady for at least window_s."""
    time, ntc1, probe = log["t_s"], log["ntc1_c"], log["probe_c"]
    good = np.isfinite(ntc1) & np.isfinite(probe) & (ntc1 >= MIN_C) & (ntc1 <= MAX_C)
    steady = np.zeros(len(time), bool)
    first = 0
    for last in range(len(time)):
        while time[last] - time[first] > window_s:
            first += 1
        part = slice(first, last + 1)
        if time[last] - time[first] < 0.9 * window_s or not good[part].all():
            continue
        slopes = np.polyfit(time[part] - time[first], np.column_stack([ntc1[part], probe[part]]), 1)[0]
        if np.abs(slopes).max() <= max_slope:
            steady[part] = True
    edges = np.flatnonzero(np.diff(np.concatenate([[False], steady, [False]]).astype(int)))
    index = np.arange(len(time))
    return [(index >= a) & (index < b) for a, b in edges.reshape(-1, 2)]


def make_point(file, log, mask):
    values = log["ntc1_c"][mask], log["probe_c"][mask]
    if not mask.any() or not all(np.isfinite(v).any() for v in values):
        sys.exit(f"{file}: no values of NTC1 and the probe in this window")
    ntc1, probe = (float(np.nanmean(v)) for v in values)
    time = log["t_s"][mask]
    print(f"{file.name} {time[0]:.0f} to {time[-1]:.0f} s: NTC1 {ntc1:.2f} °C, probe {probe:.2f} °C, "
          f"difference {probe - ntc1:+.2f} K")
    return ntc1, probe


def fit_map(points, quadratic=False):
    """Offset, slope and curve of probe - NTC1 over x = NTC1 - REF_C."""
    ntc1, probe = np.array(points).T
    if np.ptp(ntc1) < MIN_SPAN_K:
        if quadratic:
            sys.exit(f"--quadratic needs points that are at least {MIN_SPAN_K:.0f} K apart")
        print(f"The points are less than {MIN_SPAN_K:.0f} K apart: only the offset is fitted.")
        order = 0
    else:
        order = 2 if quadratic else 1
    if len(points) <= order:
        sys.exit(f"--quadratic needs at least {order + 1} points")
    coefficients = np.polyfit(ntc1 - REF_C, probe - ntc1, order)[::-1]
    return tuple(float(x) for x in np.pad(coefficients, (0, 2 - order)))


def corrected(ntc1, offset, slope, curve):
    x = np.clip(ntc1, MIN_C, MAX_C) - REF_C
    return ntc1 + offset + slope * x + curve * x * x


def ntc1_model(params):
    return params["cal"]["ntc1_beta_k"], params["cal"]["ntc1_r25_ohm"]


def parse_window(text):
    try:
        file, start, end = text.rsplit(":", 2)
        return Path(file), float(start), float(end)
    except ValueError:
        raise argparse.ArgumentTypeError("expected FILE:START:END in seconds") from None


def calibrate_map(args):
    if not args.files and not args.window:
        sys.exit("no log files")
    points = []
    models = {}
    def note_model(file):
        if meta := sage_log.load_meta(file):
            models.setdefault(ntc1_model(meta["params"]), file)

    for file in args.files:
        log = sage_log.load(file)
        note_model(file)
        sections = steady_sections(log, args.steady, args.max_slope)
        if not sections:
            print(f"{file.name}: no steady section")
        points += [make_point(file, log, mask) for mask in sections]
    for file, start, end in args.window or []:
        log = sage_log.load(file)
        note_model(file)
        points.append(make_point(file, log, (log["t_s"] >= start) & (log["t_s"] <= end)))
    if not points:
        sys.exit("no points, select sections with --window")
    if args.apply:
        models.setdefault(ntc1_model(sage_api.request(args.host, "GET", "/api/params")), args.host)
    # The map corrects T_ntc, which depends on the beta model.
    if len(models) > 1:
        sys.exit("different ntc1_beta_k or ntc1_r25_ohm in: " + ", ".join(map(str, models.values())))

    result = fit_map(points, args.quadratic)
    ntc1, probe = np.array(points).T
    error = np.abs(corrected(ntc1, *result) - probe).max()
    print(f"{len(points)} points, largest remaining error {error:.2f} K")
    return dict(zip(("ntc1_map_offset", "ntc1_map_slope", "ntc1_map_curve"), result))


def parse_pair(text):
    try:
        reading, true = map(float, text.split("="))
        return reading, true
    except ValueError:
        raise argparse.ArgumentTypeError("expected READING=TRUE in °C") from None


def calibrate_probe(args):
    cal = sage_api.request(args.host, "GET", "/api/params")["cal"]
    beta, r25 = fit_probe(args.points, cal["probe_beta_k"], cal["probe_r25_ohm"])
    return {"probe_beta_k": beta, "probe_r25_ohm": r25}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(required=True)

    probe = commands.add_parser("probe", help="beta model of the portafilter probe")
    probe.add_argument("points", type=parse_pair, nargs=2, metavar="READING=TRUE", help="in °C")
    probe.set_defaults(calibrate=calibrate_probe)

    ntc_map = commands.add_parser("map", help="NTC1 to puck temperature")
    ntc_map.add_argument("files", type=Path, nargs="*", help="CSV files to search for steady sections")
    ntc_map.add_argument("--window", type=parse_window, action="append", metavar="FILE:START:END",
                         help="use this section, in seconds (t_s) of the file")
    ntc_map.add_argument("--steady", type=float, default=10, metavar="S",
                         help="shortest steady section (default: %(default)s)")
    ntc_map.add_argument("--max-slope", type=float, default=0.05, metavar="K/S",
                         help="largest change that counts as steady (default: %(default)s)")
    ntc_map.add_argument("--quadratic", action="store_true", help="instead of a line, needs 3 points")
    ntc_map.set_defaults(calibrate=calibrate_map)

    for command in (probe, ntc_map):
        command.add_argument("--apply", action="store_true", help="store the result on the device")
        sage_api.add_arguments(command, token=True)
    args = parser.parse_args()
    if args.apply and not args.token:
        parser.error("no API token, set SAGE_TOKEN")

    try:
        params = {"cal": {name: round(value, 6) for name, value in args.calibrate(args).items()}}
        print(json.dumps(params, indent=2))
        if args.apply:
            sage_api.request(args.host, "PUT", "/api/params", json.dumps(params), args.token)
            print("stored")
    except (OSError, http.client.HTTPException) as error:
        sys.exit(f"{args.host}: {error}")


if __name__ == "__main__":
    main()
