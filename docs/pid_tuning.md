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
                            ▲                                  ▲        │
                            │                                  │        ▼
                        telemetrie  ◀──────── encoder (A + B) ─┘        │
                                                                        │
PWM_tot = clamp( PID-uitgave + duty_ff , ±MOTOR_MAX_DUTY )  ────────────┘
                 duty_ff = (setpoint / MAX_SPEED_MM_S) * MOTOR_MAX_DUTY
                           * (BAT_NOMINAL / v_bat)          feed-forward (#34)
```

De PID regelt **snelheid**, niet PWM. Daarom is de encoder-richting (#14) ook
belangrijk: zonder teken kan de regelaar niet achteruit.

---

## Waar de knoppen zitten

| Wat | Waar | Waarde |
|---|---|---|
| **Gains** | `firmware/src/main.cpp` → `PID_KP` / `PID_KI` / `PID_KD` | `1.0 / 0.6 / 0.01` |
| **Snelheidslimiet** | `firmware/src/pinout.h` → `MAX_SPEED_MM_S` | `350` mm/s |
| **Draailimiet** | `firmware/src/pinout.h` → `MAX_TURN_MM_S` | `200` mm/s |
| **Sampletijd** | `firmware/src/pinout.h` → `PID_SAMPLE_MS` | `10` ms (100 Hz) |
| **Ramp-snelheid** | `firmware/src/pinout.h` → `RAMP_MM_S_PER_S` | `100` mm/s per s |
| **Nominale accuspanning** | `firmware/src/pinout.h` → `BAT_NOMINAL` | `7.4` V (issue #34) |

> ### ⚠️ Hoe PID_v1 met tijd omgaat (belangrijk!)
>
> Onze eerste aanname hier was **fout**. We dachten dat de I- en D-term "per
> sample" werkten en zetten daarom `SetSampleTime(0)`. Maar in de bibliotheek:
>
> ```c
> SampleTime = 100;                      // default 0,1 seconde!
> void PID::SetSampleTime(int NewSampleTime) {
>    if (NewSampleTime > 0) { ... }      // ← 0 wordt GENEGEERD
> }
> ```
>
> Gevolg: `SetSampleTime(0)` deed **niets**. De regelaar rekende op **10 Hz**
> i.p.v. 100 Hz, en omdat de constructor de gains zelf schaalt
> (`ki = Ki * SampleTimeInSec`) was `Ki` stiekem **10× te klein**.
>
> **Daarom nu `SetSampleTime(PID_SAMPLE_MS)` = 10 ms.** Dat betekent:
>
> | Gain | Betekenis |
> |---|---|
> | `Kp` | uitgave per mm/s fout |
> | `Ki` | bijdrage aan de uitgave **per seconde** per mm/s fout |
> | `Kd` | demping **per seconde** |
>
> **Verander je `PID_SAMPLE_MS`, dan veranderen `Ki` en `Kd` mee** — dus opnieuw
> tunen. Deze fout is gevonden met de simulatiemodus (zie onder), niet met de
> motoren. 👇

---

## Batterij-feed-forward op PWM (issue #34)

Snelheid ∝ duty × **accuspanning**. Van 8,4 V (vol) naar 6,6 V (leeg) is dat
**21%**: dezelfde PID-uitgave geeft fors minder snelheid. Zonder compensatie
moet de PID-integraal dat volledig opvangen — traag en windup-gevoelig.

Daarom wordt de regelaar-uitgave van een **feed-forward term** versterkt
(zelfde keten, nu met accuspanning `v_bat`):

```
duty_ff   = (setpoint / MAX_SPEED_MM_S) * MOTOR_MAX_DUTY * (BAT_NOMINAL / v_bat)
PWM_tot   = clamp( PID-uitgave + duty_ff , ±MOTOR_MAX_DUTY )   (+ obstakel-rem, #26)
```

- `BAT_NOMINAL` (**7,4 V**, `pinout.h`) is de nominale accuspanning; de PID
  corrigeert alleen de **restfout**.
- **Minder integraal-activiteit** bij een setpoint-stap; snelheid blijft gelijk
  bij dalende `v_bat`.
- `v_bat` = echte accuspanning (`sensors.bat_voltage`, ADC1 GPIO33). Onbekend of
  ≤ 0 (bijv. werkbank zonder accu, of de deler is nog niet aangesloten — #21) →
  **geen** feed-forward: PID-only, en de accu-noodstop houdt de motoren toch
  tegen. Tot de deler is gekalibreerd (**#21**) en de keten op de rover is getest
  (**#48**) is dit een bewuste beperking. De totale duty blijft begrensd op
  `±MOTOR_MAX_DUTY`; geen verandering aan noodstop, time-out of accu-drempels.
- Pure logica in `control_logic.h` (`battery_feedforward_duty`,
  `duty_with_feedforward`), native getest (`pio test -e native`, issue #34).

### Gesimuleerde accuspanning in simulatiemodus

De simulator is **spannings-bewust** (zie onder): snelheid ∝ duty × v_bat. In
simulatie gebruiken feed-forward en motormodel de **gesimuleerde** spanning
`sim_v_bat` (default `BAT_NOMINAL`), niet de echte ADC-meting. Zet hem:

| JSON | Effect |
|---|---|
| `{"sim_v_bat":7.0}` | gesimuleerde accuspanning 7,0 V (> 0) |

Daarmee kun je **vóór de accu er fysiek is** bewijzen dat een dalende `v_bat`
de gemeten snelheid gelijk laat blijven: stap `sim_v_bat` omlaag terwijl je
`{"step":200}` loopt; `spd.L/R` blijft ~200.

In simulatiemodus **echo't de telemetrie `sim_v_bat`** (`"sim_v_bat":X`, in V,
afgerond op 0,01) zodat je het effect afleest in het dashboard: `spd.pwmL`/`pwmR`
schalen mee met `BAT_NOMINAL / sim_v_bat`, `spd.L/R` blijft stabiel.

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
| `{"M":2}` | noodstop wissen (start de motor niet) |

> **De client moet het test-commando ~10×/seconde herhalen.** De veiligheid stopt de
> motoren na 500 ms zonder commando; de ramp zelf houdt zich ook in leven, maar de
> herhaling houdt het gedrag voorspelbaar.
>
> Een nieuwe `{"ramp":1}` **herstart** een lopende ramp niet.
>
> ⚠️ **Let op:** ArduinoJson converteert `1` niet automatisch naar `bool`. De
> firmware checkt daarom expliciet op het type, zodat `{"ramp":1}` werkt.

### Noodstop actief: eerst vrijgeven (#67)

`{"ramp":1}` en `{"step":N}` **wissen de noodstop nooit** en starten de motor niet
zelfstandig. Is de e-stop actief, dan weigert de firmware het testcommando en
verschijnt (max. 1×/s) op de seriële poort:

```
TEST: geweigerd - noodstop actief; eerst M:2/E sturen
```

De procedure is daarom:

1. Stuur **eerst** als apart commando `{"M":2}` of `{"E":true}`. Dat heft alleen de
   e-stop op; de motor blijft staan.
2. Stuur daarna pas `{"ramp":1}` of `{"step":N}`.

Een gecombineerd bericht zoals `{"ramp":1,"E":true}` geldt **niet** als vrijgave:
op het testpad wordt `E` genegeerd. Zo kan een testcommando nooit per ongeluk een
noodstop opheffen.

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

## 🧪 Simulatiemodus — testen zonder motoren (issue #23)

De firmware kan de **encoderpulsen nadoen** alsof de motoren draaien. Daarmee
test je de hele keten (PID-lus → telemetrie → dashboard) **zonder Romi**.

```
Aanzetten:  'x' op de seriele poort   (of {"sim":1} via WebSocket)
Uitzetten:  nog eens 'x'              (of {"sim":0})
```

Hoe het model werkt:

```
PID-uitgave + feed-forward  ──▶  "motor": snelheid volgt met eerste-orde
                                  vertraging (tau ~0,4 s) ──▶ gesimuleerde
                                  encoderpulsen
```

De snelheid is **spannings-bewust** (issue #34): `snelheid ∝ duty × v_bat`
(volle duty + `BAT_NOMINAL` → `MAX_SPEED_MM_S`; `SIM_MAX_MM_S = MAX_SPEED_MM_S`),
met `v_bat = sim_v_bat`. Zie **Gesimuleerde accuspanning** hierboven.

Combineer met de ramp- of staptest:

```
x  →  s          (simulatie aan, dan een stap naar 200 mm/s)
```

Je krijgt dan 2×/seconde een statusregel:

```
SIM set= 200/ 200  meet= 196/ 196  uit=   1/   2  pwm= 410/ 412
```

| Veld | Betekenis |
|---|---|
| `set` | setpoint (mm/s) |
| `meet` | gesimuleerde gemeten snelheid |
| `uit` | **PID-uitgave** — wat de regelaar *zelf* wil doen (**exclusief `duty_ff`**; `spd.outL`/`outR`) |
| `pwm` | **toegepaste PWM inclusief feed-forward** + obstakel-clamp (= `spd.pwmL`/`pwmR`; `PWM_tot` in de keten hierboven) — zie de kanttekening onderaan |

Bij `{"step":200}` is `uit` klein (een stap-setpoint hoeft nauwelijks
PID-correctie), terwijl `pwm` ~ `PWM_tot` toont: `duty_ff` ≈ 200/350 · 716 ·
(`BAT_NOMINAL`/`sim_v_bat`) ≈ 410 bij nominale spanning.

> ⚠️ **`uit` ≠ `pwm`.** `uit` is de PID-uitgave **exclusief `duty_ff`**; `pwm`
> telt de feed-forward erbij op (en knipt obstakels af). `spd.outL`/`outR`
> toont `uit`, `spd.pwmL`/`pwmR` de toegepaste PWM; de regelaar hoort wel te
> rekenen.
>
> ⚠️ **`pwm == spd.pwmL/pwmR` klopt op de werkbank niet altijd.** `pwm` komt uit
> het moment van uitrekenen; daarna kan de **accu-noodstop**
> (`sensors.bat_voltage < BAT_CRITICAL`, bijv. geen/lege accu op de bank) de
> werkelijke motorsturing nog op **0** zetten (`motor_enable(false)`), waardoor
> `spd.pwmL/pwmR` 0 toont. Op de werkbank gebruik je daarom **`spd.outL`/`outR`**
> (PID-uitgave **exclusief `duty_ff`**) om te zien wat de regelaar wil doen.

**Belangrijke waarschuwing:** met `sim` aan **nooit de echte motoren aansluiten**
— de regelaar jaagt dan op verzonnen pulsen. De vlag staat bewust **niet in NVS**:
een reboot zet hem uit. De telemetrie meldt `"sim":true` (+ `"sim_v_bat"`) zodat
je het nooit vergeet, en het dashboard toont `AUTO/SIM` in de titel.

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
| **Terugduwen** bij omschakelen manual → auto | regelaar had in handmatige modus doorgerekend (verouderd setpoint) | Opgelost (#38): in manual staat de PID in **MANUAL**; auto begint met een schone integraal |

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
issue #15, #9, #10, #14, #34
