# AGENTS.md — mini (Rover → Drone)

## Project
- Doel: familieproject dat een rijdende rover bouwt en later uitbreidt naar een drone.
- Stack: ESP32-firmware (C++/Arduino, PlatformIO), Python-groundstation, Markdown-docs.
- Hardware: ESP32 DevKitC V1, TB6612FNG, 2× HC-SR04, MPU-6050, 4× TCRT5000,
  2S 18650 + MP1584 buck, Pololu Romi + encoders.
- Dit project bestuurt fysieke hardware. Veiligheid gaat boven features.

## Commando's
### Firmware
- Build: `cd firmware && pio run`
- Native unit tests (geen hardware): `cd firmware && pio test -e native`
- Lint: `cd firmware && pio check --skip-packages` (CI staat fouten toe; gebruik als signaal)
- PlatformIO ontbreekt? `python -m pip install platformio`
- Flashen: alleen op expliciete opdracht en met aangesloten hardware:
  `cd firmware && pio run --target upload`

### Groundstation
- CI gebruikt Python 3.14; gebruik lokaal dezelfde versie als beschikbaar.
- Test-dependencies: `cd groundstation && pip install -r requirements-test.txt`
- Syntaxcheck: `cd groundstation && python -m py_compile ws_test.py dashboard.py sim_rover.py`
- Tests: `cd groundstation && python -m pytest -q`
- Volledige dependencies (dashboard/joystick): `cd groundstation && pip install -r requirements.txt`

### Docs
- De verplichte bestanden staan in de `docs-check`-job van
  `.github/workflows/ci.yml`. Houd die lijst in sync bij nieuwe verplichte docs.

### Testbaseline (2026-12-05)
- Native: `cd firmware && pio test -e native` = **139 tests**
- Groundstation: `cd groundstation && python -m pytest -q` = **58 tests**
- Houd `docs/design.md` in sync als deze aantallen wijzigen.

## Architectuur
- `firmware/src/`: `main.cpp` (setup/loop/core0_task), `state.*` (gedeelde toestand),
  `control_logic.h` (pure, native geteste logica), `pinout.h`, en modules voor
  `motor`, `encoder`, `sonar`, `line`, `battery`, `imu`, `control`, `safety`, `comms`.
- `firmware/test/`: Unity-tests voor pure logica (`pio test -e native`).
- `groundstation/`: `ws_test.py` (WebSocket-client), `dashboard.py` (grafieken/CSV),
  `sim_rover.py` (nep-rover), `tests/` (pytest).
- `docs/`: wiring, pinout, BOM, build, PID-tuning enz. `cad/` en `art_work/` zijn
  ontwerp- en merk-assets.
- Protocol: WebSocket JSON met telemetrie en commando's; zie `firmware/src/comms.cpp`
  en de protocol-docs.

## Werkafspraken (verplicht)
- Agents pushen NOOIT direct naar `main`. Werk op branch `issue-<N>` en open een PR
  met `Closes #<N>`.
- Eén issue = één PR. Geen wijzigingen buiten de scope van het issue.
- Schrijf eerst/ook tests. Nieuwe pure logica hoort in `control_logic.h` of in een
  groundstation-module en krijgt tests.
- Draai lokaal de relevante commando's hierboven voordat je een PR opent.
- Geen geheimen in code, logs of commits. `.env` nooit lezen of committen.
- Veiligheidslogica (noodstop, motorsturing, accu, timeout) alleen wijzigen met een
  expliciete opdracht en review.
- Hardwarewijzigingen: werk `docs/wiring.md`, `docs/pinout_reference.md` en zo nodig
  `firmware/src/pinout.h` bij.
- Loop je vast of is het issue onduidelijk: stop en stel een vraag in een issue-comment.
- Commitstijl: Conventional Commits, bijvoorbeeld `feat(firmware): ...` of
  `fix(groundstation): ...`.

## Definition of done
- [ ] Alle acceptatiecriteria van het issue zijn gehaald
- [ ] Firmware bouwt (`pio run`) als firmware geraakt is
- [ ] Native tests groen (`pio test -e native`) als logica geraakt is
- [ ] Groundstation syntax + pytest groen als Python geraakt is
- [ ] Docs bijgewerkt (wiring/pinout/BOM/README/CHANGELOG waar nodig)
- [ ] CI groen
- [ ] Geen wijzigingen buiten scope

## Labels
- Status: `ready`, `blocked`, `needs-refinement`, `in-progress`
- Gebied: `area:firmware`, `area:groundstation`, `area:hardware`, `area:docs`,
  `area:sim`, `area:autonomy`
- Twee issues met hetzelfde `area:`-label gaan niet in dezelfde parallelle batch.
