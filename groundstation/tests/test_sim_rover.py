"""Tests voor sim_rover.py: protocol, gedrag en een end-to-end run (issue #25)."""

import asyncio
import json
import socket

import sim_rover
from sim_rover import RoverSim, mix_differential


def _free_port() -> int:
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


# ==================== pure logica ====================
def test_mix_differential():
    assert mix_differential(100, 0) == (350.0, 350.0)
    assert mix_differential(0, 100) == (200.0, -200.0)
    # T=100,S=100 -> links begrensd op 350, rechts 150
    assert mix_differential(100, 100) == (350.0, 150.0)


# ==================== commando's ====================
def test_pid_step_sets_setpoints():
    sim = RoverSim()
    sim.handle_command({"step": 200, "M": 1})
    assert sim.setpoint_L == 200.0
    assert sim.setpoint_R == 200.0
    assert sim.mode == 1
    assert sim.estop is False


def test_command_addressing_by_node_id():
    sim = RoverSim()
    sim.handle_command({"id": 2, "T": 100, "S": 0, "M": 1})   # voor een andere node
    assert sim.motor_enabled is False
    sim.handle_command({"id": 1, "T": 100, "S": 0, "M": 1})   # voor deze node
    assert sim.motor_enabled is True
    sim.handle_command({"T": 50, "S": 0, "M": 1})              # broadcast (geen id)
    assert sim.setpoint_L == 175.0


def test_manual_drive_sets_pwm():
    sim = RoverSim()
    sim.handle_command({"T": 50, "S": 0, "M": 0})
    assert sim.mode == 0
    assert sim.pwm_L > 0
    assert sim.pwm_R > 0


def test_drive_accelerates_toward_setpoint():
    sim = RoverSim()
    for _ in range(100):
        sim.handle_command({"T": 100, "S": 0, "M": 1})   # setpoint 350
        sim.advance(0.02)
    assert sim.speed_L > 100
    assert sim.enc_L > 0


def test_estop_clear():
    sim = RoverSim()
    sim.estop = True
    sim.handle_command({"M": 2})
    assert sim.estop is False


def test_drive_ignored_while_estop():
    sim = RoverSim()
    sim.estop = True
    sim.handle_command({"T": 100, "S": 0, "M": 1})
    assert sim.motor_enabled is False        # genegeerd (#37)
    sim.advance(0.02)
    assert abs(sim.speed_L) < 1.0            # geen beweging

    sim.handle_command({"M": 2})             # bewust wissen
    sim.handle_command({"T": 100, "S": 0, "M": 1})
    assert sim.motor_enabled is True         # nu rijdt het
    assert sim.setpoint_L == 350.0


def test_command_timeout_stops():
    sim = RoverSim()
    sim.handle_command({"T": 50, "S": 0, "M": 1})
    assert sim.estop is False
    sim.last_cmd_ms -= 1000          # doe alsof het commando lang geleden was
    sim.advance(0.02)
    assert sim.estop is True


def test_hartslag_refresht_timeout_niet():
    sim = RoverSim()
    sim.handle_command({"T": 50, "S": 0, "M": 1})
    oud = sim.last_cmd_ms
    sim.handle_command({"hb": 1})
    assert sim.last_cmd_ms == oud     # hartslag ververst de timeout NIET (#20)


# ==================== obstakels (#17) ====================
def test_obstacle_blocks_only_that_direction():
    sim = RoverSim(front_cm=5)        # obstakel vóór
    sim.advance(0.02)
    assert sim.obst_front is True

    sim.handle_command({"T": 100, "S": 0, "M": 1})
    assert sim.setpoint_L == 0.0      # vooruit geblokkeerd
    assert sim.setpoint_R == 0.0

    sim.handle_command({"T": -100, "S": 0, "M": 1})
    assert sim.setpoint_L < 0.0       # achteruit (wegrijden) mag wél


def test_obstacle_release_hysteresis():
    sim = RoverSim(front_cm=5)
    sim.advance(0.02)
    assert sim.obst_front is True
    sim.front_cm = 12                 # tussen STOP en RELEASE -> blijft
    sim.advance(0.02)
    assert sim.obst_front is True
    sim.front_cm = 20                 # boven RELEASE -> vrij
    sim.advance(0.02)
    assert sim.obst_front is False


# ==================== berichten ====================
def test_hello_and_telemetry_shape():
    sim = RoverSim()
    assert sim.hello()["hello"] == 1
    assert sim.hello()["fw"] == "0.1.0"
    assert sim.hello()["id"] == 1
    tel = sim.telemetry()
    for k in ("t", "fw", "id", "dF", "dR", "bat", "imu", "enc", "spd",
              "line", "mode", "estop", "sim", "obst"):
        assert k in tel, k
    for k in ("L", "R", "setL", "setR", "pwmL", "pwmR", "outL", "outR"):
        assert k in tel["spd"], k
    # moet JSON-serialiseerbaar zijn (het is een WebSocket-bericht)
    json.dumps(tel)


# ==================== end-to-end over een echte WebSocket ====================
def test_end_to_end_websocket():
    sim = RoverSim()
    port = _free_port()

    async def scenario():
        server = await sim_rover.serve("127.0.0.1", port, sim)
        async with server:
            import websockets
            async with websockets.connect(f"ws://127.0.0.1:{port}/ws") as ws:
                hello = json.loads(await asyncio.wait_for(ws.recv(), timeout=3))
                assert hello["hello"] == 1

                await ws.send(json.dumps({"T": 100, "S": 0, "M": 1}))
                got = None
                for _ in range(80):
                    d = json.loads(await asyncio.wait_for(ws.recv(), timeout=3))
                    if d.get("spd", {}).get("setL") == 350:
                        got = d
                        break
                assert got is not None, "setpoint niet op 350 gezien"
                assert got["mode"] == 1
                assert got["cl"] == 1

    asyncio.run(scenario())
