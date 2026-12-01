#!/usr/bin/env python3
"""
WebSocket Test Client voor ESP32 Rover
Run op Raspberry Pi (Ground Station)

Gebruik:
    python3 ws_test.py                    # Interactieve test
    python3 ws_test.py --auto             # Auto test sequence
    python3 ws_test.py --joystick         # Joystick control (vereist pygame)

PID tunen (issue #15):
    python3 ws_test.py --pid-step 200             # setpoint springt naar 200 mm/s
    python3 ws_test.py --pid-ramp --seconds 10    # setpoint loopt op
    python3 ws_test.py --pid-step 200 --csv run1.csv
"""

import asyncio
import json
import sys
import argparse
import time
import signal
from typing import Optional

try:
    import websockets
except ImportError:
    print("Install: pip install websockets")
    sys.exit(1)

# ==================== CONFIG ====================
ROVER_IP = "192.168.4.1"       # ESP32 AP IP (standaard)
ROVER_PORT = 80
WS_PATH = "/ws"
WS_URL = f"ws://{ROVER_IP}:{ROVER_PORT}{WS_PATH}"

# ==================== COMMAND HELPERS ====================
def make_command(throttle: int = 0, steer: int = 0, mode: int = 0,
                 estop_clear: bool = False, ramp: bool = False,
                 step: Optional[int] = None) -> str:
    """Maak JSON commando.

    M: 0=manual, 1=auto (PID), 2=clear emergency stop
    E: true om de noodstop te wissen (alternatief voor M=2)
    ramp: True -> {"ramp":1}, setpoint loopt op (issue #15)
    step: mm/s -> {"step":N}, setpoint springt direct (issue #15)
    """
    payload = {
        "T": max(-100, min(100, throttle)),
        "S": max(-100, min(100, steer)),
        "M": mode,
        "E": estop_clear,
    }
    if ramp:
        payload["ramp"] = 1
    if step is not None:
        payload["step"] = int(step)
    return json.dumps(payload)

def make_tlm_command(rate_hz: int) -> str:
    """Pure telemetrie-rate-commando: `{"tlm":N}` (Hz, default 50, issue #30).

    Bewust een APARTE boodschap zonder T/S/M, zodat een rate-wijziging het
    lopende rijcommando niet reset en niet de motortimeout in leven houdt.
    De rover klemt het bereik; ongeldig wordt genegeerd.
    """
    return json.dumps({"tlm": int(rate_hz)})

def parse_telemetry(json_str: str) -> dict:
    """Parse telemetrie JSON van rover"""
    try:
        return json.loads(json_str)
    except json.JSONDecodeError:
        return {}


def make_since_command(seq: int) -> str:
    """Vraag replay voor deze client: alle frames met seq > N (#30)."""
    return json.dumps({"since": int(seq)})


def hello_seq(hello) -> Optional[int]:
    """Geldige uint32-seq uit een ECHTE hello, anders None (#52 punt 1).

    Zonder seq (oude firmware) mag er geen since-commando worden gestuurd: oude
    firmware leest {"since":N} als T=0,S=0,M=0 en zet de motoren stil.
    """
    if not isinstance(hello, dict) or not hello.get("hello"):
        return None
    seq = hello.get("seq")
    if isinstance(seq, int) and not isinstance(seq, bool) and 0 <= seq <= 0xFFFFFFFF:
        return seq
    return None


def hello_boot(hello) -> Optional[int]:
    """Willekeurige boot-id uit een ECHTE hello (#52 punt 4), anders None."""
    if not isinstance(hello, dict) or not hello.get("hello"):
        return None
    boot = hello.get("boot")
    if isinstance(boot, int) and not isinstance(boot, bool) and 0 <= boot <= 0xFFFFFFFF:
        return boot
    return None


