"""Tests voor #30 / PR #51: seq, client-since, veilige controle en replay.

De WebSocket-e2e gebruikt een nep-klok en expliciete ticks. De 1 s dip,
chunking, reconnect en CSV-controles zijn daardoor deterministisch en niet
afhankelijk van flakegevoelige wall-clock sleeps.
"""

import asyncio
import csv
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
    TLM_REPLAY_CHUNK,
    tlm_rate_clamp,
)


class FakeClock:
    def __init__(self):
        self.ms = 0

    def monotonic(self):
        return self.ms / 1000.0

    def advance(self, ms):
        self.ms += ms


def _free_port() -> int:
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


async def _wait_until(predicate, timeout=2.0):
    """Wacht op een gebeurtenis, niet op een aangenomen verwerkingstijd."""
    async def poll():
        while not predicate():
            await asyncio.sleep(0)
    await asyncio.wait_for(poll(), timeout=timeout)


def _one_state(sim):
    assert len(sim.client_states) == 1
    return next(iter(sim.client_states.values()))


# ---------------------------------------------------- schema + seq
def test_telemetry_has_schema_version_and_monotonic_seq():
    assert TELEMETRY_SCHEMA_VERSION == 1
    clock = FakeClock()
    sim = RoverSim(clock=clock.monotonic)
    first = json.loads(sim._emit_frame())
    clock.advance(20)
    second = json.loads(sim._emit_frame())
    assert first["v"] == second["v"] == 1
    assert (first["seq"], second["seq"]) == (1, 2)
    assert sim.hello()["seq"] == 2


def test_ws_test_reads_version_and_seq():
    d = ws_test.parse_telemetry('{"v":1,"seq":7,"t":123,"spd":{}}')
    assert d["v"] == 1
    assert d["seq"] == 7


# ---------------------------------------------------- instelbare rate
def test_tlm_rate_clamp_defaults_and_bounds():
    assert tlm_rate_clamp(50) == 50.0
    assert tlm_rate_clamp(10) == 10.0
    assert tlm_rate_clamp(0) == TELEMETRY_RATE_MIN_HZ
    assert tlm_rate_clamp(-3) == TELEMETRY_RATE_MIN_HZ
    assert tlm_rate_clamp(1e9) == TELEMETRY_RATE_MAX_HZ
    assert tlm_rate_clamp(float("nan")) == TELEMETRY_RATE_HZ
    assert tlm_rate_clamp(True) == TELEMETRY_RATE_HZ
    assert tlm_rate_clamp("10") == TELEMETRY_RATE_HZ


def test_tlm_command_sets_rate_and_ignores_non_numeric():
    sim = RoverSim()
    assert sim.tlm_rate_hz == TELEMETRY_RATE_HZ == 50
    sim.handle_command({"tlm": 10})
    assert sim.tlm_rate_hz == 10.0
    sim.handle_command({"tlm": 100000})
    assert sim.tlm_rate_hz == TELEMETRY_RATE_MAX_HZ
    sim.handle_command({"tlm": 10})
    for bad in (float("nan"), "10", None, {}, [], True, False, "x"):
        sim.handle_command({"tlm": bad})
        assert sim.tlm_rate_hz == 10.0, bad


def test_tlm_and_since_never_fall_through_to_drive():
    """B1: key-aanwezigheid wint; cmd/motor/last_cmd blijven ongemoeid."""
    for key, bad in (("tlm", "10"), ("tlm", True), ("tlm", None),
                     ("tlm", {}), ("tlm", []), ("since", "x")):
        sim = RoverSim()
        sim.handle_command({"T": 40, "S": 0, "M": 1})
        before = (sim.last_cmd_ms, sim.motor_enabled, sim.setpoint_L,
                  sim.setpoint_R, sim.mode, sim.tlm_rate_hz)
        sim.handle_command({key: bad, "T": 50, "S": 20, "M": 0})
        after = (sim.last_cmd_ms, sim.motor_enabled, sim.setpoint_L,
                 sim.setpoint_R, sim.mode, sim.tlm_rate_hz)
        assert after == before, (key, bad)

    # Expliciete regel: numerieke tlm zet alleen de rate, GEEN rijcommando.
    sim.handle_command({"tlm": 10, "T": 50})
    assert sim.tlm_rate_hz == 10.0
    assert sim.mode == 1
    assert sim.setpoint_L == 140.0       # van het eerdere T=40, niet van T=50


