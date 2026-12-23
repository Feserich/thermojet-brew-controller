#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# ///
"""Update the controller over WiFi.

    export SAGE_TOKEN=...            # API token
    tools/ota.py app                 # firmware, waits until the new image is confirmed
    tools/ota.py www                 # web UI, the brew logs stay
"""

import argparse
import http.client
import json
import os
import sys
import time
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "src"
RESTART_TIMEOUT_S = 60
CONFIRM_TIMEOUT_S = 180


def request(host, method, path, body=None, token=None, timeout=30):
    connection = http.client.HTTPConnection(host, timeout=timeout)
    try:
        headers = {"Authorization": f"Bearer {token}"} if token else {}
        connection.request(method, path, body, headers)
        response = connection.getresponse()
        data = response.read()
    finally:
        connection.close()
    result = json.loads(data) if data else None
    if response.status >= 400:
        sys.exit(f"{method} {path}: {response.status} {(result or {}).get('error', '')}")
    return result


def diag(host):
    """None while the device does not answer."""
    try:
        return request(host, "GET", "/api/diag", timeout=3)
    except (OSError, http.client.HTTPException):
        return None


def update_app(host, token, image):
    before = request(host, "GET", "/api/diag")
    data = image.read_bytes()
    print(f"{image}: {len(data) / 1024:.0f} KB, replacing {before['version']} on {before['partition']}")
    start = time.monotonic()
    request(host, "POST", "/api/ota", data, token)
    print(f"uploaded in {time.monotonic() - start:.0f} s, waiting for the restart")

    # The old image may still answer for a moment. It is a rollback only if it has restarted.
    deadline = time.monotonic() + RESTART_TIMEOUT_S
    started = False
    while time.monotonic() < deadline:
        now = diag(host)
        if now and now["partition"] != before["partition"]:
            if not started:
                print(f"running {now['version']} on {now['partition']}, waiting for the confirmation")
                started = True
                deadline = time.monotonic() + CONFIRM_TIMEOUT_S
            if now["image_state"] == "valid":
                print("confirmed")
                return
        elif now and now["boot_id"] != before["boot_id"]:
            sys.exit(f"rolled back to {now['version']} on {now['partition']}")
        time.sleep(2)
    sys.exit("timeout: " + ("not confirmed" if started else "the device did not come back"))


def update_www(host, token, directory):
    for file in sorted(directory.iterdir()):
        if file.is_file() and not file.name.startswith("."):
            request(host, "PUT", f"/api/www/{file.name}", file.read_bytes(), token)
            print(f"{file.name}: {file.stat().st_size} bytes")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("what", choices=["app", "www"])
    parser.add_argument("path", type=Path, nargs="?", help="default: src/build/sage_controller.bin or src/web")
    parser.add_argument("--host", default="sage-ctl.local", help="name or address (default: %(default)s)")
    parser.add_argument("--token", default=os.environ.get("SAGE_TOKEN"), help="default: $SAGE_TOKEN")
    args = parser.parse_intermixed_args()  # path may follow the options
    if not args.token:
        parser.error("no API token, set SAGE_TOKEN")
    try:
        if args.what == "app":
            update_app(args.host, args.token, args.path or SRC / "build" / "sage_controller.bin")
        else:
            update_www(args.host, args.token, args.path or SRC / "web")
    except (OSError, http.client.HTTPException) as error:
        sys.exit(f"{args.host}: {error}")


if __name__ == "__main__":
    main()