def note_received_frame(session: Optional[dict], data) -> bool:
    """Accepteer echte, nog niet ontvangen telemetrie en onthoud seq + up.

    Hello, niet-telemetrie en replay-duplicaten geven False. Legacy-frames
    zonder seq blijven bruikbaar, maar kunnen uiteraard niet worden gededupliceerd.
    `last_up` wordt uit ELK frame bijgewerkt (#52 punt 4), zodat de
    reboot-fallback na een lange sessie niet verouderd is. Replay-frames mogen
    de teller niet verlagen; bij een nieuwe epoch zet request_replay() hem terug.
    """
    if not isinstance(data, dict) or data.get("hello") or "t" not in data:
        return False
    if session is not None:
        up = data.get("up")
        if isinstance(up, int) and not isinstance(up, bool) and up >= 0:
            previous = session.get("last_up")
            if previous is None or up >= previous:
                session["last_up"] = up
    seq = data.get("seq")
    if not (isinstance(seq, int) and not isinstance(seq, bool)
            and 0 <= seq <= 0xFFFFFFFF):
        return True                         # legacy telemetrie zonder seq
    last_seq = session.get("last_seq") if session is not None else None
    if last_seq is not None and seq <= last_seq:
        return False
    if session is not None:
        session["last_seq"] = seq
    return True


async def request_replay(ws, session: dict, hello: dict) -> bool:
    """Verse start = hello.seq; reconnect = laatst ontvangen telemetrie-seq.

    Alleen een echte hello met uint32-seq is een replay-anker. Legacy-firmware
    zonder seq krijgt GEEN since (dat zou T=0/S=0/M=0 zijn, #52 punt 1). Een
    reboot-signaal is een andere `hello.boot`; een lagere hello.seq of een
    DALENDE hello.up tellen ALTIJD mee als extra signaal, ook bij een gelijke
    boot-id (#52 B1). `last_up` wordt tijdens de sessie uit elk
    telemetrieframe bijgewerkt (note_received_frame), zodat die fallback niet
    veroudert. Reset bij een epoch de dedupe-cursor naar de nieuwe hello.seq.

    Geeft True terug als er een since-commando is verstuurd.
    """
    seq = hello_seq(hello)
    if seq is None:
        return False

    boot = hello_boot(hello)
    up = hello.get("up") if isinstance(hello, dict) else None
    if not (isinstance(up, int) and not isinstance(up, bool) and up >= 0):
        up = None
    last_up = session.get("last_up")
    last_seq = session.get("last_seq")
    last_boot = session.get("boot_id")

    # Boot-id is een EXTRA signaal, geen vervanging: ook bij een gelijke
    # boot-id moet een reboot met lagere up/seq gedetecteerd worden (#52 B1).
    new_epoch = (
        (boot is not None and last_boot is not None and boot != last_boot)
        or (last_seq is not None and seq < last_seq)
        or (last_up is not None and up is not None and up < last_up)
    )
    if boot is not None:
        session["boot_id"] = boot
    if up is not None:
        session["last_up"] = up
    if last_seq is None or new_epoch:
        session["last_seq"] = seq

    await ws.send(make_since_command(session["last_seq"]))
    return True

# ==================== TEST SEQUENCES ====================
async def test_basic_movement(ws):
    """Test basis bewegingen"""
    print("\n🧪 TEST: Basic Movement")
    print("=" * 40)
    
    sequences = [
        ("Vooruit", 50, 0),
        ("Stop", 0, 0),
        ("Achteruit", -50, 0),
        ("Stop", 0, 0),
        ("Links draaien", 0, 50),
        ("Stop", 0, 0),
        ("Rechts draaien", 0, -50),
        ("Stop", 0, 0),
    ]
    
    for name, t, s in sequences:
        print(f"  → {name}: T={t}, S={s}")
        await ws.send(make_command(t, s))
        await asyncio.sleep(1.0)
    
    # Hard stop
    await ws.send(make_command(0, 0))

async def test_speed_ramp(ws):
    """Test PWM ramp"""
    print("\n🧪 TEST: Speed Ramp")
    print("=" * 40)
    
    # Opbouwen
    for pwm in range(0, 101, 10):
        await ws.send(make_command(pwm, 0))
        await asyncio.sleep(0.2)
    
    # Afbouwen
    for pwm in range(100, -101, -10):
        await ws.send(make_command(pwm, 0))
        await asyncio.sleep(0.2)
    
    await ws.send(make_command(0, 0))

