#!/usr/bin/env python3
"""
Live dashboard voor de ESP32 rover (issue #19).

Toont setpoint vs gemeten snelheid, PWM, afstanden en accu — en schrijft alles
weg naar CSV zodat je een testrun later kunt terugkijken.

Gebruik:
    # Alleen meekijken (read-only). Let op: de rover stopt de motoren na 500 ms
    # zonder commando, dus om te RIJDEN gebruik je --pid-step/--pid-ramp.
    python3 dashboard.py

    # PID-test met live grafiek
    python3 dashboard.py --pid-step 200
    python3 dashboard.py --pid-ramp --seconds 15

    # Op een Pi zonder scherm (SSH): geen GUI, wel CSV + statusregels
    python3 dashboard.py --headless --pid-ramp

    # Grafiek als PNG opslaan (geen scherm nodig, bv. voor een verslag)
    python3 dashboard.py --pid-ramp --duration 18 --save-png grafiek.png

Het CSV-bestand staat standaard in ./logs/ met een tijdstempel.
"""

import argparse
import asyncio
import csv
import json
import os
import sys
import threading
import time
from collections import deque
from datetime import datetime

ROVER_IP = "192.168.4.1"
ROVER_PORT = 80
WS_PATH = "/ws"

# Beeldmerk dat als stempel op de grafieken komt (issue #19)
HERE = os.path.dirname(os.path.abspath(__file__))
LOGO_DEFAULT = os.path.normpath(os.path.join(HERE, "..", "docs", "images", "logo_mini.png"))

# Velden uit de telemetrie die we bijhouden
FIELDS = ["setL", "L", "setR", "R", "pwmL", "pwmR", "outL", "outR",
          "dF", "dR", "line", "bat"]
UINT32_MAX = 0xFFFFFFFF


def telemetry_seq(d) -> int | None:
    """Geldige monotone uint32-seq, of None voor legacy/ongeldige berichten."""
    return uint32_field(d, "seq")


def uint32_field(d, key) -> int | None:
    """Geldige uint32-integer onder `key`, anders None (bool/float/negatief)."""
    if not isinstance(d, dict):
        return None
    value = d.get(key)
    if isinstance(value, int) and not isinstance(value, bool) and 0 <= value <= UINT32_MAX:
        return value
    return None


def hello_seq(hello) -> int | None:
    """Alleen een echte hello MET geldige uint32-seq telt als replay-anker.

    Oude firmware heeft geen seq. In dat geval mag het groundstation NOOIT
    `{"since":N}` sturen: oude firmware leest dat als T=0,S=0,M=0 en zet de
    motoren (fail-safe) stil (#52 punt 1).
    """
    if not isinstance(hello, dict) or not hello.get("hello"):
        return None
    return uint32_field(hello, "seq")


def hello_boot(hello) -> int | None:
    """Willekeurige boot-id uit een echte hello (#52 punt 4), anders None."""
    if not isinstance(hello, dict) or not hello.get("hello"):
        return None
    return uint32_field(hello, "boot")


def is_telemetry(d) -> bool:
    """Hello en niet-telemetrie komen nooit in grafiek, cursor of CSV."""
    return isinstance(d, dict) and not d.get("hello") and "t" in d


def note_telemetry_session(session: dict, d) -> None:
    """Houd `last_up` actueel vanuit ELK telemetrieframe (#52 punt 4).

    Alleen naar hello kijken is niet genoeg: na een lange sessie is die waarde
    uren oud en mist de epoch-detectie een reboot waarvan de nieuwe `up` al
    boven de oude hello-`up` ligt. Replay-frames mogen de teller niet verlagen
    (die zijn ouder); daarom `max` binnen dezelfde boot. Bij een herkende epoch
    zet `request_replay()` de waarde juist terug naar de nieuwe hello.up.
    """
    if not is_telemetry(d):
        return
    up = uint32_field(d, "up")
    if up is None:
        return
    previous = session.get("last_up")
    if previous is None or up >= previous:
        session["last_up"] = up