def test_since_validates_uint32_without_touching_drive_timeout():
    sim = RoverSim()
    sim.handle_command({"T": 40, "M": 1})
    before = sim.last_cmd_ms
    for bad in ("x", True, None, {}, [], -1, 1.0, 1.5, 2**32):
        sim.handle_command({"since": bad, "T": 100})
        assert sim.last_cmd_ms == before
        assert sim.setpoint_L == 140.0
    for good in (0, 1, 2**32 - 1):
        sim.handle_command({"since": good})
        assert sim.last_cmd_ms == before


def test_command_helpers_and_rate_period():
    assert json.loads(ws_test.make_tlm_command(10)) == {"tlm": 10}
    assert json.loads(ws_test.make_since_command(42)) == {"since": 42}
    assert json.loads(dashboard.make_since_command(42)) == {"since": 42}
    sim = RoverSim()
    sim.handle_command({"tlm": 10})
    assert sim.telemetry_dt == pytest.approx(0.1)


# ---------------------------------------------------- #52 punt 1/2/3
def test_tlm_and_since_combined_handles_rate_and_replay():
    """#52 punt 2: de tlm-branch mag since niet meer overslaan."""
    clock = FakeClock()
    sim = RoverSim(clock=clock.monotonic)
    for _ in range(5):
        clock.advance(20)
        sim._emit_frame()

    state = sim_rover.ReplayClient(FakeWsStub(), cursor=sim.seq)
    sim.handle_command({"tlm": 10, "since": 3, "T": 100, "M": 1}, client=state)
    assert sim.tlm_rate_hz == 10.0
    assert state.awaiting_since is False
    assert state.cursor == 3
    assert state.replay_pending is True
    assert state.since_event.is_set()
    # Controlebericht: nooit het rijpad op.
    assert sim.motor_enabled is False
    assert sim.mode == 0


def test_hello_uses_the_cursor_captured_at_connect():
    """#52 punt 3: hello.seq is dezelfde snapshot als de replay-cursor.

    Via `RoverSim.connect()` (dezelfde pure snapshot als de handler gebruikt),
    niet door handmatig een seq in `hello()` te stoppen.
    """
    class FakeWsStub2:
        async def send(self, payload):
            return None

    sim = RoverSim()
    for _ in range(3):
        sim._emit_frame()
    state = sim.connect(FakeWsStub2())
    assert state.cursor == 3
    # Een frame dat na de connect-snapshot in de ring komt, mag hello.seq niet
    # veranderen: de client zou dat frame anders nooit meer opvragen.
    sim._emit_frame()
    assert sim.seq == 4
    assert sim.hello(state.cursor)["seq"] == 3
    # De cursor van de client blijft ook op de connect-snapshot staan.
    assert state.cursor == 3


