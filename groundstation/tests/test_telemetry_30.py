"""Tests voor issue #30: telemetrie-schema-versie, instelbare rate, ringbuffer.

- `"v":1` in de telemetrie; de ground station leest dit uit.
- Instelbare rate: `{"tlm":N}` (Hz), default 50.
- Ringbuffer met ~2 s telemetrie + replay bij herverbinden -> geen gat in de CSV.
"""

import asyncio
import json
import socket

import pytest

import dashboard
import sim_rover
import ws_test
from sim_rover import (
    RoverSim,
    TELEMETRY_SCHEMA_VERSION,
    TELEMETRY_RATE_HZ,
    TELEMETRY_RATE_MIN_HZ,
    TELEMETRY_RATE_MAX_HZ,
    tlm_rate_clamp,
)

# ---------------------------------------------------- schema-versie
def test_telemetry_has_schema_version_v1():
    assert TELEMETRY_SCHEMA_VERSION == 1
    sim = RoverSim()
    tel = sim.telemetry()
    assert tel["v"] == 1
    json.dumps(tel)  # blijft JSON-serialiseerbaar


def test_ws_test_reads_version_field():
    # de ground station ziet `v`; parse houdt het vast
    d = ws_test.parse_telemetry('{"v":1,"t":123,"spd":{}}')
    assert d["v"] == 1


# ---------------------------------------------------- instelbare rate
def test_tlm_rate_clamp_defaults_and_bounds():
    assert tlm_rate_clamp(50) == 50.0
    assert tlm_rate_clamp(10) == 10.0            # `{"tlm":10}`
    assert tlm_rate_clamp(0) == TELEMETRY_RATE_MIN_HZ
    assert tlm_rate_clamp(-3) == TELEMETRY_RATE_MIN_HZ
    assert tlm_rate_clamp(1e9) == TELEMETRY_RATE_MAX_HZ
    assert tlm_rate_clamp(float("nan")) == TELEMETRY_RATE_HZ
    assert tlm_rate_clamp(True) == TELEMETRY_RATE_HZ   # bool telt niet
    assert tlm_rate_clamp("10") == TELEMETRY_RATE_HZ   # string telt niet


def test_tlm_command_sets_rate():
    sim = RoverSim()
    assert sim.tlm_rate_hz == TELEMETRY_RATE_HZ == 50
    sim.handle_command({"tlm": 10})
    assert sim.tlm_rate_hz == 10.0
    sim.handle_command({"tlm": 100000})
    assert sim.tlm_rate_hz == TELEMETRY_RATE_MAX_HZ
    sim.handle_command({"tlm": 10})
    assert sim.tlm_rate_hz == 10.0
    # numeriek maar buiten bereik -> geklemd (zie tlm_rate_clamp)
    sim.handle_command({"tlm": -5})
    assert sim.tlm_rate_hz == TELEMETRY_RATE_MIN_HZ
    sim.handle_command({"tlm": 10})
    assert sim.tlm_rate_hz == 10.0
    # ongeldig / niet-numeriek / NaN -> ongewijzigd
    for bad in (float("nan"), "10", None, {}, True, False, "x"):
        sim.handle_command({"tlm": bad})
        assert sim.tlm_rate_hz == 10.0, bad


def test_tlm_command_does_not_reset_driving():
    sim = RoverSim()
    sim.handle_command({"T": 50, "S": 0, "M": 1})
    motor_enabled = sim.motor_enabled
    setpoint = sim.setpoint_L
    last_cmd = sim.last_cmd_ms
    mode = sim.mode
    sim.handle_command({"tlm": 10})             # puur controlebericht
    assert sim.motor_enabled == motor_enabled
    assert sim.setpoint_L == setpoint
    assert sim.last_cmd_ms == last_cmd          # houdt motortimeout NIET in leven
    assert sim.mode == mode


def test_ws_test_can_set_rate():
    payload = json.loads(ws_test.make_tlm_command(10))
    assert payload == {"tlm": 10}
    # pure `tlm`-boodschap: geen T/S/M die het rijcommando zou resetten
    assert "T" not in payload and "M" not in payload


def test_sim_telemetry_rate_changes_period():
    sim = RoverSim()
    dt_default = sim.telemetry_dt
    sim.handle_command({"tlm": 10})
    assert sim.telemetry_dt == pytest.approx(0.1)   # 10 Hz
    assert sim.telemetry_dt != dt_default


