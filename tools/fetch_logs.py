#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# ///
"""Download the brew logs that are not in the directory yet.

    tools/fetch_logs.py              # all new logs to logs/
    tools/fetch_logs.py 12 13        # only these
    tools/fetch_logs.py --idle       # the last 30 minutes, for example for cal_ntc.py
    tools/fetch_logs.py --raw        # record all input signals for 2 seconds: every edge, 1 kHz analog

Every log is a CSV file and a JSON file with the start time, firmware version and parameters.
"""

import argparse
import http.client
import json
import sys
import time
from pathlib import Path

import sage_api

LOGS = Path(__file__).resolve().parent.parent / "logs"


def write(path, data):
    """The file appears only when it is complete."""
    part = path.with_name(path.name + ".part")
    part.write_bytes(data)
    part.replace(path)


def stamp(unix):
    return time.strftime("%Y-%m-%d-%H%M", time.localtime(unix))


def file_name(log):
    """The same name as in the web UI."""
    return f"brew-{log['id']}" + (f"-{stamp(log['start_unix'])}" if log["start_unix"] else "")


def fetch(host, ids, directory):
    logs = sage_api.request(host, "GET", "/api/logs")
    if missing := set(ids) - {log["id"] for log in logs}:
        sys.exit(f"no log {', '.join(map(str, sorted(missing)))} on the device")
    new = 0
    for log in sorted(logs, key=lambda log: log["id"]):
        if ids and log["id"] not in ids:
            continue
        file = directory / f"{file_name(log)}.csv"
        if file.exists():
            continue
        meta = sage_api.request(host, "GET", f"/api/logs/{log['id']}.json")
        data = sage_api.request(host, "GET", f"/api/logs/{log['id']}.csv")
        # The CSV file last: it marks the log as downloaded.
        write(file.with_suffix(".json"), (json.dumps(meta, indent=2) + "\n").encode())
        write(file, data)
        print(f"{file}: brew of {log['brew_s']:.1f} s")
        new += 1
    print(f"{new} new, {len(logs)} on the device")


def fetch_idle(host, directory):
    file = directory / f"idle-{time.strftime('%Y-%m-%d-%H%M%S')}.csv"
    params = sage_api.request(host, "GET", "/api/params")
    data = sage_api.request(host, "GET", "/api/idle.csv")
    write(file.with_suffix(".json"), (json.dumps({"params": params}, indent=2) + "\n").encode())
    write(file, data)
    print(file)


def fetch_raw(host, directory):
    file = directory / f"raw-{time.strftime('%Y-%m-%d-%H%M%S')}.csv"
    write(file, sage_api.request(host, "GET", "/api/raw.csv"))
    print(file)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("ids", type=int, nargs="*", metavar="id", help="default: all")
    parser.add_argument("--idle", action="store_true", help="the last 30 minutes instead of the brew logs")
    parser.add_argument("--raw", action="store_true", help="record the input signals for 2 seconds instead")
    parser.add_argument("--dir", type=Path, default=LOGS, help="default: %(default)s")
    sage_api.add_arguments(parser)
    args = parser.parse_intermixed_args()
    if args.idle + args.raw + bool(args.ids) > 1:
        parser.error("use only one of ids, --idle and --raw")
    args.dir.mkdir(parents=True, exist_ok=True)
    try:
        if args.idle:
            fetch_idle(args.host, args.dir)
        elif args.raw:
            fetch_raw(args.host, args.dir)
        else:
            fetch(args.host, args.ids, args.dir)
    except (OSError, http.client.HTTPException) as error:
        sys.exit(f"{args.host}: {error}")


if __name__ == "__main__":
    main()