# ---------------------------------------------------- #52 punt 4: epoch
def test_epoch_reset_on_decreasing_up_even_when_seq_is_higher(tmp_path):
    """#52 punt 4: reboot met hoge nieuwe seq; up daalt -> reset + monotone t."""
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    csv_path = tmp_path / "epoch_up.csv"
    store = dashboard.Store(maxlen=10)
    writer = dashboard.CsvWriter(str(csv_path))
    old = json.dumps({"v": 1, "seq": 100, "t": 500000, "spd": {}})
    assert store.add(old) and writer.row(old)

    async def scenario():
        session = {"last_seq": 100, "last_up": 500,
                   "store": store, "writer": writer}
        ws = FakeWs()
        # Nieuwe epoch seq=150 > oude 100, maar up=2 < 500: toch een reboot.
        await dashboard.request_replay(ws, session, {"hello": 1, "seq": 150, "up": 2})
        assert ws.sent == [{"since": 150}]
        assert session["last_seq"] == 150
        assert store.last_seq == writer.last_seq == 150

        # Geen frame kwijt: de eerste live frame na hello wordt geaccepteerd.
        msg = json.dumps({"v": 1, "seq": 151, "t": 0, "spd": {}})
        assert store.add(msg) is True
        assert writer.row(msg) is True

    asyncio.run(scenario())
    writer.close()
    with open(csv_path, newline="") as f:
        rows = list(csv.DictReader(f))
    ts = [float(r["t"]) for r in rows]
    assert ts == sorted(ts) and len(ts) == 2       # geen achteruitlopende t
    assert [int(r["seq"]) for r in rows] == [100, 151]


def test_same_epoch_with_climbing_up_does_not_reset_cursor(tmp_path):
    """Alleen een dalende up (of lagere seq) is een nieuwe epoch."""
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    store = dashboard.Store(maxlen=10)
    writer = dashboard.CsvWriter(str(tmp_path / "epoch_same.csv"))

    async def scenario():
        session = {"last_seq": 100, "last_up": 5,
                   "store": store, "writer": writer}
        ws = FakeWs()
        await dashboard.request_replay(ws, session, {"hello": 1, "seq": 150, "up": 6})
        assert ws.sent == [{"since": 100}]         # gewone reconnect
        assert session["last_seq"] == 100
        assert store.last_seq == writer.last_seq == 0

    asyncio.run(scenario())
    writer.close()


def test_ws_test_epoch_reset_on_decreasing_up():
    """Ook ws_test.py herkent een reboot aan een dalende hello.up (#52)."""
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    async def scenario():
        session = {"last_seq": 100, "last_up": 500}
        ws = FakeWs()
        await ws_test.request_replay(ws, session, {"hello": 1, "seq": 150, "up": 2})
        assert ws.sent == [{"since": 150}]
        assert session["last_seq"] == 150
        # En de volgende gewone reconnect gebruikt weer de ontvangen seq.
        session["last_seq"] = 151
        await ws_test.request_replay(ws, session, {"hello": 1, "seq": 160, "up": 3})
        assert ws.sent[-1] == {"since": 151}

    asyncio.run(scenario())


def test_telemetry_up_refreshes_stale_last_up_and_keeps_csv_monotone(tmp_path):
    """Realistische stale hello.up (20 min) vs. actuele up (2 uur, #52 punt 4).

    Zonder `up` uit telemetrieframes blijft `last_up` op 1200 staan. Een reboot
    met hello.up=1500 en een nieuwe seq=150 (beide hoger dan de oude waarden)
    zou dan GEEN epoch lijken, waarna de nieuwe frames met t=0 de CSV-tijdas
    achteruit laten lopen. Met de fix is last_up=7200 en wél een epoch.
    """
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    class MsgWs:
        def __init__(self, messages):
            self.messages = list(messages)

        def __aiter__(self):
            return self

        async def __anext__(self):
            if not self.messages:
                raise StopAsyncIteration
            return self.messages.pop(0)

    csv_path = tmp_path / "stale_up.csv"
    store = dashboard.Store(maxlen=20)
    writer = dashboard.CsvWriter(str(csv_path))
    # De laatste hello was 20 min geleden; de sessie loopt inmiddels al 2 uur.
    session = {"last_seq": 100, "last_up": 1200, "boot_id": None,
               "store": store, "writer": writer}
    frames = [
        json.dumps({"v": 1, "seq": 101, "t": 3_600_000, "up": 3600, "spd": {}}),
        json.dumps({"v": 1, "seq": 102, "t": 7_200_000, "up": 7200, "spd": {}}),
    ]

    async def scenario():
        await dashboard.recv_loop(MsgWs(frames), store, writer, session)
        assert session["last_up"] == 7200       # uit het laatste frame
        assert store.count == 2
        assert writer.rows == 2

        # Reboot: nieuwe seq is al boven de oude last_seq (150 > 102) en de
        # nieuwe up (1500) ligt boven de OUDE hello.up (1200), maar onder de
        # werkelijk geziene up (7200). Alleen de bijgewerkte last_up vangt dit.
        ws = FakeWs()
        await dashboard.request_replay(
            ws, session, {"hello": 1, "seq": 150, "up": 1500})
        assert ws.sent == [{"since": 150}]
        assert session["last_seq"] == 150
        assert session["last_up"] == 1500        # nieuwe epoch -> reset
        assert store.last_seq == writer.last_seq == 150

        # Eerste frame van de nieuwe epoch heeft t=0; de CSV-offset maakt de
        # tijdas toch monotoon.
        msg = json.dumps({"v": 1, "seq": 151, "t": 0, "up": 1, "spd": {}})
        assert store.add(msg) is True
        assert writer.row(msg) is True

    asyncio.run(scenario())
    writer.close()
    with open(csv_path, newline="") as f:
        rows = list(csv.DictReader(f))
    ts = [float(r["t"]) for r in rows]
    assert ts == sorted(ts) and len(ts) == 3
    assert [int(r["seq"]) for r in rows] == [101, 102, 151]


