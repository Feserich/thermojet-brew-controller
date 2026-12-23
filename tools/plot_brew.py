#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["matplotlib>=3.8"]
# ///
"""Plot brew logs, and print the values for the table in docs/measurements.md.

    tools/plot_brew.py logs/brew-12-*.csv           # writes a PNG file next to each log
    tools/plot_brew.py --show logs/brew-12-*.csv    # opens a window instead
"""

import argparse
from pathlib import Path

import matplotlib
import numpy as np

import sage_log

# Colours of the web UI (style.css), one per signal.
NTC1, PROBE, HEATER, PUMP, FLOW = "#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac"
TEXT, GRID = "#666666", "#e4e4e4"


def available(log, name):
    return name in log and np.isfinite(log[name]).any()


def panels(log):
    """Title and lines (label, values, colour) of every panel that has data. One unit per panel."""
    def line(label, name, colour, factor=1):
        return [(label, log[name] * factor, colour)] if available(log, name) else []

    if available(log, "flow_ml_s"):
        flow = ("Flow (ml/s)", line("Flow", "flow_ml_s", FLOW))
    else:
        flow = ("Flow (pulses/s)", line("Flow", "flow_hz", FLOW))
    # The puck temperature is the calibrated NTC1.
    ntc1 = line("Puck, from NTC1", "puck_c", NTC1) or line("NTC1", "ntc1_c", NTC1)
    result = [
        ("Temperature (°C)", ntc1 + line("Probe", "probe_c", PROBE)),
        ("Power (%)", line("Heater, 1 s", "heater_duty_1s", HEATER, 100) + line("Pump", "pump_power", PUMP, 100)),
        flow,
        ("E-FAST duty (%)", line("E-FAST duty", "ef1_duty", TEXT, 100)),
    ]
    return [(title, lines) for title, lines in result if lines]


def draw(log, title):
    import matplotlib.pyplot as plt

    shown = panels(log)
    figure, axes = plt.subplots(max(len(shown), 1), 1, sharex=True, squeeze=False, layout="constrained",
                                figsize=(10, 1 + 2.1 * max(len(shown), 1)))
    figure.suptitle(title, x=0.01, ha="left", fontsize=11)
    time = log["t_s"]
    brew = time[log["sol1"] == 1]
    for axis, (name, lines) in zip(axes[:, 0], shown):
        if brew.size:
            axis.axvspan(brew[0], brew[-1], color=GRID, alpha=0.4, linewidth=0)
        for label, values, colour in lines:
            axis.plot(time, values, color=colour, linewidth=1.8, label=label)
        axis.set_title(name, loc="left", fontsize=10)
        axis.grid(color=GRID, linewidth=0.8)
        axis.set_axisbelow(True)
        axis.tick_params(colors=TEXT, length=0)
        axis.spines[:].set_visible(False)
        axis.margins(x=0)
        if name == "Power (%)":
            axis.set_ylim(-3, 103)
        if len(lines) > 1:
            axis.legend(loc="lower right", bbox_to_anchor=(1, 1), ncols=len(lines), frameon=False, fontsize=9,
                        borderaxespad=0.1)
    axes[-1, 0].set_xlabel("Time since the start of the brew (s), brew shaded" if brew.size else "Time (s)",
                           color=TEXT)
    return figure


def summary(log):
    """Values during the brew."""
    brew = log["sol1"] == 1
    if not brew.any():
        return "no brew"
    time = log["t_s"][brew]
    parts = [f"brew {time[-1] - time[0]:.1f} s"]
    for label, name in (("probe", "probe_c"), ("NTC1", "ntc1_c"), ("puck", "puck_c")):
        if available(log, name) and np.isfinite(values := log[name][brew]).any():
            parts.append(f"{label} {np.nanmin(values):.1f} to {np.nanmax(values):.1f} °C")
    pulses = log["flow_pulses"][brew]
    parts.append(f"{pulses[-1] - pulses[0]:.0f} pulses")
    return ", ".join(parts)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", type=Path, nargs="+", help="CSV files")
    parser.add_argument("--show", action="store_true", help="open a window instead of writing PNG files")
    args = parser.parse_args()
    if not args.show:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    for file in args.files:
        log = sage_log.load(file)
        print(f"{file.name}: {summary(log)}")
        figure = draw(log, file.stem)
        if not args.show:
            figure.savefig(file.with_suffix(".png"), dpi=130)
            plt.close(figure)
            print(f"  {file.with_suffix('.png')}")
    if args.show:
        plt.show()


if __name__ == "__main__":
    main()
