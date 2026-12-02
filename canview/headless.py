"""Headless v1 calls and the deterministic reference run."""
import argparse
import json

from .client import Client, core, panel_demo, permit, start_check

TX = {"id": 0x322, "idFormat": "standard", "frameFormat": "classical", "dlc": 3, "dataHex": "A1 B2 C3"}


def reference(client):
    channels = client.call("channels.list")
    opened = client.call("channels.open")
    received = client.call("sim.peerSend", fragmentBytes=7)
    state = client.call("channels.arm", **permit(opened))
    job = client.send(state, TX, "reference-tx")
    client.call("sim.advance", ms=0)
    tx = client.call("tx.get", attemptId=job["attemptId"])
    frames = client.call("frames.read")["frames"]
    stopped = client.call("senders.stopAll")

    panel = panel_demo(client)
    run = start_check(client, panel, "baseline.lv", "reference-baseline")
    client.call("checks.respond", runId=run["runId"], promptId="confirm-lv", value=True,
                expectedStepRevision=run["stepRevision"], evidenceRef="reference-operator", clientKey="reference-confirm")
    client.call("sim.advance", ms=100, stepMs=25)
    baseline = client.call("checks.result", runId=run["runId"])
    run = start_check(client, panel, "relay.air_n", "reference-relay")
    client.call("sim.advance", ms=400, stepMs=5)
    relay = client.call("checks.result", runId=run["runId"])
    run = start_check(client, panel, "relay.air_n", "reference-abort")
    client.call("sim.advance", ms=150, stepMs=5)
    abort = client.call("checks.stop", runId=run["runId"], reason="ReferenceOperatorStop")
    assert received["delivered"] == 1 and len(frames) == 2
    assert [(f["direction"], f["id"], f["dataHex"]) for f in frames] == [
        ("rx", 0x321, "11 22 33"), ("tx", 0x322, "A1 B2 C3")]
    assert [e["status"] for e in tx["evidence"]] == ["requested", "controllerAccepted", "externallyObserved"]
    assert baseline["result"] == "PASS" and relay["result"] == "PASS" and abort["result"] == "ABORTED"
    return {"simulated": True, "channels": channels, "peer": received, "tx": tx, "frames": frames,
            "stopped": stopped, "bms": {"baseline": baseline, "relay": relay, "aborted": abort}}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--instance", default="")
    parser.add_argument("op", help="Operation, stream or reference")
    parser.add_argument("args", nargs="?", default="{}")
    options = parser.parse_args()
    args = json.loads(options.args)
    if options.op == "reference":
        with core(manual=True) as client:
            result = reference(client)
    else:
        with Client(options.instance) as client:
            if options.op == "stream":
                for batch in client.batches(**args):
                    print(json.dumps(batch, ensure_ascii=False), flush=True)
                return
            result = client.call(options.op, **args)
    print(json.dumps(result, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