def test_boot_id_is_primary_epoch_signal(tmp_path):
    """#52 punt 4: andere boot-id = nieuwe epoch, ook bij stijgende seq/up."""
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    store = dashboard.Store(maxlen=10)
    writer = dashboard.CsvWriter(str(tmp_path / "boot.csv"))
    session = {"last_seq": 100, "last_up": 5000, "boot_id": 0xAAAA,
               "store": store, "writer": writer}

    async def scenario():
        ws = FakeWs()
        # Zowel seq als up stijgen, maar de boot-id verandert -> reboot.
        await dashboard.request_replay(
            ws, session, {"hello": 1, "seq": 150, "up": 6000, "boot": 0xBBBB})
        assert ws.sent == [{"since": 150}]
        assert session["last_seq"] == 150
        assert session["boot_id"] == 0xBBBB
        assert store.last_seq == writer.last_seq == 150

        # Zelfde boot-id: gewone reconnect, geen reset.
        await dashboard.request_replay(
            ws, session, {"hello": 1, "seq": 160, "up": 6100, "boot": 0xBBBB})
        assert ws.sent[-1] == {"since": 150}
        assert session["last_seq"] == 150
        assert store.last_seq == writer.last_seq == 150

    asyncio.run(scenario())
    writer.close()


def test_equal_boot_id_lower_up_or_seq_still_resets_epoch(tmp_path):
    """B1: boot-id is een EXTRA signaal; de up/seq-fallback blijft altijd actief.

    Een gelijke boot-id mag de fallback niet uitschakelen: een reboot met een
    lagere up (of seq) moet nog steeds dedupe/CSV resetten, anders bevriezen
    grafiek en CSV en loopt `t` achteruit.
    """
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    async def scenario():
        # Lagere up, hogere seq: fallback op up.
        store = dashboard.Store(maxlen=10)
        writer = dashboard.CsvWriter(str(tmp_path / "same_boot_up.csv"))
        session = {"last_seq": 100, "last_up": 500, "boot_id": 0xAAAA,
                   "store": store, "writer": writer}
        ws = FakeWs()
        await dashboard.request_replay(
            ws, session, {"hello": 1, "seq": 150, "up": 2, "boot": 0xAAAA})
        assert ws.sent == [{"since": 150}]
        assert session["last_seq"] == 150
        assert store.last_seq == writer.last_seq == 150
        writer.close()

        # Lagere seq, hogere up: fallback op seq.
        store = dashboard.Store(maxlen=10)
        writer = dashboard.CsvWriter(str(tmp_path / "same_boot_seq.csv"))
        session = {"last_seq": 100, "last_up": 500, "boot_id": 0xAAAA,
                   "store": store, "writer": writer}
        ws = FakeWs()
        await dashboard.request_replay(
            ws, session, {"hello": 1, "seq": 4, "up": 600, "boot": 0xAAAA})
        assert ws.sent == [{"since": 4}]
        assert session["last_seq"] == 4
        assert store.last_seq == writer.last_seq == 4
        # Het eerste nieuwe frame wordt niet door dedupe weggegooid.
        msg = json.dumps({"v": 1, "seq": 5, "t": 0, "spd": {}})
        assert store.add(msg) is True
        assert writer.row(msg) is True
        writer.close()

    asyncio.run(scenario())


