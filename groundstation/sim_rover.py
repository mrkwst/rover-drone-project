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
import random
import time
from collections import deque
from typing import Optional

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

# Motormodel (net als de firmware-simulatie, issue #23 + #34)
# Gelijkgetrokken met firmware (control.cpp / control_logic.h / pinout.h):
# snelheid ∝ toegepaste duty × accuspanning; volle duty + BAT_NOMINAL ->
# MAX_SPEED_MM_S; SIM_MAX_MM_S == MAX_SPEED_MM_S; feed-forward duty_ff zoals
# battery_feedforward_duty; gesimuleerde accuspanning sim_v_bat (default
# BAT_NOMINAL, zetbaar met {"sim_v_bat":X}; zie comms.cpp).
SIM_MAX_MM_S = MAX_SPEED_MM_S
SIM_TAU_L = 0.40
SIM_TAU_R = 0.55
BAT_NOMINAL = 7.4                       # pinout.h BAT_NOMINAL (V)

# ---------- telemetrie (issue #30, pariteit met firmware) ----------
# Telemetrie-schema-versie `"v":1` in elk frame.
TELEMETRY_SCHEMA_VERSION = 1
# Instelbare rate `{"tlm":N}` (Hz), default 50, begrensd.
TELEMETRY_RATE_HZ = 50
TELEMETRY_RATE_MIN_HZ = 1.0
TELEMETRY_RATE_MAX_HZ = 100.0
TELEMETRY_HZ = TELEMETRY_RATE_HZ          # achterwaarts compatibel
TELEMETRY_DT = 1.0 / TELEMETRY_RATE_HZ
# Ringbuffer: laatste ~2 s + capacity; client vraagt replay met {"since":N}.
TLM_BUFFER_FRAMES = 200
TLM_BUFFER_WINDOW_MS = 2000
TLM_REPLAY_CHUNK = 8
UINT32_MAX = 0xFFFFFFFF

# Nagebootste firmwareversie (issue #36) - verschijnt als "fw" in de berichten.
SIM_FW_VERSION = "0.1.0"
# Nagebootste node-id (zwerm-voorbereiding) - verschijnt als "id".
SIM_NODE_ID = 1


def tlm_rate_clamp(hz, fallback=float(TELEMETRY_RATE_HZ)):
    """Begrens een gevraagde rate (Hz); ongeldig/NaN -> default; buiten bereik -> klem.

    Spiegelt tlm_rate_clamp in firmware/src/control_logic.h. bool is geen rate.
    """
    if isinstance(hz, bool) or not isinstance(hz, (int, float)):
        return fallback
    hz = float(hz)
    if hz != hz:                                  # NaN
        return fallback
    if hz < TELEMETRY_RATE_MIN_HZ:
        return TELEMETRY_RATE_MIN_HZ
    if hz > TELEMETRY_RATE_MAX_HZ:
        return TELEMETRY_RATE_MAX_HZ
    return hz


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


def clamp_obstacle_pwm(pwm: int, obst_front: bool, obst_rear: bool, enabled: bool) -> int:
    """Richtingbewuste rem op de toegepaste PWM (#26), spiegelt clamp_obstacle_pwm."""
    if not enabled:
        return pwm
    if obst_front and pwm > 0:
        return 0
    if obst_rear and pwm < 0:
        return 0
    return pwm


def battery_feedforward_duty(setpoint_mm_s: float, v_bat: float,
                             max_speed_mm_s: float = MAX_SPEED_MM_S,
                             motor_max_duty: int = MOTOR_MAX_DUTY,
                             bat_nominal: float = BAT_NOMINAL) -> float:
    """duty_ff = (setpoint / MAX_SPEED_MM_S) * MOTOR_MAX_DUTY * (BAT_NOMINAL / v_bat).

    Ongeldige/ontbrekende accumeting (<= 0 / NaN) -> geen feed-forward (0),
    spiegelt battery_feedforward_duty in control_logic.h (issue #34).
    """
    if not (v_bat > 0.0):        # NaN -> not True; keert hier ook uit (geen /0)
        return 0.0
    duty_ff = (setpoint_mm_s / max_speed_mm_s) * motor_max_duty * (bat_nominal / v_bat)
    if math.isnan(duty_ff):      # NaN-guard, zoals duty_ff != duty_ff in C
        return 0.0
    return duty_ff


