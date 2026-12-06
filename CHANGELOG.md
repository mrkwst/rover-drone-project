# Changelog

Alle noemenswaardige wijzigingen aan dit project.
Opzet: [Keep a Changelog](https://keepachangelog.com/) ·
versienummering: [Semantic Versioning](https://semver.org/).

De firmwareversie staat in `firmware/src/version.h` (`FW_VERSION`) en verschijnt
in de telemetrie als `fw`; houd die gelijk aan het tagnummer.

## [Unreleased]

### Toegevoegd
- Documentatie (#87): **modulaire stapelmontage** in `docs/mounting.md` §11.
  Drie niveaus: **0 Romi-basis** (motoren + encoders op de achteras, vast),
  **1 accupack** (2× 18650 + BMS, laag en centraal op het châssis, **enige
  XT30** uitneembaar) en **2 carrier-module** (ESP32 · TB6612 · MPU · buck ·
  delers) op **lange standoffs ≥ ~25–35 mm boven de encoder-as**. Mechanische
  **quick-release** met **2 uitlijnpinnen** (board terug op exact dezelfde plek,
  IMU-assen #13) en **2 thumbscrews** (tool-less, of keyhole-slots).
  **Hoogtebudget** (§11.6) herleidt de **≈32 mm** nominale boardhoogte uit
  encoder-as → chassisdek → pack-top → board-onderkant, met **≈10 mm vrijloop**
  (min. 8 mm, meet na). **Accupack-borging** zonder lijm: Romi-box als **tray**
  + **borgstrip** (3 mm acryl/MDF, **60 × 20 mm**) over de houders, vast in de
  boxwand; **cellen blijven verticaal uitneembaar** en de **XT30 blijft
  uitneembaar**; BMS naast de houders en schuimrand. **Connector-plan** op de
  boardrand: **J1 = board-voedingsingang** (2p schroefklem, geschakelde `P+`/`P−`,
  **geen XT30**), J3 4p schroefklem (motoren), J4 8p JST-XH (encoders ×2),
  J5 8p JST-XH (sonars ×2), J6 12p JST-XH (TCRT5000 ×4) en J7 2p JST-XH
  (externe noodstop #16, **GPIO0-strappingwaarschuwing**). **J2 is chassis-side**
  (KCD1 in `P+`) en telt niet mee: **6 boardconnectoren, 36 pinnen**. De **enige
  XT30** zit in de boxwand tussen BMS en zekering; alleen de korte **J1-kabel**
  steekt de kabel-gap over. Board-interne netten (P+/P−, sterpunten, buck
  IN/OUT, TB6612 VM/GND_VM, 200k/10k → GPIO33) gaan **niet** via J1…Jn.
  Consistent met `wiring.md`; trekontlasting op board én châssis, geen losse
  Dupont. Nieuwe SVG **`docs/images/mounting_stack.svg`** (zijaanzicht +
  borging + connector-plan), `docs-check` en docs-consistentietests bijgewerkt.
  Docs-only; testbaseline **139/58** ongewijzigd.
- Documentatie (#79): **mechanisch montageplan** `docs/mounting.md` voor de
  eigen carrier-board (perfboard **30 × 42 gaten**, **76 × 107 mm**): zones,
  board-rails, sterpunt-voeding, signaaltabel met pin-nummers uit
  `firmware/src/pinout.h`, 1k/2k- en 200k/10k-delers, off-board-plaatsing en
  board-op-Romi-montage. Eén SVG-schema
  **`docs/images/mounting_layout.svg`** (bovenaanzicht + voornaamste
  verbindingen), documentatie-index en `docs-check` bijgewerkt. Docs-only.
- Telemetrie (#30): **`"v":1` en monotone uint32 `seq`** in elk frame.
  **Instelbare rate `{"tlm":N}`** (Hz, default 50, bereik 1..100) en
  client-gestuurde replay **`{"since":N}`** (alleen deze client, `0` = alles
  bewaard). `hello` bevat de huidige `seq` en veroorzaakt geen automatische
  historie; een verse client vraagt `hello.seq`, een reconnect zijn laatst
  ontvangen seq. De ringbuffer bewaart ~2 s/max. 200 **binaire** frames met
  evictie (issue #54; JSON wordt pas bij verzenden opgebouwd); herstel
  daarbuiten is expliciet **best effort**. Groundstation (`ws_test.py`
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
- Documentatie (#70): **BOM** aangevuld met de voeding/bekabelingsonderdelen
  (n.n.b.) en `wiring.md` kreeg een sectie **“Fysiek aansluiten — voeding”** met
  topologie, kabeldiktes, aansluittabel, stapvolgorde en meetcontroles
  (docs-only; `FW_VERSION` blijft 0.1.0).

### Gewijzigd
- Documentatie (#85): **pin-layouts gecorrigeerd naar de bestelde modules**:
  ESP32 **2×15**, TB6612 **2×8**, MPU-6050 **1×8** en buck **8 pinnen
  (2 per hoek)** = **62 modulepinnen**; daarvan **55 socketcontacten** en
  **7 TB6612-soldeerpads** (**9 socket + 7 direct = 16**; direct: `VM`,
  `GND_VM`, `GND_AUX`, `AO1`, `AO2`, `BO1`, `BO2`). `VM`/vermogens-GND en de
  motoruitgangen gaan **niet** via de 2,54-socket: **signaal via socket,
  voeding/motor direct**.
  De **TCRT5000 is 1×3 digitaal**
  (`VCC`/`GND`/`OUT`), op **3V3**, `OUT` **direct op de GPIO**, geen deler.
  `mounting.md`, de SVG, `wiring.md`, `pinout_reference.md`, `bom.md`/`bom.csv`
  en de TCRT-beschrijving in `design.md`/`troubleshooting.md` zijn gelijkgetrokken;
  docs-consistentietests toegevoegd. Docs-only; testbaseline **139/58** ongewijzigd.
- Documentatie (#83): **accupack in de Romi-accubox (optie A)** vastgelegd in
  `docs/mounting.md` §7.2: box ≈ **87 × 50,5 × 16 mm**, twee 18650-houders
  (≈ **77 × 42 × 19 mm**) naast elkaar, deksel sluit niet; **destructieve ombouw**
  (tussenwand, celwiegen, AA-contacten; buitenwand blijft als tray) met
  gereedschap en veiligheid; klittenband/tie-wrap, schuimpad, BMS, XT30 voor
  extern laden en **20 AWG** naar het −sterpunt met **motorgnd apart**. De SVG
  kreeg **detail A** met box-omtrek en label; leesbaar zonder overlap. Docs-only;
  testbaseline **139/58** ongewijzigd.
- Documentatie (#81): **`docs/images/mounting_layout.svg`** leesbaar gemaakt:
  labels blijven binnen hun kader, niets afgekapt of overlappend (MP1584,
  TB6612FNG, zekering/KCD1, TB6612-socketcallout, antenne, titelmaat), netlabels
  binnen de legenda en socket-totalen in de legenda. `docs/mounting.md` noemt de
  TB6612-socket als 2×6 met verificatienoot (**kan 2×8 → 58 pinnen**). Docs-only.
- Documentatie (#77): **README is weer een landingspagina** (~150 regels) zonder
  dubbele BOM-, pinout-, protocol-, testvolgorde- of troubleshootingtabellen. De
  volledige troubleshooting staat nu in **`docs/troubleshooting.md`**
  (docs-check en documentatie-index bijgewerkt); `docs/build.md` en het
  encoderdiagram in `docs/wiring.md` noemen de montageorde **bord eerst, dan
  magneet**. Geen firmware- of versiewijziging.
- Documentatie bijgewerkt naar de stand van firmware `fc4ee6b` en de gemeten
  hardware (2026-12-05): README, sprint-01, roadmap, build, wiring, design en
  AGENTS. Romi-chassis + encoders staan weer als **onderweg** (levering verwacht
  2026-12-05); het **accupack-deel is als gebouwd** vastgelegd (cellen
  4,00/4,00 V, pack 8,0 V, buck 5,0 V), met **#11 nog open** (aankoppelen;
  spanningsdeler #4/#21). Geen firmware- of versiewijziging.

### Opgelost
- #63 (hartslag reset mode): **`{"hb":1}` zonder rijcommando laat `mode`,
  `T`/`S` en setpoints ongemoeid.** De `| 0`-defaults maakten van een hartslag
  voorheen een impliciet `T=0,S=0,M=0` en beëindigden zo de auto-modus.
  `handle_ws_command()` past de commandovelden nu toe via de pure
  `control_state_apply_drive_message()`, die een hartslag (int of bool)
  vóór de velden laat terugkeren. Een echt rijcommando (`T`/`S`/`M`, met of
  zonder `t`) gedraagt zich ongewijzigd. De **pure** overgang is native getest;
  de aanroep in `comms.cpp` wordt native niet gecompileerd en is door review
  gedekt. `ws_test.py` verstuurde al uitsluitend `{"hb":1}`.
- #33 (cross-core data-race): rijcommando (`T`/`S`/`M`/`t`), PID-setpoints,
  **PID-uitgave** (`pid_output_L/R`), `emergency_stop` en `last_cmd_ms` staan nu
  in één `ControlState`-snapshot achter een **portMUX**-kritieke sectie
  (`state.*`). Core 1 (AsyncTCP/WS) schrijft en Core 0 (1 kHz-lus) leest alleen
  nog via `control_*`-accessors, dus een 8-byte `double` kan niet meer
  verscheuren ("rover op een half setpoint"); dat geldt nu ook voor de
  PID-uitgave die de telemetrie leest. De pure overgangen
  (`control_state_apply_command_fields`, `control_state_touch_last_cmd`,
  `control_state_decide_drive`, `control_state_apply_setpoint`,
  `control_state_set_pid_output`, `control_state_set_estop`) zijn native
  getest; een `static_assert(std::is_trivially_copyable<ControlState>)` borgt
  dat de snapshot een gewone struct-kopie is. De gedeelde `LockedState`-store
  (lock + kopie/read-modify-write) wordt native getest met een nep-lock, zodat
  een snapshot of mutatie **buiten** de kritieke sectie een testfout is en er
  geen enter->enter-pad bestaat. Semantiek is bewust ongewijzigd:
  een hartslag ververst de motortimeout niet, `M:2`/`E` wissen de noodstop
  zonder automatisch te rijden en een actieve noodstop blokkeert elk
  rijcommando. **Eerlijkheid:** de nep-lock-tests vangen een enter->enter-pad
  **binnen** `LockedState`, maar niet een lambda in `state.cpp` die
  `control_snapshot()` aanroept; dat is door structuur/review geborgd. De
  portMUX-glue (`state.cpp`) en de dunne aanroepen in
  `comms.cpp`/`safety.cpp`/`control.cpp` worden natief niet gecompileerd; die
  zijn door codereview geborgd; de build compileert ze, maar controleert de
  aanroepen niet. De Core-0-werkkopieën
  (`pid_setpoint_*`/`pid_output_*`) staan in `pid_work.h`, dat `comms.cpp`
  bewust niet includeert: het lezen van een losse `double` uit de cross-core
  state op Core 1 geeft daardoor een compilefout, tenzij iemand de extern
  handmatig redeclareert (zachte guard; de echte afdwinging is dat `state.h` de
  externs niet meer declareert). Vervolg (buiten #33): #63 (hartslag
  `{"hb":1}` reset mode).
- #62 (noodstop-check-then-act): Core 0 dwingt de noodstop nu **niveau-
  getriggerd en onvoorwaardelijk** af in de 1 kHz-lus, als laatste stap vóór
  `vTaskDelayUntil`. Nam Core 1 bij een rijcommando een snapshot terwijl de
  noodstop nog vrij was en zette Core 0 hem daarna, dan kon
  `motor_enable(true)` + `motor_drive*()` de motor met een actieve noodstop
  aanzetten; `update_pid_speed()` controleert de noodstop niet, dus de rover
  reed door tot de 500 ms-timeout. De afdwinging kijkt bewust **niet** naar
  `motor.enabled`: `motor_enable(true)` zet eerst `enabled` en pas daarna STBY
  HIGH, dus een preemptie daartussen kan een eindstand `enabled == false` /
  STBY HIGH / PWM != 0 geven waarin een gate blind is. `core0_estop_action()`
  (puur, native getest in `test_control_state`) laat Core 0 daarom elke cyclus
  **onvoorwaardelijk** `motor_enable(false)` uitvoeren zolang de noodstop
  actief is; dat is idempotent en draait een te late schrijf terug.
  **Ontwerpdoel, niet op hardware gemeten:** een e-stop is binnen ≈1 ms +
  loopjitter (één Core-0-cyclus) ongedaan gemaakt in plaats van pas bij de
  500 ms-timeout. De native modeltest speelt de interleaving
  (`enabled=true` → Core-0-tick → STBY HIGH + PWM != 0 → volgende tick) na. Het
  wissen van de noodstop
  (`M:2`/`E`) is ongewijzigd: dat heft de afdwinging op en start de motor niet
  automatisch. **Bekend, apart te volgen gat (buiten #62):** het
  `{"ramp":1}`/`{"step":N}`-pad in `comms.cpp` wist de e-stop en zet de motor
  aan zonder `control_state_decide_drive()`.
  **Eerlijkheid:** `main.cpp` wordt natief niet gecompileerd. De pure
  `core0_estop_action()` en de interleaving zijn **als model** native getest
  (inclusief de `FakeMotor`-koppeling). De **echte** koppeling in de 1 kHz-lus
  is **niet geautomatiseerd getest**; de build compileert `main.cpp` maar
  controleert de aanroep niet. Niet op hardware gemeten.
- #59 (replay-pump, restrisico uit #56): een WS-client waarvan de TCP-wachtrij
  nooit leegloopt, bleef voor altijd `Retry` en dus in `replay_pending`. De
  pump houdt nu per client het aantal **opeenvolgende Retry-passes zonder
  vooruitgang** bij; na `TLM_REPLAY_RETRY_LIMIT` (2000 passes = **minimaal
  ~2 s** zonder één geaccepteerd frame bij de 1 kHz-pump; onder belasting
  langer) breekt hij de replay expliciet af (client overslaan,
  `replay_pending` uit) met één **rate-limited** log (max. 1/min per client).
  Een afgebroken client wordt niet opnieuw pending door een volle
  live-wachtrij; live hervat pas als er weer ruimte is. Reconnect of een
  nieuwe `since` reset de stall-status. Na afbreken volgt een seq-sprong: de
  overgeslagen replay-frames worden niet nagestuurd en alleen de abandon-log
  meldt de onderbreking (geen protocol-marker). Replay-semantiek voor gezonde
  clients is ongewijzigd. De pure `replay_stall_update()`,
  `replay_step_made_progress()` (getest op echte `ReplayStep`-uitkomsten),
  `replay_note_connect()`, `replay_note_since()`, `replay_apply_pass()` en
  `telemetry_live_plan()`/`telemetry_apply_live_result()` zijn native getest.
  **Eerlijkheid:** `comms.cpp` zelf wordt natief niet gecompileerd
  (`build_src_filter = -<*>`); de dunne aanroepen daar zijn alleen door
  codereview geborgd.
- #56 (replay-pump, review A8 + WS-clientgrens): een replay-frame dat
  niet in de vaste JSON-buffer past, wordt nu **overgeslagen** (cursor schuift
  op) i.p.v. de client voor altijd in `replay_pending` te laten hangen; de
  foutlog is begrensd op max. 1/min per client. Een seq-gat kan daardoor ook
  een bewust overgeslagen frame betekenen (naast ring-evictie). De pump
  verzamelt pending clients in een **vaste array** i.p.v. een `std::vector`;
  een onverwachte overflow wordt expliciet (rate-limited) gelogd. Nieuwe
  WS-clients boven `WS_CLIENT_LIMIT` (8, gelijk aan `DEFAULT_MAX_WS_CLIENTS`)
  worden in `WS_EVT_CONNECT` geweigerd met `close()` + rate-limited log, want
  de library zelf begrenst het aantal clients niet. Het weigeren is pas
  volledig met de **datapad-guard** `ws_data_should_process()`: de library
  levert `WS_EVT_DATA` zonder `_status`-check, dus een client in
  `WS_DISCONNECTING` kan anders alsnog `T`/`S` zetten en rijden. Alleen
  `WS_CONNECTED` bereikt nu `handle_ws_command()`. Pure
  `should_accept_client`/`ws_data_should_process`/`ReplaySendResult`/
  `collect_pending_ids` met native tests voor de grens (8/9), het datapad
  (connected vs. disconnecting/disconnected), logbeleid incl. millis()-wrap,
  skip, retry en buffer-overflow. **Eerlijkheid:** dit maakt het pump-pad niet
  heap-vrij; `client->text()` alloceert in de library nog per frame een
  WS-buffer (vervolg #58). Een vastgelopen client die eeuwig `Retry` blijft,
  is #59. Bewust geen TCP-hard-close (`client->client()->close(true)`) bij de
  weigering: die kan via `onDisconnect` de `AsyncClient`-facade synchroon
  vrijgeven terwijl de connect-callback nog loopt. **Restrisico (afgeleid uit
  de librarybron, NIET empirisch getest):** een geweigerde client die de
  close-handshake niet afrondt, blijft in `_clients`; `shouldBeDeleted()` is
  `!_client` (`AsyncWebSocket.h:212`), `setRxTimeout(0)` staat in de
  constructor en `cleanupClients()` ruimt pas op als TCP echt weg is.
  `count()` blijft dan laag, maar het geheugen groeit per halfopen verbinding.
  Samen met de eeuwige-`Retry`-kwestie is dat #59.
- #54 (**boot-crash op echte hardware**): de telemetrie-ring bewaarde 200 x
  524 B JSON = 104.800 B (104,8 kB / 102,3 KiB) en probeerde dat bij static
  init op de heap te alloceren. Op de ESP32 (dram0_0_seg 124.580 B, ~75 kB vrij
  bij boot) gaf dat `std::bad_alloc` -> `std::terminate` -> boot-loop. De ring
  is nu **binair**: 200 x 60 B = 12.000 B (12,0 kB / 11,7 KiB) in een vaste
  .bss-array; `sizeof(TelemetryRingBuffer)` = 12.020 B. Geen heapallocatie bij
  static init of per frame. JSON (protocolvelden ONGEWIJZIGD) wordt pas bij
  live-send/replay in een tijdelijke 512 B-stackbuffer opgebouwd. Harde
  `static_assert`s + native test bewaken 120 B/frame en 24 KiB ringbudget.
  Gemeten op echte ESP32 DevKitC: boot zonder crash, AP `Rover_AP` up,
  267.656 B vrije heap vóór WiFi/WS en 190.232 B ná `server.begin()`.
- #52 (telemetrie-replay-randgevallen): het groundstation stuurt alleen nog
  `{"since":N}` na een **echte hello met uint32-`seq`**. Tegen oude firmware
  (zonder seq) wordt daardoor geen `T=0,S=0,M=0` meer gestuurd en stopt de
  rover niet onbedoeld. `{"tlm":N,"since":M}` verwerkt nu **beide** keys (eerst
  rate, dan replay), zowel in firmware, simulator als native tests. De
  connect-cursor wordt één keer vastgelegd en als `hello.seq` gebruikt. Een
  reboot-signaal is een nieuwe willekeurige `hello.boot`
  (uint32 per firmwarestart); daarnaast blijven een lagere seq of een
  dalende `hello.up` altijd de fallback. Het groundstation werkt `last_up` uit **elk
  telemetrieframe** bij, zodat die fallback niet veroudert; bij een herkende
  epoch reset dedupe en blijft de CSV-tijdas via een offset monotoon. Dat is
  expliciet best effort: een legacy-reboot die zowel `up` als `seq` laat
  stijgen blijft onzichtbaar. De firmware-replay-kern is als pure
  `replay_step()` native getest (chunking/stop-bij-falen/geen duplicaat).
  Daarnaast logt de firmware de vrije heap na WiFi/WS-init en is de
  pre-existing Core-1/Core-0 clientlijst-race gedocumenteerd. Zie
  `docs/pinout_reference.md`.
- #52 reviewronde 3 (delta-review op `64ca536`):
  - **B1:** de boot-id mag de up/seq-fallback niet uitschakelen. Een gelijke
    boot-id met een lagere `up`/`seq` is nu ook een epoch-reset; anders
    bevriezen dedupe/CSV en loopt `t` terug. Fix + tests in `dashboard.py` en
    `ws_test.py`.
  - **B2:** `boot_id` wordt pas **na `WiFi.softAP()`** gezet en gemengd met
    `micros()` (`esp_random() ^ micros()`), zodat de hardware-RNG met RF-ruis
    is gevoed. Op echte hardware (ESP32 DevKitC, 3 resets van de finale build)
    gemeten: `0x2C8A2993`, `0x02A279D4`, `0x7A72E129` — drie verschillende
    id's.
  - **A1:** `mode` is `int16_t` in de binaire ring i.p.v. `uint8_t`; `M:-1`
    blijft -1 (het oude JSON-frame klemde niet). Alleen buiten ±32767
    satureert de firmware bewust.
  - **A3:** `sat_i16_round()` vangt NaN expliciet als 0 af (geen
    `llround(NaN)`/`-32768`) en satureert ±inf; native getest.
  - **A4:** sensor -> `TelemetrySample` (incl. saturatie) is de pure
    `make_telemetry_sample()` in `control_logic.h`; de worst-case-test gebruikt
    die mapping i.p.v. een handmatige kopie.
  - **A5:** `pump_telemetry_replay()` kopieert één chunk (max. 8 x 60 B) onder
    `tlm_mtx` en serialiseert/send daarbuiten via de native geteste
    `replay_step_frames()`; de lock omvat geen JSON-opbouw meer.
  - **A8:** een replay-frame dat niet in de vaste JSON-buffer past
    (`serialize == 0`) wordt gelogd i.p.v. stil te blijven hangen.
  - Nitpick: `TelemetryFrame` heeft weer default-initializers
    (`seq = 0; t_ms = 0; clients = 0;`).
  - Verwacht/gedocumenteerd: `up` is uint32-seconden en **wrap na ~49,7
    dagen** (epoch-detectie is dan best effort); de JSON-types van `spd.*` en
    `enc.*` zijn integer i.p.v. double, numeriek protocol-compatibel. Zie
    `docs/pinout_reference.md`.
- PR #51/B1 (safety): `tlm` en `since` worden op **key-aanwezigheid** herkend.
  Niet-numerieke waarden worden genegeerd en vallen nooit door naar het rijpad;
  ook `{"tlm":10,"T":50}` voert geen rijcommando uit en ververst `last_cmd_ms`
  niet. De 500 ms-timeout, disconnect-stop en noodstop zijn ongewijzigd.
- PR #51/B2/B3: replay verhuisd uit de async_tcp-connectcallback naar een
  per-client Core-1-pump (chunks van 8, cursor pas na geslaagde enqueue, live
  pauzeert tijdens replay). Geen volledige buffercopy of aggregaat-
  `PARTIALLY_ENQUEUED` als succes. Fixed-size ringframes (sinds #54 binair:
  12,0 kB in .bss), gedeelde livebuffer en heap-log bij boot/na replay.
  Simulator heeft dezelfde cursors en annuleert haar broadcaster bij
  serverclose.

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