def test_ws_test_uses_telemetry_up_and_boot_id():
    """ws_test: last_up uit frames + boot-id als primaire reboot-detectie."""
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    session = {"last_seq": 100, "last_up": 1200, "boot_id": 0xAAAA}
    assert ws_test.note_received_frame(
        session, {"seq": 101, "t": 7_200_000, "up": 7200}) is True
    assert session["last_up"] == 7200

    async def scenario():
        ws = FakeWs()
        await ws_test.request_replay(
            ws, session, {"hello": 1, "seq": 150, "up": 8000, "boot": 0xBBBB})
        assert ws.sent == [{"since": 150}]
        assert session["last_seq"] == 150
        assert session["boot_id"] == 0xBBBB

    asyncio.run(scenario())


def test_ws_test_equal_boot_id_lower_up_or_seq_still_resets():
    """B1: ook ws_test.py laat de fallback altijd meewegen bij gelijke boot-id."""
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    async def scenario():
        session = {"last_seq": 100, "last_up": 500, "boot_id": 0xAAAA}
        ws = FakeWs()
        # Gelijke boot-id, lagere up, hogere seq -> epoch.
        await ws_test.request_replay(
            ws, session, {"hello": 1, "seq": 150, "up": 2, "boot": 0xAAAA})
        assert ws.sent == [{"since": 150}]
        assert session["last_seq"] == 150

        # Gelijke boot-id, lagere seq, hogere up -> epoch.
        session = {"last_seq": 100, "last_up": 500, "boot_id": 0xAAAA}
        ws = FakeWs()
        await ws_test.request_replay(
            ws, session, {"hello": 1, "seq": 4, "up": 600, "boot": 0xAAAA})
        assert ws.sent == [{"since": 4}]
        assert session["last_seq"] == 4

    asyncio.run(scenario())


def test_legacy_hello_without_seq_sends_no_since():
    """#52 punt 1: geen since naar oude firmware; dat zou T=0/S=0/M=0 zijn."""
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    async def scenario():
        ws = FakeWs()
        session = {"last_seq": None}
        assert await ws_test.request_replay(ws, session, {"hello": 1}) is False
        assert ws.sent == []
        assert session["last_seq"] is None

        # Ook een reconnect met oude dedupe-state mag geen since sturen als de
        # firmware geen seq in de hello heeft.
        reconnect = {"last_seq": 42}
        assert await ws_test.request_replay(ws, reconnect, {"hello": 1}) is False
        assert await dashboard.request_replay(ws, reconnect, {"hello": 1}) is False
        assert ws.sent == []
        assert reconnect["last_seq"] == 42

        # Niet-hello/legacy eerste bericht: evenmin een since sturen.
        assert await dashboard.request_replay(ws, {"last_seq": None}, {}) is False
        assert ws.sent == []

    asyncio.run(scenario())


class FakeWsStub:
    async def send(self, payload):        # noqa: D401 - stub
        return None


