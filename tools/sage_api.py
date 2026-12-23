"""REST API of the controller, for the tools in this directory. Standard library only."""

import http.client
import json
import os
import sys


def request(host, method, path, body=None, token=None, timeout=30):
    """The body of the answer, decoded if it is JSON. Ends the program if the device refuses."""
    connection = http.client.HTTPConnection(host, timeout=timeout)
    try:
        headers = {"Authorization": f"Bearer {token}"} if token else {}
        connection.request(method, path, body, headers)
        response = connection.getresponse()
        data = response.read()
    finally:
        connection.close()
    if data and response.getheader("Content-Type") == "application/json":
        data = json.loads(data)
    if response.status >= 400:
        message = data.get("error", "") if isinstance(data, dict) else ""
        sys.exit(f"{method} {path}: {response.status} {message}")
    return None if data == b"" else data


def add_arguments(parser, token=False):
    parser.add_argument("--host", default="sage-ctl.local", help="name or address (default: %(default)s)")
    if token:
        parser.add_argument("--token", default=os.environ.get("SAGE_TOKEN"), help="default: $SAGE_TOKEN")
