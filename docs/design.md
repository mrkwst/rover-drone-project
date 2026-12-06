# Ontwerp — mini (Rover → Drone)

> **Scope:** dit ontwerp beschrijft **de rover** (mijlpalen 1-3). De **drone**
> (mijlpaal 4) valt hier bewust buiten en krijgt een **eigen ontwerp-sessie**;
> daarvoor is mogelijk een **totaal andere set chips en sensoren** geschikter dan
> de ESP32-set van de rover.

## Overzicht (1 alinea)
mini is een **2WD ESP32-rover met encoder-terugkoppeling**. De firmware draait
**realtime op Core 0** (motoren, encoders, PID, veiligheid) en de **netwerklaag op
Core 1** (WiFi-AP + WebSocket). Het ground station is een **Python
WebSocket-client**; een **nep-rover** (`sim_rover.py`) bootst het protocol na voor
tests zonder hardware. De firmware is opgesplitst in kleine modules, met **pure
logica in `control_logic.h`** die native getest wordt. Dit ontwerp is grotendeels
al gebouwd (v0.1.0); het vastleggen houdt visie → ontwerp → roadmap consistent.

## Componenten en verantwoordelijkheden

**Firmware** (`firmware/src/`):

| Module | Verantwoordelijkheid |
|---|---|
| `main.cpp` | `setup()`/`loop()`/`core0_task()`; bedrading van de modules |
| `state.*` | gedeelde toestand tussen cores |
| `pinout.h` | pinnen, constanten (o.a. `NODE_ID`, `MOTOR_MAX_DUTY`) |
| `control_logic.h` | **pure** logica (tick-omrekening, mix, lijnpositie) — native getest |
| `motor.*` | TB6612: richting + PWM, clamp, STBY |
| `encoder.*` | x2-quadrature tellen (A = pulsen, B = richting) |
| `sonar.*` | HC-SR04 voor/achter |
| `line.*` | 4× TCRT5000 (**3-pins digitaal**, input-only) |
| `battery.*` | ADC-meting + drempels |
| `imu.*` | MPU-6050 (Wire1) + calibratie |
| `control.*` | PID 100 Hz, ramp/stap-test, simulatie, MANUAL/AUTO |
| `safety.*` | noodstop, accu, obstakel, motortimeout |
| `comms.*` | WiFi-AP + WebSocket, telemetrie, commando's |
| `version.h` | `FW_VERSION` (bron van waarheid) |

**Ground station** (`groundstation/`): `ws_test.py` (WS-client), `dashboard.py`
(grafieken/CSV), `sim_rover.py` (nep-rover, protocol-pariteit), `tests/` (pytest).