# ---------------------------------------------------- groundstation filter/dedup
def test_dashboard_filters_hello_and_non_telemetry():
    store = dashboard.Store(maxlen=10)
    store.add(json.dumps({"hello": 1, "seq": 99, "up": 1}))
    store.add(json.dumps({"seq": 100, "status": "geen telemetrie"}))
    assert store.count == 0
    store.add(json.dumps({"v": 1, "seq": 1, "t": 1000, "spd": {}}))
    assert store.count == 1
    _, _, last = store.snapshot()
    assert last["v"] == 1
    assert last["seq"] == 1


def test_store_and_csv_drop_duplicate_and_out_of_order_frames(tmp_path):
    store = dashboard.Store(maxlen=10)
    writer = dashboard.CsvWriter(str(tmp_path / "dedup.csv"))
    for seq in (1, 2, 2, 1, 3):
        msg = json.dumps({"v": 1, "seq": seq, "t": seq * 20, "spd": {}})
        store.add(msg)
        writer.row(msg)
    writer.close()
    assert store.count == 3
    with open(tmp_path / "dedup.csv", newline="") as f:
        rows = list(csv.DictReader(f))
    assert [int(r["seq"]) for r in rows] == [1, 2, 3]
    assert len(rows) == writer.rows == 3


def test_ws_test_tracks_only_received_telemetry_seq():
    session = {"last_seq": None}
    ws_test.note_received_frame(session, {"hello": 1, "seq": 99})
    assert session["last_seq"] is None
    assert ws_test.note_received_frame(session, {"seq": 4, "t": 10}) is True
    assert ws_test.note_received_frame(session, {"seq": 3, "t": 20}) is False
    assert ws_test.note_received_frame(session, {"seq": 4, "t": 30}) is False
    assert ws_test.note_received_frame(session, {"status": "geen telemetrie"}) is False
    assert session["last_seq"] == 4


def test_request_replay_fresh_uses_hello_and_reconnect_uses_last():
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    async def scenario():
        session = {"last_seq": None}
        ws = FakeWs()
        await ws_test.request_replay(ws, session, {"hello": 1, "seq": 80})
        assert ws.sent == [{"since": 80}]
        session["last_seq"] = 42
        await ws_test.request_replay(ws, session, {"hello": 1, "seq": 90})
        assert ws.sent[-1] == {"since": 42}

        fresh = {"last_seq": None}
        await dashboard.request_replay(ws, fresh, {"hello": 1, "seq": 90})
        assert ws.sent[-1] == {"since": 90}
        fresh["last_seq"] = 42
        await dashboard.request_replay(ws, fresh, {"hello": 1, "seq": 100})
        assert ws.sent[-1] == {"since": 42}

    asyncio.run(scenario())


def test_reconnect_after_rover_reboot_resets_sequence_epoch(tmp_path):
    class FakeWs:
        def __init__(self):
            self.sent = []

        async def send(self, payload):
            self.sent.append(json.loads(payload))

    async def scenario():
        # ws_test: een nieuwe, lagere hello.seq mag niet tegen oude dedupe
        # aanlopen; de eerste nieuwe telemetrie wordt meteen geaccepteerd.
        session = {"last_seq": 100}
        ws = FakeWs()
        await ws_test.request_replay(ws, session, {"hello": 1, "seq": 2})
        assert ws.sent[-1] == {"since": 2}
        assert ws_test.note_received_frame(session, {"seq": 3, "t": 20}) is True

        # Dashboard reset beide onafhankelijke dedupe-cursors mee.
        store = dashboard.Store(maxlen=10)
        writer = dashboard.CsvWriter(str(tmp_path / "epoch.csv"))
        session = {"last_seq": 100, "store": store, "writer": writer}
        await dashboard.request_replay(ws, session, {"hello": 1, "seq": 2})
        assert ws.sent[-1] == {"since": 2}
        assert store.last_seq == writer.last_seq == 2
        msg = json.dumps({"v": 1, "seq": 3, "t": 20, "spd": {}})
        assert store.add(msg) is True
        assert writer.row(msg) is True
        writer.close()

    asyncio.run(scenario())


