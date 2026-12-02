import hashlib
import copy
import json
from pathlib import Path
import struct
import unittest
import zlib

from canview.client import ApiError, Client, core, panel_demo, permit, start_check
from canview.headless import TX, reference

FIXTURES = Path(__file__).parent / "fixtures"


class Phase1Tests(unittest.TestCase):
    def setup_core(self):
        manager = core(manual=True)
        client = manager.__enter__()
        self.addCleanup(manager.__exit__, None, None, None)
        return client

    def arm(self, c):
        return c.call("channels.arm", **permit(c.call("channels.open")))

    def rejected(self, code, fn, *args, **kwargs):
        with self.assertRaises(ApiError) as caught:
            fn(*args, **kwargs)
        self.assertEqual(caught.exception.code, code)

    def bind(self, c, data=None, expected="0"):
        data = (FIXTURES / "bench.dbc").read_bytes() if data is None else data
        result = c.call("dbc.import", name="bench.dbc", dataHex=data.hex(), encoding="cp1252")
        self.assertEqual(result["sha256"], hashlib.sha256(data).hexdigest())
        binding = c.call("dbc.bind", expectedRevision=expected, hashes=[result["sha256"]])
        return binding["bindingRevision"]

    def events(self, c, kind, after="0"):
        result = c.call("events.read", afterCursor=after)
        return [event["data"] for event in result["events"] if event["type"] == kind]

    def sender(self, c, state, config=None, **changes):
        config = dict(config or {"frame": TX, "periodMs": 1})
        draft = c.call("senders.create", **config)
        return c.call("senders.start", senderId=draft["senderId"], expectedRevision=draft["revision"],
                      **permit(state), clientKey=f"start-{draft['senderId']}", **changes)["runId"]

    def test_roundtrip_reference_and_independent_crc(self):
        c = self.setup_core()
        result = reference(c)
        vector = json.loads((FIXTURES / "bridge-rx-v1.json").read_text())
        data = bytes.fromhex(vector["wireHex"])
        self.assertEqual(bytes.fromhex(result["peer"]["bridgeHex"]), data)
        self.assertEqual(struct.unpack_from("<4sBBHIQ", data), (b"CANB", 1, 2, 0, 40, 1))
        fields = struct.unpack_from("<HHQQIIBBH8s", data, 20)
        self.assertEqual(fields[:9], (0, 1, 1, 1, 0, vector["id"], vector["dlc"], 0, 0))
        self.assertEqual(fields[-1][:3], bytes.fromhex(vector["dataHex"]))
        (wire_crc,) = struct.unpack_from("<I", data, 60)
        self.assertEqual(wire_crc, int(vector["crc32"], 16))
        self.assertEqual(wire_crc, zlib.crc32(data[:-4]))
        evidence = result["tx"]["evidence"]
        observations = [e for e in evidence if e["status"] == "externallyObserved"]
        self.assertEqual(len(observations), 1)
        self.assertEqual(observations[0]["source"], "virtual-peer")
        self.assertEqual(observations[0]["frame"]["dataHex"], "A1 B2 C3")
        self.assertFalse(result["stopped"]["armed"])

    def test_fragment_crc_gap_stop_reconnect(self):
        c = self.setup_core()
        before = self.arm(c)
        self.assertEqual(c.call("sim.peerSend", fragmentBytes=1, badCrc=True)["delivered"], 0)
        self.assertEqual(c.call("sim.peerSend", fragmentBytes=2, drops=2)["delivered"], 1)
        self.assertEqual([x["count"] for x in self.events(c, "Gap")], ["1", "3"])
        queued = c.send(before, TX, "queue-before-stop")
        other = c.call("tx.send", frame=dict(reversed(list(TX.items()))), clientKey="queue-before-stop", **permit(before))
        self.assertEqual(queued, other)
        c.call("senders.stopAll")
        c.call("sim.advance", ms=0)
        self.assertEqual(c.call("tx.get", attemptId=queued["attemptId"])["status"], "canceled")
        c.call("sim.disconnect")
        after = c.call("channels.open")
        self.assertNotEqual(before["channelEpoch"], after["channelEpoch"])
        self.assertFalse(after["armed"])
        self.rejected("StaleEpoch", c.send, before, TX)
        self.rejected("NeedsArm", c.send, after, TX)
        self.assertEqual(c.call("sim.peerSend", channelEpoch=before["channelEpoch"])["delivered"], 0)
        self.assertEqual(c.call("sim.peerSend")["delivered"], 1)

    def test_batch_duplicate_and_tx_wire_attempt_correlation(self):
        c = self.setup_core()
        state = self.arm(c)
        entries = [dict(TX, id=0x321), dict(TX, id=0x322), dict(TX, id=0x323)]
        got = c.call("sim.peerBatch", frames=entries, fragmentBytes=5)
        self.assertEqual(got["delivered"], 3)
        self.assertEqual(c.call("sim.peerBatch", frames=entries, duplicate=True)["delivered"], 0)
        attempts = [c.send(state, f) for f in entries]
        c.call("sim.advance", ms=0)
        for i, attempt in enumerate(attempts, start=1):
            proof = c.call("tx.get", attemptId=attempt["attemptId"])["evidence"][-1]
            self.assertEqual(proof["wireAttempt"], str(i))
            self.assertEqual(proof["frame"]["id"], entries[i-1]["id"])
        self.assertEqual([frame["seq"] for frame in c.call("frames.read")["frames"]],
                         [str(i) for i in range(1, 7)])

    def test_bridge_timestamp_wrap(self):
        c = self.setup_core()
        c.call("channels.open")
        # A 32-bit 1 MHz timer wraps after 4294.967296 seconds.
        for _ in range(429):
            c.call("sim.advance", ms=10000)
        c.call("sim.advance", ms=4968)
        c.call("sim.peerSend", measurementNs="4294967000000")
        c.call("sim.peerSend")
        stamps = [f["stamp"] for f in c.call("frames.read")["frames"]]
        self.assertEqual([s["measurementNs"] for s in stamps], ["4294967000000", "4294968000000"])
        self.assertEqual([s["nativeTicks"] for s in stamps], ["4294967000", "704"])

    def test_pipe_stream_and_client_protocol(self):
        c = self.setup_core()
        with Client(name=c.name) as subscriber:
            batches = subscriber.batches()
            status = c.call("channels.open")
            first = next(batches)
            self.assertEqual(first["events"][0]["type"], "ChannelOpened")
            self.assertEqual(first["events"][0]["data"]["channelEpoch"], status["channelEpoch"])
            c.call("sim.peerSend")
            batch = next(batches)
            self.assertEqual(batch["events"][0]["data"]["dataHex"], "11 22 33")
            self.assertFalse(c.call("senders.stopAll")["armed"])
        self.rejected("UnsupportedVersion", c.call, "hello", version=2)

    def test_dbc_encoder_decoder_collision_and_history(self):
        c = self.setup_core()
        state = self.arm(c)
        old = c.call("sim.peerSend")
        self.assertEqual(old["delivered"], 1)
        rev = self.bind(c)
        c.call("sim.peerSend")
        tx = c.send(state, {"dbcRevision": rev, "message": "CodecProof",
                            "signals": {"SignedIntel": -1.5, "UnsignedMotorola": 2748}})
        c.call("sim.advance", ms=0)
        got = c.call("tx.get", attemptId=tx["attemptId"])
        self.assertEqual(got["frame"]["dataHex"], "FE 0F AB C0")
        c.call("sim.peerSend", frame={"id": 803, "dlc": 4, "dataHex": "FE 0F AB C0"})
        c.call("sim.peerSend", frame={"id": 803, "dlc": 3, "dataHex": "FE 0F AB"})
        c.call("sim.peerSend", frame={"id": 804, "dlc": 2, "dataHex": "01 2A"})
        c.call("sim.peerSend", frame={"id": 804, "dlc": 2, "dataHex": "03 2A"})
        frames = c.call("frames.read")["frames"]
        self.assertEqual([f["decode"]["quality"] for f in frames],
                         ["unbound", "valid", "valid", "valid", "invalidLength", "valid", "invalidMux"])
        self.assertEqual(frames[1]["decode"]["signals"]["FirstByte"]["value"], 17)
        proof = frames[3]["decode"]["signals"]
        self.assertEqual((proof["SignedIntel"]["raw"], proof["SignedIntel"]["value"]), (-2, -1.5))
        self.assertEqual(proof["UnsignedMotorola"]["value"], 2748)
        self.assertEqual(frames[4]["decode"]["signals"], {})
        self.assertEqual(frames[5]["decode"]["signals"]["Selected"]["choice"], "Selected example")
        self.assertNotIn("Other", frames[5]["decode"]["signals"])
        self.rejected("InvalidArgument", c.send, state, {"message": "Multiplexed", "signals": {"Mode": 1, "Other": 2}})
        self.rejected("OutOfRange", c.send, state,
                      {"message": "CodecProof", "signals": {"SignedIntel": 511, "UnsignedMotorola": 2748}})
        data = (FIXTURES / "bench.dbc").read_bytes()
        self.rejected("DbcCollision", c.call, "dbc.import", text=(data + b"\nBO_ 801 Repeat: 3 Peer\n").decode())
        self.rejected("Overlap", c.call, "dbc.import", text=data.decode().replace("8|8@1+", "0|8@1+", 1))
        another = c.call("dbc.import", text=data.decode() + '\nCM_ "Second snapshot";\n')
        existing = c.call("dbc.list")
        c.call("dbc.bind", expectedRevision=rev, hashes=existing["hashes"] + [another["sha256"]])
        c.call("sim.peerSend")
        self.assertEqual(c.call("frames.read")["frames"][-1]["decode"]["quality"], "ambiguous")
        self.rejected("DbcCollision", c.send, state, {"message": "CodecProof", "signals": {}})
        self.rejected("StaleRevision", c.call, "dbc.bind", expectedRevision=rev, hashes=[])
        c.call("dbc.bind", expectedRevision="2", hashes=[*existing["hashes"], another["sha256"]],
               choices=[{"id": 801, "sha256": existing["hashes"][0]}])
        c.call("sim.peerSend")
        self.assertEqual(c.call("frames.read")["frames"][-1]["decode"]["quality"], "valid")

    def test_project_restores_pinned_binding_and_sender_without_arm(self):
        c = self.setup_core()
        rev = self.bind(c)
        old = c.call("dbc.list")["hashes"]
        c.call("dbc.bind", expectedRevision=rev, hashes=[])
        c.call("senders.create", frame={"dbcRevision": rev, "message": "CodecProof",
               "signals": {"SignedIntel": -1.5, "UnsignedMotorola": 2748}}, periodMs=1)
        project = c.call("project.snapshot")
        self.assertEqual(project["databases"][0]["sha256"], old[0])

        receiver = self.setup_core()
        state = self.arm(receiver)
        invalid = copy.deepcopy(project)
        invalid["senders"][0]["frame"]["signals"]["UnsignedMotorola"] = 9000
        self.rejected("OutOfRange", receiver.call, "project.restore", project=invalid)
        self.assertEqual(receiver.call("dbc.list")["databases"], [])
        self.assertTrue(receiver.call("channels.status")["armed"])
        loaded = receiver.call("project.restore", project=project)
        self.assertFalse(loaded["channel"]["armed"])
        config = receiver.call("senders.get", senderId="s1")["config"]
        self.assertEqual(config["frame"]["dbcRevision"], loaded["bindingRemap"][rev])
        self.assertEqual(receiver.call("senders.preview", **config)["dataHex"], "FE 0F AB C0")
        self.rejected("NeedsArm", receiver.call, "senders.start", senderId="s1", expectedRevision=1,
                      **permit(state), clientKey="blocked")

    def test_stable_virtual_1ms_profile_1000_slots(self):
        c = self.setup_core()
        state = self.arm(c)
        self.sender(c, state)
        c.call("sim.advance", ms=0)
        c.call("sim.advance", ms=999, stepMs=1)
        after = "0"
        observed = []
        while True:
            batch = c.call("events.read", afterCursor=after)
            if not batch["events"]:
                break
            after = batch["cursor"]
            observed.extend(e["data"] for e in batch["events"]
                            if e["type"] == "TxEvidence" and e["data"]["status"] == "externallyObserved")
        self.assertEqual([int(e["slotIndex"]) for e in observed], list(range(1000)))
        self.assertEqual([int(e["timeNs"]) for e in observed], [slot * 1_000_000 for slot in range(1000)])

    def test_1ms_slots_and_no_catchup(self):
        c = self.setup_core()
        state = self.arm(c)
        run = self.sender(c, state)
        c.call("sim.advance", ms=0)
        c.call("sim.advance", ms=8, stepMs=1)
        c.call("sim.advance", ms=3)  # two deadlines missed, latest slot transmitted once
        c.call("sim.advance", ms=1)
        observed = [e for e in self.events(c, "TxEvidence") if e["status"] == "externallyObserved"]
        self.assertEqual([int(e["slotIndex"]) for e in observed], list(range(9)) + [11, 12])
        self.assertEqual([int(e["timeNs"]) for e in observed], [i * 1_000_000 for i in list(range(9)) + [11, 12]])
        self.assertEqual(self.events(c, "SlotGap"), [{"runId": run, "fromSlot": "9", "toSlot": "10", "reason": "DeadlineMissed"}])
        c.call("senders.stopAll")
        c.call("sim.advance", ms=2, stepMs=1)
        self.assertEqual(c.call("senders.status", runId=run)["state"], "needsRearm")
        self.assertEqual(len(c.call("frames.read")["frames"]), 11)

    def test_periodic_generator_values_resume_and_unknown_outcome(self):
        c = self.setup_core()
        state = self.arm(c)
        target = {"startBit": 8, "bitLength": 8}
        config = {"frame": TX, "periodMs": 1, "generators": [
            {"target": target, "type": "counter", "initial": 254, "step": 1, "min": 0, "max": 255,
             "overflow": "wrap", "tick": "accepted"}]}
        run = self.sender(c, state, config)
        c.call("sim.advance", ms=0)
        c.call("sim.nextTxFault", fault="queueFull")
        c.call("sim.advance", ms=1)
        c.call("sim.advance", ms=1)
        c.call("senders.pause", runId=run)
        c.call("sim.advance", ms=50)
        c.call("senders.resume", runId=run, **permit(state))
        c.call("sim.advance", ms=1)
        self.assertEqual([f["dataHex"] for f in c.call("frames.read")["frames"]], ["A1 FE C3", "A1 FF C3", "A1 00 C3"])
        c.call("sim.nextTxFault", fault="outcomeUnknown")
        c.call("sim.advance", ms=1)
        self.assertEqual(c.call("senders.status", runId=run)["state"], "needsRearm")
        self.assertFalse(c.call("channels.status")["armed"])
        self.assertEqual(c.call("frames.read")["seq"], "3")

    def test_generator_formulas_and_validation(self):
        c = self.setup_core()
        state = self.arm(c)
        target = {"startBit": 8, "bitLength": 8}
        vectors = [
            ({"type": "constant", "value": 23}, 23),
            ({"type": "sine", "offset": 50, "amplitude": 12, "frequencyHz": 2, "phaseCycles": .25}, 62),
            ({"type": "square", "low": 10, "high": 22, "frequencyHz": 2, "phaseCycles": .5, "dutyCycle": .5}, 10),
            ({"type": "ramp", "start": 10, "end": 30, "durationMs": 4, "mode": "triangle", "phaseCycles": .25}, 20),
        ]
        for generator, want in vectors:
            out = c.call("senders.preview", frame=TX, periodMs=1, generators=[dict(generator, target=target)])
            self.assertEqual(bytes.fromhex(out["dataHex"])[1], want)
        g = {"target": target, "type": "constant", "value": 1}
        self.rejected("Overlap", c.call, "senders.preview", frame=TX, periodMs=1, generators=[g, g])
        self.rejected("OutOfRange", c.call, "senders.preview", frame=TX, periodMs=1, generators=[dict(g, value=256)])
        self.bind(c)
        stream = self.sender(c, state, {"frame": {"message": "BenchStimulus", "signals": {"Trim": 0}},
                              "periodMs": 500, "generators": [{"target": {"signal": "Demand"}, "type": "sine",
                              "offset": 25, "amplitude": 10, "frequencyHz": .5}]})
        c.call("sim.advance", ms=0)
        c.call("sim.advance", ms=500)
        self.assertEqual([f["dataHex"] for f in c.call("frames.read")["frames"]], ["19 00", "23 00"])
        c.call("senders.stop", runId=stream)
        for overflow, values in (("saturate", [254, 255, 255]), ("error", [254, 255])):
            cursor = c.call("frames.read")["seq"]
            config = {"frame": TX, "periodMs": 1, "generators": [{"target": target, "type": "counter",
                       "initial": 254, "step": 1, "min": 0, "max": 255, "overflow": overflow, "tick": "time", "tickMs": 2}]}
            stream = self.sender(c, state, config)
            c.call("sim.advance", ms=0)
            c.call("sim.advance", ms=2)
            c.call("sim.advance", ms=2)
            self.assertEqual([bytes.fromhex(f["dataHex"])[1] for f in c.call("frames.read", afterSeq=cursor)["frames"]], values)
            self.assertEqual(c.call("senders.status", runId=stream)["state"], "running" if overflow == "saturate" else "failed")
            c.call("senders.stop", runId=stream)

    def test_queue_and_scheduler_overload(self):
        c = self.setup_core()
        state = self.arm(c)
        for i in range(32):
            c.send(state, TX, str(i))
        self.rejected("QueueFull", c.send, state, TX)
        self.assertFalse(c.call("senders.stopAll")["armed"])
        state = c.call("channels.arm", **permit(c.call("channels.status")))
        for _ in range(17):
            self.sender(c, state)
        recorded = c.call("events.read")["cursor"]
        c.call("sim.advance", ms=0)
        self.assertEqual(len(c.call("frames.read")["frames"]), 16)
        self.assertEqual(self.events(c, "SlotGap", after=recorded)[0]["reason"], "SimulatorBudget")

    def test_slow_stream_reports_gap_and_stop_is_independent(self):
        c = self.setup_core()
        state = self.arm(c)
        self.sender(c, state)
        with Client(name=c.name) as subscriber:
            subscriber.call("events.subscribe", topic="all", afterCursor="0")
            for _ in range(6):
                c.call("sim.advance", ms=500, stepMs=1)
            self.assertFalse(c.call("senders.stopAll")["armed"])
            self.rejected("HistoryExpired", c.call, "events.read", afterCursor="0")
        with Client(name=c.name) as late:
            first = next(late.batches())
            self.assertEqual(first["events"][0]["type"], "Gap")
            self.assertEqual(first["events"][0]["data"]["layer"], "subscriber")

    def test_bms_baseline_quality_and_profile_validation(self):
        c = self.setup_core()
        document = json.loads((FIXTURES.parents[1] / "Dokumentation" / "bms-master.panel.json").read_text(encoding="utf-8"))
        self.assertEqual(c.call("panels.validate", panelDocument=document)["tabs"], 8)
        self.assertFalse(c.call("panels.validate", mode="live")["valid"])
        self.rejected("UnsupportedCapability", c.call, "panels.open", mode="live")
        panel = panel_demo(c)
        instance = panel["panelInstanceId"]
        planned = next(check for check in c.call("checks.list", panelInstanceId=instance)["checks"] if check["planned"])
        self.rejected("UnsupportedCapability", start_check, c, panel, planned["checkId"])
        run = start_check(c, panel, "baseline.lv", "baseline")
        self.assertEqual(run["state"], "waitingOperator")
        self.rejected("StaleRevision", c.call, "checks.respond", runId=run["runId"],
                      expectedStepRevision=1, promptId=run["prompt"]["promptId"], value=True, clientKey="bad-rev")
        args = dict(runId=run["runId"], expectedStepRevision=run["stepRevision"], promptId=run["prompt"]["promptId"],
                    value=True, clientKey="prompt")
        c.call("checks.respond", **args)
        c.call("checks.respond", **args)
        c.call("sim.advance", ms=100, stepMs=25)
        result = c.call("checks.result", runId=run["runId"])
        self.assertEqual(result["result"], "PASS")
        self.assertTrue(result["evidence"][-1]["allOutputsOff"])
        names = ["BMS_Status.DangerVoltage", "BMS_Status.Unknown"]
        snap = c.call("signals.snapshot", panelInstanceId=instance, signals=names)
        self.assertEqual([(s["quality"], s.get("value")) for s in snap["samples"]], [("FRESH", 0), ("UNBOUND", None)])
        c.call("sim.bmsFault", fault="stale")
        c.call("sim.advance", ms=250)
        self.assertEqual(c.call("signals.snapshot", panelInstanceId=instance, signals=names)["samples"][0]["quality"], "STALE")
        c.call("sim.bmsFault", fault="gap")
        self.assertEqual(c.call("signals.snapshot", panelInstanceId=instance, signals=names)["samples"][0]["quality"], "GAP")
        c.call("sim.bmsFault", fault="incoherentPages")
        self.assertEqual(c.call("signals.snapshot", panelInstanceId=instance)["matrixQuality"], "INCOHERENT")
        self.assertEqual(c.call("frames.read")["frames"], [])  # separate DICV3 session

    def test_shared_bms_service_broker_and_stop_paths(self):
        c = self.setup_core()
        panel = panel_demo(c)
        relay = start_check(c, panel, "relay.air_n", "relay")
        self.assertEqual(start_check(c, panel, "relay.air_n", "relay")["runId"], relay["runId"])
        c.call("sim.advance", ms=400, stepMs=5)
        result = c.call("checks.result", runId=relay["runId"])
        self.assertEqual(result["result"], "PASS")
        matched = [e for e in result["evidence"] if e.get("status") == "matched"]
        self.assertIn(True, [e["keepalive"] for e in matched])
        self.assertIn(8, [e["command"] for e in matched])
        self.assertEqual([e["alive"] for e in matched], list(range(len(matched))))
        self.assertEqual([e["sequence"] for e in matched], list(range(len(matched))))
        for item in matched:
            self.assertGreater(int(item["response"]["cursor"]), int(item["afterCursor"]))
            self.assertEqual(item["sequence"], item["response"]["sequence"])
        self.assertEqual([e["airNActual"] for e in result["evidence"] if "airNActual" in e], ["CLOSED", "OPEN"])
        run = start_check(c, panel, "relay.air_n")
        c.call("sim.advance", ms=145, stepMs=5)
        stopped = c.call("checks.stop", runId=run["runId"])
        self.assertEqual(stopped["result"], "ABORTED")
        self.assertTrue(stopped["cleanup"]["serviceConfirmed"])
        self.assertTrue(stopped["cleanup"]["fixtureRevoked"])
        run = start_check(c, panel, "relay.air_n")
        c.call("sim.advance", ms=145, stepMs=5)
        c.call("senders.stopAll")
        stopped = c.call("checks.result", runId=run["runId"])
        self.assertEqual(stopped["cleanup"]["reason"], "StopAll")
        self.assertFalse(stopped["cleanup"]["shutdownRequested"])
        for fault in ("wrongSequence", "wrongEpoch", "staleResponse", "outcomeUnknown"):
            run = start_check(c, panel, "relay.air_n")
            c.call("sim.bmsFault", fault=fault)
            c.call("sim.advance", ms=5)
            self.assertEqual(c.call("checks.result", runId=run["runId"])["result"], "ABORTED")
        self.rejected("InvalidArgument", c.call, "deployment.simulate", action="flash")
        for action, expected in (("validate", "validated"), ("build", "built"), ("flash", "flashed"), ("verify", "verified")):
            result = c.call("deployment.simulate", action=action)
            self.assertTrue(result["simulated"])
            self.assertEqual(result["state"], expected)


if __name__ == "__main__":
    unittest.main()