# ==================== DATA ====================
class Store:
    """Thread-veilige opslag van de laatste telemetrie (WS-thread -> plot-thread)."""

    def __init__(self, maxlen: int):
        self.lock = threading.Lock()
        self.maxlen = maxlen
        self.reset()
        self.stop = False

    def reset(self):
        self.t = deque(maxlen=self.maxlen)
        self.d = {k: deque(maxlen=self.maxlen) for k in FIELDS}
        self.last = {"mode": 0, "estop": False, "t": 0, "fw": "?", "id": "?"}
        self.count = 0
        self.last_seq = 0

    def start_epoch(self, seq: int = 0):
        """Nieuwe rover-epoch (reboot): oude grafiek weg, dedupe opnieuw beginnen.

        De seq-teller van de rover begint weer laag. Door hier op `seq` te
        resetten accepteren we de eerste frames van de nieuwe epoch en gooien we
        geen nieuwe telemetrie weg omdat haar seq toevallig onder de oude
        `last_seq` ligt (#52 punt 4). De CSV houdt de tijdas monotoon via
        CsvWriter.start_epoch.
        """
        with self.lock:
            self.reset()
            self.last_seq = seq

    def add(self, msg: str):
        try:
            d = json.loads(msg)
        except (ValueError, TypeError):
            return False
        if not is_telemetry(d):
            return False
        s = d.get("spd") or {}
        seq = telemetry_seq(d)
        with self.lock:
            # Replay + reconnect mogen geen dubbele of achterlopende CSV/grafiek-
            # punten geven. Frames zonder seq blijven als legacy toegestaan.
            if seq is not None and seq <= self.last_seq:
                return False
            self.t.append(d.get("t", 0) / 1000.0)
            self.d["setL"].append(s.get("setL", 0))
            self.d["L"].append(s.get("L", 0))
            self.d["setR"].append(s.get("setR", 0))
            self.d["R"].append(s.get("R", 0))
            self.d["pwmL"].append(s.get("pwmL", 0))
            self.d["pwmR"].append(s.get("pwmR", 0))
            self.d["outL"].append(s.get("outL", s.get("pwmL", 0)))
            self.d["outR"].append(s.get("outR", s.get("pwmR", 0)))
            self.d["dF"].append(d.get("dF", -1))
            self.d["dR"].append(d.get("dR", -1))
            self.d["line"].append(d.get("line", 0.0))
            self.d["bat"].append(d.get("bat", 0.0))
            ob = d.get("obst") or {}
            self.last = {"mode": d.get("mode", 0), "estop": d.get("estop", False),
                         "sim": d.get("sim", False),
                         "fw": d.get("fw", "?"),
                         "id": d.get("id", "?"),
                         "obstF": bool(ob.get("F", False)),
                         "obstR": bool(ob.get("R", False)),
                         "obstOn": bool(ob.get("on", True)),
                         "t": d.get("t", 0),
                         "v": d.get("v", "?"),
                         "seq": seq if seq is not None else "?"}
            if seq is not None:
                self.last_seq = seq
            self.count += 1
            return True

    def snapshot(self):
        with self.lock:
            return list(self.t), {k: list(v) for k, v in self.d.items()}, dict(self.last)


# ==================== WEBSOCKET ====================
def make_since_command(seq: int) -> str:
    return json.dumps({"since": int(seq)})


async def request_replay(ws, session: dict, hello: dict) -> bool:
    """Vraag replay ALLEEN bij een echte hello met geldige uint32-seq.

    - Verse start = hello.seq; reconnect = laatst werkelijk ontvangen seq.
    - Reboot-detectie: een andere `hello.boot` (willekeurige boot-id per
      firmwarestart) is een extra signaal; een lagere hello.seq of een DALENDE
      hello.up blijven ALTIJD meetellen (ook bij een gelijke boot-id). Zonder
      boot-id (oudere firmware) werkt dus dezelfde fallback. `last_up` wordt
      tijdens de sessie uit elk telemetrieframe bijgewerkt (zie
      `note_telemetry_session`), zodat die fallback niet verouderd raakt.
    - Bij een nieuwe epoch resetten de dedupe-cursors van store/CSV, anders
      worden nieuwe frames verworpen en loopt `t` achteruit (#52 punt 4).
    - Legacy-firmware zonder seq: stuur géén since. Oude firmware leest
      {"since":N} als T=0,S=0,M=0 en zet de motoren stil (#52 punt 1).

    Geeft True terug als er een since-commando is verstuurd.
    """
    seq = hello_seq(hello)
    if seq is None:
        return False                       # legacy/geen echte hello: niets sturen

    boot = hello_boot(hello)
    up = uint32_field(hello, "up")
    last_seq = session.get("last_seq")
    last_up = session.get("last_up")
    last_boot = session.get("boot_id")

    # Boot-id is een EXTRA signaal, geen vervanging: ook bij een gelijke
    # boot-id moet een reboot met lagere up/seq gedetecteerd worden (#52 B1).
    # Anders blijven de dedupe-cursors staan en bevriezen CSV/grafiek.
    new_epoch = (
        (boot is not None and last_boot is not None and boot != last_boot)
        or (last_seq is not None and seq < last_seq)
        or (last_up is not None and up is not None and up < last_up)
    )

    if boot is not None:
        session["boot_id"] = boot
    if up is not None:
        # Bij een reboot is dit de nieuwe (lage) uptime; bij een gewone
        # reconnect de actuele. Zo blijft de fallback in dezelfde epoch kloppen.
        session["last_up"] = up

    if last_seq is None:
        session["last_seq"] = seq          # verse start op 'nu'
    elif new_epoch:
        session["last_seq"] = seq
        store = session.get("store")
        if store is not None:
            store.start_epoch(seq)
        writer = session.get("writer")
        if writer is not None:
            writer.start_epoch(seq)

    await ws.send(make_since_command(session["last_seq"]))
    return True