# ---------------------------------------------------- ringbuffer + bounded replay
def test_sim_ringbuffer_evicts_and_replays_bounded():
    clock = FakeClock()
    sim = RoverSim(clock=clock.monotonic)
    for _ in range(10):
        clock.advance(20)
        sim._emit_frame()
    first = sim.replay_missed(0, max_count=3)
    assert [seq for seq, _payload in first] == [1, 2, 3]
    assert len(sim.replay_missed(8, max_count=8)) == 2
    assert sim.replay_missed(10) == []
    # Venster-evictie: na >2 s blijft alleen de recente historie.
    for _ in range(100):
        clock.advance(20)
        sim._emit_frame()
    remaining = sim.replay_missed(0, max_count=200)
    newest_t = json.loads(remaining[-1][1])["t"]
    assert all(newest_t - json.loads(payload)["t"] <= 2000
               for _seq, payload in remaining)


def test_sim_send_failure_keeps_cursor_and_resumes_without_duplicate():
    """Sim-pariteit: alleen een geslaagde send markeert een frame."""
    clock = FakeClock()
    sim = RoverSim(clock=clock.monotonic)
    for _ in range(5):
        clock.advance(20)
        sim._emit_frame()

    class FlakyWs:
        def __init__(self):
            self.sent = []
            self.failed = False

        async def send(self, payload):
            seq = json.loads(payload)["seq"]
            if seq == 2 and not self.failed:
                self.failed = True
                raise ConnectionError("geïnjecteerde enqueue-fout")
            self.sent.append(seq)

    async def scenario():
        ws = FlakyWs()
        state = sim_rover.ReplayClient(ws, cursor=0)
        state.awaiting_since = False
        state.replay_pending = True
        sim.client_states[ws] = state

        await sim_rover.replay_pump(sim)       # seq 1 ok, seq 2 fout
        assert state.cursor == 1 and state.replay_pending
        assert ws.sent == [1]
        await sim_rover.replay_pump(sim)       # hervat bij 2, geen dup van 1
        assert state.cursor == 5 and not state.replay_pending
        assert ws.sent == [1, 2, 3, 4, 5]

    asyncio.run(scenario())