async def test_steering(ws):
    """Test sturing bij vaste snelheid"""
    print("\n🧪 TEST: Steering at Fixed Speed")
    print("=" * 40)
    
    await ws.send(make_command(30, 0))  # Vaste snelheid
    await asyncio.sleep(0.5)
    
    for steer in [-80, -40, 0, 40, 80, 0]:
        await ws.send(make_command(30, steer))
        print(f"  Steer: {steer}")
        await asyncio.sleep(1.0)
    
    await ws.send(make_command(0, 0))

async def test_mode_switch(ws):
    """Test mode switching"""
    print("\n🧪 TEST: Mode Switch")
    print("=" * 40)
    
    await ws.send(make_command(0, 0, 0))  # Manual
    print("  Mode: MANUAL")
    await asyncio.sleep(1)
    
    await ws.send(make_command(0, 0, 1))  # Auto
    print("  Mode: AUTO")
    await asyncio.sleep(1)
    
    await ws.send(make_command(0, 0, 0))  # Manual
    print("  Mode: MANUAL")

# ==================== TELEMETRY HANDLER ====================
async def telemetry_listener(ws, stop_event: asyncio.Event, session: Optional[dict] = None):
    """Luister continu naar telemetrie en onthoud de laatste seq voor reconnect."""
    print("📡 Telemetry listener started")
    try:
        async for message in ws:
            data = parse_telemetry(message)
            if note_received_frame(session, data):
                # Compact display
                t = data.get('t', 0)
                dF = data.get('dF', -1)
                dR = data.get('dR', -1)
                bat = data.get('bat', 0.0)
                imu = data.get('imu', {})
                enc = data.get('enc', {})
                line = data.get('line', 0.0)
                mode = data.get('mode', 0)
                estop = data.get('estop', False)
                v = data.get('v', '?')     # telemetrie-schema-versie (issue #30)
                
                print(f"\r📊 v={v} t={t}ms | dF={dF}cm dR={dR}cm | "
                      f"bat={bat}V | roll={imu.get('r',0)}° pitch={imu.get('p',0)}° "
                      f"| enc L={enc.get('L',0)} R={enc.get('R',0)} | "
                      f"line={line:.2f} | mode={mode} {'🛑 ESTOP' if estop else ''}", 
                      end="", flush=True)
    except asyncio.CancelledError:
        pass
    except Exception as e:
        print(f"\n❌ Telemetry error: {e}")

# ==================== INTERACTIVE CONTROL ====================
async def interactive_control(ws, session: Optional[dict] = None):
    """Handmatige controle via toetsenbord"""
    print("\n🎮 INTERACTIVE CONTROL")
    print("=" * 40)
    print("WASD = rijden | SPACE = stop | Q = quit")
    print("M = mode toggle | C = clear emergency | 1-9 = snelheid preset")
    print("-" * 40)
    
    throttle = 0
    steer = 0
    mode = 0
    speed_step = 10
    
    # Start telemetry listener
    stop_event = asyncio.Event()
    telemetry_task = asyncio.create_task(telemetry_listener(ws, stop_event, session))
    
    try:
        while True:
            # Non-blocking input check
            print("\n> ", end="", flush=True)
            cmd = await asyncio.get_event_loop().run_in_executor(None, sys.stdin.readline)
            cmd = cmd.strip().lower()
            
            if cmd == 'q':
                break
            elif cmd == 'w':
                throttle = min(100, throttle + speed_step)
            elif cmd == 's':
                throttle = max(-100, throttle - speed_step)
            elif cmd == 'a':
                steer = max(-100, steer - speed_step)
            elif cmd == 'd':
                steer = min(100, steer + speed_step)
            elif cmd == ' ':
                throttle = 0
                steer = 0
            elif cmd == 'm':
                mode = 1 - mode
                print(f"  Mode: {'AUTO (PID)' if mode else 'MANUAL'}")
            elif cmd == 'c':
                # Clear emergency stop
                await ws.send(make_command(0, 0, 0, estop_clear=True))
                print("  Sent: Emergency stop CLEAR")
                continue
            elif cmd in '123456789':
                throttle = int(cmd) * 10
            elif cmd == '0':
                throttle = 0
            elif cmd == 'h':
                print("WASD=move SPACE=stop M=mode C=clear estop 1-9=speed Q=quit")
                continue
            else:
                continue
            
            await ws.send(make_command(throttle, steer, mode))
            print(f"  Sent: T={throttle} S={steer} M={mode}")
            
    except KeyboardInterrupt:
        pass
    finally:
        stop_event.set()
        telemetry_task.cancel()
        await ws.send(make_command(0, 0, 0))