## Interfaces en datamodel
- **Protocol:** WebSocket JSON. Bij verbinden eerst alleen een **begroeting**
  (`hello` met huidige `seq`), daarna vraagt de client met `{"since":N}` replay
  aan voor zichzelf; een verse client gebruikt `hello.seq`, een reconnect zijn
  laatst ontvangen seq. Telemetrie loopt ~50 Hz (instelbaar `{"tlm":N}` Hz,
  default 50, bereik 1..100, #30), commando's 10-50 Hz. Adressering via `id`
  (0 = broadcast). Elk telemetrie-frame heeft `"v":1` en monotone uint32 `seq`.
  De per-client replay-pump (max. 8 frames/iteratie) haalt frames uit een
  ringbuffer (~2 s, max. 200, evictie) vóór live; daarbuiten best effort.
  Aanwezigheid van `tlm`/`since` is altijd controle en valt nooit naar het rijpad.
- **Referenties (niet dupliceren):** protocol + velden staan in
  [`pinout_reference.md`](pinout_reference.md) (regel "WEBSOCKET PROTOCOL") en de
  bron `firmware/src/comms.cpp`.
- **Eenheden:** snelheid in **mm/s**, encoders in **ticks**, afstand in **cm**,
  spanning in **V**.
- **Cross-core commando-state (#33):** rijcommando, PID-setpoints, PID-uitgave,
  noodstop en de safety-timeout staan in één `ControlState`-snapshot achter een
  **portMUX** (`state.*`). Core 1 publiceert/leest alleen via
  `control_*`-accessors; geen enkele **64-bit `double`** gaat los tussen de
  cores. De overige gedeelde velden zijn ≤32-bit (`float`/`bool`/`int`; geen
  64-bit tearing); samenhang tussen velden en het `volatile`-gebruik van die
  velden valt buiten #33 en is niet geborgd. De pure overgangen staan in
  `control_logic.h`
  en zijn native getest (`test_control_state`), inclusief een nep-lock die
  afdwingt dat snapshot en read-modify-write binnen de kritieke sectie vallen.
  De Core-0-werkkopieën staan in `pid_work.h`; `comms.cpp` includeert dat
  bewust niet, zodat het lezen van een losse `double` uit de cross-core state
  op Core 1 een compilefout geeft — tenzij iemand de extern handmatig
  redeclareert (zachte guard).
- **Noodstop niveau-getriggerd (#62):** Core 0 dwingt de noodstop elke cyclus
  (nominaal 1 kHz, in de praktijk ≈1 ms + loopjitter) **onvoorwaardelijk** af
  (`core0_estop_action()` + `motor_enable(false)`).
  De afdwinging is niet gegated op `motor.enabled`: `motor_enable(true)` zet
  eerst `enabled` en pas daarna STBY HIGH, dus een preemptie daartussen kan een
  eindstand `enabled == false` / STBY HIGH / PWM != 0 opleveren waarin een gate
  blind is. Onvoorwaardelijk uitzetten is idempotent en draait zo'n te late
  schrijf terug. **Ontwerpdoel:** een e-stop die Core 1 ná zijn snapshot zette,
  is binnen ≈1 ms + loopjitter (één Core-0-cyclus) ongedaan gemaakt in plaats
  van pas bij de 500 ms safety-timeout. Dit is **niet op hardware gemeten**; de
  modeltest in `test_control_state` dekt de pure beslissing en de interleaving
  **als model**; de koppeling in `main.cpp` is niet geautomatiseerd getest. Het
  wissen (`M:2`/`E`) blijft ongewijzigd: dat heft alleen de noodstop op en start
  de motor niet automatisch. Het `{"ramp":1}`/`{"step":N}`-pad in `comms.cpp`
  gebruikt dezelfde e-stop-guard via `control_state_decide_test_drive()` (#67):
  een actieve noodstop blokkeert het testcommando, dat de e-stop nooit zelfstandig
  wist en de motor niet start. Eerst bewust `M:2`/`E` sturen blijft de regel.

## Teststrategie
| Laag | Wat | Hoe |
|---|---|---|
| Pure logica | tick-omrekening, wiel-mix, lijnpositie | Unity, `pio test -e native` (139 tests) |
| Firmware | bouwt + lint | `pio run`, `pio check` (CI) |
| Protocol-pariteit | rover vs. nep-rover | pytest-suite `groundstation/tests/` (58 tests: sim_rover 24, telemetry 28, dashboard 6) |
| Integratie | dashboard/CSV tegen nep-rover | handmatig + `ws_test.py` |
| Hardware | encoders, PID, veiligheid | meetprotocol (Romi, in uitvoering) |

## Hardware
Zie de bestaande docs (niet dupliceren): [`wiring.md`](wiring.md) ·
[`pinout_reference.md`](pinout_reference.md) · [`pid_tuning.md`](pid_tuning.md) ·
[`build.md`](build.md) · [`bom.md`](bom.md).

## Belangrijke keuzes (opties + aanbeveling)

1. **Communicatie-architectuur** → [ADR 0002](decisions/0002-communicatie-architectuur.md).
   (a) WS JSON rechtstreeks rover↔ground station — *huidig*; (b) MQTT-broker op de
   Pi; (c) web-UI op de ESP32 zelf.
   **Aanbeveling:** (a) houden voor M1-M3; (b) pas voor de zwerm (M5, #42).

2. **Besturingslus** → [ADR 0003](decisions/0003-besturingslus-dual-core.md).
   (a) dual-core: Core 0 realtime PID, Core 1 netwerk — *huidig*; (b) single-core
   superloop; (c) FreeRTOS-tasks met prioriteiten over beide cores.
   **Aanbeveling:** (a) — bewezen, eenvoudig, gescheiden realtime/netwerk.

3. **Lokalisatie voor de kaart (M3)** → [ADR 0004](decisions/0004-lokalisatie-m3.md).
   (a) odometrie op encoders alleen; (b) odometrie + IMU-fusie (complementair
   filter); (c) externe referentie (AprilTag/UWB).
   **Aanbeveling:** (b), met (a) als basislijn; (c) is overkill voor één kamer.

## Buiten scope: de drone (M4)
De drone krijgt een **eigen ontwerp-sessie**. Mogelijk is een andere MCU/sensor-set
geschikter dan de rover (bijv. een dedicated flight controller i.p.v. ESP32-only).
Daar horen eigen keuzes, risico's en ADR's bij; de rover-architectuur is er niet
leidend voor.

## Risico's
- **Veiligheid boven features:** noodstop (GPIO0), accu-drempel, obstakelstop en
  motortimeout mogen nooit sneuvelen voor een feature.
- **Realtime vs. netwerk:** netwerkwerk op Core 0 kan de PID verstoren → strikt
  gescheiden houden.
- **Drift (M3):** zonder absolute referentie loopt de kaart weg.
- **Budget:** de grootste kostenpost zit in de latere fasen (drone); overschrijding
  alleen in overleg.

## Open vragen
1. **OTA (#36):** wanneer voegen we OTA-partitie + uploadpad toe — nu, of pas bij
   een latere fase?
2. **Pi:** sprint 4 heet "Pi Intelligence" — komt er een Raspberry Pi als
   broker/mapper? Zo ja, welke?
3. **Meetcriterium PID:** is "binnen ~10%" de juiste lat voor de rijtest (#15), of
   strenger/losser?
4. **Lijnregeling:** PID op lijnpositie, of eenvoudigere drempel-logica (M2)?
5. **Drone (M4):** aparte ontwerp-sessie — welke chipset/sensoren?
