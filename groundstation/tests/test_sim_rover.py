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
    assert sim.hello()["seq"] == 0
    assert 0 <= sim.hello()["boot"] <= 0xFFFFFFFF
    assert sim.hello()["boot"] == sim.boot_id
    tel = sim.telemetry()
    for k in ("v", "seq", "t", "fw", "id", "dF", "dR", "bat", "imu", "enc", "spd",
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
                # Nieuw client-gestuurd protocol (#30): eerst since, daarna
                # replay/live. Verse client start op hello.seq (geen historie).
                await ws.send(json.dumps({"since": hello["seq"]}))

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


# ==================== issue #34: spannings-bewuste sim + sim_v_bat ====================
from sim_rover import (  # noqa: E402
    BAT_NOMINAL,
    MOTOR_MAX_DUTY,
    MAX_SPEED_MM_S,
    SIM_MAX_MM_S,
    battery_feedforward_duty,
    clamp_obstacle_pwm,
    duty_with_feedforward,
    sim_target_speed_mm_s,
)


def test_constants_tied_to_firmware():
    """Constanten gelijkgetrokken met pinout.h / control_logic.h (issue #34)."""
    assert BAT_NOMINAL == 7.4
    assert MOTOR_MAX_DUTY == 716
    assert MAX_SPEED_MM_S == 350.0
    assert SIM_MAX_MM_S == MAX_SPEED_MM_S   # firmware: SIM_MAX_MM_S = MAX_SPEED_MM_S


def test_sim_v_bat_command_sets_value():
    sim = RoverSim()
    assert sim.sim_v_bat == BAT_NOMINAL
    sim.handle_command({"sim_v_bat": 6.6})
    assert sim.sim_v_bat == 6.6
    sim.handle_command({"sim_v_bat": 8})   # int telt ook (ArduinoJson is<int>)
    assert sim.sim_v_bat == 8.0


def test_sim_v_bat_command_ignores_invalid():
    sim = RoverSim()
    sim.handle_command({"sim_v_bat": 6.6})
    for bad in (0, -1, -7.4, 0.0, True, False, float("nan"), "7.4", None, {}):
        sim.handle_command({"sim_v_bat": bad})
        assert sim.sim_v_bat == 6.6, bad


def test_sim_v_bat_echo_in_telemetry():
    """Maak sim_v_bat zichtbaar in de telemetrie/sim (issue #34, req 3).

    Firmware-pariteit (comms.cpp): `sim_v_bat` echo't ALLEEN in simulatiemodus
    (`sim` == true); buiten sim is het veld afwezig.
    """
    sim = RoverSim()
    # buiten simulatiemodus: geen echo
    tel = sim.telemetry()
    assert tel["sim"] is False
    assert "sim_v_bat" not in tel
    sim.handle_command({"sim": 1})
    tel = sim.telemetry()
    assert tel["sim"] is True
    assert tel["sim_v_bat"] == BAT_NOMINAL
    sim.handle_command({"sim_v_bat": 7.0})
    tel = sim.telemetry()
    assert tel["sim"] is True
    assert tel["sim_v_bat"] == 7.0
    json.dumps(tel)  # blijft JSON-serialiseerbaar
    # sim uit -> echo weg
    sim.handle_command({"sim": 0})
    assert "sim_v_bat" not in sim.telemetry()


def test_battery_feedforward_duty_formula_parity():
    """duty_ff = (setpoint/MAX_SPEED) * MOTOR_MAX_DUTY * (BAT_NOMINAL/v_bat)."""
    assert battery_feedforward_duty(0.0, BAT_NOMINAL) == 0.0
    ff = battery_feedforward_duty(MAX_SPEED_MM_S, BAT_NOMINAL)
    assert abs(ff - MOTOR_MAX_DUTY) < 0.01
    # lagere accuspanning -> hogere duty_ff
    assert battery_feedforward_duty(100.0, 6.6) > battery_feedforward_duty(100.0, 8.4)
    # ongeldige accumeting -> geen feed-forward
    assert battery_feedforward_duty(100.0, 0.0) == 0.0
    assert battery_feedforward_duty(100.0, -7.4) == 0.0
    assert battery_feedforward_duty(100.0, float("nan")) == 0.0


def test_duty_with_feedforward_clamps_total():
    d = duty_with_feedforward(9999.0, MAX_SPEED_MM_S, BAT_NOMINAL, MOTOR_MAX_DUTY)
    assert d == MOTOR_MAX_DUTY
    d = duty_with_feedforward(-9999.0, -MAX_SPEED_MM_S, BAT_NOMINAL, MOTOR_MAX_DUTY)
    assert d == -MOTOR_MAX_DUTY
    # PID-only bij ongeldige spanning
    assert duty_with_feedforward(50.0, MAX_SPEED_MM_S, 0.0, MOTOR_MAX_DUTY) == 50


def test_sim_target_speed_scales_with_duty_and_voltage():
    full = sim_target_speed_mm_s(MOTOR_MAX_DUTY, MOTOR_MAX_DUTY, BAT_NOMINAL, SIM_MAX_MM_S, BAT_NOMINAL)
    assert abs(full - SIM_MAX_MM_S) < 0.01
    half = sim_target_speed_mm_s(MOTOR_MAX_DUTY / 2, MOTOR_MAX_DUTY, BAT_NOMINAL, SIM_MAX_MM_S, BAT_NOMINAL)
    assert abs(half - full / 2.0) < 0.01
    # snelheid ∝ duty × v_bat
    low = sim_target_speed_mm_s(MOTOR_MAX_DUTY / 2, MOTOR_MAX_DUTY, BAT_NOMINAL * 0.9, SIM_MAX_MM_S, BAT_NOMINAL)
    assert abs(low - half * 0.9) < 0.01


def test_outL_outR_is_applied_minus_duty_ff():
    """spd.outL/outR = PID-uitgave EXCLUSIEF duty_ff (firmware-pariteit, issue #34).

    Firmware: spd.outL/outR = pid_output (excl. duty_ff); in sim doorgaans ~0.
    Nep-rover heeft geen eigen PID (pid_out=0): out_L = applied_duty - duty_ff
    (PID-restfout), niet duty_ff. ~0 tenzij een clamp (motor-max/obstakel)
    de toegepaste duty afknijpt.
    """
    sim = RoverSim()
    # lage accuspanning + vol setpoint -> duty_ff > MOTOR_MAX -> applied
    # geklemd op +MOTOR_MAX_DUTY; PID-restfout = applied - duty_ff < 0.
    sim.handle_command({"sim": 1, "sim_v_bat": 6.6, "step": 350, "M": 1})
    sim.last_cmd_ms = sim._now_ms()      # houd de commando-timeout uit deze test
    for _ in range(100):
        sim.advance(0.02)
    spd = sim.telemetry()["spd"]
    duty_ff = sim_rover.battery_feedforward_duty(350.0, 6.6)
    # out == applied - duty_ff (niet duty_ff, niet applied)
    assert spd["outL"] == round(spd["pwmL"] - duty_ff)
    assert spd["outR"] == round(spd["pwmR"] - duty_ff)
    assert spd["outL"] != round(duty_ff)
    # motor-max clamp -> applied == MOTOR_MAX_DUTY, restfout < 0
    assert spd["pwmL"] == MOTOR_MAX_DUTY
    assert spd["outL"] < 0


def test_outL_outR_approx_zero_without_clamp():
    """Zonder clamping is applied ~ duty_ff -> PID-restfout ~0 (in sim ~0)."""
    sim = RoverSim()
    sim.handle_command({"sim": 1, "step": 200, "M": 1})
    sim.last_cmd_ms = sim._now_ms()
    for _ in range(200):
        sim.advance(0.02)
    spd = sim.telemetry()["spd"]
    assert abs(spd["outL"]) <= 1
    assert abs(spd["outR"]) <= 1
    # applied = duty_ff (+~0 restfout)
    assert spd["pwmL"] > 0


def test_obstacle_clamp_blocks_feedforward_direction():
    """Feed-forward omzeilt de obstakel-rem niet (#26 + #34)."""
    pwm = duty_with_feedforward(10.0, 200.0, BAT_NOMINAL, MOTOR_MAX_DUTY)
    assert pwm > 0
    assert clamp_obstacle_pwm(pwm, obst_front=True, obst_rear=False, enabled=True) == 0
    assert clamp_obstacle_pwm(pwm, obst_front=False, obst_rear=False, enabled=True) == pwm


def test_voltage_aware_speed_constant_when_sim_v_bat_drops():
    """Zelfde model als firmware (#34): dalende sim_v_bat laat snelheid gelijk.

    Feed-forward schaalt de duty omhoog met BAT_NOMINAL/sim_v_bat; het
    motormodel snelheid ∝ duty × sim_v_bat laat dat weer wegvallen, terwijl
    de applied duty (pwm) meeschaalt -> effect afleesbaar.
    """
    def run(v_bat: float):
        sim = RoverSim()
        # setpoint 200 mm/s (niet MAX_SPEED, anders satureert duty_ff op 716)
        # sim=1 zodat de sim_v_bat-echo in de telemetrie verschijnt (firmware-pariteit)
        sim.handle_command({"sim": 1, "sim_v_bat": v_bat, "step": 200})
        sim.last_cmd_ms = sim._now_ms()      # houd de commando-timeout uit deze test
        for _ in range(200):
            sim.advance(0.02)
        return sim

    full = run(8.4)
    low = run(6.6)
    # snelheid blijft ~setpoint bij beide spanningen (feed-forward cancelt v_bat)
    sp_full = full.setpoint_L
    assert abs(full.speed_L - sp_full) < 5.0
    assert abs(low.speed_L - sp_full) < 5.0
    # maar de applied duty schaalt mee met BAT_NOMINAL / sim_v_bat -> effect zichtbaar
    assert low.pwm_L > full.pwm_L > 0
    # echo in telemetrie klopt
    assert low.telemetry()["sim_v_bat"] == 6.6
    assert full.telemetry()["sim_v_bat"] == 8.4
