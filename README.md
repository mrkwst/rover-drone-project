<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo_mini_transparent.png">
  <img src="docs/images/logo_mini.png" alt="mini" width="400">
</picture>

# mini — Rover → Drone Familie Project

**mini** is een familieproject waarin we samen een rijdende ESP32-rover bouwen en
die later laten uitgroeien tot een drone en misschien een zwerm. De kinderen
(5, 7 en 9) leren elektronica, programmeren en sensoren kennen; de ouder leert
een project gestructureerd te draaien met een LLM als hulp. Fase 1 — de rover —
is leidend; zie [`docs/vision.md`](docs/vision.md) en [`docs/roadmap.md`](docs/roadmap.md).

---

## ✅ Status (stand 2026-12-06)

- **Elektronica-bring-up klaar:** flash, WiFi-AP en WebSocket beide richtingen
  getest; IMU, sonar en lijnsensoren geverifieerd.
- **Accupack gebouwd en gemeten:** cellen **4,22/4,19 V**, pack ≈8,4 V, buck
  5,0 V. Aankoppelen (#11) en spanningsdeler (#4/#21) zijn nog open.
- **Romi-chassis + encoders binnen** (2026-12-05, #1 gesloten); montage en
  verificatie: **#5 → #10 → #6 → {#14/#15/#9}**, poort **#48**.
- **Firmware en ground station code-klaar:** WebSocket, simulatie, native tests
  en nep-rover; de rijtest op de echte rover is de laatste open stap.
- **Budget:** overschreden; de goedkope variant loopt als mitigerend spoor mee.

---

## 🚀 Snel starten

**Volledige bouwgids:** [`docs/build.md`](docs/build.md) — van onderdelen tot rijdende rover.

### Firmware flashen
```bash
cd firmware
pio run --target upload
pio device monitor
```

### Ground station
```bash
cd groundstation
pip install -r requirements.txt
python3 ws_test.py --interactive        # rijden met toetsenbord
python3 dashboard.py                    # live grafieken + CSV
```

### Zonder rover (nep-rover)
```bash
python3 groundstation/sim_rover.py
python3 groundstation/dashboard.py --ip 127.0.0.1 --port 8080 --pid-step 200
```

### WiFi
Verbind met **`Rover_AP`** / **`rover123`**; de rover staat op **192.168.4.1**
(`ws://192.168.4.1:80/ws`).

> Seriële werkbankcommando's, testvolgorde en sensorchecks staan in
> [`docs/build.md`](docs/build.md); PID-testen in [`docs/pid_tuning.md`](docs/pid_tuning.md).

---

## 📁 Projectstructuur

```
rover-drone/
├── firmware/                 # ESP32 PlatformIO-project (+ native unit tests)
│   ├── src/                  # main, state, pinout, control_logic + modules
│   └── test/                 # Unity-tests (`pio test -e native`)
├── groundstation/            # Python: ws_test, dashboard, sim_rover, tests
├── docs/
│   ├── wiring.md · pinout_reference.md · esp32_header_labels.md
│   ├── pid_tuning.md · build.md · troubleshooting.md
│   ├── bom.md · bom.csv · bom-cheap.md
│   ├── roadmap.md · vision.md · design.md
│   └── sprints/ · decisions/ · images/
├── art_work/                 # bronfoto's van het beeldmerk
├── cad/                      # 3D-printbestanden (later)
├── CHANGELOG.md              # wijzigingen per versie
├── CONTRIBUTING.md           # werkwijze en commitstijl
└── .github/                  # CI, issue/PR-templates, dependabot
```

Presentaties (Marp) staan buiten deze repo in `../slides/` en worden niet
mee-versioneerd.

---

## 📚 Documentatie-index

| Document | Wat |
|---|---|
| [`docs/wiring.md`](docs/wiring.md) | Complete schakeling, pinout, gotchas en testpunten |
| [`docs/mounting.md`](docs/mounting.md) | Mechanisch montageplan: carrier-board, zones, rails, voeding en signaalroutes |
| [`docs/pinout_reference.md`](docs/pinout_reference.md) | Printbare A6-referentiekaart + WebSocket-protocol |
| [`docs/esp32_header_labels.md`](docs/esp32_header_labels.md) | De opdruk van dit bord (VP/VN/RX0/TX0 = welke GPIO?) |
| [`docs/pid_tuning.md`](docs/pid_tuning.md) | PID tunen: testmodi, simulatiemodus, procedure, telemetrie |
| [`docs/build.md`](docs/build.md) | Bouwgids: van onderdelen tot een rijdende rover |
| [`docs/troubleshooting.md`](docs/troubleshooting.md) | Probleem → oorzaak → oplossing |
| [`docs/bom.md`](docs/bom.md) | Bestellijst: leveranciers, links, prijzen en "wat niet werkte" |
| [`docs/bom.csv`](docs/bom.csv) | Ruwe BOM-data |
| [`docs/bom-cheap.md`](docs/bom-cheap.md) | Goedkope variant (verkoop/bouwpakketten) + firmware-impact |
| [`docs/roadmap.md`](docs/roadmap.md) | Mijlpalen M1-M5 met meetbare uitkomsten |
| [`docs/vision.md`](docs/vision.md) | Visie, doelgroep, leerdoelen en risico's |
| [`docs/design.md`](docs/design.md) | Ontwerp, componenten, interfaces en teststrategie |
| [`docs/sprints/`](docs/sprints/) | Sprintverslagen; nu [`sprint-01.md`](docs/sprints/sprint-01.md) |
| [`docs/decisions/`](docs/decisions/) | ADR's: [0000](docs/decisions/0000-template.md), [0001](docs/decisions/0001-opencode-agent-workflow.md), [0002](docs/decisions/0002-communicatie-architectuur.md), [0003](docs/decisions/0003-besturingslus-dual-core.md), [0004](docs/decisions/0004-lokalisatie-m3.md) |
| [`docs/images/`](docs/images/) | Beeldmerk (logo's), dashboard- en social-preview |
| [`CHANGELOG.md`](CHANGELOG.md) | Alle noemenswaardige wijzigingen |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | Werkwijze, branch/PR-afspraken en commitstijl |
| [`AGENTS.md`](AGENTS.md) | Instructies voor de ontwikkel-agent |
| [`BRANDING.md`](BRANDING.md) | Logo- en merkregels |
| [`NOTICE`](NOTICE) | Licentie-overzicht per inhoudsoort |

---

## ⚡ Top-5 gotchas

1. **Noodstop = GPIO0** (de `BOOT`-knop, actief LOW). Nooit GPIO1/GPIO3 — dat
   zijn TX0/RX0 en dat sloopt de seriële poort.
2. **HC-SR04 Echo via 1k/2k deler** en VCC op 5 V (niet 3V3); anders leest de
   ESP32 niets of te weinig.
3. **Encoders: A én B via 1k/2k deler.** B is verplicht voor de richting; zonder
   B telt de teller netto 0 en meet de rover 0 snelheid.
4. **MPU-6050 op Wire1 (GPIO 16/17)**, niet Wire0 — dat botst met de motor driver.
5. **Motoren max 70% duty** en **nooit USB + buck tegelijk** op de ESP32.

> De volledige gotcha-lijst (24 stuks), met achtergrond en oplossingen, staat in
> [`docs/wiring.md`](docs/wiring.md).

---

## 📄 Licentie

Dit project heeft **drie licenties** (één per inhoudsoort) — zie [`NOTICE`](NOTICE):

| Inhoud | Licentie |
|---|---|
| **Software** (firmware, ground station) | GNU **GPL v3.0** — [`LICENSE`](LICENSE) |
| **Hardware-ontwerp** (wiring, pinout, CAD) | **CERN-OHL-S v2** — [`LICENSE-HARDWARE.txt`](LICENSE-HARDWARE.txt) |
| **Documentatie & afbeeldingen** | **CC BY-SA 4.0** — [`LICENSE-DOCS.txt`](LICENSE-DOCS.txt) |
| **Beeldmerk (logo)** | Merk **voorbehouden** — [`BRANDING.md`](BRANDING.md) |

© 2026 **mrkwst**. Je mag alles gebruiken, bouwen en aanpassen — mits
afgeleiden **open blijven** (copyleft). Het **logo** mag niet hergebruikt worden
zonder toestemming; je mag er wel naar verwijzen.

---

**Veel bouwplezier! 🚗💨**
