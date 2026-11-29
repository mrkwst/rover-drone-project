#!/usr/bin/env python3
"""
sim_rover.py - Nagebootste ESP32 rover (issue #25)
==================================================

Draait een WebSocket-server die zich gedraagt als de rover: hij stuurt 50 Hz
telemetrie en reageert op precies dezelfde commando's als de firmware. Zo kun je
het dashboard (#19) en `ws_test.py` testen ZONDER ESP32 - handig nu de Romi nog
onderweg is, en voor CI.

Gebruik:
    # Terminal 1 - de nep-rover
    python3 sim_rover.py                      # ws://0.0.0.0:8080/ws

    # Terminal 2 - de ground station erop richten
    python3 dashboard.py --ip 127.0.0.1 --port 8080 --pid-step 200
    python3 ws_test.py   --ip 127.0.0.1 --port 8080 --auto

Wat de sim wél doet: het protocol, het gedrag van de regelkring (eerste-orde
motormodel), de commando-timeout (500 ms), de noodstop, het richtingbewuste
obstakel-remmen en de encoder-tellers.

Wat de sim NIET doet: echte sensoren. Afstand/IMU/lijn zijn plausibele
constanten (met `--front-cm`/`--rear-cm` stel je de afstanden in).

Het commando-formaat en de telemetrie-velden zijn 1-op-1 overgenomen uit
`firmware/src/comms.cpp`.
"""

import argparse
import asyncio
import json
import math
import time

# ==================== CONSTANTEN (uit pinout.h / control_logic.h) ====================
TICKS_PER_WHEEL_REV = 12 * 2 * 120          # ENCODER_PPR * EDGES * GEAR_RATIO
WHEEL_CIRCUMFERENCE_MM = 70.0 * math.pi
TICKS_PER_MM = TICKS_PER_WHEEL_REV / WHEEL_CIRCUMFERENCE_MM

MOTOR_MAX_DUTY = 716
MAX_SPEED_MM_S = 350.0
MAX_TURN_MM_S = 200.0
RAMP_MM_S_PER_S = 100.0
CMD_TIMEOUT_MS = 500

US_STOP_CM = 10
US_RELEASE_CM = 15

# Motormodel (net als de firmware-simulatie, issue #23)
SIM_MAX_MM_S = 500.0
SIM_TAU_L = 0.40
SIM_TAU_R = 0.55

TELEMETRY_HZ = 50
TELEMETRY_DT = 1.0 / TELEMETRY_HZ

# Nagebootste firmwareversie (issue #36) - verschijnt als "fw" in de berichten.
SIM_FW_VERSION = "0.1.0"
# Nagebootste node-id (zwerm-voorbereiding) - verschijnt als "id".
SIM_NODE_ID = 1


# ==================== PURE HELPERS (spiegelen de firmware) ====================
def mix_differential(throttle: float, steer: float):
    """Additief: L = base+turn, R = base-turn, begrensd op +-MAX_SPEED."""
    base = (throttle / 100.0) * MAX_SPEED_MM_S
    turn = (steer / 100.0) * MAX_TURN_MM_S
    left = base + turn
    right = base - turn
    return (_clamp(left, -MAX_SPEED_MM_S, MAX_SPEED_MM_S),
            _clamp(right, -MAX_SPEED_MM_S, MAX_SPEED_MM_S))


def clamp_obstacle(mm_s: float, obst_front: bool, obst_rear: bool, enabled: bool) -> float:
    """Richtingbewust (#17): alleen de kant van het obstakel wordt geblokkeerd."""
    if not enabled:
        return mm_s
    if obst_front and mm_s > 0:
        return 0.0
    if obst_rear and mm_s < 0:
        return 0.0
    return mm_s


def ramp_setpoint(elapsed_s: float, rate: float, target: float) -> float:
    return min(rate * elapsed_s, target)


def _clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def _map(x, in_min, in_max, out_min, out_max):
    """Zoals de Arduino `map()`: gehele deling die naar nul afkapt."""
    return int((x - in_min) * (out_max - out_min) / (in_max - in_min)) + out_min