def duty_with_feedforward(pid_out: float, setpoint_mm_s: float, v_bat: float,
                          motor_max_duty: int = MOTOR_MAX_DUTY, **kw) -> int:
    """PWM-duty = PID-restfout + duty_ff, begrensd op +-motor_max_duty, trunceert."""
    total = pid_out + battery_feedforward_duty(setpoint_mm_s, v_bat, **kw)
    if math.isnan(total):        # NaN-guard
        return 0
    total = _clamp(total, -motor_max_duty, motor_max_duty)
    return int(total)  # trunceren naar nul, zoals (int) in C


def sim_applied_duty(pid_out: float, setpoint_mm_s: float, v_bat: float,
                     motor_max_duty: int = MOTOR_MAX_DUTY, auto_mode: bool = True) -> int:
    """Toegepaste duty voor het sim-model; 0 in handmatige modus (sim_applied_duty)."""
    if not auto_mode:
        return 0
    return duty_with_feedforward(pid_out, setpoint_mm_s, v_bat, motor_max_duty)


def sim_target_speed_mm_s(applied_duty: float, motor_max_duty: float, v_bat: float,
                          sim_max_at_nominal_mm_s: float = SIM_MAX_MM_S,
                          bat_nominal: float = BAT_NOMINAL) -> float:
    """Spannings-bewust motormodel: snelheid ∝ duty × v_bat (issue #34).

    Volle duty + v_bat == bat_nominal -> sim_max_at_nominal_mm_s; spiegelt
    sim_target_speed_mm_s in control_logic.h.
    """
    if motor_max_duty <= 0.0 or bat_nominal <= 0.0:
        return 0.0
    return (applied_duty / motor_max_duty) * sim_max_at_nominal_mm_s * (v_bat / bat_nominal)


def ramp_setpoint(elapsed_s: float, rate: float, target: float) -> float:
    return min(rate * elapsed_s, target)


def _clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def _map(x, in_min, in_max, out_min, out_max):
    """Zoals de Arduino `map()`: gehele deling die naar nul afkapt."""
    return int((x - in_min) * (out_max - out_min) / (in_max - in_min)) + out_min


# ==================== DE NEP-ROVER ====================
class ReplayClient:
    """Per-client replay-cursor; cursor schuift pas na een geslaagde send."""

    def __init__(self, websocket, cursor: int):
        self.websocket = websocket
        self.cursor = cursor
        self.awaiting_since = True
        self.replay_pending = False
        self.replay_frames = 0
        # Deterministische tests kunnen wachten tot het since-commando verwerkt
        # is, in plaats van op een arbitraire sleep/tijdsduur te vertrouwen.
        self.since_event = asyncio.Event()


