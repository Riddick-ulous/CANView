"""Version 1 client shared by the desktop and headless workflows."""
from contextlib import contextmanager, suppress
import ctypes
from ctypes import wintypes
import itertools
import json
import msvcrt
from pathlib import Path
import struct
import subprocess
from time import monotonic, sleep
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[1]
PANEL = ROOT / "Dokumentation" / "bms-master.panel.json"
LIMIT = 1024 * 1024


class ApiError(RuntimeError):
    def __init__(self, error):
        self.code = error["code"]
        self.details = error.get("details", {})
        super().__init__(f"{self.code} · {error['message']}")


def binary():
    for path in (ROOT / "build" / "Release", ROOT / "build"):
        executable = path / "canview-core.exe"
        if executable.is_file():
            return executable
    raise FileNotFoundError("Run scripts/build.ps1 to build the Windows core")


def pipe_name(instance=""):
    return subprocess.check_output(
        [str(binary()), "--instance", instance, "--pipe-name"], text=True
    ).strip()


def _read_exact(handle, length):
    data = bytearray()
    while len(data) < length:
        chunk = handle.read(length - len(data))
        if not chunk:
            raise EOFError("Core pipe closed")
        data.extend(chunk)
    return data


def _read(handle):
    (length,) = struct.unpack("<I", _read_exact(handle, 4))
    if not 0 < length <= LIMIT:
        raise ValueError(f"Invalid frame length {length}")
    return json.loads(_read_exact(handle, length).decode("utf-8", errors="strict"))


def _write(handle, value):
    body = json.dumps(value, ensure_ascii=False, allow_nan=False, separators=(",", ":")).encode("utf-8")
    if len(body) > LIMIT:
        raise ValueError("Request exceeds 1 MiB")
    pending = memoryview(struct.pack("<I", len(body)) + body)
    while pending:
        size = handle.write(pending)
        if not size:
            raise EOFError("Core pipe closed")
        pending = pending[size:]

def _server_pid(handle):
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    get_pid = kernel.GetNamedPipeServerProcessId
    get_pid.argtypes = (wintypes.HANDLE, ctypes.POINTER(wintypes.ULONG))
    get_pid.restype = wintypes.BOOL
    pid = wintypes.ULONG()
    if not get_pid(msvcrt.get_osfhandle(handle.fileno()), ctypes.byref(pid)):
        raise ctypes.WinError(ctypes.get_last_error())
    return pid.value


class Client:
    def __init__(self, instance="", *, name=None, timeout=5.0):
        self.name = name or pipe_name(instance)
        self.ids = itertools.count(1)
        deadline = monotonic() + timeout
        while True:
            try:
                self.handle = open(self.name, "r+b", buffering=0)
                break
            except OSError:
                if monotonic() >= deadline:
                    raise
                sleep(0.025)
        try:
            process_id = _server_pid(self.handle)
            self.hello = self.call("hello", version=1)
            if self.hello["serverPid"] != process_id:
                raise ValueError("Named Pipe server identity mismatch")
        except Exception:
            self.close()
            raise

    def close(self):
        self.handle.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def call(self, operation, **args):
        request_id = str(next(self.ids))
        _write(self.handle, {"id": request_id, "op": operation, "args": args})
        reply = _read(self.handle)
        if reply.get("id") != request_id:
            raise ValueError("Response request ID mismatch")
        if not reply["ok"]:
            raise ApiError(reply["error"])
        return reply["result"]

    def batches(self, after="0", topic="all"):
        self.call("events.subscribe", afterCursor=str(after), topic=topic)
        while True:
            yield _read(self.handle)

    def send(self, state, frame, client_key=None):
        return self.call(
            "tx.send",
            **permit(state),
            clientKey=client_key or uuid4().hex,
            frame=frame,
        )


def permit(state):
    return {key: state[key] for key in ("channelKey", "channelEpoch", "armedGeneration")}


def panel_demo(client):
    return client.call("panels.open", panelDocument=json.loads(PANEL.read_text(encoding="utf-8")),
                       mode="demo", profileId="PCB_LV")


def start_check(client, panel, check_id, client_key=None):
    return client.call(
        "checks.start",
        panelInstanceId=panel["panelInstanceId"],
        panelRevision=panel["panelRevision"],
        checkId=check_id,
        parameters={},
        clientKey=client_key or uuid4().hex,
    )


@contextmanager
def core(instance=None, *, manual=False):
    instance = instance or "test-" + uuid4().hex[:12]
    name = pipe_name(instance)
    args = [str(binary()), "--instance", instance, "--panel", str(PANEL)]
    if manual:
        args.append("--manual-clock")
    process = subprocess.Popen(args, cwd=ROOT, creationflags=subprocess.CREATE_NO_WINDOW)
    try:
        with Client(name=name) as client:
            if client.hello["serverPid"] != process.pid:
                raise RuntimeError("The chosen instance belongs to another core")
            yield client
    finally:
        if process.poll() is None:
            with suppress(ApiError, EOFError, OSError):
                with Client(name=name, timeout=0.25) as controller:
                    if controller.hello["serverPid"] == process.pid:
                        controller.call("core.shutdown")
            try:
                process.wait(2)
            except subprocess.TimeoutExpired:
                process.terminate()
                process.wait(2)