async def recv_loop(ws, store, writer, session: dict):
    async for msg in ws:
        try:
            d = json.loads(msg)
        except (ValueError, TypeError):
            continue
        if not is_telemetry(d):
            continue                         # hello/niet-telemetrie negeren
        note_telemetry_session(session, d)    # last_up vers houden (#52)
        seq = telemetry_seq(d)
        last_seq = session.get("last_seq")
        if seq is not None and (last_seq is None or seq > last_seq):
            session["last_seq"] = seq         # alleen ontvangen frames tellen
        store.add(msg)                        # Store + CSV dedupliceren zelf ook
        if writer:
            writer.row(msg)


def build_cmd(step_mm_s, ramp: bool, estop_clear: bool = False) -> str:
    cmd = {"T": 0, "S": 0, "M": 1}
    if estop_clear:
        cmd["M"] = 2
    if ramp:
        cmd["ramp"] = 1
    if step_mm_s is not None:
        cmd["step"] = int(step_mm_s)
    return json.dumps(cmd)


async def send_loop(ws, args, store):
    """Stuurt de PID-test ~10 Hz (de rover stopt na 500 ms zonder commando)."""
    if args.pid_step is None and not args.pid_ramp:
        return                      # read-only meekijken
    await ws.send(build_cmd(None, False, estop_clear=True))
    await asyncio.sleep(0.2)
    print(f"▶ PID-test gestart (max {args.seconds:.0f} s)")
    t0 = time.time()
    while time.time() - t0 < args.seconds and not store.stop:
        await ws.send(build_cmd(args.pid_step, args.pid_ramp))
        await asyncio.sleep(0.1)
    await ws.send(build_cmd(0, False))          # stoppen
    await ws.send(build_cmd(None, False, estop_clear=True))
    print("■ PID-test gestopt")


async def ws_main(store, args, writer):
    import websockets
    url = f"ws://{args.ip}:{args.port}{WS_PATH}"
    # Sessie overleeft reconnects; store/writer alleen voor een seq-reset bij
    # een nieuwe rover-epoch (hello.seq lager dan de vorige sessie).
    session = {"last_seq": None, "store": store, "writer": writer}
    while not store.stop:
        try:
            async with websockets.connect(url) as ws:
                print(f"✅ Verbonden met {url}")
                # Eerste bericht is hello en bevat de huidige laatste seq. Vraag
                # direct replay aan vóór de ontvangst-/zendloops starten.
                first = json.loads(await ws.recv())
                if isinstance(first, dict) and first.get("hello"):
                    sent = await request_replay(ws, session, first)
                    if not sent:
                        print("ℹ️ hello zonder seq (legacy firmware) - geen "
                              "replay/since verstuurd")
                else:
                    # Robuust tegen legacy/niet-hello: GEEN since afdwingen
                    # (oude firmware zou dat als T=0/S=0/M=0 lezen, #52).
                    if is_telemetry(first):
                        note_telemetry_session(session, first)
                        seq = telemetry_seq(first)
                        if seq is not None:
                            session["last_seq"] = seq
                        store.add(json.dumps(first))
                        if writer:
                            writer.row(json.dumps(first))
                await asyncio.gather(recv_loop(ws, store, writer, session),
                                     send_loop(ws, args, store))
        except Exception as e:              # noqa: BLE001 - alles mag opnieuw
            if store.stop:
                break
            # Snel opnieuw proberen: een vaste 2 s pauze + handshake zou het
            # ~2 s replayvenster kunnen laten verstrijken vóór `since` verzonden is.
            print(f"⚠️ Verbinding weg ({e}) — opnieuw in 0,2 s")
            await asyncio.sleep(0.2)


