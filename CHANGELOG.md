# Changelog

Alle noemenswaardige wijzigingen aan dit project.
Opzet: [Keep a Changelog](https://keepachangelog.com/) ·
versienummering: [Semantic Versioning](https://semver.org/).

De firmwareversie staat in `firmware/src/version.h` (`FW_VERSION`) en verschijnt
in de telemetrie als `fw`; houd die gelijk aan het tagnummer.

## [Unreleased]

### Toegevoegd
- Telemetrie (#30): **`"v":1` en monotone uint32 `seq`** in elk frame.
  **Instelbare rate `{"tlm":N}`** (Hz, default 50, bereik 1..100) en
  client-gestuurde replay **`{"since":N}`** (alleen deze client, `0` = alles
  bewaard). `hello` bevat de huidige `seq` en veroorzaakt geen automatische
  historie; een verse client vraagt `hello.seq`, een reconnect zijn laatst
  ontvangen seq. De ringbuffer bewaart ~2 s/max. 200 frames met evictie;
  herstel daarbuiten is expliciet **best effort**. Groundstation (`ws_test.py`
  en dashboard) vraagt replay bij (re)connect, filtert hello/niet-telemetrie en
  dedupliceert; de dashboard-CSV bevat `seq`. De aanwezigheid van `tlm`/`since`
  is altijd controle: **`{"tlm":10,"T":50}` rijdt niet** en raakt cmd,
  `last_cmd_ms` of motoracties niet. Replay gebruikt vaste ringopslag en een
  per-client cursor (max. 8 frames/iteratie, alleen ophogen na enqueue/send).
  Pure firmwarelogica + native tests; nep-rover met dezelfde semantiek en
  deterministische WebSocket-e2e.
- Protocol: **node-id** (`id`) in de begroeting en de telemetrie, plus adressering
  van commando's (`{"id":N}` richt zich tot node N; `0` of weglaten = broadcast) —
  voorbereiding op een rover-zwerm.
- Firmware (#34): **batterij-feed-forward op PWM**. `duty_ff = (setpoint /
  MAX_SPEED_MM_S) * MOTOR_MAX_DUTY * (BAT_NOMINAL / v_bat)`; nieuwe constante
  `BAT_NOMINAL` (7,4 V); de PID corrigeert alleen de restfout; totale duty
  begrensd op ±MOTOR_MAX_DUTY; geen feed-forward bij ongeldige accuspanning.
  Pure logica in `control_logic.h`, native getest.
- Simulatie (#34): **spannings-bewuste simulator** (`snelheid ∝ duty × v_bat`);
  gesimuleerde accuspanning `sim_v_bat` (default `BAT_NOMINAL`, `{"sim_v_bat":X}`);
  `SIM_MAX_MM_S = MAX_SPEED_MM_S`; in simulatie gebruikt de feed-forward
  `sim_v_bat`. Bewijst vóór de accu dat een dalende `v_bat` de snelheid gelijk
  laat blijven.
- Telemetrie + nep-rover-pariteit (#34): **`sim_v_bat`-echo** in telemetrie
  (`"sim_v_bat":X`, V, 0,01 afgerond; alleen in simulatiemodus `sim`, zoals
  firmware `comms.cpp`); nep-rover `spd.outL/outR` = `applied_duty − duty_ff`
  (PID-restfout **exclusief** feed-forward, zoals firmware `spd.outL/R`); en de
  richtingbewuste obstakel-clamp `clamp_obstacle_pwm` wordt nu ook in de
  firmware-sim `update_sim_motor()` toegepast (pariteit met `apply_pid_output`
  en de nep-rover).

### Opgelost
- #52 (telemetrie-replay-randgevallen): het groundstation stuurt alleen nog
  `{"since":N}` na een **echte hello met uint32-`seq`**. Tegen oude firmware
  (zonder seq) wordt daardoor geen `T=0,S=0,M=0` meer gestuurd en stopt de
  rover niet onbedoeld. `{"tlm":N,"since":M}` verwerkt nu **beide** keys (eerst
  rate, dan replay), zowel in firmware, simulator als native tests. De
  connect-cursor wordt één keer vastgelegd en als `hello.seq` gebruikt. Een
  reboot wordt ook herkend aan een **dalende `hello.up`** (niet alleen een
  lagere seq): groundstation reset dedupe en houdt de CSV-tijdas monotoon. De
  firmware-replay-kern is als pure `replay_step()` native getest
  (chunking/stop-bij-falen/geen duplicaat). Daarnaast logt de firmware de vrije
  heap na WiFi/WS-init en is de pre-existing Core-1/Core-0 clientlijst-race
  gedocumenteerd. Zie `docs/pinout_reference.md`.
- PR #51/B1 (safety): `tlm` en `since` worden op **key-aanwezigheid** herkend.
  Niet-numerieke waarden worden genegeerd en vallen nooit door naar het rijpad;
  ook `{"tlm":10,"T":50}` voert geen rijcommando uit en ververst `last_cmd_ms`
  niet. De 500 ms-timeout, disconnect-stop en noodstop zijn ongewijzigd.
- PR #51/B2/B3: replay verhuisd uit de async_tcp-connectcallback naar een
  per-client Core-1-pump (chunks van 8, cursor pas na geslaagde enqueue, live
  pauzeert tijdens replay). Geen volledige buffercopy of aggregaat-
  `PARTIALLY_ENQUEUED` als succes. Fixed-size ringframes (~103 KiB eenmalig),
  gedeelde livebuffer en heap-log bij boot/na replay. Simulator heeft dezelfde
  cursors en annuleert haar broadcaster bij serverclose.

## [0.1.0] - 2026-11-29

Eerste ijkpunt: **elektronica-bring-up klaar**. De rover rijdt nog niet (wacht op
de Romi-aandrijflijn en de accu), maar alle elektronica, firmware en tooling staan
en zijn getest.

### Toegevoegd
- Firmware (ESP32, dual-core): motoraansturing (TB6612FNG), encoders (x2
  kwadratuur), PID-snelheidsregeling, noodstop, veiligheidstimeout.
- Sensoren: 2× HC-SR04 (non-blocking), MPU-6050 (gekalibreerd), 4× TCRT5000,
  accuspanning.
- WiFi-AP + WebSocket-protocol met begroeting en hartslag (#20).
- Simulatiemodus — encoders nadoen zonder motoren (#23).
- Native unit tests (`pio test -e native`, #24).
- Nep-rover + pytest (`groundstation/sim_rover.py`, #25).
- Ground station: `ws_test.py` + live dashboard met CSV (`dashboard.py`, #19).
- Documentatie: bouwgids, bestellijst (BOM), wiring, pinout, PID-tuning,
  bordopdruk, printbare referentiekaart.

### Gewijzigd
- `main.cpp` opgesplitst in modules (#32); pure logica in `control_logic.h`.

### Opgelost
- Obstakel-rem in auto/PID-modus werd omzeild door integraal-windup (#26).
- Motoren gingen niet aan bij rijden via `T`/`S` (STBY), #37.
- PID rekende door in handmatige modus → slechte overgang naar auto (#38).

### Veiligheid
- Richtingbewuste obstakelstop (#17) en 500 ms-commando-timeout.

### Licenties
- Code GPL-3.0 · hardware CERN-OHL-S v2 · docs CC BY-SA 4.0 · beeldmerk merk
  voorbehouden (zie `NOTICE`, `BRANDING.md`).
