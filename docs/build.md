# 🛠️ Bouwgids — mini (2WD rover)

Stap-voor-stap om de rover zelf te bouwen: van losse onderdelen tot een rijdende
rover met WiFi-besturing. Deze gids verbindt de andere documenten; de details
staan steeds gelinkt.

**Markeringen:**

| | Betekenis |
|---|---|
| ✅ | **Geverifieerd** — zo hebben wij het gedaan, en het werkt |
| ⏳ | **Nog te doen / onbewezen** — wij hebben deze stap nog niet doorlopen; zie het gekoppelde issue |
| ⚠️ | **Valkuil** — hier gaat het vaak mis |

> Eerlijk over de stand: **fase 1 en 5** zijn grotendeels ✅ (elektronica +
> kalibratie op de werkbank); **fase 2 (accupack) is gebouwd en definitief gemeten**
> (cellen **4,22 / 4,19 V** op **2026-12-06**, pack **≈8,4 V**), maar het
> **aankoppelen (#11)** is nog open. De fysieke voeding/bekabeling is **#69**
> (documentatie: #70, zie
> [`wiring.md` §Fysiek aansluiten — voeding](wiring.md#fysiek-aansluiten-voeding)).
> **Fase 6 (firmware & ground station) is code-matig klaar** (🟡: nog niet op de
> echte rover geverifieerd); alleen de **rijtest in §7 (fase 7)** is open.
> **Fase 3** (Romi-aandrijflijn): Romi + encoders zijn **binnen** (geverifieerd
> **2026-12-05**, #1 gesloten). Assemblage **#5** en encoderverificatie **#10** zijn
> de volgende stappen; **fase 4** volgt daarna (**#6**). De accu-monitor (fase 5.2,
> #21) en de spanningsdeler → GPIO33 (#4/#21) zijn nog open. Zie de
> [status in de README](../README.md).

---

## 0. Wat je nodig hebt

- **Onderdelen:** zie **[`bom.md`](bom.md)** (met leveranciers, links en prijzen).
- **Gereedschap:** soldeerbout + tin, multimeter, kleine schroevendraaier/sleutel
  (M2.5/M3), draad/strips, krimpkous, een 1k- en 2k-weerstand per spanningsdeler.
- **Software:** [PlatformIO](https://platformio.org/) (of `firmware/get-platformio.py`),
  Python 3.12+ voor de ground station.
- **Kennis van veiligheid:** accu's en de noodstop — lees **§7 Veiligheid** vóór
  je de accu aansluit.

---

## 1. Elektronica op de werkbank ✅

**Doel:** eerst alles los testen, vóór er iets op de rover wordt geschroefd.

1. **Headers solderen** op de TB6612FNG en de MPU-6050 (de ESP32 heeft ze al). ✅ (#3)
2. **Buck nameten.** MP1584 is **vast** 5 V → meet ~5,0 V (bij ons 5,0 V
   gemeten op 2026-12-05; eerder 5,06 V met 12 V in). ⚠️ Nooit
   USB én buck tegelijk op de ESP32. ✅ (#2)
3. **Breadboard-opbouw:** voeding, spanningsdelers en signalen. Volg
   **[`wiring.md`](wiring.md)** (dat is de gezaghebbende pinout) en
   **[`esp32_header_labels.md`](esp32_header_labels.md)** (de opdruk van dít bord).
   ⚠️ De ESP32 met voorgsoldeerde headers **past niet** in een breadboard. ✅ (#4)
4. **Firmware flashen** (zie §6) en de **sensorcheck** doen:
   - IMU: `i` (1 Hz), daarna `C` binnen 3 s → 6-standen-kalibratie → zie §5. ✅ (#12)
   - Lijnsensoren: `l` → ruwe waarden + min/max per kanaal. ✅ (#18)
   - Ultrasoon: zie de `SAFETY: obstakel …`-regels zodra je iets voor/achter houdt. ✅

**Verwacht resultaat:** boot-log toont `MPU6050 connected OK`, `AP Started…`,
`HTTP + WS Server started`, `Core 0: Real-time loop started`.

---

## 2. Accu-pack bouwen 🟡 (#11 — pack-deel klaar, aankoppelen open)

**Doel:** 2S 18650-pack met BMS en hoofdschakelaar.

> 🟡 **Pack-deel klaar, aankoppelen open.** Het pack is gebouwd en gemeten, maar
> #11 is pas klaar als de spanningsdeler (#4/#21) is aangesloten en de eerste
> accutest op de rover is gedaan (USB eruit).

> ⚠️ **Veiligheid eerst.** Onze cellen zijn **onbeschermd** (8 A). Soldeer **nooit**
> direct aan een cel — gebruik de houders. De BMS is verplicht.

1. Twee **losse** 18650-houders (met contacten) — niet de plastic bracket. ✅
2. **2S BMS:** `B+` → pack `+`, `B−` → pack `−`, en **`BM` → middenpunt**
   (tussen de twee cellen). ✅ aangesloten.
3. **Hoofdschakelaar** (KCD1) in de plusleiding naar de rover. ✅
4. **Naven en meten:** pack-spanning 6,6–8,4 V; laad **extern** met de OT6229-lader
   (cellen buiten de rover). ✅ Definitief gemeten: cellen **4,22 / 4,19 V**
   (**2026-12-06**), pack **≈8,4 V** vol, buck **5,0 V**. De eerdere 4,00/4,00 V was
   de pre-charge-meting. Laad de cellen altijd samen en buiten de rover.
5. **Spanningsdeler → GPIO33 (#4/#21):** nog open. De deler komt **ná de
   schakelaar**, zodat de ADC 0 V leest als de rover uit staat.
6. Later in §5: de **accu-monitor** kalibreren (#21). ⏳
7. **Fysieke voeding/bekabeling (#69):** `P+` → zekering → KCD1 → **+sterpunt**
   → buck `IN+` / TB6612 `VM` / deler, en `P−` → **−sterpunt** → alle GND's.
   Gesoldeerd, met krimpkous en trekontlasting; meten **zonder ESP** (≈8,4 V /
   5,0 V / ≈0,40 V). Stapvolgorde en valkuilen:
   [`wiring.md` §Fysiek aansluiten — voeding](wiring.md#fysiek-aansluiten-voeding). ⏳

**Verwacht resultaat:** een pack dat je met de schakelaar aan/uit zet, met een
gemeten spanning die klopt met de multimeter. **Pack-deel behaald** (≈8,4 V pack,
5,0 V buck); **aankoppelen + deler (#11/#4/#21) en de fysieke voeding (#69) nog
open**.

---

## 3. Aandrijflijn — Romi-chassis 🟡 (#5, #10)

**Doel:** motoren, wielen, caster en **encoders** gemonteerd.

> ✅ De Romi + encoders zijn **binnen** (geverifieerd **2026-12-05**, #1 gesloten).
> De assemblage (#5) is `in-progress`; daarna volgt de encoderverificatie (#10).

> ⚠️ **Controleer dit vóór montage:** de Pololu magnetische encoders monteren op de
> **achteras** van de motor. Daarvoor moet de achteras **uitsteken** (extended
> back shaft). Controleer of de meegeleverde motoren dat hebben; zo niet, dan past
> de encoderkit niet en zijn andere motoren nodig. ⏳

1. Motoren in de motorclips, **wielen** op de assen. ⏳
2. **Caster** (balwiel) monteren. ⏳
3. **Encoders:** zet **eerst het encoderprintje** op de motorbeugel vast en pers
   **daarna pas de magneet** op de achteras (Pololu-montageorde: bord eerst, dan
   magneet). Sluit de draden aan (**VCC/GND/A/B**). ⚠️ Draad de signalen via de
   **1k/2k-deler** als de encoderprint op 5 V draait — zie `wiring.md`. ⏳
4. **Encoder-verificatie:** draai een wiel **10 slagen met de hand** →
   teller moet **28.800 ticks** zijn (12 CPR × 2 flanken × 120 = 2880/slag). ⏳ (#10)
5. **Richting:** draai vooruit → de signaalteller moet **positief** zijn. ⏳ (#14)

---

## 4. Elektronica op het chassis + vaste bekabeling ⏳ (#6, #22)

**Doel:** **sockets gesoldeerd, modules plugbaar** — geen breadboard op een
rijdende rover.

1. **Sensordek / montage:** ⏳ nog te ontwerpen — zie issue **#39** (mechanisch
   ontwerp sensordek, CAD-bestanden en bouwfoto's).
2. Elektronica met **M3-boutjes + nylon spacers** vastzetten. ⏳
3. **Harness solderen:** alle verbindingen definitief, met de spanningsdelers op
   de 5 V-signalen. ⚠️ Zie gotcha 23 — geen jumperwires op de rover (trillingen). ⏳ (#22)
4. Kabelmanagement zodat niets de wielen raakt. ⏳

---

## 5. Kalibreren

**Doel:** de sensoren kloppend maken voor dít bord en déze montage.

1. **IMU** — 6-standen, `C` binnen 3 s na boot. ✅ (#12) — controle: vectorlengte
   ~1,00 g en yaw-drift ~1°/min. Een nieuwe montage-oriëntatie → mapping
   vastleggen. ⏳ (#13)
2. **Accu-monitor** — deler 21:1 **ná de schakelaar → GPIO33** (#4/#21, nog open),
   drempels (`BAT_LOW_WARNING`/`BAT_CRITICAL`) verifiëren tegen de multimeter. ⏳ (#21)
3. **Lijnsensoren** — drempel is op montagehoogte al gevalideerd (✅ #18), maar
   **hercontroleer op de echte vloer** met de zwarte tape. ⏳

---

## 6. Firmware & ground station 🟡

> 🟡 **Code-matig klaar** (#24, #25, #20, #30), maar nog niet op de echte rover
> geverifieerd. Alleen de **rijtest in §7 (fase 7)** is hier nog open.

1. **Clonen:**
   ```bash
   git clone <deze-repo> && cd rover-drone/firmware
   ```
2. **Firmware bouwen + flashen:**
   ```bash
   pio run                       # bouwen
   pio run -t upload             # flashen (pas bord-reset toe)
   pio device monitor            # boot-log bekijken
   ```
   Optioneel, zonder hardware: `pio test -e native` (unit tests). ✅ (#24)
3. **Ground station** (op je PC/Pi):
   ```bash
   cd groundstation
   python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
   ```
4. **Zonder rover testen** (nagemaakte rover): ✅ (#25)
   ```bash
   python3 sim_rover.py &
   python3 dashboard.py --ip 127.0.0.1 --port 8080 --pid-step 200
   ```

---

## 7. Eerste rijtest ⏳ (#9)

**Doel:** rijden via WiFi, dan de regelaars verifiëren.

1. **WiFi:** verbind met **`Rover_AP`** / **`rover123`**; rover-IP **192.168.4.1**,
   WebSocket **`ws://192.168.4.1/ws`**.
2. **Rijden:**
   ```bash
   python3 ws_test.py --interactive          # WASD met het toetsenbord
   ```
3. **Dashboard:**
   ```bash
   python3 dashboard.py --pid-step 200       # stap + live grafiek
   python3 dashboard.py --pid-ramp --headless
   ```
4. **Verifiëren:**
   - [ ] Vooruit → `spd` is **positief**; achteruit negatief (#14)
   - [ ] ~500 ms geen commando → rover **stopt** (veiligheidstimeout)
   - [ ] Obstakel voor → niet meer vooruit; **wegrijden/wegdraaien** kan wél (#17)
   - [ ] `M:2`/`E` wist de noodstop; daarna rijdt hij weer (#37)
5. **PID tunen:** volg **[`pid_tuning.md`](pid_tuning.md)** met `--pid-ramp`. ⏳ (#15)

---

## 8. Veiligheid

- **Noodstop:** de `BOOT`-knop (GPIO0) + software. De **harde stop (motorspanning)
  is nog open (#27)** — tot die tijd: hou de rover vast of zet hem op blokken.
- **Nooit USB + buck tegelijk** op de ESP32.
- **Onbeschermde cellen:** nooit solderen; BMS verplicht; niet overladen/ontladen.
- **Eerste tests op blokken** (wielen vrij), daarna pas op de grond.
- Zet op de werkbank de **obstakel-rem uit** met `Z` (er staat altijd iets binnen 10 cm).

### Seriële commando's (werkbank)

Eén teken via de seriële monitor — handig als de AP even niet bereikbaar is.
Kleine letter = **aan**, hoofdletter = **uit** (bewust geen toggle: losse tekens
gaan soms verloren, en dan zou een gemiste toets de verkeerde toestand geven).

| Toets | Effect |
|---|---|
| `x` / `X` | **simulatiemodus** aan / uit (encoders nadoen, geen motoren!) — [`pid_tuning.md`](pid_tuning.md) |
| `z` / `Z` | **obstakel-rem** aan / uit (`Z` is nodig op de bank: er staat altijd iets binnen 10 cm) |
| `w` / `b` | rijden: **vooruit** / **achteruit** (PID-modus, T=±60) |
| `p` | PID-**ramp** starten (= `{"ramp":1}`) |
| `s` | PID-**stap** naar 200 mm/s (= `{"step":200}`) |
| `q` | test **stoppen** |
| `l` / `L` | **lijnsensoren**: 2 Hz ruwe waarden + min/max per kanaal (voor #18) |
| `i` / `o` | IMU-debug aan / uit |
| `C` | IMU **kalibreren** (binnen 3 s na boot) |

---

## 9. Klaar-check ("Definition of Done")

- [ ] Rover rijdt 5 m vooruit/achteruit en draait op zijn as (⏳)
- [ ] Stopt < 0,5 s na loslaten / bij een obstakel (⏳)
- [ ] Accu-monitor klopt met de multimeter (⏳)
- [ ] Encoders: 2880 ticks/slag, 28.800 per 10 wielslagen (⏳)
- [ ] Sockets gesoldeerd, modules plugbaar; niets los op het chassis (⏳)
- [x] Accupack (pack-deel) gebouwd en definitief gemeten: cellen 4,22/4,19 V
      (2026-12-06), pack ≈8,4 V, buck 5,0 V — aankoppelen (#11) nog open
- [ ] Firmware bouwt vanaf een verse clone (`pio run`)

---

## 10. Hulp

- **Wiring/pinout:** [`wiring.md`](wiring.md) · [`pinout_reference.md`](pinout_reference.md)
- **PID tunen:** [`pid_tuning.md`](pid_tuning.md)
- **Bordopdruk:** [`esp32_header_labels.md`](esp32_header_labels.md)
- **Problemen:** de [troubleshootingtabel](troubleshooting.md)
- **Openstaande taken:** de [issues](https://github.com/mrkwst/rover-drone-project/issues)