def ws_thread(store, args, writer):
    try:
        asyncio.run(ws_main(store, args, writer))
    except KeyboardInterrupt:
        pass


# ==================== CSV ====================
class CsvWriter:
    def __init__(self, path: str):
        os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
        self.f = open(path, "w", newline="")
        self.w = csv.writer(self.f)
        self.w.writerow(["t"] + FIELDS + ["mode", "estop", "sim", "seq"])
        self.rows = 0
        self.last_seq = 0
        # Rover-epochs: na een reboot begint `t` weer bij 0. Deze offset houdt
        # de CSV-tijdas monotoon (#52 punt 4).
        self.t_base_s = 0.0
        self.last_t_s = 0.0

    def start_epoch(self, seq: int = 0):
        """Nieuwe rover-epoch: dedupe opnieuw beginnen en t laten doorlopen."""
        if self.rows:
            self.t_base_s = self.last_t_s + 0.001
        self.last_seq = seq

    def row(self, msg: str):
        try:
            d = json.loads(msg)
        except (ValueError, TypeError):
            return False
        if not is_telemetry(d):
            return False
        seq = telemetry_seq(d)
        if seq is not None and seq <= self.last_seq:
            return False                       # geen replay-duplicaat in de CSV
        s = d.get("spd") or {}
        t_s = self.t_base_s + d.get("t", 0) / 1000.0
        self.w.writerow([round(t_s, 3)]
                        + [s.get(k, 0) for k in ("setL", "L", "setR", "R", "pwmL", "pwmR",
                                                 "outL", "outR")]
                        + [d.get("dF", -1), d.get("dR", -1), d.get("line", 0.0), d.get("bat", 0.0)]
                        + [d.get("mode", 0), int(bool(d.get("estop", False))),
                           int(bool(d.get("sim", False))), seq if seq is not None else ""])
        self.last_t_s = t_s
        if seq is not None:
            self.last_seq = seq
        self.rows += 1
        self.f.flush()          # zodat je tijdens de run kunt meekijken
        return True

    def close(self):
        self.f.close()


# ==================== WEERGAVE ====================
def status_line(last, d, t_end, window):
    mode = "AUTO" if last["mode"] == 1 else "MAN"
    es = "ESTOP!" if last["estop"] else "ok"
    obst = ""
    if last.get("obstF"):
        obst += " OBST-voor"
    if last.get("obstR"):
        obst += " OBST-achter"
    if not last.get("obstOn", True):
        obst += " (obst-rem uit)"
    sim_bat = ""
    if last.get("sim"):
        # issue #34: gesimuleerde accuspanning echo (simulatiemodus)
        sim_bat = f"  sim_v_bat {last.get('sim_v_bat', 0.0):.2f} V"
    return (f"t={t_end:8.2f}s  {mode:4} {es:7}{obst} "
            f"| set {d['setL'][-1] if d['setL'] else 0:4}/{d['setR'][-1] if d['setR'] else 0:4}"
            f"  meet {d['L'][-1] if d['L'] else 0:4}/{d['R'][-1] if d['R'] else 0:4} mm/s"
            f"  pwm {d['pwmL'][-1] if d['pwmL'] else 0:4}/{d['pwmR'][-1] if d['pwmR'] else 0:4}"
            f"  dF {d['dF'][-1] if d['dF'] else -1:3} dR {d['dR'][-1] if d['dR'] else -1:3} cm"
            f"  line {d['line'][-1] if d['line'] else 0:+.2f}  bat {d['bat'][-1] if d['bat'] else 0:.1f} V"
            f"{sim_bat}"
            f"  fw {last.get('fw', '?')}  id {last.get('id', '?')}")