# ==================== JOYSTICK CONTROL ====================
async def joystick_control(ws, session: Optional[dict] = None):
    """Joystick controle (vereist pygame)"""
    try:
        import pygame
    except ImportError:
        print("❌ pygame niet geïnstalleerd: pip install pygame")
        return
    
    pygame.init()
    pygame.joystick.init()
    
    if pygame.joystick.get_count() == 0:
        print("❌ Geen joystick gevonden")
        return
    
    joystick = pygame.joystick.Joystick(0)
    joystick.init()
    print(f"🎮 Joystick: {joystick.get_name()}")
    
    stop_event = asyncio.Event()
    telemetry_task = asyncio.create_task(telemetry_listener(ws, stop_event, session))
    
    try:
        while True:
            pygame.event.pump()
            
            # Axis 0 = links/rechts, Axis 1 = voor/achter
            steer_axis = joystick.get_axis(0)   # -1.0 .. 1.0
            throttle_axis = -joystick.get_axis(1)  # -1.0 .. 1.0 (omgekeerd)
            
            # Deadzone
            deadzone = 0.1
            if abs(steer_axis) < deadzone:
                steer_axis = 0
            if abs(throttle_axis) < deadzone:
                throttle_axis = 0
            
            # Map naar -100..100
            steer = int(steer_axis * 100)
            throttle = int(throttle_axis * 100)
            
            # Knoppen
            if joystick.get_button(0):  # A button = stop
                throttle = 0
                steer = 0
            if joystick.get_button(1):  # B button = mode toggle
                # TODO: mode toggle
                pass
            
            await ws.send(make_command(throttle, steer))
            
            await asyncio.sleep(0.05)  # 20Hz
            
    except KeyboardInterrupt:
        pass
    finally:
        stop_event.set()
        telemetry_task.cancel()
        await ws.send(make_command(0, 0))
        pygame.quit()

