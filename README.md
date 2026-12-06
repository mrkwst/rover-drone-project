<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo_mini_transparent.png">
  <img src="docs/images/logo_mini.png" alt="mini" width="400">
</picture>

# mini — Rover → Drone Familie Project

**Status:** Elektronica-bring-up **klaar** (flash + WiFi-AP + WebSocket beide richtingen getest, IMU/sonar/lijnsensoren geverifieerd) · **accupack gebouwd en definitief gemeten** (cellen 4,22/4,19 V op 2026-12-06, pack ≈8,4 V, buck 5,0 V) · **Romi-chassis + encoders binnen** (geverifieerd 2026-12-05, #1 gesloten) · **M1 code-klaar**; fysieke stappen: #5 → #10 → #6 → {#14/#15/#9}, poort #48

---

## ✅ Waar staat het project

**Legenda:** ✅ = geverifieerd op de hardware · 🟡 = deels klaar (code of
hardware), nog niet end-to-end geverifieerd op de rover · ⏳ = wacht op
onderdelen of nog te bouwen

**Hardware**

| Onderdeel | Status | Bewijs |
|---|:---:|---|
| ESP32 DevKitC | ✅ | flasht, boot, WiFi-AP + WebSocket |
| TB6612FNG motor driver | ✅ | aangesloten (motoren nog niet belast) |
| MPU-6050 | ✅ | gekalibreerd; vectorlengte 1,00 g, yaw-drift ~1°/min (#12) |
| HC-SR04 ×2 | ✅ | non-blocking + mediaanfilter getest |
| TCRT5000 ×4 | ✅ | drempel gevalideerd op montagehoogte (#18) |
| Buck MP1584 | ✅ | 5,0 V gemeten (2026-12-05; eerder 5,06 V) (#2) |
| Encoders | ✅ | binnen (2026-12-05, #1); 2880 ticks per wielomwenteling (28.800 per 10 slagen) nog verifiëren (#10) |
| Accu + 2S BMS | 🟡 | pack gebouwd en definitief gemeten: cellen 4,22/4,19 V (2026-12-06), pack ≈8,4 V; #11 open (aankoppelen, deler #4/#21) |
| Romi-aandrijflijn | ✅ | binnen (2026-12-05, #1); assemblage #5 `in-progress` |
| Externe noodstop | ⏳ | nog bouwen (#16) |

**Firmware / ground station**

| Functie | Status | Issue |
|---|:---:|---|
| WebSocket-protocol + auto-herverbinden | ✅ | #20 |
| Simulatiemodus (encoders nadoen) | ✅ | #23 |
| Native unit tests (`pio test -e native`) | ✅ | #24 |
| Nep-rover + pytest (`sim_rover.py`) | ✅ | #25 |
| Obstakelstop richtingbewust | 🟡 | #17 |
| Encoder-richting | 🟡 | #14 |
| PID-snelheidsregeling (op motoren getuned) | 🟡 | #15 |
| Dashboard tegen de echte rover | 🟡 | #19 |
| Motoren aan bij rijden (STBY) | 🟡 | #37 |
| PID niet doorrekenen in handmatig | 🟡 | #38 |
| Lijnvolgen | ⏳ | #18 |

---

## 📦 Hardware Overzicht

> **Volledige, bestelbare lijst** (leveranciers, links, prijzen, "wat niet
> werkte"): **[`docs/bom.md`](docs/bom.md)** — ruwe data in
> [`docs/bom.csv`](docs/bom.csv). Hieronder een korte samenvatting.

| Component | Leverancier | Status |
|-----------|-------------|--------|
| ESP32 DevKitC V1 (USB-C) | OTRONIC | ✅ Besteld |
| TB6612FNG Motor Driver | OTRONIC | ✅ Besteld |
| HC-SR04 Ultrasonic (2x) | OTRONIC | ✅ Besteld |
| MPU-6050 IMU | OTRONIC | ✅ Besteld |
| TCRT5000 1-ch Module (4x) | OTRONIC | ✅ Besteld |
| Samsung INR18650-35E 3400mAh, 8A (**onbeschermd**) (2x) | OTRONIC | ✅ Besteld |
| 2×18650 plastic bracket (blijkt **zonder contacten**) | OTRONIC | ⚠️ Onbruikbaar |
| 18650 single battery holder met contacten (2x) | OTRONIC | ✅ Besteld (29-11) |
| Tuimelschakelaar KCD1 ON/OFF 6 A (`OT3785`) | OTRONIC | ✅ Besteld (29-11) |
| 2S BMS laad/beveiliging (`OT3681`) | OTRONIC | ✅ Besteld (29-11) |
| Lader 2× 18650 (`OT6229`) | OTRONIC | ✅ Besteld (29-11) |
| Buck Converter — **MP1584** (vast 5 V, gemeten 5,0 V) | in voorraad | ✅ In bezit |
| Mini Breadboard 170 | OTRONIC | ✅ In bezit — **alleen werkbank**, niet op de rover (zie gotcha 23 / #22) |
| 40-pin Headers (2x) | OTRONIC | ✅ Besteld |
| M3 200-set Standoff/Screw/Nut | OTRONIC | ✅ Besteld |
| Mini sleutel M2.5/M3/M4 | OTRONIC | ✅ Besteld |
| ~~2WD Chassis (DollaTek)~~ | ~~Amazon~~ | ↩️ **Retour** (encoderprintjes ontbraken) |
| Pololu Romi Chassis Kit - Black | Opencircuit | ✅ Binnen (2026-12-05) |
| Pololu Magnetic Encoder Paar (12 CPR) | Opencircuit | ✅ Binnen (2026-12-05) |

> Totalen, prijzen en toelichting per regel: zie **[`docs/bom.md`](docs/bom.md)**.

---

## 🚀 Quick Start

> **Nu al bruikbaar:** firmware flashen en het ground station tegen de nep-rover
> draaien kan zonder Romi. **Rijden op de echte rover** is nu mogelijk: de Romi +
> encoders zijn binnen (2026-12-05). Rond eerst #5 en #10 af. Zie de status-tabel
> hierboven.

> **Nieuw hier / zelf bouwen?** Volg de volledige **bouwgids: [docs/build.md](docs/build.md)**
> (van onderdelen tot rijdende rover). Hieronder de korte commando's.

### 1. Firmware uploaden
```bash
cd firmware
pio run --target upload
pio device monitor
```

### 2. Ground Station testen
```bash
cd groundstation
pip install -r requirements.txt
python3 ws_test.py --interactive        # rijden met toetsenbord
```

### 2b. Live dashboard (grafieken + CSV)
```bash
python3 dashboard.py                    # meekijken (read-only)
python3 dashboard.py --pid-step 200     # PID-stap + live grafiek
python3 dashboard.py --pid-ramp --headless   # op een Pi zonder scherm
python3 dashboard.py --pid-ramp --duration 18 --save-png grafiek.png
```
Toont setpoint vs gemeten snelheid, PWM, afstanden en accu; schrijft alles naar
`groundstation/logs/*.csv`. Zie `docs/pid_tuning.md`.

![Dashboard preview](docs/images/dashboard_preview.png)

### 2c. Seriële commando's (op de werkbank)

Eén teken via de seriële monitor — handig als de AP even niet bereikbaar is:

Kleine letter = **aan**, hoofdletter = **uit** (bewust geen toggle: losse tekens
gaan soms verloren, en dan zou een gemiste toets de verkeerde toestand geven).

| Toets | Effect |
|---|---|
| `x` / `X` | **simulatiemodus** aan / uit (encoders nadoen, geen motoren!) — `docs/pid_tuning.md` |
| `z` / `Z` | **obstakel-rem** aan / uit (`Z` is nodig op de bank: er staat altijd iets binnen 10 cm) |
| `w` / `b` | rijden: **vooruit** / **achteruit** (PID-modus, T=±60) |
| `p` | PID-**ramp** starten (= `{"ramp":1}`) |
| `s` | PID-**stap** naar 200 mm/s (= `{"step":200}`) |
| `q` | test **stoppen** |
| `l` / `L` | **lijnsensoren**: 2 Hz ruwe waarden + min/max per kanaal (voor #18) |
| `i` / `o` | IMU-debug aan / uit |
| `C` | IMU **kalibreren** (binnen 3 s na boot) |

> Voorbeeld (PID-ramp, gesimuleerde rover): **setpoint** (streeplijn) loopt van 0
> naar 350 mm/s, de **gemeten** snelheid volgt met een kleine vertraging. PWM en
> afstanden eronder. `--save-png` maakt zo'n plaatje zonder scherm — handig voor
> een verslag of presentatie.

### 3. WiFi verbinden
- Telefoon/laptop/pi connecten met: **Rover_AP** / **rover123**
- IP van rover: **192.168.4.1**

---

## 📁 Project Structuur

```
rover-drone/
├── firmware/                 # ESP32 PlatformIO project
│   ├── platformio.ini       # Build config (+ [env:native] voor unit tests)
│   ├── src/                 # Firmware, opgesplitst in modules (issue #32)
│   │   ├── main.cpp         # setup() + loop() + core0_task()
│   │   ├── state.h/.cpp     # Gedeelde toestand (motoren, sensoren, PID, ...)
│   │   ├── control_logic.h  # Pure regel-logica (native getest)
│   │   ├── pinout.h         # Alle pin definities
│   │   ├── motor / encoder / sonar / line / battery / imu
│   │   └── control / safety / comms     # elk een .h + .cpp
│   └── test/                # Native unit tests (`pio test -e native`)
├── groundstation/           # Raspberry Pi / PC software
│   ├── requirements.txt     # Python dependencies
│   ├── ws_test.py          # WebSocket test client (rijden + PID-tests)
│   ├── dashboard.py        # Live grafieken + CSV-log (issue #19)
│   ├── sim_rover.py        # Nagebootste rover — testen zonder ESP32 (#25)
│   └── tests/              # pytest smoke-tests (sim_rover + dashboard)
├── docs/
│   ├── wiring.md               # Complete wiring diagram + pinout + gotchas
│   ├── pinout_reference.md     # Printbare A6 referentiekaart + protocol
│   ├── esp32_header_labels.md  # De OPDRIJK van dit bord (VP/VN/RX0/TX0)
│   ├── pid_tuning.md           # PID: test-modi, simulatie, procedure
│   └── images/                 # Beeldmerk + dashboard-voorbeeld
├── art_work/                # Bronfoto's van het beeldmerk (mini)
├── .github/                 # CI, issue/PR-templates, dependabot
└── cad/                     # 3D print files (later)
```

> **Presentaties** (Marp) staan **buiten deze repo** in `../slides/` en worden niet
> mee-versioneerd.

---

## 🔌 Belangrijkste Pinout (samenvatting - Option B: Encoders verplaatst)

| Functie | GPIO | Type | Let op |
|---------|------|------|--------|
| Motor STBY | 4 | Output | |
| Motor AIN1/AIN2 | 5, 18 | Output | |
| Motor PWMA | 19 | PWM (LEDc Ch 0) | 20kHz, 10-bit, max 70% duty |
| Motor BIN1/BIN2 | 21, 22 | Output | |
| Motor PWMB | 23 | PWM (LEDc Ch 1) | 20kHz, 10-bit, max 70% duty |
| Encoder LA (L-A) | 14 | Input, interrupt | Kanaal A voor snelheid, **via 1k/2k deler** |
| Encoder LB (L-B) | 25 | Input | **RICHTING — verplicht** (per 1k/2k deler) |
| Encoder RA (R-A) | 26 | Input, interrupt | Kanaal A voor snelheid, **via 1k/2k deler** |
| Encoder RB (R-B) | 27 | Input | **RICHTING — verplicht** (per 1k/2k deler) |
| US Front Trig/Echo | 13, 12 | Out/In | Echo: **1k/2k spanningsdeler!** |
| US Rear Trig/Echo | 2, 15 | Out/In | Echo: **1k/2k spanningsdeler!** Trig op GPIO2 |
| MPU6050 SDA/SCL | 16, 17 | I2C (Wire1) | Niet Wire0 (conflict motor) |
| Line L2 (linksbuiten) | 36 | ADC1_CH0 | Werkt met WiFi |
| Line L1 (linksbinnen) | 39 | ADC1_CH3 | Werkt met WiFi |
| Line R1 (rechtsbinnen) | 34 | ADC1_CH6 | Werkt met WiFi |
| Line R2 (rechtsbuiten) | 35 | ADC1_CH7 | Werkt met WiFi |
| Battery ADC | 33 | ADC1_CH5 | Werkt met WiFi, divider 21:1 |
| Buzzer | 32 | Output, PWM | Geen boot conflict |
| Emergency Stop | 0 | Input, pull-up | Active LOW = de **BOOT-knop**. **Niet GPIO3** — dat is RX0 |

> **Status-LED vervallen:** GPIO2 was dubbel bezet (onboard LED én US Rear Trig).
> De achterste ultrasoon wint. Zie `firmware/src/pinout.h`.

---

## ⚡ Belangrijke Hardware Gotchas

1. **Buck converter nagemeten** vóór aansluiten — MP1584 is vast 5 V (5,0 V gemeten op 2026-12-05; eerder 5,06 V). **Nooit USB + buck tegelijk** op de ESP32.
2. **HC-SR04 Echo pins** MOETEN via 1k/2k spanningsdeler (5V → 3.3V)
3. **MPU6050 op Wire1** (GPIO 16/17), niet Wire0 (conflict motor driver BIN1/BIN2 op 21/22)
4. **Encoders op GPIO 14, 25, 26, 27** — kanaal A (14, 26) levert de pulsen, kanaal B (25, 27) de **richting en is VERPLICHT**: zonder B telt de teller netto 0 en meet de rover 0 snelheid. **Alle vier de kanalen via 1k/2k deler** (encoderprintje draait op 5V)
5. **Motoren max 70% duty** (`MOTOR_MAX_DUTY` 716) - 2S vol is 8,4V maar de Romi-motoren zijn 3-6V. Nooit verhogen.
6. **Alle line sensors + battery op ADC1** (GPIO 33, 34, 35, 36, 39) - **geen ADC2 workaround meer nodig!**
7. **Alle GND** verbinden (sterpuntsbreiding op perboard)
8. **TB6612FNG STBY** (GPIO 4) moet HIGH voor motoren werken
9. **Buzzer op GPIO 32** (niet GPIO 0 - boot strapping conflict)
10. **Emergency stop op GPIO 0** = de BOOT-knop (niet GPIO 3/RX0 en niet GPIO 1/TX0 — die slopen de seriele poort)
11. **Romi extended backshaft**: motorasje moet achteraan uitsteken, anders past de encodermagneet niet - direct bij uitpakken checken
12. **TCRT5000 onder de bodemplaat** (Romi-bodemvrijheid ~10mm), 3-5mm boven de grond
13. ⚠️ **De ESP32 past NIET in een standaard breadboard** (eigen opgave OTRONIC). Gebruik **jumperdraden** naar het bord i.p.v. hem erin te prikken. En: **geen breadboard/jumpers op de rijdende rover** — trillingen geven valse metingen en resets. Solderen voor de einduitvoering (#22).
14. ✅ **TCRT5000's op 3V3** (beslissing 2026-11-28) — uitgang ≤ 3,3 V, dus **geen delers nodig**. GPIO 34/35/36/39 zijn **input-only ADC-pinnen en niet 5V-tolerant**; 5 V zou 4 delers (8 weerstanden) én een opgetilde 3,3 V-rail betekenen, voor bereik dat we niet nodig hebben.

---

## 🧪 Test Volgorde

| Stap | Wat | Hoe |
|------|-----|-----|
| 1 | Headers solderen | TB6612, MPU6050, 4x TCRT, 2x HC-SR04 |
| 2 | Buck converter | MP1584 vast 5 V — nameten met multimeter (gedaan: 5,0 V op 2026-12-05; eerder 5,06 V) |
| 3 | Breadboard opbouw (**werkbank**) | Voeding, spanningsdelers, signalen — voor de rover daarna solderen (#22) |
| 4 | Chassis montage | Romi: motoren in clips, wielen, caster, zelfgemaakt sensordek |
| 5 | Encoders monteren | Magneet op achteras, printje solderen (VCC/GND/A/B) |
| 6 | **Encoderverificatie** | 10 wielomwentelingen met de hand = **28.800 ticks** (2880 per slag) |
| 7 | Elektronica mounten | M3 set + nylon spacers |
| 8 | Firmware upload | `pio run -t upload` |
| 9 | Serial monitor | Check boot logs, WiFi AP start |
| 10 | WiFi connect | Tel/PC → Rover_AP / rover123 |
| 11 | WS test | `python ws_test.py --interactive` |
| 12 | Eerste rijtest | WASD besturing |

> **Unit tests zonder hardware:** de rekenkundige kern (obstakel-rem, lijnpositie,
> encoder-omrekening, differentieel-mix) staat in `firmware/src/control_logic.h` en
> is native getest: **`cd firmware && pio test -e native`**. Dit draait in CI en
> werkt zonder Romi of accu.

> **Ground station zonder rover:** start `python groundstation/sim_rover.py` en richt
> het dashboard erop: `python dashboard.py --ip 127.0.0.1 --port 8080 --pid-step 200`.
> De nep-rover bootst het hele WebSocket-protocol na (issue #25) — handig zolang de
> rover nog niet rijdt, en de basis van de CI-tests.

---

## 📡 Communicatie Protocol

Bij verbinden stuurt de rover eerst **alleen een begroeting** met de toen
laatste telemetrie-`seq`; er volgt geen automatische historie:
```json
{"hello":1,"estop":false,"sim":false,"up":42,"fw":"0.1.0","id":1,"seq":123}
```
De client antwoordt daarna met `{"since":123}` om live vanaf 'nu' te starten.
Bij een reconnect gebruikt hij zijn laatst werkelijk ontvangen telemetrie-`seq`.

**Pi → Rover (10-50 Hz):**
```json
{"T":100,"S":0,"M":1}
```
- `T` throttle −100..100 · `S` steer −100..100
- `M` mode: **0**=manual (open-loop), **1**=auto (PID), **2**=noodstop wissen
- `E:true` = noodstop wissen (alternatief voor `M:2`)
- `hb:1` = hartslag (houdt de verbinding levend). Een bericht met `hb` wordt in
  zijn geheel als keepalive behandeld: `T`/`S`/`M`/`t` worden genegeerd en de
  motortimeout wordt **niet** ververst. Mode en setpoints blijven dus
  ongemoeid (issue #63).
- `tlm:N` = telemetrie-rate in Hz (default **50**, bereik **1..100**). Alleen
  numeriek; string/bool/null/object/array wordt genegeerd. De aanwezigheid van
  `tlm` maakt het bericht altijd controle: **`{"tlm":10,"T":50}` voert GEEN
  rijcommando uit** en ververst de 500 ms-motortimeout niet (issue #30).
- `since:N` = stuur alleen aan deze client alle nog bewaarde frames met `seq > N`,
  in volgorde en vóór nieuwe live frames. `since:0` = alles in de buffer. Alleen
  een integer in uint32-bereik is geldig; ook ongeldige `since` valt nooit door
  naar het rijpad. Na de eerste `hello` wacht live telemetrie op dit bericht.
- `ramp:1` / `step:N` = PID-test · `sim:0|1` = simulatie · `obst:0|1` = obstakel-rem
- `id:N` = adressering (alleen node N; **0 of weglaten = broadcast**) — zwerm-voorbereiding

**Rover → Pi (50 Hz, instelbaar met `tlm`):**
> De ringbuffer bewaart maximaal 200 frames én alleen frames binnen circa **2 s**.
> Replay op aanvraag dekt een korte WiFi-dip zonder CSV-gat. Buiten dat venster
> zijn oudere frames ge-evict en is herstel expliciet **best effort**; er is geen
> garantie voor langere onderbrekingen. Replay loopt per client in chunks van 8;
> live wacht voor die client zodat volgorde behouden blijft zonder duplicaten.

```json
{"v":1,"seq":124,"t":12345,"up":42,"cl":1,"fw":"0.1.0","id":1,"dF":45,"dR":120,"bat":11.3,
 "imu":{"r":1,"p":-2,"y":0},"enc":{"L":450,"R":448},
 "spd":{"L":450,"R":448,"setL":450,"setR":450,"pwmL":0,"pwmR":0,"outL":500,"outR":500},
 "line":0.0,"mode":1,"estop":false,"sim":false,"obst":{"F":false,"R":false,"on":true}}
```
- `v` telemetrie-schema-versie (huidig `1`, issue #30)
- `seq` monotone uint32 per frame; dashboard en `ws_test.py` onthouden de laatste
  ontvangen seq voor reconnect, en de CSV filtert duplicaten en bevat `seq`.
- `up` uptime (s) · `cl` aantal verbonden clients · `fw` firmwareversie · `id` node-id
- `dF`/`dR` afstand voor/achter (cm) · `bat` accuspanning (V)
- `imu` roll/pitch/yaw (graden) · `enc` encoder-tellers
- `spd` gemeten snelheid, setpoint, toegepaste PWM en **PID-uitgave** (`outL/R`)
- `line` lijnpositie −1.0..+1.0 · `mode`/`estop`/`sim`/`obst` status

> Het volledige protocol staat in `docs/pinout_reference.md`.

---

## 🛠 Volgende Stappen (Sprint 1-4)

- [ ] **Sprint 1:** Fundament - Rover rijdt met joystick
- [ ] **Sprint 2:** Zintuigen & Veiligheid - Sensoren, noodstop, telemetrie
- [ ] **Sprint 3:** Autonoom - PID, lijnvolgen, obstakelvermijden
- [ ] **Sprint 4:** Pi Intelligence - Camera, CV, Web Dashboard, Mission Planner

---

## 📚 Documentatie

- `docs/esp32_header_labels.md` - **De opdruk van JOUW bord** (VP/VN/RX0/TX0 = welke GPIO?)
- `docs/wiring.md` - Complete schakeling, pinout, testpunten
- `docs/pid_tuning.md` - **PID tunen**: test-modi, simulatiemodus, procedure, telemetrie
- `docs/pinout_reference.md` - Printbaar A6-kaartje
- `docs/bom.md` - **Bestellijst**: leveranciers, links, prijzen + "wat niet werkte"
- `docs/bom-cheap.md` - **Goedkope variant** (verkoop/bouwpakketten) + firmware-impact
- `docs/build.md` - **Bouwgids**: stap-voor-stap van onderdelen tot een rijdende rover
- `firmware/src/pinout.h` - Alle GPIO definities
- `firmware/src/main.cpp` - `setup()` + `loop()` + `core0_task()`
- `firmware/src/state.h` - Gedeelde toestand tussen de modules
- `firmware/src/control_logic.h` - Pure regel-logica, native getest (`pio test -e native`)
- `groundstation/ws_test.py` - Test client met joystick support + PID-tests + auto-herverbinden
- `groundstation/dashboard.py` - Live dashboard (grafieken + CSV-log)
- `groundstation/sim_rover.py` - Nagebootste rover: testen zonder ESP32 (issue #25)

---

## 🆘 Troubleshooting

| Probleem | Oorzaak | Oplossing |
|----------|---------|-----------|
| ESP32 boot niet | GPIO 0/2/12/15 hoog tijdens boot | Check strapping pins, spanningsdelers (buzzer nu op GPIO 32) |
| AP start (`softAP()` OK) maar niet zichtbaar | **Eigen taak verhongert de WiFi** — de WiFi-taak van de ESP32 draait op **prioriteit 23**; een eigen taak met hogere prioriteit die blokkeert (bv. `pulseIn`) sloopt de beacons | Taakprioriteit **onder 23** zetten (nu 5). Zie plan §2G. Sinds 2026-11-29 is de ultrasoon **non-blocking** (interrupt op beide flanken), dus dit risico is structureel weg |
| Apparaten tonen geen enkel netwerk | **Locatievoorzieningen uit** — Windows én Android tonen de WiFi-lijst alleen met Locatie aan | Instellingen → Privacy → Locatie aan (Windows: `ms-settings:privacy-location`) |
| ESP32 niet herkend (geen `/dev/ttyUSB`) | CH340 op de **USB 1.1-controller** van een VM | VM op **USB 3.0/3.1** zetten; de CH340 komt dan op xHCI. Zie plan §2F |
| Netwerk verdwijnt uit de lijst zodra je verbindt | Normaal gedrag van je OS | Je zit erop — het staat dan bij "verbonden"/"huidige verbinding" |
| Geen WiFi AP | Voeding instabiel | Buck converter checken, 5 V nameten (MP1584: 5,0 V) |
| Ground station herstarten → rover staat op noodstop | **Bewust**: als de **laatste** client wegvalt stoppen de motoren en gaat de noodstop aan (veiligheid). Wissen blijft een bewuste handeling (`c` in de client, of `M=2`). De client verbindt nu zelf opnieuw (backoff 1-15 s) en stuurt een hartslag (`hb`) |
| Meerdere ground stations tegelijk | Werkt: de rover telt de clients (`cl` in de telemetrie) en stopt pas als de **laatste** weg is |
| Motor draait niet | STBY laag, PWM 0, VM geen spanning | `digitalWrite(STBY,HIGH)`, buck→VM check |
| Encoder telt niet / dubbel | Pull-up ontbreekt, 1k/2k deler vergeten, beide kanalen geteld | `INPUT_PULLUP`, deler op **alle vier** (14/25/26/27), alleen kanaal A tellen — maar **B moet aangesloten zijn** voor de richting |
| Encoder telt half/onregelmatig | Magneet niet goed op de as, luchtspleet te groot | Magneet opnieuw persen, printje dichter bij de as |
| Snelheid/topsnelheid te laag | `MOTOR_MAX_DUTY` of lege accu | 70% clamp is bewust; accu laden of 6V-rail overwegen |
| Lijnsensor leest **0** op alle kanalen | **Normaal** als er niets voor de lens is — geen reflectie = 0 V, geen fout. Hand of papier ervoor → ~3560. Pas bij 0 **met** een wit oppervlak 3–5 mm ervoor is er een probleem |
| Lijnsensor geeft geen verschil tussen zwart en wit | Montagehoogte verkeerd (te hoog/te laag) of IR-LED stuk — check met telefooncamera of de LED brandt |
| `spd` blijft 0 terwijl het wiel draait | **Encoder kanaal B niet aangesloten.** De teller telt dan +1/−1 en netto 0. Sluit B aan (GPIO 25 links, 27 rechts) — zie #14 |
| `spd` is positief terwijl je achteruit draait | Richting verkeerd om: teken in de encoder-ISR omdraaien, of A/B verwisselen |
| **Beide HC-SR04's TIMEOUT** | **VCC op 3,3 V i.p.v. 5 V** — dan wordt het knooppunt 2,2 V en dat is onder de 2,5 V-drempel van de ESP32. Zet VCC op `VN` (VIN) |
| Seriele commando's werken alleen direct na het opstarten | **GPIO3 (RX0) als input gebruikt** (bv. de oude noodstop). `pinMode()` erop sloopt de UART-ontvangst — de tekens die al in de buffer stonden worden nog gelezen, later niet meer | Zet niets op GPIO1/GPIO3. Noodstop zit nu op GPIO0 |
| HC-SR04 TIMEOUT, VCC = 5 V | 1 kΩ en 2 kΩ omgewisseld (knooppunt 1,67 V) of Echo-draad niet op de deler |
| ROM-banner (`ets Jul 29…`) verdwenen uit de bootlog | **Normaal** — GPIO 15 (achter-Echo) is laag bij boot. Onze eigen output blijft werken |
| Afstand springt tussen 2 en 20 cm | **Valse echo's** van de HC-SR04 (losse uitschieters). Opgelost met `median3()` — mediaan over 3 metingen |
| `SAFETY: Front obstacle` herhaalt zich | **Opgelost**: hysterese (10 cm trigger / 15 cm release) + mediaanfilter. Zonder dat kantelt elke losse uitschieter de noodstop |
| Je kunt niet **vooruit** (of niet achteruit) terwijl de wielen vrij zijn | **Obstakel-rem** actief: er zit iets binnen 10 cm aan die kant. Je kunt altijd wegrijden/wegdraaien (alleen díe richting blokkeert). Op de bank: **`Z`** om de rem uit te zetten |
| Rover **stopt niet** voor een muur tijdens rijden | Obstakel-rem uitgeschakeld (`obst.on:false` in de telemetrie) — zet hem aan met **`z`** |
| MPU6050 niet gevonden | I²C adres, verkeerde Wire | `Wire1.begin(16,17)`, I2C scanner draaien |
| Yaw loopt weg bij stilstand | Ongekalibreerde **gyro-offset** (~−8,7 °/s op deze module) | Kalibreren: stuur **`C`** over de seriele poort binnen 3 s na boot, draai langs 6 standen — zie `docs/wiring.md` → MPU6050 kalibratie |
| Roll/pitch staan er een paar graden naast | **Accel-offsets + versterking** (vectorlengte 0,85 g i.p.v. 1,00 g) | Idem — dezelfde 6-standen-kalibratie |
| Wil je de IMU live zien | — | Stuur **`i`** over de seriele poort → 1 Hz print met vectorlengte en gyro |
| HC-SR04 meet niet | Echo pin 5V op ESP32 | **Spanningsdeler 1k/2k!** |
| Bat 0V | Divider 21:1? GPIO 33 (ADC1) | Check spanningsdeler, ADC pin 33 |
| WiFi instabiel / disconnect | ADC2 lezing tijdens WiFi | **Opgelost:** alle sensors nu op ADC1 |
| Noodstop werkt niet | Verkeerde pin — zat eerder op **GPIO3 = RX0** (dat sloopte de seriele RX) | Noodstop zit op **GPIO0** = de `BOOT`-knop, pull-up, actief LOW. **Nooit** op GPIO1/GPIO3 |
| Rover rijdt niet met `T`/`S` (wel met `step`/`ramp`) | Noodstop actief (bv. na 500 ms stilte of een verbroken client) | Eerst bewust wissen: **`M:2`** of **`E`**. Daarna zet de firmware `STBY` hoog en rijdt hij (#37) |
| Serial commando's werken alleen direct na boot | GPIO3 (RX0) als input ingesteld | Zet niets op GPIO1/GPIO3 — zie gotcha 22 in `docs/wiring.md` |

---

## 📄 Licentie

Dit project heeft **drie licenties** (één per soort inhoud) — zie [`NOTICE`](NOTICE):

| Inhoud | Licentie |
|---|---|
| **Software** (firmware, ground station) | GNU **GPL v3.0** — [`LICENSE`](LICENSE) |
| **Hardware-ontwerp** (wiring, pinout, CAD) | **CERN-OHL-S v2** (sterk wederkerig) — [`LICENSE-HARDWARE.txt`](LICENSE-HARDWARE.txt) |
| **Documentatie & afbeeldingen** | **CC BY-SA 4.0** — [`LICENSE-DOCS.txt`](LICENSE-DOCS.txt) |
| **Beeldmerk (logo)** | Merk **voorbehouden** — [`BRANDING.md`](BRANDING.md) |

© 2026 **mrkwst**. Kort: je mag alles gebruiken, bouwen en aanpassen — mits
afgeleiden **open blijven** (copyleft). Het **logo** mag niet hergebruikt worden
zonder toestemming; je mag er wel naar verwijzen.

---

**Veel bouwplezier! 🚗💨**  
Vragen? Check `docs/wiring.md` of serial monitor output.