#!/usr/bin/env python3
"""Run the firmware in QEMU and test the REST API, OTA and rollback, without a board.

    . <esp-idf>/export.sh                       # or the EIM activation script
    python $IDF_PATH/tools/idf_tools.py install qemu-xtensa   # once, needs libslirp
    src/test/qemu/run.py

Not covered: WiFi, ADC, captures, timing, octal PSRAM. $QEMU overrides the path of the emulator.
"""

import argparse
import http.client
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
OTA_TOOL = HERE.parents[2] / "tools" / "ota.py"
GOOD = HERE / "build"
BAD = HERE / "build-bad"  # crashes 10 s after boot
IMAGE = "sage_controller.bin"
TOKEN = "qemu-token"
CRASH_MESSAGE = "rollback test image, crashing"  # from main.cpp
BREW_PPML = 99  # see main/sensor_stubs.cpp

failures = 0


def check(name, ok, details=""):
    global failures
    failures += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {name}" + ("" if ok else f": {details}"), flush=True)


def tool(*command, cwd=None):
    result = subprocess.run(command, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if result.returncode != 0:
        sys.exit(f"{result.stdout[-4000:]}\nfailed: {' '.join(map(str, command))}")


def idf_python():
    env = os.environ.get("IDF_PYTHON_ENV_PATH")
    if not env or "IDF_PATH" not in os.environ:
        sys.exit("activate the ESP-IDF environment first")
    return Path(env) / "bin" / "python"


def find_qemu():
    name = "qemu-system-xtensa"
    if path := os.environ.get("QEMU") or shutil.which(name):
        return path
    tools = Path(os.environ.get("IDF_TOOLS_PATH", Path.home() / ".espressif"))
    for pattern in ("qemu-xtensa/*/qemu/bin", "tools/qemu-xtensa/*/qemu/bin"):
        if found := sorted(tools.glob(f"{pattern}/{name}")):
            return found[-1]
    sys.exit(f"{name} not found: python $IDF_PATH/tools/idf_tools.py install qemu-xtensa")


def build():
    idf = [idf_python(), Path(os.environ["IDF_PATH"]) / "tools" / "idf.py"]
    print("building", flush=True)
    tool(*idf, "build", cwd=HERE)
    tool(*idf, "-B", BAD, "-D", "ROLLBACK_TEST=1", "build", cwd=HERE)


class Device:
    """QEMU with a new flash image. Every restart of the firmware is a cold start of QEMU: after a
    warm one, an image crashes during startup if its partition has held a different one before. The
    same image works after a cold start, so this looks like stale state in the emulator."""

    def __init__(self, directory):
        self.serial = directory / "serial.log"
        flash = directory / "flash.bin"
        tool(idf_python(), "-m", "esptool", "--chip", "esp32s3", "merge_bin", "--fill-flash-size", "16MB",
             "-o", flash, "@flash_args", cwd=GOOD)
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            self.host = f"127.0.0.1:{s.getsockname()[1]}"
        self.command = [
            find_qemu(), "-no-reboot", "-M", "esp32s3", "-m", "8M", "-display", "none", "-monitor", "none",
            "-chardev", f"file,id=serial,path={self.serial},append=on", "-serial", "chardev:serial",
            "-drive", f"file={flash},if=mtd,format=raw",
            "-nic", f"user,model=open_eth,hostfwd=tcp:{self.host}-:80",
            "-global", "driver=timer.esp32s3.timg,property=wdt_disable,value=true",
        ]
        self.stopping = False
        self.lock = threading.Lock()
        self.process = subprocess.Popen(self.command)
        self.thread = threading.Thread(target=self.restart_after_exit)
        self.thread.start()

    def restart_after_exit(self):
        while self.process.wait() == 0:
            with self.lock:
                if self.stopping:
                    return
                self.process = subprocess.Popen(self.command)

    def stop(self):
        with self.lock:
            self.stopping = True
            self.process.terminate()
        self.thread.join()

    def request(self, method, path, body=None, token=TOKEN):
        """Status and body, decoded if it is JSON."""
        connection = http.client.HTTPConnection(self.host, timeout=30)
        try:
            headers = {"Authorization": f"Bearer {token}"} if token else {}
            if isinstance(body, dict):
                body = json.dumps(body)
            connection.request(method, path, body, headers)
            response = connection.getresponse()
            data = response.read()
        finally:
            connection.close()
        if response.getheader("Content-Type") == "application/json":
            data = json.loads(data)
        return response.status, data

    def wait_until(self, condition, timeout_s):
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            if not self.thread.is_alive():
                sys.exit("QEMU has failed")
            try:
                if condition():
                    return True
            except (OSError, http.client.HTTPException):
                pass
            time.sleep(0.5)
        return False

    def diag(self):
        return self.request("GET", "/api/diag")[1]

    def start_update(self, image):
        return subprocess.Popen([sys.executable, OTA_TOOL, "app", image, "--host", self.host, "--token", TOKEN],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    def expect(self, name, status, method, path, body=None, **kwargs):
        got = self.request(method, path, body, **kwargs)
        check(name, got[0] == status, f"expected {status}, got {got}")
        return got[1]


def params(ppml):
    return {"cal": {"flow_ppml": ppml}}


def test_api(device):
    status = device.expect("status", 200, "GET", "/api/status")
    check("status values", status["mode"] == "BYPASS" and status["probe_c"] == 93.25
          and status["ntc1_c"] is None, status)

    device.expect("params without token", 401, "PUT", "/api/params", params(2), token=None)
    device.expect("params with wrong token", 401, "PUT", "/api/params", params(2), token="qemu-tokeN")
    device.expect("params", 200, "PUT", "/api/params", params(2.1))
    device.expect("params out of range", 400, "PUT", "/api/params", {"cal": {"ntc1_beta_k": 0}})
    device.expect("params without body", 400, "PUT", "/api/params")
    stored = device.expect("params read back", 200, "GET", "/api/params")
    check("params values", stored["cal"]["flow_ppml"] == 2.1 and stored["cal"]["ntc1_beta_k"] == 3884, stored)

    device.expect("net without token", 401, "PUT", "/api/net", {"ssid": "x"}, token=None)
    device.expect("net", 204, "PUT", "/api/net", {"ssid": "home", "password": "12345678"})
    net = device.expect("net read back", 200, "GET", "/api/net")
    check("net without secrets", net == {"hostname": "sage-ctl", "ssid": "home", "token_needed": True}, net)

    for path in ("/", "/app.js", "/style.css", "/setup"):
        device.expect(f"page {path}", 200, "GET", path)
    for path in ("/nope.js", "/../nvs", "/.upload"):
        device.expect(f"no page {path}", 404, "GET", path)
    device.expect("www without token", 401, "PUT", "/api/www/t.txt", b"x", token=None)
    device.expect("www", 204, "PUT", "/api/www/t.txt", b"hello")
    check("www read back", device.request("GET", "/t.txt") == (200, b"hello"))
    device.expect("www bad name", 400, "PUT", "/api/www/../x", b"x")
    device.expect("www too large", 413, "PUT", "/api/www/big", bytes(600_000))


def test_refused_images(device):
    good = (GOOD / IMAGE).read_bytes()
    damaged = bytearray(good)
    damaged[len(good) // 2] ^= 1
    device.expect("ota without token", 401, "POST", "/api/ota", good, token=None)
    device.expect("ota of something else", 400, "POST", "/api/ota", bytes(100_000))
    device.expect("ota of a damaged image", 400, "POST", "/api/ota", bytes(damaged))
    device.expect("ota of a truncated image", 400, "POST", "/api/ota", good[:200_000])


def test_brew(device):
    def brewing():
        return device.request("GET", "/api/status")[1]["brewing"]

    device.expect("start a brew", 200, "PUT", "/api/params", params(BREW_PPML))
    check("brew runs", device.wait_until(brewing, 10))
    device.expect("params during a brew", 409, "PUT", "/api/params", params(3))
    device.expect("ota during a brew", 409, "POST", "/api/ota", (GOOD / IMAGE).read_bytes())
    check("brew ends", device.wait_until(lambda: not brewing(), 30))
    device.expect("params after a brew", 200, "PUT", "/api/params", params(2.1))


def test_update(device):
    before = device.diag()
    update = device.start_update(GOOD / IMAGE)
    pending = device.wait_until(lambda: device.diag()["image_state"] == "pending", 60)
    check("new image is pending", pending)
    if pending:
        device.expect("ota while pending", 409, "POST", "/api/ota", (GOOD / IMAGE).read_bytes())
    output = update.communicate()[0]
    check("ota.py reports the confirmation", update.returncode == 0 and "confirmed" in output, output)
    after = device.diag()
    check("new partition is valid", after["partition"] != before["partition"]
          and after["image_state"] == "valid", after)
    check("params survive the update", device.request("GET", "/api/params")[1]["cal"]["flow_ppml"] == 2.1)


def test_rollback(device):
    before = device.diag()
    update = device.start_update(BAD / IMAGE)
    output = update.communicate()[0]
    check("ota.py reports the rollback", update.returncode == 1 and "rolled back" in output, output)
    # Any other crash would cause a rollback too.
    crashes = device.serial.read_text(errors="replace").count(CRASH_MESSAGE)
    check("the image has run until its planned crash", crashes == 1, f"{crashes} times")
    after = device.diag()
    check("old partition runs again", after["partition"] == before["partition"]
          and after["image_state"] == "valid" and after["rejected_partition"] is not None, after)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--no-build", action="store_true", help="use the images of the last run")
    args = parser.parse_args()
    find_qemu()
    if not args.no_build:
        build()

    with tempfile.TemporaryDirectory(prefix="sage-qemu-") as directory:
        device = Device(Path(directory))
        try:
            if not device.wait_until(device.diag, 30):
                check("boot", False, "no answer")
            else:
                for test in (test_api, test_refused_images, test_brew, test_update, test_rollback):
                    test(device)
        except (OSError, http.client.HTTPException) as error:
            check("connection", False, error)
        finally:
            device.stop()
            if failures:
                log = HERE / "build" / "serial.log"
                shutil.copy(device.serial, log)
                print(f"serial log: {log}")
    print("all passed" if not failures else f"{failures} failed")
    return failures != 0


if __name__ == "__main__":
    sys.exit(main())
