"""Reads the CSV files of the controller, for the tools in this directory."""

import csv
import json
import sys

import numpy as np


def load(path):
    """Columns by name. Values that were not available are NaN."""
    try:
        with open(path, newline="") as file:
            header, *rows = csv.reader(file)
        data = np.array([[float(x) if x else np.nan for x in row] for row in rows], dtype=float)
    except (OSError, ValueError) as error:
        sys.exit(f"{path}: {error}")
    if header[0] != "t_s" or data.ndim != 2 or data.shape[1] != len(header):
        sys.exit(f"{path}: not a log of the controller")
    return dict(zip(header, data.T))


def load_meta(path):
    """The JSON file next to the CSV file (start time, parameters), None if there is none."""
    try:
        return json.loads(path.with_suffix(".json").read_text())
    except FileNotFoundError:
        return None
    except (OSError, ValueError) as error:
        sys.exit(f"{path.with_suffix('.json')}: {error}")
