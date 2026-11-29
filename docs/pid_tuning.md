<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/logo_mini_transparent.png">
  <img src="images/logo_mini.png" alt="mini" width="300">
</picture>

# 🎛️ PID tunen — voorbereiding en procedure (issue #15)

> **Status:** de firmware is **klaar om te tunen** (test-modi + telemetrie).
> De gains zijn nog **startwaarden** — het echte tunen gebeurt zodra de Romi er is.

---

## De keten

```
commando (T, S)  ──▶  setpoint mm/s  ──▶  PID (100 Hz)  ──▶  PWM  ──▶  motor
                            ▲                                          │
                            │                                          ▼
                        telemetrie  ◀────  encoder (A + B)  ◀─────────┘
```

De PID regelt **snelheid**, niet PWM. Daarom is de encoder-richting (#14) ook
belangrijk: zonder teken kan de regelaar niet achteruit.

---

## Waar de knoppen zitten

| Wat | Waar | Waarde |
|---|---|---|
| **Gains** | `firmware/src/main.cpp` → `PID_KP` / `PID_KI` / `PID_KD` | `1.0 / 0.08 / 0.05` |
| **Snelheidslimiet** | `firmware/src/pinout.h` → `MAX_SPEED_MM_S` | `350` mm/s |
| **Draailimiet** | `firmware/src/pinout.h` → `MAX_TURN_MM_S` | `200` mm/s |
| **Sampletijd** | `firmware/src/pinout.h` → `PID_SAMPLE_MS` | `10` ms (100 Hz) |
| **Ramp-snelheid** | `firmware/src/pinout.h` → `RAMP_MM_S_PER_S` | `100` mm/s per s |

> ⚠️ **PID_v1 is NIET dt-bewust** — de I- en D-term werken **per sample**. De gains
> horen dus bij 100 Hz. Verander je `PID_SAMPLE_MS`, dan moet je **opnieuw tunen**.

---

## Test-commando's (nieuw, issue #15)

| JSON | Effect |
|---|---|
| `{"step":200}` | setpoint springt direct naar **200 mm/s** (beide wielen) |
| `{"step":0}` | stoppen |
| `{"step":-150}` | achteruit (test dat het teken klopt!) |
| `{"ramp":1}` | setpoint loopt in ~3,5 s van **0 → 350 mm/s** |
| `{"ramp":1,"step":150}` | ramp **tot 150 mm/s** (korter, veiliger op de bank) |
| `{"T":57,"S":0,"M":1}` | gewone PID-besturing (57% van 350 = 200 mm/s) |
| `{"M":2}` | noodstop wissen |

> **De client moet het test-commando ~10×/seconde herhalen.** De veiligheid stopt de
> motoren na 500 ms zonder commando; de ramp zelf houdt zich ook in leven, maar de
> herhaling houdt het gedrag voorspelbaar.
>
> Een nieuwe `{"ramp":1}` **herstart** een lopende ramp niet.
>
> ⚠️ **Let op:** ArduinoJson converteert `1` niet automatisch naar `bool`. De
> firmware checkt daarom expliciet op het type, zodat `{"ramp":1}` werkt.

### Zonder WiFi: seriële triggers

Op de werkbank (waar de AP niet altijd bereikbaar is) kun je de test ook starten
met één teken op de seriële poort:

| Toets | Effect |
|---|---|
| **`p`** | PID-**ramp** starten (= `{"ramp":1}`) |
| **`s`** | PID-**stap** naar 200 mm/s (= `{"step":200}`) |
| **`q`** | **stop** (= `{"step":0}`) |
| `i` / `o` | IMU-debug aan / uit |

Tijdens een ramp print de firmware **2×/seconde** de voortgang:

```
RAMP set=150  links 148 mm/s (pwm 520)  rechts 152 mm/s (pwm 531)
```

> Zonder accu (of met een lege) zie je `pwm 0` en snelheid 0 — de
> **accu-noodstop** houdt de motoren dan tegen. Dat is verwacht.

---

## Telemetrie

```json
"spd":{"L":198,"R":201,"setL":200,"setR":200,"pwmL":540,"pwmR":551}
```

| Veld | Betekenis |
|---|---|
| `spd.L` / `spd.R` | **gemeten** snelheid (mm/s, **met teken**) |
| `spd.setL` / `spd.setR` | setpoint (mm/s) |
| `spd.pwmL` / `spd.pwmR` | werkelijke PWM (−716 … +716) |

Met `setL` naast `L` zie je in één oogopslag of de regelaar het haalt.

---

## Ground station

```bash
cd groundstation
./.venv/bin/python ws_test.py --pid-step 200                # stap naar 200 mm/s
./.venv/bin/python ws_test.py --pid-ramp --seconds 10       # ramp
./.venv/bin/python ws_test.py --pid-step 200 --csv run1.csv # + CSV voor #19
```

Het script herhaalt het commando ~10 Hz, print een tabel (`setL / L / setR / R /
pwmL / pwmR`) en vat aan het eind de gemiddelde fout samen:

```
Gemiddeld (2e helft):
  links : set   200  gemeten   198  fout    -2 mm/s
  rechts: set   200  gemeten   205  fout    +5 mm/s
```

---

## Procedure (zodra de Romi er is)

1. **Controleer eerst de richting (#14)** — draai een wiel met de hand vooruit →
   `spd.L` moet **positief** zijn. Klopt het niet: teken omdraaien in de ISR.
2. **Zet de rover op blokken** zodat de wielen vrij draaien.
3. **Kp** — begin laag (~0,3), verhoog tot de snelheid netjes volgt zonder
   oscilleren.
4. **Ki** — klein (~0,02), om de **restfout** weg te werken. Te hoog = de motor
   schiet naar vol vermogen. Let op **windup** (blijft `pwm` op ±716 hangen?).
5. **Kd** — tegen **overshoot**. Meestal klein of 0.
6. **Beide wielen apart** — ze verschillen (wrijving, motoren).
7. **Vastleggen** in dit bestand (tabel hieronder).

---

## Waar je op let

| Symptoom | Betekenis | Wat doen |
|---|---|---|
| Komt traag op setpoint | Kp te laag | Kp omhoog |
| **Oscilleert** (heen en weer) | Kp te hoog | Kp omlaag |
| Blijft **onder** setpoint hangen | Ki te laag | Ki omhoog |
| Schiet naar **vol vermogen** | Ki te hoog | Ki omlaag |
| **Overshoot** (piekt boven setpoint) | Kd te laag | Kd omhoog |
| `pwm` blijft op **±716** | verzadiging / windup | setpoint te hoog of Ki lager |

---

## Veiligheid

- **Eerste tests: rover op blokken** (wielen vrij). Daarna pas op de grond.
- De **noodstop** (`BOOT`-knop, GPIO0) blijft werken.
- De **commando-timeout** (500 ms) blijft werken — behalve tijdens een lopende ramp.
- Test-commando's **zetten de motoren aan** — hou de rover vast of zet hem vrij.
- Bij een **te hoge accu** (8,4 V) is de max snelheid hoger dan bij een lege — de
  duty-clamp houdt de motoren onder 5,9 V, maar de regelaar moet het wel halen.

---

## Ingevulde gains (na het tunen)

| | Kp | Ki | Kd |
|---|---|---|---|
| **Links** | _n.t.b._ | _n.t.b._ | _n.t.b._ |
| **Rechts** | _n.t.b._ | _n.t.b._ | _n.t.b._ |

> Let op: de firmware gebruikt **nu dezelfde gains voor beide wielen**
> (`pid_L` en `pid_R` krijgen dezelfde constanten). Wil je ze apart, dan moeten
> de gains gesplitst worden — meld het, dan pas ik dat aan.

---

## Referentie
`firmware/src/main.cpp` → `motor_drive_pid()`, `update_pid_speed()`, `update_test_ramp()` ·
`groundstation/ws_test.py` → `--pid-step` / `--pid-ramp` ·
issue #15, #9, #10, #14