class RoverSim:
    """Houdt de volledige toestand bij. Pure state + optionele WS-transport."""

    def __init__(self, front_cm: int = 45, rear_cm: int = 120, clock=None):
        self.front_cm = front_cm
        self.rear_cm = rear_cm
        self.clients = 0
        self._clock = clock or time.monotonic   # injecteerbare klok voor e2e
        self._t0 = self._clock()
        # Willekeurige boot-id per gesimuleerde firmwarestart (#52 punt 4).
        self.boot_id = random.getrandbits(32)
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
        # Gesimuleerde accuspanning (V, issue #34); zetbaar met {"sim_v_bat":X}.
        self.sim_v_bat = BAT_NOMINAL
        self.obst_stop_enabled = True
        self.obst_front = False
        self.obst_rear = False

        self.motor_enabled = False
        self.last_cmd_ms = self._now_ms()

        self.test_ramp_active = False
        self.test_ramp_start_ms = 0
        self.test_ramp_target = 0.0

        # ---- telemetrie (issue #30) ----
        self.tlm_rate_hz = float(TELEMETRY_RATE_HZ)   # `{"tlm":N}` Hz, default 50
        self.seq = 0                                  # monotone uint32 per frame
        self.buffer = deque(maxlen=TLM_BUFFER_FRAMES)  # (seq, t_ms, json)
        self.websockets = set()                        # verbonden clients
        self.client_states = {}                        # ws -> ReplayClient

    # ---------- tijd ----------
    def _now_ms(self) -> int:
        return int((self._clock() - self._t0) * 1000)

    # ---------- commando's (spiegelt handle_ws_command) ----------
    def handle_command(self, d: dict, client: ReplayClient = None):
        if not isinstance(d, dict):
            return

        # Adressering: {"id":N} voor node N; 0 of afwezig = broadcast.
        tid = d.get("id")
        if isinstance(tid, int) and not isinstance(tid, bool) and tid not in (0, SIM_NODE_ID):
            return

        # Telemetrie-controle (issue #30, #52 punt 2): `tlm` en `since` worden
        # BEIDE verwerkt (eerst rate, daarna replay). Aanwezigheid van een key =
        # controlebericht, dus ook {"tlm":"x","T":50} valt NOOIT door naar het
        # rijpad. Ongeldige waarden laten de corresponderende kant ongemoeid.
        handled_control = False

        # Telemetrie-rate: `{"tlm":N}` Hz (default 50). Puur controlebericht:
        # rijtoestand + motortimeout ongemoeid laten.
        if "tlm" in d:
            handled_control = True
            v = d.get("tlm")
            # numeriek, niet bool, niet NaN -> klem; ongeldig -> ongewijzigd
            if isinstance(v, (int, float)) and not isinstance(v, bool) and v == v:
                self.tlm_rate_hz = tlm_rate_clamp(v)

        # Client-gestuurde replay (#30 / PR #51 B1+B3). Alleen een integer in
        # uint32-bereik is geldig (bool/float niet).
        if "since" in d:
            handled_control = True
            if client is not None:
                v = d["since"]
                valid = (isinstance(v, int) and not isinstance(v, bool)
                         and 0 <= v <= UINT32_MAX)
                client.awaiting_since = False
                client.replay_frames = 0
                if valid:
                    client.cursor = v
                    client.replay_pending = True
                else:
                    # Ongeldig: geen historie en geen vastlopende client; live
                    # gaat vanaf nu verder. Rijtoestand/timeout blijven ongemoeid.
                    client.cursor = self.seq
                    client.replay_pending = False
                client.since_event.set()

        if handled_control:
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

        # Gesimuleerde accuspanning (#34, spiegelt comms.cpp):
        # {"sim_v_bat":X}; X in V, numeriek, > 0 en niet NaN -> anders negeren.
        if "sim_v_bat" in d:
            v = d["sim_v_bat"]
            # X numeriek, > 0, niet NaN/inf -> anders negeren (comms.cpp: v > 0.0f)
            if isinstance(v, (int, float)) and not isinstance(v, bool):
                try:
                    vf = float(v)
                except (ValueError, OverflowError):
                    vf = float("nan")
                if vf > 0.0 and math.isfinite(vf):
                    self.sim_v_bat = vf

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

        # Doelsnelheid + toegepaste PWM per wiel.
        # AUTO (mode 1): spannings-bewuste sim zoals firmware update_sim_motor
        # (issue #34): applied_duty = clamp_obstacle_pwm(duty_with_feedforward(
        #   pid_out=0, setpoint, sim_v_bat, MOTOR_MAX_DUTY), obst, ...)
        # snelheid = sim_target_speed_mm_s(applied_duty, ..., sim_v_bat,
        #   SIM_MAX_MM_S, BAT_NOMINAL). Deze nep-rover heeft geen eigen PID;
        #   pid_out=0, setpoint wordt exact gevolgd.
        v_bat = self.sim_v_bat
        # feed-forward duty per wiel (0 in handmatige modus / noodstop; spiegelt apply_pid_output)
        duty_ff_L = duty_ff_R = 0.0
        if self.estop:
            tgt_L = tgt_R = 0.0
            applied_L = applied_R = 0
        elif self.mode == 0:
            # handmatige open-loop PWM (geen feed-forward, net als firmware)
            applied_L = clamp_obstacle_pwm(int(_clamp(self.pwm_L, -MOTOR_MAX_DUTY, MOTOR_MAX_DUTY)),
                                           self.obst_front, self.obst_rear, self.obst_stop_enabled)
            applied_R = clamp_obstacle_pwm(int(_clamp(self.pwm_R, -MOTOR_MAX_DUTY, MOTOR_MAX_DUTY)),
                                           self.obst_front, self.obst_rear, self.obst_stop_enabled)
            tgt_L = (applied_L / MOTOR_MAX_DUTY) * SIM_MAX_MM_S
            tgt_R = (applied_R / MOTOR_MAX_DUTY) * SIM_MAX_MM_S
        else:
            sp_L = clamp_obstacle(self.setpoint_L, self.obst_front, self.obst_rear, self.obst_stop_enabled)
            sp_R = clamp_obstacle(self.setpoint_R, self.obst_front, self.obst_rear, self.obst_stop_enabled)
            duty_ff_L = battery_feedforward_duty(sp_L, v_bat)
            duty_ff_R = battery_feedforward_duty(sp_R, v_bat)
            applied_L = clamp_obstacle_pwm(sim_applied_duty(0.0, sp_L, v_bat, MOTOR_MAX_DUTY, auto_mode=True),
                                           self.obst_front, self.obst_rear, self.obst_stop_enabled)
            applied_R = clamp_obstacle_pwm(sim_applied_duty(0.0, sp_R, v_bat, MOTOR_MAX_DUTY, auto_mode=True),
                                           self.obst_front, self.obst_rear, self.obst_stop_enabled)
            tgt_L = sim_target_speed_mm_s(applied_L, MOTOR_MAX_DUTY, v_bat, SIM_MAX_MM_S, BAT_NOMINAL)
            tgt_R = sim_target_speed_mm_s(applied_R, MOTOR_MAX_DUTY, v_bat, SIM_MAX_MM_S, BAT_NOMINAL)

        # Eerste-orde motormodel
        self.speed_L += (tgt_L - self.speed_L) * min(1.0, dt / SIM_TAU_L)
        self.speed_R += (tgt_R - self.speed_R) * min(1.0, dt / SIM_TAU_R)

        # Encoders
        self.enc_L += int(round(self.speed_L * TICKS_PER_MM * dt))
        self.enc_R += int(round(self.speed_R * TICKS_PER_MM * dt))

        # PID-uitgave EXCLUSIEF duty_ff (spd.outL/outR, zoals firmware):
        # PID-restfout = toegepaste duty - feed-forward. Deze nep-rover heeft
        # geen eigen PID (pid_out=0); ~0 tenzij een clamp (motor-max /
        # obstakel) de toegepaste duty afknijpt.
        self.out_L = applied_L - duty_ff_L
        self.out_R = applied_R - duty_ff_R
        # Toegepaste PWM inclusief feed-forward + obstakel-clamp (#26/#34)
        self.pwm_L = int(applied_L)
        self.pwm_R = int(applied_R)

        # Obstakels met hysterese
        if self.front_cm < US_STOP_CM and not self.obst_front:
            self.obst_front = True
        elif self.front_cm > US_RELEASE_CM and self.obst_front:
            self.obst_front = False
        if self.rear_cm < US_STOP_CM and not self.obst_rear:
            self.obst_rear = True
        elif self.rear_cm > US_RELEASE_CM and self.obst_rear:
            self.obst_rear = False

    # ---------- telemetrie-rate + ringbuffer (issue #30) ----------
    @property
    def telemetry_dt(self) -> float:
        return 1.0 / self.tlm_rate_hz

    def _emit_frame(self) -> str:
        """Bouw en buffer één frame; cursors horen bij de WS-send, niet hier."""
        tel = self.telemetry()             # bevat seq == self.seq + 1
        self.seq += 1
        t_ms = int(tel["t"])
        payload = json.dumps(tel)
        self.buffer.append((self.seq, t_ms, payload))
        # tijdsvenster (~2 s) + capacity (deque maxlen knipt hard af)
        newest = t_ms
        while self.buffer and (newest - self.buffer[0][1]) > TLM_BUFFER_WINDOW_MS:
            self.buffer.popleft()
        return payload

    def replay_missed(self, since_seq=0, max_count=TLM_REPLAY_CHUNK) -> list:
        """Bounded (seq, JSON)-pointers/referenties met seq > since_seq.

        Geen volledige buffercopy. Cursor-update gebeurt pas na `await send`.
        """
        if max_count <= 0:
            return []
        out = []
        for seq, _t, payload in self.buffer:
            if seq > since_seq:
                out.append((seq, payload))
                if len(out) >= max_count:
                    break
        return out

    # ---------- berichten ----------
    def connect(self, websocket) -> ReplayClient:
        """Leg de connect-snapshot ÉÉN keer vast en maak de clientstate (#52 punt 3).

        De handler gebruikt dezelfde `state.cursor` in `hello()`. Een frame dat
        tussen connect en hello wordt gepusht, verhoogt hello.seq dus niet; de
        client kan dat frame later gewoon met `since` opvragen.
        """
        cursor = self.seq
        state = ReplayClient(websocket, cursor)
        self.websockets.add(websocket)
        self.client_states[websocket] = state
        self.clients = len(self.websockets)
        return state

    def hello(self, seq: Optional[int] = None) -> dict:
        """Begroeting; seq is de cursor-snapshot van DEZE connect (#52 punt 3).

        Zonder expliciete seq valt hij terug op de huidige stand (handig in
        tests/CLI). De handler geeft altijd de snapshot mee die ook de
        ReplayClient-cursor werd, zodat een frame tussen connect en hello niet
        stil uit de replay valt. `boot` is de primaire reboot-detectie (#52
        punt 4); up/seq blijven de fallback.
        """
        return {"hello": 1, "estop": self.estop, "sim": self.sim,
                "up": self._now_ms() // 1000, "fw": SIM_FW_VERSION,
                "id": SIM_NODE_ID, "boot": self.boot_id,
                "seq": self.seq if seq is None else seq}

    def telemetry(self) -> dict:
        bat = 7.8
        tel = {
            "v": TELEMETRY_SCHEMA_VERSION,   # telemetrie-schema-versie (#30)
            "seq": self.seq + 1,              # monotone uint32 in elk frame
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
        # issue #34: in simulatiemodus echo-en van de gesimuleerde accuspanning
        # (zoals firmware comms.cpp: alleen als sim_enabled)
        if self.sim:
            tel["sim_v_bat"] = round(self.sim_v_bat, 2)
        return tel


# ==================== SERVER ====================
def _remove_client(sim: RoverSim, websocket):
    sim.websockets.discard(websocket)
    sim.client_states.pop(websocket, None)       # per-client state opruimen
    sim.clients = len(sim.websockets)
    if sim.clients == 0:
        # Laatste client weg -> motoren uit + noodstop (net als de rover).
        sim.estop = True
        sim.motor_enabled = False


def make_handler(sim: RoverSim):
    async def handler(websocket, path=None):        # path: legacy-API, ongebruikt
        # CONNECT = alleen hello. Live wacht op {"since":N}; geen automatische
        # replay en dus geen 2 s historie voor een verse client.
        # Leg de cursor één keer vast en gebruik diezelfde snapshot in hello
        # (#52 punt 3), net als de firmware.
        state = sim.connect(websocket)
        try:
            await websocket.send(json.dumps(sim.hello(state.cursor)))
            async for message in websocket:
                try:
                    sim.handle_command(json.loads(message), client=state)
                except (ValueError, TypeError):
                    continue
        except asyncio.CancelledError:
            raise
        except Exception:                            # noqa: BLE001 - client weg
            pass
        finally:
            _remove_client(sim, websocket)
    return handler


async def _pump_clients(sim: RoverSim, live=None):
    """Gechunkte per-client replay, daarna pas live; geen duplicaten.

    `live` is optioneel (seq, JSON). Bij een mislukte send blijft de cursor
    staan en gaat de client naar replay; alleen een geslaagde send markeert.
    """
    for state in list(sim.client_states.values()):
        if state.awaiting_since:
            continue

        if state.replay_pending:
            missed = sim.replay_missed(state.cursor, TLM_REPLAY_CHUNK)
            if not missed:
                state.replay_pending = False
                state.cursor = sim.seq           # ook toekomstige since normaliseren
            else:
                stopped = False
                for seq, payload in missed:
                    try:
                        await state.websocket.send(payload)
                    except asyncio.CancelledError:
                        raise
                    except Exception:             # noqa: BLE001 - verbinding weg
                        stopped = True             # cursor NIET ophogen
                        break
                    state.cursor = seq            # pas NA geslaagde send
                    state.replay_frames += 1
                if stopped:
                    continue                     # live blijft gepauzeerd
                if len(missed) >= TLM_REPLAY_CHUNK:
                    continue                     # volgende pump: eerst rest-replay
                state.replay_pending = False
                state.cursor = sim.seq

        if live is not None:
            seq, payload = live
            if state.cursor >= seq:
                continue                         # live zat al in replay: geen dup
            try:
                await state.websocket.send(payload)
            except asyncio.CancelledError:
                raise
            except Exception:                     # noqa: BLE001 - geen succes
                state.replay_pending = True
                state.replay_frames = 0
                continue
            state.cursor = seq                    # pas NA geslaagde send


async def replay_pump(sim: RoverSim):
    """Pomp max. 8 oude frames per client, zonder een nieuw live frame te maken."""
    await _pump_clients(sim)


async def telemetry_tick(sim: RoverSim, dt: float):
    """Eén deterministische telemetrie-tick; ook direct bruikbaar in e2e-tests."""
    sim.advance(dt)
    seq = sim.seq + 1
    payload = sim._emit_frame()
    await _pump_clients(sim, live=(seq, payload))


async def _broadcaster(sim: RoverSim):
    """Eén globale klok; fan-out en replay-cursors blijven per client."""
    last = time.monotonic()
    while True:
        now = time.monotonic()
        dt = now - last
        last = now
        await telemetry_tick(sim, dt)
        await asyncio.sleep(max(0.0, sim.telemetry_dt - (time.monotonic() - now)))


class SimServer:
    """Server-wrapper die de broadcaster gegarandeerd bij close annuleert."""

    def __init__(self, server, broadcaster_task):
        self._server = server
        self._broadcaster_task = broadcaster_task

    def close(self):
        self._server.close()
        if self._broadcaster_task is not None:
            self._broadcaster_task.cancel()

    async def wait_closed(self):
        await self._server.wait_closed()
        if self._broadcaster_task is not None:
            try:
                await self._broadcaster_task
            except asyncio.CancelledError:
                pass

    async def __aenter__(self):
        return self

    async def __aexit__(self, exc_type, exc, tb):
        self.close()
        await self.wait_closed()

    def __getattr__(self, name):
        return getattr(self._server, name)


async def serve(host: str, port: int, sim: RoverSim, start_broadcaster=True):
    """Start de nep-rover; `start_broadcaster=False` geeft deterministische e2e."""
    import websockets
    handler = make_handler(sim)
    server = await websockets.serve(handler, host, port)
    task = asyncio.create_task(_broadcaster(sim)) if start_broadcaster else None
    sim._broadcaster_task = task
    return SimServer(server, task)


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