# ---------------------------------------------------- echte WebSocket-e2e
def test_reconnect_since_one_second_dip_has_no_csv_gap_or_duplicates(tmp_path):
    """25 live + 50 gemist + 1 live: CSV seq 1..76, zonder gat/duplicaat."""
    clock = FakeClock()
    sim = RoverSim(clock=clock.monotonic)
    port = _free_port()
    csv_path = tmp_path / "dip.csv"
    store = dashboard.Store(maxlen=200)
    writer = dashboard.CsvWriter(str(csv_path))
    session = {"last_seq": None}

    async def scenario():
        server = await sim_rover.serve("127.0.0.1", port, sim,
                                       start_broadcaster=False)
        async with server:
            import websockets
            url = f"ws://127.0.0.1:{port}/ws"

            # 1) Eerste sessie: verse start op hello.seq en 25 live frames.
            async with websockets.connect(url) as ws:
                hello = json.loads(await asyncio.wait_for(ws.recv(), timeout=2))
                assert hello == sim.hello()
                await dashboard.request_replay(ws, session, hello)
                state = _one_state(sim)
                await asyncio.wait_for(state.since_event.wait(), timeout=2)
                receiver = asyncio.create_task(
                    dashboard.recv_loop(ws, store, writer, session))
                for _ in range(25):
                    clock.advance(20)
                    await sim_rover.telemetry_tick(sim, 0.02)
                await _wait_until(lambda: store.count == 25)
                await ws.close()
                await asyncio.wait_for(receiver, timeout=2)
            assert session["last_seq"] == 25
            await _wait_until(lambda: not sim.client_states)

            # 2) Precies 1 s zonder client: seq 26..75 komt alleen in de ring.
            for _ in range(50):
                clock.advance(20)
                sim._emit_frame()
            assert sim.seq == 75
            assert store.count == 25

            # 3) Reconnect vraagt since=25. Pomp gechunkd vóór nieuwe live.
            async with websockets.connect(url) as ws:
                hello = json.loads(await asyncio.wait_for(ws.recv(), timeout=2))
                assert hello["seq"] == 75
                await dashboard.request_replay(ws, session, hello)
                state = _one_state(sim)
                await asyncio.wait_for(state.since_event.wait(), timeout=2)
                assert state.cursor == 25
                receiver = asyncio.create_task(
                    dashboard.recv_loop(ws, store, writer, session))

                chunks = []
                previous = 0
                pumps = 0
                while state.replay_pending:
                    await sim_rover.replay_pump(sim)
                    pumps += 1
                    chunks.append(state.replay_frames - previous)
                    previous = state.replay_frames
                    assert pumps <= 10           # harde anti-oneindige-lus
                assert state.replay_frames == 50
                assert max(chunks) <= TLM_REPLAY_CHUNK
                assert sum(chunks) == 50
                await _wait_until(lambda: store.count == 75)
                assert store.count == 75         # nog geen extra live/dup

                # Nu pas live: seq 76 volgt op replay, niet ervóór of tweemaal.
                clock.advance(20)
                await sim_rover.telemetry_tick(sim, 0.02)
                await _wait_until(lambda: store.count == 76)
                await ws.close()
                await asyncio.wait_for(receiver, timeout=2)
            assert session["last_seq"] == 76

    try:
        asyncio.run(scenario())
    finally:
        writer.close()

    with open(csv_path, newline="") as f:
        rows = list(csv.DictReader(f))
    seqs = [int(row["seq"]) for row in rows]
    ts = [float(row["t"]) for row in rows]
    assert seqs == list(range(1, 77))         # geen gat én geen duplicaten
    assert store.count == writer.rows == 76
    assert all(b - a == pytest.approx(0.020) for a, b in zip(ts, ts[1:]))


def test_connect_only_hello_and_invalid_since_never_replays_or_drives():
    """Ongeldige since: geen historie, geen rijpad; volgende live komt gewoon."""
    clock = FakeClock()
    sim = RoverSim(clock=clock.monotonic)
    for _ in range(3):                       # historie die niet auto-replayt
        clock.advance(20)
        sim._emit_frame()
    port = _free_port()

    async def scenario():
        server = await sim_rover.serve("127.0.0.1", port, sim,
                                       start_broadcaster=False)
        async with server:
            import websockets
            async with websockets.connect(f"ws://127.0.0.1:{port}/ws") as ws:
                hello = json.loads(await asyncio.wait_for(ws.recv(), timeout=2))
                assert hello["hello"] == 1 and hello["seq"] == 3
                before = (sim.last_cmd_ms, sim.motor_enabled, sim.mode, sim.setpoint_L)
                await ws.send(json.dumps({"since": "x", "T": 100, "M": 1}))
                state = _one_state(sim)
                await asyncio.wait_for(state.since_event.wait(), timeout=2)
                assert state.cursor == 3 and not state.replay_pending
                assert (sim.last_cmd_ms, sim.motor_enabled, sim.mode,
                        sim.setpoint_L) == before

                # Als CONNECT stiekem historie stuurde, komt hier seq 1 i.p.v. 4.
                clock.advance(20)
                await sim_rover.telemetry_tick(sim, 0.02)
                frame = json.loads(await asyncio.wait_for(ws.recv(), timeout=2))
                assert frame["seq"] == 4

    asyncio.run(scenario())


def test_broadcaster_is_cancelled_when_server_closes():
    sim = RoverSim()
    port = _free_port()

    async def scenario():
        server = await sim_rover.serve("127.0.0.1", port, sim)
        task = sim._broadcaster_task
        assert task is not None and not task.done()
        server.close()
        await server.wait_closed()
        assert task.done()
        assert task.cancelled()

    asyncio.run(scenario())