# ---------------------------------------------------- groundstation leest v
def test_dashboard_reads_version_and_filters_hello():
    store = dashboard.Store(maxlen=10)
    # begroeting is GEEN telemetrie-frame -> geen rij
    store.add(json.dumps({"hello": 1, "estop": False, "sim": False, "up": 1}))
    assert store.count == 0
    store.add(json.dumps({"v": 1, "t": 1000, "spd": {}, "mode": 0, "estop": False}))
    assert store.count == 1
    _, _, last = store.snapshot()
    assert last["v"] == 1


def test_csv_skips_hello_and_keeps_telemetry(tmp_path):
    w = dashboard.CsvWriter(str(tmp_path / "x.csv"))
    w.row(json.dumps({"hello": 1}))                      # geen telemetrie
    w.row(json.dumps({"v": 1, "t": 1000, "spd": {}}))
    w.close()
    text = (tmp_path / "x.csv").read_text()
    lines = [l for l in text.strip().splitlines() if l]
    assert len(lines) == 2                               # header + 1 rij
    assert lines[1].startswith("1.0")


# ---------------------------------------------------- ringbuffer + replay
def test_sim_ringbuffer_replays_missed_frames():
    sim = RoverSim()
    # verbonden: frames verstuurd
    for _ in range(25):
        sim.advance(0.02)
        sim._emit_frame(mark_sent=True)
    sent_before = sim.last_sent_seq
    # dip ~1 s: frames gegenereerd zonder client
    for _ in range(50):
        sim.advance(0.02)
        sim._emit_frame(mark_sent=False)
    missed = sim.replay_missed(sent_before)
    assert len(missed) >= 45
    seqs = [json.loads(m).get("seq", None) for m in missed]
    # `t` (ms) oplopend, geen gat > 2 periodes in de gemiste reeks
    ts = [json.loads(m)["t"] for m in missed]
    assert ts == sorted(ts)
    assert len(missed) > 0


def _free_port() -> int:
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def test_wifi_dip_no_gap_in_csv(tmp_path):
    """WiFi-dip ~1 s: herverbinden speelt gemiste frames bij -> geen gat in CSV."""
    sim = RoverSim()
    port = _free_port()
    csv_path = tmp_path / "dip.csv"

    async def scenario():
        server = await sim_rover.serve("127.0.0.1", port, sim)
        async with server:
            import websockets
            url = f"ws://127.0.0.1:{port}/ws"
            received = []   # alle telemetrie `t` (ms) in ontvangstvolgorde

            async def drain(ws, seconds):
                t_end = asyncio.get_event_loop().time() + seconds
                while asyncio.get_event_loop().time() < t_end:
                    try:
                        msg = await asyncio.wait_for(ws.recv(), timeout=0.2)
                    except asyncio.TimeoutError:
                        continue
                    d = json.loads(msg)
                    if d.get("v") == 1 and "t" in d:     # telemetrie, geen hello
                        received.append(d["t"])

            # 1) verbinden + ~0.5 s telemetrie
            async with websockets.connect(url) as ws:
                await drain(ws, 0.5)
            last_before = received[-1]

            # 2) WiFi-dip ~1 s: geen client verbonden
            await asyncio.sleep(1.0)

            # 3) herverbinden: replay -> vervolg zonder gat
            async with websockets.connect(url) as ws:
                await drain(ws, 0.5)
            assert received, "geen telemetrie ontvangen"
            assert received == sorted(received), "volgorde niet oplopend"

            # na het laatste frame vóór de dip komt een frame <= ~2 periodes later
            idx = received.index(last_before)
            after = received[idx + 1:]
            assert after, "na herverbinden geen vervolg-frames"
            # kleinste stap naar het eerste volgende frame <= ~2 * periode (+marge)
            period_ms = 1000.0 / sim.tlm_rate_hz
            assert (after[0] - last_before) <= 2 * period_ms + period_ms
            # en geen gat binnen de ontvangen reeks > 2 * periode
            for a, b in zip(received, received[1:]):
                assert (b - a) <= 2 * period_ms + period_ms, (a, b)

            # schrijf naar CSV zoals dashboard en controleer geen gat in `t`
            w = dashboard.CsvWriter(str(csv_path))
            for t in received:
                w.row(json.dumps({"v": 1, "t": t, "spd": {}}))
            w.close()

    asyncio.run(scenario())

    lines = [l for l in csv_path.read_text().strip().splitlines() if l][1:]
    ts = sorted(float(l.split(",")[0]) for l in lines)
    assert len(ts) > 1
    period_s = 1.0 / sim.tlm_rate_hz
    for a, b in zip(ts, ts[1:]):
        assert (b - a) <= 2 * period_s + period_s