def run_headless(store, args):
    print("Headless modus — status elke seconde, CSV wordt weggeschreven. Ctrl+C stopt.\n")
    t_start = time.time()
    try:
        while not store.stop:
            time.sleep(1.0)
            if args.duration and (time.time() - t_start) >= args.duration:
                break
            t, d, last = store.snapshot()
            if not t:
                continue
            print(status_line(last, d, t[-1], args.window))
    except KeyboardInterrupt:
        pass
    store.stop = True


def draw_panels(fig, axes, store, args, full_history=False):
    """Teken de 3 panelen. Geeft False terug als er nog geen data is."""
    ax1, ax2, ax3 = axes
    t, d, last = store.snapshot()
    if not t:
        return False
    t_end = t[-1]
    t0 = t[0] if full_history else max(t[0], t_end - args.window)

    ax1.clear(); ax2.clear(); ax3.clear()
    ax1.axhline(0, color="#888", lw=0.6)
    ax1.plot(t, d["setL"], "--", color="#1f77b4", lw=1.2, label="set L")
    ax1.plot(t, d["L"], "-", color="#1f77b4", lw=1.8, label="L")
    ax1.plot(t, d["setR"], "--", color="#d62728", lw=1.2, label="set R")
    ax1.plot(t, d["R"], "-", color="#d62728", lw=1.8, label="R")
    ax1.set_ylabel("snelheid [mm/s]")
    ax1.legend(loc="upper left", ncol=4, fontsize=8)
    ax1.grid(alpha=0.3)

    ax2.axhline(0, color="#888", lw=0.6)
    ax2.plot(t, d["outL"], color="#1f77b4", lw=1.2, label="PID-uitgave L")
    ax2.plot(t, d["outR"], color="#d62728", lw=1.2, label="PID-uitgave R")
    ax2.set_ylabel("PID-uitgave [-]")
    ax2.legend(loc="upper left", ncol=2, fontsize=8)
    ax2.grid(alpha=0.3)

    ax3.plot(t, d["dF"], color="#2ca02c", lw=1.2, label="dF")
    ax3.plot(t, d["dR"], color="#ff7f0e", lw=1.2, label="dR")
    ax3.set_ylabel("afstand [cm]")
    ax3.set_xlabel("tijd [s]")
    ax3.legend(loc="upper left", ncol=2, fontsize=8)
    ax3.grid(alpha=0.3)

    es = "  ESTOP!" if last["estop"] else ""
    mode = "AUTO" if last["mode"] == 1 else "MAN"
    if last.get("sim"):
        mode += "/SIM"
    fig.suptitle(f"ESP32 Rover — {mode}{es}   |   {status_line(last, d, t_end, args.window)}",
                 fontsize=9)
    for ax in (ax1, ax2, ax3):
        ax.set_xlim(t0, t_end)
    return True


def add_logo(fig, args):
    """Klein beeldmerk rechtsonder in de figuur (issue #19)."""
    path = args.logo
    if not path or not os.path.exists(path):
        return
    try:
        import matplotlib.image as mpimg
        img = mpimg.imread(path)
        h, w = img.shape[0], img.shape[1]
        fw, fh = fig.get_size_inches()
        box_w = 0.15                                  # 15% van de figuurbreedte
        box_h = box_w * (fw / fh) * (h / w)           # zelfde verhouding als het bestand
        ax = fig.add_axes([0.98 - box_w, 0.012, box_w, box_h])
        ax.imshow(img)
        ax.axis("off")
        ax.set_zorder(10)
    except Exception as e:                            # noqa: BLE001
        print(f"⚠️ logo kon niet worden geplaatst: {e}")


def run_save_png(store, args, path):
    """Verzamel N seconden en schrijf de grafiek als PNG (geen scherm nodig)."""
    import matplotlib
    matplotlib.use("Agg")           # geen GUI
    import matplotlib.pyplot as plt

    wait = args.duration or 12.0
    print(f"⏳ {wait:.0f} s verzamelen, daarna grafiek opslaan...")
    t0 = time.time()
    while (time.time() - t0) < wait and not store.stop:
        time.sleep(0.5)

    fig, axes = plt.subplots(3, 1, sharex=True, figsize=(11, 7.5))
    if not draw_panels(fig, axes, store, args, full_history=True):
        print("⚠️ Geen data ontvangen — geen grafiek.")
        plt.close(fig)
        return
    fig.tight_layout()
    add_logo(fig, args)
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    fig.savefig(path, dpi=110)
    plt.close(fig)
    print(f"🖼️  Grafiek opgeslagen: {path}")