# ==================== PID TEST (issue #15) ====================
async def pid_test(ws, step_mm_s: Optional[int] = None, ramp: bool = False,
                   seconds: float = 8.0, csv_path: Optional[str] = None,
                   session: Optional[dict] = None):
    """Stuur een stap of ramp (~10 Hz) en log setpoint vs gemeten snelheid.

    De ~10 Hz herhaling is nodig omdat de firmware de motoren na 500 ms zonder
    commando stopt (veiligheids-timeout).
    """
    await ws.send(make_command(0, 0, 2))       # noodstop wissen
    await asyncio.sleep(0.2)

    mode_txt = "RAMP" if ramp else f"STAP naar {step_mm_s} mm/s"
    print(f"\n▶ PID-test: {mode_txt}  ({seconds:.0f} s)\n")
    print(f"{'t [s]':>6} {'setL':>6} {'L':>6} {'setR':>6} {'R':>6} {'pwmL':>6} {'pwmR':>6}")
    print("-" * 48)

    rows = []
    t0 = time.time()
    last_send = 0.0
    last_print = -1.0
    while time.time() - t0 < seconds:
        now = time.time() - t0
        if now - last_send > 0.1:              # ~10 Hz commando herhalen
            last_send = now
            await ws.send(make_command(0, 0, 1, ramp=ramp, step=step_mm_s))
        try:
            msg = await asyncio.wait_for(ws.recv(), timeout=0.2)
        except asyncio.TimeoutError:
            continue
        d = parse_telemetry(msg)
        if not isinstance(d, dict) or "spd" not in d:
            continue                            # begroeting of ander bericht
        if not note_received_frame(session, d):
            continue                            # hello/niet-telemetrie/duplicaat
        s = d.get("spd", {}) or {}
        row = [round(now, 2), s.get("setL", 0), s.get("L", 0),
               s.get("setR", 0), s.get("R", 0),
               s.get("pwmL", 0), s.get("pwmR", 0)]
        rows.append(row)
        # De rover stuurt 50 Hz; op het scherm is 10 Hz ruim genoeg (de CSV
        # krijgt wel alles).
        if now - last_print >= 0.1:
            last_print = now
            print(f"{row[0]:6.2f} {row[1]:6} {row[2]:6} {row[3]:6} {row[4]:6} "
                  f"{row[5]:6} {row[6]:6}")

    await ws.send(make_command(0, 0, 1, step=0))   # stoppen
    await ws.send(make_command(0, 0, 2))           # noodstop wissen (motoren uit)
    print("\n■ Gestopt")

    if csv_path and rows:
        with open(csv_path, "w") as f:
            f.write("t,setL,L,setR,R,pwmL,pwmR\n")
            for r in rows:
                f.write(",".join(str(x) for x in r) + "\n")
        print(f"💾 Weggeschreven: {csv_path} ({len(rows)} samples)")

    # Korte samenvatting: komt de gemeten snelheid op het setpoint?
    if rows:
        tail = rows[len(rows) // 2:]          # tweede helft = op toeren
        sL = sum(r[1] for r in tail) / len(tail)
        mL = sum(r[2] for r in tail) / len(tail)
        sR = sum(r[3] for r in tail) / len(tail)
        mR = sum(r[4] for r in tail) / len(tail)
        print(f"\nGemiddeld (2e helft):")
        print(f"  links : set {sL:6.0f}  gemeten {mL:6.0f}  fout {mL - sL:+6.0f} mm/s")
        print(f"  rechts: set {sR:6.0f}  gemeten {mR:6.0f}  fout {mR - sR:+6.0f} mm/s")


# ==================== MAIN ====================
async def main():
    parser = argparse.ArgumentParser(description="ESP32 Rover WebSocket Test Client")
    parser.add_argument("--ip", default=ROVER_IP, help=f"Rover IP (default: {ROVER_IP})")
    parser.add_argument("--port", type=int, default=ROVER_PORT, help=f"Port (default: {ROVER_PORT})")
    parser.add_argument("--auto", action="store_true", help="Run auto test sequence")
    parser.add_argument("--joystick", action="store_true", help="Joystick control")
    parser.add_argument("--interactive", action="store_true", help="Interactive keyboard control")
    parser.add_argument("--pid-step", type=int, metavar="MM_S",
                        help="PID-test: setpoint springt naar MM_S mm/s (issue #15)")
    parser.add_argument("--pid-ramp", action="store_true",
                        help="PID-test: setpoint loopt op van 0 naar max (issue #15)")
    parser.add_argument("--seconds", type=float, default=8.0,
                        help="Duur van de PID-test in seconden (default: 8)")
    parser.add_argument("--csv", metavar="FILE",
                        help="Schrijf de PID-test weg als CSV (voor #19)")
    parser.add_argument("--tlm", type=int, metavar="HZ",
                        help='Telemetrie-rate in Hz (`{"tlm":N}`, default 50, issue #30)')
    args = parser.parse_args()
    
    ws_url = f"ws://{args.ip}:{args.port}{WS_PATH}"
    attempt = 0
    # Bewaar seq/up/boot-id over reconnects (reboot-detectie, #52 punt 4).
    session = {"last_seq": None, "last_up": None, "boot_id": None}

    while True:
        attempt += 1
        try:
            print(f"🔌 Verbinden met {ws_url}  (poging {attempt})...")
            async with websockets.connect(ws_url) as ws:
                print("✅ Verbonden!")
                attempt = 0
                stop_evt = asyncio.Event()
                hb = asyncio.create_task(heartbeat(ws, stop_evt))
                try:
                    # Het eerste bericht is de begroeting van de rover (#20),
                    # daarna komt de telemetrie.
                    try:
                        first = await asyncio.wait_for(ws.recv(), timeout=5.0)
                        d = parse_telemetry(first)
                        first_is_hello = isinstance(d, dict) and bool(d.get("hello"))
                        if first_is_hello:
                            print(f"👋 rover: noodstop={d.get('estop')}  sim={d.get('sim')}  "
                                  f"uptime={d.get('up')}s")
                            if d.get("estop"):
                                print("   ⚠️ de rover staat op NOODSTOP - wissen is een bewuste "
                                      "handeling (in interactive: 'c', of M=2)")
                        else:
                            print(f"📥 eerste bericht: {first[:100]}...")
                            note_received_frame(session, d)
                        # Verse sessie vraagt hello.seq; reconnect vraagt de
                        # laatst ontvangen seq. Hello zelf is geen telemetrie.
                        # Legacy-firmware zonder seq: GEEN since sturen (#52).
                        sent = await request_replay(
                            ws, session, d if isinstance(d, dict) else {})
                        if not sent:
                            if first_is_hello:
                                why = "hello zonder seq (legacy firmware)"
                            else:
                                why = ("geen hello met seq (legacy firmware of "
                                       "telemetrie als eerste bericht)")
                            print(f"ℹ️ {why} - geen replay/since verstuurd")
                    except asyncio.TimeoutError:
                        print("⚠️ geen eerste bericht ontvangen")

                    if args.tlm is not None:
                        await ws.send(make_tlm_command(args.tlm))   # issue #30
                        print(f"telemetrie-rate -> {args.tlm} Hz")

                    await run_session(ws, args, session)
                finally:
                    stop_evt.set()
                    hb.cancel()
                return                      # sessie netjes afgelopen -> stoppen

        except KeyboardInterrupt:
            print("\n👋 gestopt door gebruiker")
            return
        except Exception as e:
            if attempt == 1 and "refused" in str(e).lower():
                print(f"❌ Verbinding geweigerd. Draait het AP op {args.ip}?")
                print("   Check: WiFi verbinden met 'Rover_AP' / 'rover123'")
            # Eerste retry binnen 0,2 s: anders kan de 2 s wachttijd zelf het
            # replayvenster laten verstrijken. Daarna begrensde exponentiële backoff.
            delay = min(0.2 * 2 ** min(max(attempt - 1, 0), 4), 3.0)
            print(f"⚠️ verbinding weg ({e}) - opnieuw in {delay}s  (Ctrl+C stopt)")
            try:
                await asyncio.sleep(delay)
            except KeyboardInterrupt:
                print("\n👋 gestopt door gebruiker")
                return


async def run_session(ws, args, session: Optional[dict] = None):
    """Eén verbindingssessie: kies de modus en voer hem uit."""
    if args.pid_step is not None or args.pid_ramp:
        await pid_test(ws, step_mm_s=args.pid_step, ramp=args.pid_ramp,
                       seconds=args.seconds, csv_path=args.csv, session=session)
    elif args.auto:
        await test_basic_movement(ws)
        await test_speed_ramp(ws)
        await test_steering(ws)
        await test_mode_switch(ws)
    elif args.joystick:
        await joystick_control(ws, session)
    elif args.interactive:
        await interactive_control(ws, session)
    else:
        await interactive_control(ws, session)      # default


async def heartbeat(ws, stop_evt):
    """Stuurt {"hb":1} zodat NAT/proxies de verbinding niet stil sluiten.

    Let op: dit ververst in de firmware BEWUST NIET de motortimeout - een client
    kan de rover dus niet laten doorrijden met alleen hartslagen (#20).
    """
    while not stop_evt.is_set():
        try:
            await ws.send(json.dumps({"hb": 1}))
        except Exception:
            return
        try:
            await asyncio.wait_for(stop_evt.wait(), timeout=1.0)
        except asyncio.TimeoutError:
            pass

if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        print("\n👋 Stopped by user")