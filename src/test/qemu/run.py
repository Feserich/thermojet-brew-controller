#!/usr/bin/env python3
"""Run the firmware in QEMU and test the REST API, brew logs, OTA and rollback, without a board.

    . <esp-idf>/export.sh                       # or the EIM activation script
    python $IDF_PATH/tools/idf_tools.py install qemu-xtensa   # once, needs libslirp
    src/test/qemu/run.py

Not covered: WiFi, ADC, captures, timing, octal PSRAM. $QEMU overrides the path of the emulator.
"""

import argparse
import csv
import http.client
import io
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parents[2] / "tools"
GOOD = HERE / "build"
BAD = HERE / "build-bad"  # crashes 10 s after boot
IMAGE = "sage_controller.bin"
TOKEN = "qemu-token"
CRASH_MESSAGE = "rollback test image, crashing"  # from main.cpp
BREW_PPML = 99  # see main/sensor_stubs.cpp
BREW_S = 6
NTP_PORT = 10123  # see CMakeLists.txt
HOST = "10.0.2.2"  # this computer, seen from QEMU

# QEMU sometimes rejects an access to its own system timer ("Invalid access to non-RAM device ...
# esp.systimer" with -d guest_errors), and the firmware panics. This is rare in normal operation, but
# hits up to every second firmware update, so several attempts in a row can fail.
# Only this exception at a register of the timer (0x60023xxx) counts, every other crash is a failure.
EMULATOR_FAULT = re.compile(r"LoadStorePIFAddrError(?:(?!Guru Meditation).)*?EXCVADDR: 0x60023", re.DOTALL)
ATTEMPTS = 3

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
        return subprocess.Popen([sys.executable, TOOLS / "ota.py", "app", image, "--host", self.host, "--token", TOKEN],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    def expect(self, name, status, method, path, body=None, **kwargs):
        got = self.request(method, path, body, **kwargs)
        check(name, got[0] == status, f"expected {status}, got {got}")
        return got[1]


class NtpServer:
    """Answers every request with the time of this computer."""

    def __init__(self):
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.socket.bind(("127.0.0.1", NTP_PORT))
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            request, client = self.socket.recvfrom(1024)
            now = struct.pack(">II", int(time.time()) + 2_208_988_800, 0)  # NTP counts from 1900
            # Version 4, server, stratum 1; the client checks that its transmit time comes back.
            self.socket.sendto(b"\x24\x01\x00\x00" + bytes(12) + now + request[40:48] + now + now, client)


def params(ppml):
    return {"cal": {"flow_ppml": ppml}}


def test_api(device):
    status = device.expect("status", 200, "GET", "/api/status")
    check("status values", status["mode"] == "BYPASS" and status["probe_c"] == 93.25
          and status["ntc1_c"] == 90 and status["ef1_hz"] is None, status)

    check("status of the 50/60 signal", status["zc_mode"] == "square" and status["zc_raw_hz"] == 50, status)

    device.expect("params without token", 401, "PUT", "/api/params", params(2), token=None)
    device.expect("params with wrong token", 401, "PUT", "/api/params", params(2), token="qemu-tokeN")
    device.expect("params", 200, "PUT", "/api/params", params(2.1))
    device.expect("params out of range", 400, "PUT", "/api/params", {"cal": {"ntc1_beta_k": 0}})
    device.expect("params without body", 400, "PUT", "/api/params")
    stored = device.expect("params read back", 200, "GET", "/api/params")
    check("params values", stored["cal"]["flow_ppml"] == 2.1 and stored["cal"]["ntc1_beta_k"] == 3884, stored)

    device.expect("net without token", 401, "PUT", "/api/net", {"ssid": "x"}, token=None)
    device.expect("net", 204, "PUT", "/api/net", {"ssid": "home", "password": "12345678", "ntp_server": HOST})
    net = device.expect("net read back", 200, "GET", "/api/net")
    check("net without secrets", net == {"hostname": "sage-ctl", "ssid": "home", "ntp_server": HOST, "token_needed": True}, net)

    def clock_error():
        now = device.diag()["time_unix"]
        return None if now is None else abs(now - time.time())

    check("clock is set", device.wait_until(lambda: clock_error() is not None, 30))
    check("clock is right", (clock_error() or 0) < 3, clock_error())

    for path in ("/", "/app.js", "/live.js", "/cal.js", "/uPlot.iife.min.js", "/style.css", "/setup"):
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


def test_flow_calibration(device):
    """During a brew. The stub counts 50 pulses/s all the time."""
    check("calibration runs during a brew", device.request("GET", "/api/status")[1]["brewing"])
    device.expect("flowcal without token", 401, "POST", "/api/flowcal/start", token=None)
    device.expect("flowcal stop before start", 409, "POST", "/api/flowcal/stop", {"grams": 20})
    device.expect("flowcal start", 200, "POST", "/api/flowcal/start")
    device.expect("flowcal without pulses", 409, "POST", "/api/flowcal/stop", {"grams": 20})
    time.sleep(1.5)
    for body in (None, {"grams": 0}, {"grams": "20"}):
        device.expect(f"flowcal stop with {body}", 400, "POST", "/api/flowcal/stop", body)
    flow = device.expect("flowcal stop", 200, "POST", "/api/flowcal/stop", {"grams": 20})["flow"]
    ppml = flow["runs"][0]["pulses"] / 20
    check("flowcal result", 3 < ppml < 8 and abs(flow["proposal"]["cal"]["flow_ppml"] - ppml) < 1e-4
          and not flow["running"], flow)
    check("flowcal does not store anything",
          device.request("GET", "/api/params")[1]["cal"]["flow_ppml"] == BREW_PPML)
    flow = device.expect("flowcal remove", 200, "DELETE", "/api/flowcal/run")["flow"]
    check("flowcal is empty", flow["runs"] == [] and flow["proposal"] is None, flow)


def test_ntc_calibration(device):
    """The stub has NTC1 at 90 and the probe at 93.25 degC."""
    device.expect("ntc point without token", 401, "POST", "/api/cal/ntc_point", token=None)
    device.expect("ntc point with a bad value", 400, "POST", "/api/cal/ntc_point", {"probe_c": 300})
    ntc1 = device.expect("ntc point", 200, "POST", "/api/cal/ntc_point")["ntc1"]
    check("ntc proposal", ntc1["points"] == [{"ntc1_c": 90, "ntc1_spread_k": 0, "probe_c": 93.25}]
          and ntc1["proposal"]["cal"]["ntc1_map_offset"] == 3.25, ntc1)
    ntc1 = device.expect("ntc point by hand", 200, "POST", "/api/cal/ntc_point", {"probe_c": 92.25})["ntc1"]
    check("ntc proposal is the mean", ntc1["proposal"]["cal"]["ntc1_map_offset"] == 2.75, ntc1)
    device.expect("store the ntc proposal", 200, "PUT", "/api/params", ntc1["proposal"])
    stored = device.request("GET", "/api/params")[1]["cal"]
    check("ntc proposal is stored", stored["ntc1_map_offset"] == 2.75 and stored["flow_ppml"] == 2.1, stored)
    device.expect("ntc point far off", 200, "POST", "/api/cal/ntc_point", {"probe_c": 0})
    for _ in range(2):
        device.expect("ntc point remove", 200, "DELETE", "/api/cal/ntc_point")
    check("one ntc point is left", len(device.request("GET", "/api/cal")[1]["ntc1"]["points"]) == 1)


def test_brew(device):
    def brewing():
        return device.request("GET", "/api/status")[1]["brewing"]

    device.expect("start a brew", 200, "PUT", "/api/params", params(BREW_PPML))
    check("brew runs", device.wait_until(brewing, 10))
    device.expect("params during a brew", 409, "PUT", "/api/params", params(3))
    device.expect("delete during a brew", 409, "DELETE", "/api/logs/1")
    device.expect("ota during a brew", 409, "POST", "/api/ota", (GOOD / IMAGE).read_bytes())
    test_flow_calibration(device)
    check("brew ends", device.wait_until(lambda: not brewing(), 30))
    device.expect("params after a brew", 200, "PUT", "/api/params", params(2.1))
    refused = device.expect("ota before the log is stored", 409, "POST", "/api/ota", (GOOD / IMAGE).read_bytes())
    check("ota names the log as the reason", "log" in refused["error"], refused)


def csv_rows(data):
    return list(csv.DictReader(io.StringIO(data.decode())))


def test_log(device):
    """The log of the brew from test_brew."""
    stored = device.wait_until(lambda: device.request("GET", "/api/logs")[1], 60)
    check("log is stored", stored)
    if not stored:
        return
    logs = device.request("GET", "/api/logs")[1]
    check("log list", len(logs) == 1 and logs[0]["id"] == 1 and abs(logs[0]["brew_s"] - BREW_S) < 0.2, logs)
    age = time.time() - logs[0]["start_unix"]
    check("log has the start time", BREW_S + 30 <= age < BREW_S + 60, age)
    check("last log in the status", device.request("GET", "/api/status")[1]["last_log"] == 1)

    rows = csv_rows(device.expect("log csv", 200, "GET", "/api/logs/1.csv"))
    times = [float(r["t_s"]) for r in rows]
    check("csv length", len(rows) == logs[0]["samples"], len(rows))
    check("csv covers pre-roll and tail", -10.5 < times[0] < -9.5 and 35.5 < times[-1] < 36.5, (times[0], times[-1]))
    steps = [b - a for a, b in zip(times, times[1:])]
    check("csv is without gaps at 20 Hz", max(steps) < 0.1 and 0.045 < sum(steps) / len(steps) < 0.055,
          (max(steps), sum(steps) / len(steps)))
    brew = [t for t, r in zip(times, rows) if r["sol1"] == "1"]
    check("csv brew time", brew[0] == 0 and abs(brew[-1] - BREW_S) < 0.2
          and len(brew) == sum(0 <= t <= brew[-1] for t in times), (brew[0], brew[-1], len(brew)))
    check("csv values", all(r["probe_c"] == "93.250" and r["ntc1_c"] == "90.000" and r["ef1_hz"] == "" and r["mains_hz"] == "50.000"
                            for r in rows), rows[0])
    check("csv heater mask", all(int(r["stm32_mask"]) in (0b01010101 & (1 << int(r["halfwaves"])) - 1,
                                                         0b10101010 & (1 << int(r["halfwaves"])) - 1)
                                 for r in rows), rows[1])
    check("csv pump values", all(int(r["pump_mask"]) == (1 << int(r["halfwaves"])) - 1 and r["pump_power"] == "0.5000"
                                 for r in rows), rows[1])
    halfwaves = sum(int(r["halfwaves"]) for r in rows[1:])
    check("csv covers all half-waves", abs(halfwaves - (times[-1] - times[0]) * 100) <= 5, halfwaves)

    meta = device.expect("log parameters", 200, "GET", "/api/logs/1.json")
    check("log parameters are those of the brew", meta["params"]["cal"]["flow_ppml"] == BREW_PPML, meta["params"])
    check("start time with the parameters", meta["start_unix"] == logs[0]["start_unix"], meta["start_unix"])
    for path in ("/api/logs/2.csv", "/api/logs/1.txt", "/api/logs/1", "/api/logs/x.csv", "/api/logs/"):
        device.expect(f"no log {path}", 404, "GET", path)

    idle = [float(r["t_s"]) for r in csv_rows(device.expect("idle csv", 200, "GET", "/api/idle.csv"))]
    check("idle csv at 2 Hz", len(idle) > 80 and idle[-1] == 0
          and all(0.4 < b - a < 0.6 for a, b in zip(idle, idle[1:])), idle[-10:])


def test_raw(device):
    """No signals in the emulator: only the levels at the start."""
    rows = csv_rows(device.expect("raw csv", 200, "GET", "/api/raw.csv"))
    check("raw signals", [r["signal"] for r in rows] == ["zc", "pump", "heater", "ef1", "flow"]
          and all(r["t_ms"] == "0.000" and r["value"] in "01" for r in rows), rows[:10])
    free = [device.diag()["heap_free"]]
    for _ in range(3):
        device.request("GET", "/api/raw.csv")
        free.append(device.diag()["heap_free"])
    check("raw recording frees its memory", free[0] - free[-1] < 8192, free)


def test_fetch_logs(device):
    def fetch(*arguments):
        return subprocess.run([sys.executable, TOOLS / "fetch_logs.py", "--host", device.host, "--dir", directory,
                               *arguments], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    with tempfile.TemporaryDirectory(prefix="sage-logs-") as directory:
        first = fetch()
        check("fetch_logs.py", first.returncode == 0 and "1 new, 1 on" in first.stdout, first.stdout)
        files = sorted(Path(directory).iterdir())
        check("fetched files", [f.suffix for f in files] == [".csv", ".json"]
              and all(re.fullmatch(r"brew-1-\d{4}-\d\d-\d\d-\d{4}", f.stem) for f in files), files)
        if files:
            check("fetched log", files[0].read_bytes() == device.request("GET", "/api/logs/1.csv")[1])
        again = fetch()
        check("fetch_logs.py skips old logs", "0 new, 1 on" in again.stdout, again.stdout)
        check("fetch_logs.py unknown log", fetch("7").returncode == 1)
        idle = fetch("--idle")
        check("fetch_logs.py --idle", idle.returncode == 0 and len(list(Path(directory).glob("idle-*.csv"))) == 1,
              idle.stdout)
        raw = fetch("--raw")
        check("fetch_logs.py --raw", raw.returncode == 0 and len(list(Path(directory).glob("raw-*.csv"))) == 1,
              raw.stdout)


def receive(connection, count):
    data = b""
    while len(data) < count:
        part = connection.recv(count - len(data))
        if not part:
            raise OSError("connection closed")
        data += part
    return data


def test_live(device):
    fields = device.expect("fields", 200, "GET", "/api/fields")
    layout = struct.Struct("<" + "".join({"u8": "B", "u32": "I", "f32": "f"}[f["type"]] for f in fields))
    device.expect("plain request to the WebSocket", 400, "GET", "/ws")

    host, port = device.host.split(":")
    with socket.create_connection((host, int(port)), timeout=10) as connection:
        connection.sendall(f"GET /ws HTTP/1.1\r\nHost: {device.host}\r\nUpgrade: websocket\r\n"
                           "Connection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                           "Sec-WebSocket-Version: 13\r\n\r\n".encode())
        answer = b""
        while not answer.endswith(b"\r\n\r\n"):
            answer += receive(connection, 1)
        check("WebSocket handshake", answer.startswith(b"HTTP/1.1 101"), answer)
        start = time.monotonic()
        samples = []
        for _ in range(30):
            kind, length = receive(connection, 2)
            if (kind, length) != (0x82, layout.size):  # one binary frame
                check("WebSocket frame", False, (kind, length))
                return
            samples.append(dict(zip([f["name"] for f in fields], layout.unpack(receive(connection, length)))))
        duration = time.monotonic() - start
        check("live samples at 10 Hz", 2 < duration < 5, duration)
        times = [s["t_ms"] for s in samples]
        check("live samples are current", times == sorted(times) and 2000 < times[-1] - times[0] < 5000, times)
        check("live values", all(s["probe_c"] == 93.25 for s in samples), samples[0])
        # A message from the client must not disturb the server.
        connection.sendall(b"\x81\x82\x00\x00\x00\x00hi")
        receive(connection, 2 + layout.size)
    device.expect("status after the WebSocket", 200, "GET", "/api/status")


def test_delete_log(device):
    """After the updates: the log must have survived them."""
    device.expect("log after the updates", 200, "GET", "/api/logs/1.csv")
    device.expect("delete without token", 401, "DELETE", "/api/logs/1", token=None)
    device.expect("delete", 204, "DELETE", "/api/logs/1")
    device.expect("delete again", 404, "DELETE", "/api/logs/1")
    check("log list is empty", device.request("GET", "/api/logs") == (200, []))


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


def run_tests():
    """True if the result does not count because of an emulator fault."""
    global failures
    failures = 0
    with tempfile.TemporaryDirectory(prefix="sage-qemu-") as directory:
        device = Device(Path(directory))
        try:
            if not device.wait_until(device.diag, 30):
                check("boot", False, "no answer")
            else:
                for test in (test_api, test_refused_images, test_brew, test_ntc_calibration, test_live, test_log, test_raw,
                             test_fetch_logs, test_update, test_rollback, test_delete_log):
                    test(device)
        except (OSError, http.client.HTTPException) as error:
            check("connection", False, error)
        finally:
            device.stop()
            if failures:
                log = HERE / "build" / "serial.log"
                shutil.copy(device.serial, log)
                print(f"serial log: {log}")
        return failures > 0 and EMULATOR_FAULT.search(device.serial.read_text(errors="replace")) is not None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--no-build", action="store_true", help="use the images of the last run")
    args = parser.parse_args()
    find_qemu()
    if not args.no_build:
        build()

    NtpServer()
    for attempt in range(1, ATTEMPTS + 1):
        if not run_tests():
            break
        print(f"emulator fault in attempt {attempt} of {ATTEMPTS}, see EMULATOR_FAULT", flush=True)
    print("all passed" if not failures else f"{failures} failed")
    return failures != 0


if __name__ == "__main__":
    sys.exit(main())