def run_plot(store, args):
    import matplotlib
    # Betrouwbaarder dan naar DISPLAY kijken: matplotlib kiest zelf Agg als er
    # geen bruikbare GUI is. Met Agg kun je geen venster tonen.
    if matplotlib.get_backend().lower() == "agg":
        print("⚠️ Geen interactieve grafiek-backend (Agg) beschikbaar.")
        print("   Val terug op headless. Tip: gebruik een scherm, of --headless.")
        return run_headless(store, args)

    import matplotlib.pyplot as plt
    from matplotlib.animation import FuncAnimation

    # Zorg dat het grafiekvenster de stop kan doorgeven
    plt.rcParams["toolbar"] = "None"
    fig, (ax1, ax2, ax3) = plt.subplots(3, 1, sharex=True, figsize=(11, 7.5))
    fig.suptitle("ESP32 Rover — live (issue #19)")

    t_start = time.time()

    def update(_frame):
        if args.duration and (time.time() - t_start) >= args.duration:
            plt.close(fig)
            return
        draw_panels(fig, (ax1, ax2, ax3), store, args)

    add_logo(fig, args)
    ani = FuncAnimation(fig, update, interval=args.interval, cache_frame_data=False)
    # ani moet blijven leven
    fig._ani = ani
    try:
        plt.show()
    except KeyboardInterrupt:
        pass
    finally:
        store.stop = True
        try:
            plt.close(fig)
        except Exception:
            pass


# ==================== MAIN ====================
def main():
    ap = argparse.ArgumentParser(description="Live dashboard voor de ESP32 rover (#19)")
    ap.add_argument("--ip", default=ROVER_IP, help=f"Rover IP (default: {ROVER_IP})")
    ap.add_argument("--port", type=int, default=ROVER_PORT, help=f"Poort (default: {ROVER_PORT})")
    ap.add_argument("--pid-step", type=int, metavar="MM_S",
                    help="Stuur een PID-stap naar MM_S mm/s (roept de test ook aan)")
    ap.add_argument("--pid-ramp", action="store_true",
                    help="Stuur een PID-ramp (0 -> max)")
    ap.add_argument("--seconds", type=float, default=30.0,
                    help="Duur van de PID-test in seconden (default: 30)")
    ap.add_argument("--window", type=float, default=30.0,
                    help="Tijdsvenster van de grafiek in seconden (default: 30)")
    ap.add_argument("--interval", type=int, default=200,
                    help="Verversingsinterval van de grafiek in ms (default: 200)")
    ap.add_argument("--csv", metavar="FILE", help="CSV-bestand (default: logs/<tijdstempel>.csv)")
    ap.add_argument("--headless", action="store_true",
                    help="Geen GUI: alleen statusregels + CSV (voor SSH/Pi zonder scherm)")
    ap.add_argument("--duration", type=float, default=0.0,
                    help="Stop automatisch na N seconden (0 = tot Ctrl+C)")
    ap.add_argument("--logo", metavar="FILE", default=LOGO_DEFAULT,
                    help="Beeldmerk als stempel op de grafiek (default: docs/images/logo_mini.png)")
    ap.add_argument("--no-logo", action="store_true", help="Geen beeldmerk op de grafiek")
    ap.add_argument("--save-png", metavar="FILE",
                    help="Verzamel --duration seconden en schrijf de grafiek als PNG "
                         "(geen scherm nodig — ook voor de presentatie)")
    args = ap.parse_args()

    if args.no_logo:
        args.logo = None

    csv_path = args.csv or os.path.join(
        "logs", f"run_{datetime.now().strftime('%Y%m%d_%H%M%S')}.csv")
    writer = CsvWriter(csv_path)

    store = Store(maxlen=int(args.window * 60) + 60)   # ruim genoeg voor het venster
    th = threading.Thread(target=ws_thread, args=(store, args, writer), daemon=True)
    th.start()

    print(f"💾 CSV: {csv_path}")
    try:
        if args.save_png:
            run_save_png(store, args, args.save_png)
        elif args.headless:
            run_headless(store, args)
        else:
            run_plot(store, args)
    except KeyboardInterrupt:
        pass
    finally:
        store.stop = True
        time.sleep(0.3)
        writer.close()
        print(f"\n💾 {writer.rows} samples weggeschreven naar {csv_path}")


if __name__ == "__main__":
    main()
