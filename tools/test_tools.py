#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["matplotlib>=3.8"]
# ///
"""Tests of the calibration and of the plots with synthetic logs: tools/test_tools.py"""

import contextlib
import io
import json
import tempfile
import unittest
from argparse import Namespace
from pathlib import Path

import matplotlib
import numpy as np

import cal_ntc
import plot_brew
import sage_log

matplotlib.use("Agg")
OFFSET, SLOPE = -3.0, 0.1


def write_log(path, time, ntc1, probe, beta=3884):
    """A log in which SOL1 is on from 0 to 30 s. NaN becomes an empty cell."""
    with open(path, "w") as file:
        file.write("t_s,flow_pulses,flow_hz,flow_ml_s,pump_power,heater_duty_1s,ntc1_c,puck_c,probe_c,ef1_duty,sol1\n")
        for i, (t, a, b) in enumerate(zip(time, ntc1, probe)):
            cells = ["" if np.isnan(x) else f"{x:.3f}" for x in (a, b)]
            file.write(f"{t:.3f},{i},5.0,,0.8,0.5,{cells[0]},,{cells[1]},0.4,{int(0 <= t <= 30)}\n")
    path.with_suffix(".json").write_text(json.dumps({"params": {"cal": {"ntc1_beta_k": beta, "ntc1_r25_ohm": 48600}}}))


def staircase():
    """Three steady minutes with ramps in between, and the probe missing at the end."""
    time = np.arange(-1000, 0, 0.5)
    ntc1 = np.interp(time, [-1000, -900, -800, -700, -600, -500, -400, 0], [20, 86, 86, 93, 93, 100, 100, 100])
    probe = ntc1 + OFFSET + SLOPE * (ntc1 - 93)
    noise = np.random.default_rng(1).normal(0, 0.05, (2, len(time)))
    probe[time > -300] = np.nan
    return time, ntc1 + noise[0], probe + noise[1]


class Tools(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.file = Path(directory.name) / "log.csv"

    def calibrate(self, files=(), window=None, **kwargs):
        args = Namespace(files=list(files), window=window, steady=10, max_slope=0.05, quadratic=False, apply=False)
        vars(args).update(kwargs)
        with contextlib.redirect_stdout(io.StringIO()) as output:
            return cal_ntc.calibrate_map(args), output.getvalue()

    def test_probe(self):
        # Two readings that a wrong model makes of the resistances of a known NTC
        def reading(true):
            r = cal_ntc.resistance(true, 3950, 47000)
            return 1 / (1 / cal_ntc.T25 + np.log(r / 48600) / 3884) - cal_ntc.KELVIN
        beta, r25 = cal_ntc.fit_probe([(reading(0), 0), (reading(98.4), 98.4)], 3884, 48600)
        self.assertAlmostEqual(beta, 3950, places=3)
        self.assertAlmostEqual(r25, 47000, places=1)

    def test_map_from_steady_sections(self):
        write_log(self.file, *staircase())
        result, output = self.calibrate([self.file])
        self.assertIn("3 points", output)
        self.assertAlmostEqual(result["ntc1_map_offset"], OFFSET, delta=0.05)
        self.assertAlmostEqual(result["ntc1_map_slope"], SLOPE, delta=0.01)
        self.assertEqual(result["ntc1_map_curve"], 0)

    def test_map_from_a_window(self):
        write_log(self.file, *staircase())
        result, _ = self.calibrate(window=[(self.file, -690, -610)])
        self.assertAlmostEqual(result["ntc1_map_offset"], OFFSET, delta=0.05)
        self.assertEqual(result["ntc1_map_slope"], 0)
        with self.assertRaises(SystemExit):  # the probe is missing there
            self.calibrate(window=[(self.file, -200, -100)])

    def test_quadratic_map(self):
        points = [(t, float(cal_ntc.corrected(t, -2, 0.1, 0.005))) for t in (85, 93, 100)]
        np.testing.assert_allclose(cal_ntc.fit_map(points, quadratic=True), (-2, 0.1, 0.005), atol=1e-9)
        with self.assertRaises(SystemExit):
            cal_ntc.fit_map(points[1:], quadratic=True)

    def test_logs_with_different_models_are_refused(self):
        other = self.file.with_name("other.csv")
        write_log(self.file, *staircase())
        write_log(other, *staircase(), beta=3900)
        with self.assertRaisesRegex(SystemExit, "ntc1_beta_k"):
            self.calibrate([self.file, other])

    def test_plot(self):
        time = np.arange(-200, 1200) / 20
        write_log(self.file, time, 93 - time / 10, np.where(time < 50, 95 - time / 5, np.nan))
        log = sage_log.load(self.file)
        titles = [title for title, _ in plot_brew.panels(log)]
        self.assertEqual(titles, ["Temperature (°C)", "Power (%)", "Flow (pulses/s)", "E-FAST duty (%)"])
        self.assertIn("brew 30.0 s, probe 89.0 to 95.0 °C, NTC1 90.0 to 93.0 °C, 600 pulses", plot_brew.summary(log))
        plot_brew.draw(log, "test").savefig(self.file.with_suffix(".png"))

    def test_other_files_are_refused(self):
        for text in ("", "a,b\n1,2\n", "t_s,x\n1\n"):
            self.file.write_text(text)
            with self.assertRaises(SystemExit):
                sage_log.load(self.file)


if __name__ == "__main__":
    unittest.main()