# ==================== DE NEP-ROVER ====================
class RoverSim:
    """Houdt de volledige toestand bij. Puur Python, geen I/O."""

    def __init__(self, front_cm: int = 45, rear_cm: int = 120):
        self.front_cm = front_cm
        self.rear_cm = rear_cm
        self.clients = 0
        self._t0 = time.monotonic()
        self.reset()

    def reset(self):
        self.speed_L = 0.0
        self.speed_R = 0.0
        self.enc_L = 0
        self.enc_R = 0

        self.setpoint_L = 0.0
        self.setpoint_R = 0.0
        self.pwm_L = 0
        self.pwm_R = 0
        self.out_L = 0.0
        self.out_R = 0.0

        self.mode = 0
        self.estop = False
        self.sim = False                    # de firmware "simulatiemodus"-vlag
        self.obst_stop_enabled = True
        self.obst_front = False
        self.obst_rear = False

        self.motor_enabled = False
        self.last_cmd_ms = self._now_ms()

        self.test_ramp_active = False
        self.test_ramp_start_ms = 0
        self.test_ramp_target = 0.0

    # ---------- tijd ----------
    def _now_ms(self) -> int:
        return int((time.monotonic() - self._t0) * 1000)

    # ---------- commando's (spiegelt handle_ws_command) ----------
    def handle_command(self, d: dict):
        if not isinstance(d, dict):
            return

        # Adressering: {"id":N} voor node N; 0 of afwezig = broadcast.
        tid = d.get("id")
        if isinstance(tid, int) and not isinstance(tid, bool) and tid not in (0, SIM_NODE_ID):
            return

        # Hartslag: houdt de verbinding levend, maar ververst BEWUST NIET de
        # motortimeout (#20) - de rover mag niet doorrijden op alleen hartslagen.
        if "hb" in d:
            return

        self.last_cmd_ms = self._now_ms()
        self.mode = int(d.get("M", 0) or 0)
        estop_clear = bool(d.get("E", False))

        # Obstakel-rem aan/uit (#17)
        if "obst" in d:
            v = d["obst"]
            self.obst_stop_enabled = bool(v) if isinstance(v, bool) else (int(v) != 0)

        # Simulatievlag (#23)
        if "sim" in d:
            v = d["sim"]
            self.sim = bool(v) if isinstance(v, bool) else (int(v) != 0)

        # Test-modi (#15)
        want_ramp = bool(d.get("ramp", False))
        has_step = "step" in d
        step_ms = int(d.get("step", 0) or 0)

        if want_ramp or has_step:
            self.estop = False
            self.motor_enabled = True
            self.mode = 1
            if want_ramp:
                if not self.test_ramp_active:
                    self.start_test_ramp(step_ms if step_ms > 0 else MAX_SPEED_MM_S)
            else:
                self.test_ramp_active = False
                sp = _clamp(float(step_ms), -MAX_SPEED_MM_S, MAX_SPEED_MM_S)
                self.setpoint_L = sp
                self.setpoint_R = sp
            return

        if self.mode == 2 or estop_clear:
            # Noodstop wissen - start de motoren NIET automatisch
            self.estop = False
            self.motor_enabled = False
        elif self.mode in (0, 1):
            self.test_ramp_active = False
            # Noodstop actief? Rijcommando negeren - wissen moet bewust (#37).
            if not self.estop:
                self.motor_enabled = True
                if self.mode == 0:
                    self._drive_open_loop(int(d.get("T", 0) or 0), int(d.get("S", 0) or 0))
                else:
                    self._drive_pid(int(d.get("T", 0) or 0), int(d.get("S", 0) or 0))

    def start_test_ramp(self, target_mm_s: float):
        self.test_ramp_target = _clamp(float(target_mm_s), 0.0, MAX_SPEED_MM_S)
        self.test_ramp_start_ms = self._now_ms()
        self.test_ramp_active = True

    def _drive_open_loop(self, throttle: int, steer: int):
        left = _map(_clamp(throttle + steer, -200, 200), -200, 200, -MOTOR_MAX_DUTY, MOTOR_MAX_DUTY)
        right = _map(_clamp(throttle - steer, -200, 200), -200, 200, -MOTOR_MAX_DUTY, MOTOR_MAX_DUTY)
        self.pwm_L = int(clamp_obstacle(left, self.obst_front, self.obst_rear, self.obst_stop_enabled))
        self.pwm_R = int(clamp_obstacle(right, self.obst_front, self.obst_rear, self.obst_stop_enabled))

    def _drive_pid(self, throttle: int, steer: int):
        sp_l, sp_r = mix_differential(throttle, steer)
        self.setpoint_L = clamp_obstacle(sp_l, self.obst_front, self.obst_rear, self.obst_stop_enabled)
        self.setpoint_R = clamp_obstacle(sp_r, self.obst_front, self.obst_rear, self.obst_stop_enabled)

    # ---------- fysica + tijd (elke telemetrie-tick) ----------
    def advance(self, dt: float):
        if dt <= 0:
            return

        # Commando-timeout (alleen als de motoren aan stonden)
        if self.motor_enabled and not self.estop \
                and (self._now_ms() - self.last_cmd_ms) > CMD_TIMEOUT_MS:
            self.estop = True
            self.motor_enabled = False
            self.setpoint_L = self.setpoint_R = 0.0

        # Test-ramp bijwerken (houdt zichzelf in leven, net als de firmware)
        if self.test_ramp_active:
            elapsed = (self._now_ms() - self.test_ramp_start_ms) / 1000.0
            sp = ramp_setpoint(elapsed, RAMP_MM_S_PER_S, self.test_ramp_target)
            if sp >= self.test_ramp_target:
                self.test_ramp_active = False
            self.setpoint_L = sp
            self.setpoint_R = sp
            self.last_cmd_ms = self._now_ms()

        # Doelsnelheid per wiel
        if self.estop:
            tgt_L = tgt_R = 0.0
        elif self.mode == 0:
            tgt_L = (self.pwm_L / MOTOR_MAX_DUTY) * SIM_MAX_MM_S
            tgt_R = (self.pwm_R / MOTOR_MAX_DUTY) * SIM_MAX_MM_S
        else:
            tgt_L = clamp_obstacle(self.setpoint_L, self.obst_front, self.obst_rear, self.obst_stop_enabled)
            tgt_R = clamp_obstacle(self.setpoint_R, self.obst_front, self.obst_rear, self.obst_stop_enabled)

        # Eerste-orde motormodel
        self.speed_L += (tgt_L - self.speed_L) * min(1.0, dt / SIM_TAU_L)
        self.speed_R += (tgt_R - self.speed_R) * min(1.0, dt / SIM_TAU_R)

        # Encoders
        self.enc_L += int(round(self.speed_L * TICKS_PER_MM * dt))
        self.enc_R += int(round(self.speed_R * TICKS_PER_MM * dt))

        # PID-uitgave (proxy) + toegepaste PWM
        self.out_L = (tgt_L / SIM_MAX_MM_S) * MOTOR_MAX_DUTY
        self.out_R = (tgt_R / SIM_MAX_MM_S) * MOTOR_MAX_DUTY
        if self.estop:
            self.pwm_L = self.pwm_R = 0
        else:
            self.pwm_L = int(_clamp(self.out_L, -MOTOR_MAX_DUTY, MOTOR_MAX_DUTY))
            self.pwm_R = int(_clamp(self.out_R, -MOTOR_MAX_DUTY, MOTOR_MAX_DUTY))

        # Obstakels met hysterese
        if self.front_cm < US_STOP_CM and not self.obst_front:
            self.obst_front = True
        elif self.front_cm > US_RELEASE_CM and self.obst_front:
            self.obst_front = False
        if self.rear_cm < US_STOP_CM and not self.obst_rear:
            self.obst_rear = True
        elif self.rear_cm > US_RELEASE_CM and self.obst_rear:
            self.obst_rear = False

    # ---------- berichten ----------
    def hello(self) -> dict:
        return {"hello": 1, "estop": self.estop, "sim": self.sim,
                "up": self._now_ms() // 1000, "fw": SIM_FW_VERSION, "id": SIM_NODE_ID}

    def telemetry(self) -> dict:
        bat = 7.8
        return {
            "t": self._now_ms(),
            "up": self._now_ms() // 1000,
            "cl": self.clients,
            "fw": SIM_FW_VERSION,
            "id": SIM_NODE_ID,
            "dF": self.front_cm,
            "dR": self.rear_cm,
            "bat": bat,
            "imu": {"r": 0.0, "p": 0.0, "y": 0.0},
            "enc": {"L": self.enc_L, "R": self.enc_R},
            "spd": {
                "L": round(self.speed_L),
                "R": round(self.speed_R),
                "setL": round(self.setpoint_L),
                "setR": round(self.setpoint_R),
                "pwmL": self.pwm_L,
                "pwmR": self.pwm_R,
                "outL": round(self.out_L),
                "outR": round(self.out_R),
            },
            "line": 0.0,
            "mode": self.mode,
            "estop": self.estop,
            "sim": self.sim,
            "obst": {"F": self.obst_front, "R": self.obst_rear, "on": self.obst_stop_enabled},
        }


# ==================== SERVER ====================
def make_handler(sim: RoverSim):
    async def handler(websocket, path=None):        # path: legacy-API, ongebruikt
        sim.clients += 1
        sender = None
        try:
            await websocket.send(json.dumps(sim.hello()))
            sender = asyncio.create_task(_telemetry_loop(websocket, sim))
            try:
                async for message in websocket:
                    try:
                        sim.handle_command(json.loads(message))
                    except (ValueError, TypeError):
                        continue
            except Exception:                        # noqa: BLE001 - client weg
                pass
        finally:
            if sender:
                sender.cancel()
            sim.clients = max(0, sim.clients - 1)
            if sim.clients == 0:
                # Laatste client weg -> motoren uit + noodstop (net als de rover)
                sim.estop = True
                sim.motor_enabled = False
    return handler


async def _telemetry_loop(websocket, sim: RoverSim):
    last = time.monotonic()
    while True:
        now = time.monotonic()
        dt = now - last
        last = now
        sim.advance(dt)
        try:
            await websocket.send(json.dumps(sim.telemetry()))
        except Exception:                            # noqa: BLE001 - verbinding weg
            return
        await asyncio.sleep(max(0.0, TELEMETRY_DT - (time.monotonic() - now)))


async def serve(host: str, port: int, sim: RoverSim):
    import websockets
    handler = make_handler(sim)
    return await websockets.serve(handler, host, port)


async def _amain(args):
    sim = RoverSim(front_cm=args.front_cm, rear_cm=args.rear_cm)
    server = await serve(args.host, args.port, sim)
    print(f"🤖 Nep-rover draait op ws://{args.host}:{args.port}/ws")
    print(f"   dF={args.front_cm}cm  dR={args.rear_cm}cm  (Ctrl+C stopt)")
    print("   Ground station:  python3 dashboard.py --ip 127.0.0.1 --port "
          f"{args.port} --pid-step 200")
    async with server:
        await asyncio.Future()                       # tot Ctrl+C


def main():
    ap = argparse.ArgumentParser(description="Nagebootste ESP32 rover (#25)")
    ap.add_argument("--host", default="0.0.0.0", help="Bind-adres (default: 0.0.0.0)")
    ap.add_argument("--port", type=int, default=8080, help="Poort (default: 8080)")
    ap.add_argument("--front-cm", type=int, default=45, help="Afstand voor (cm)")
    ap.add_argument("--rear-cm", type=int, default=120, help="Afstand achter (cm)")
    args = ap.parse_args()
    try:
        asyncio.run(_amain(args))
    except KeyboardInterrupt:
        print("\n👋 gestopt")


if __name__ == "__main__":
    main()
