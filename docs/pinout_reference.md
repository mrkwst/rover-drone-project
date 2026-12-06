<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/logo_mini_transparent.png">
  <img src="images/logo_mini.png" alt="mini" width="300">
</picture>

# ESP32 Rover - Pinout Reference Card
**Print deze pagina (A6 formaat) en houd bij de build**

```
+--------------------------------------------------------------------+
|   ESP32 DevKitC (30-pin)                                           |
|   De OPDRIJK van dit bord (VP / VN / RX0 / TX0) staat in:          |
|        docs/esp32_header_labels.md                                 |
+--------------------------------------------------------------------+

  RIJ 1:  VIN GND D13 D12 D14 D27 D26 D25 D33 D32 D35 D34 VN(39) VP(36) EN
  RIJ 2:  3V3 GND D15  D2  D4 D16 D17  D5 D18 D19 D21 RX0 TX0 D22 D23

  BOOT-knop (GPIO 0 = noodstop) zit NIET op een header - alleen op het bord

  LEGENDA:  ● = gebruikt
```

⚠ **De ESP32 past NIET in een breadboard** — verbind met jumperdraden.

════════════════════════════════════════════════════════════════════════
MOTOR DRIVER (TB6612FNG)                    ENCODERS (Pololu 12 CPR, 120:1)
════════════════════════════════════════════════════════════════════════
STBY    → GPIO 4        ●                   Enc LA   → GPIO 14  ● (via 1k/2k deler)
AIN1    → GPIO 5        ●                   Enc LB   → GPIO 25  ● (RICHTING, verplicht!)
AIN2    → GPIO 18       ●                   Enc RA   → GPIO 26  ● (via 1k/2k deler)
PWMA    → GPIO 19       ● (LEDc Ch 0)       Enc RB   → GPIO 27  ● (RICHTING, verplicht!)
BIN1    → GPIO 21       ●
BIN2    → GPIO 22       ●
PWMB    → GPIO 23       ● (LEDc Ch 1)

PWM: 20kHz, 10-bit. Clamp: MOTOR_MAX_DUTY 716 = 70% → 5,9V bij 8,4V accu
A (14, 26) = pulsen (CHANGE, 2 flanken); B (25, 27) = RICHTING (verplicht, #14)
2880 ticks/wielomwenteling = 13,10 ticks/mm (70mm wiel, 120:1, 12 CPR)

═════════════════════════════════════════════════════════════════════════
ULTRASONIC (HC-SR04)                        MPU6050 (I²C - Wire1)
═════════════════════════════════════════════════════════════════════════
US Front Trig  → GPIO 13  ●                 SDA      → GPIO 16  ● (Wire1)
US Front Echo  → GPIO 12  ● ⚠              SCL      → GPIO 17  ● (Wire1)
US Rear Trig   → GPIO 2   ●                 ADDR     → 0x68
US Rear Echo   → GPIO 15  ● ⚠

⚠ ECHO PINS: 1k/2k spanningsdeler NOODZAKELIJK (5V→3.3V)!
  5V ───[1kΩ]───┬───[2kΩ]─── GND
                │
                └──▶ ESP32 GPIO (3.3V max)

═════════════════════════════════════════════════════════════════════════
TCRT5000 LINE SENSORS (4x, 1×3 digitaal)    BATTERY MONITOR
═════════════════════════════════════════════════════════════════════════
Line L2 (linksbuiten)  → GPIO 36  ● 0/1    Bat Voltage → GPIO 33  ● ADC1
Line L1 (linksbinnen)  → GPIO 39  ● 0/1    Divider: 200k/10k (2× 100k + 10k) = 21:1
Line R1 (rechtsbinnen) → GPIO 34  ● 0/1    Max 8.4V → 0.4V (veilig)
Line R2 (rechtsbuiten) → GPIO 35  ● 0/1    Meet op ADC1_CH5 (GPIO33)

✅ 3-pins digitaal: VCC/GND/OUT. OUT is binair 0/1 en gaat DIRECT op de GPIO.
✅ TCRT5000 op 3V3 (BESLISSING) - geen deler.
   De firmware leest de pin via de ADC (0/≈4095) - binair bruikbaar; leeswijze #18.
   GPIO 34-39 zijn input-only en NIET 5V-tolerant.
HC-SR04 moet 5V - Echo verplicht via 1k/2k deler.

═════════════════════════════════════════════════════════════════════════
STATUS & CONTROL
═════════════════════════════════════════════════════════════════════════
~~Status LED     → GPIO 2~~    ⚠ VERVALLEN (GPIO2 = US Rear Trig)
Emergency Stop  → GPIO 0    ● (input pull-up, active LOW = BOOT-knop)
Buzzer          → GPIO 32   ● (PWM capable, geen boot conflict)

═════════════════════════════════════════════════════════════════════════
VOEDING
═════════════════════════════════════════════════════════════════════════
2S 18650 pack (⚠ ONBESCHERMD) ──▶ 2S BMS (OT3681) ──▶ schakelaar (KCD1 6A)
   houder1 + ──────────────┐                          │
   houder1 - ──┐           │  BM = middenpunt         │
   houder2 + ──┘           │                          │
   houder2 - ──────────────┴── P-                     │
                                                      ▼
   ── TB6612FNG VM (direct, max 70% duty = 5,9V)
   ── MP1584 Buck IN ──▶ 5.0V OUT ──▶ ESP32 VIN (5 V-ingang; niet VN=GPIO39)
                  │
                  ├─▶ HC-SR04 VCC (5V)
                  ├─▶ Encoderprintjes VCC (5V)
                  └─▶ Sensoren VCC
   ── ESP32 3V3 ──▶ TB6612FNG VCC (3,3 V-logica; geen aparte regulator)
   ── Spanningsdeler (21:1) ──▶ GPIO 33 (ADC1)

GND: TB6612 vermogens-GND (GND_VM, GND_AUX) → −sterpunt (20 AWG);
     TB6612 logica-GND (GND) → GND-rail (22 AWG). Zie docs/mounting.md §3.
ALLE GND VERBINDEN (sterpunt op het carrier-board)!

Buck MP1584: VAST 5V (geen potmeter, gemeten 5,0V op 2026-12-05; eerder 5,06V), soldeereilandjes
              IN 4,5-28V · max 3A piek (~1,5-2A continu) · wij ~0,5A
              NOOIT USB + buck tegelijk · geen ompoolbeveiliging
Accu: 2 losse houders in SERIE; BMS BM op middenpunt; laden in externe lader
      (cellen zijn onbeschermd - nooit kortsluiten of mixen)

═════════════════════════════════════════════════════════════════════════
TESTPUNTEN (na solderen, VOOR power-on)
═════════════════════════════════════════════════════════════════════════
☐ Buck OUT = 5.0V ±0.05V
☐ ESP32 VIN = 5.0V (5 V-ingang; niet VN=GPIO39)
☐ ESP32 3.3V pin = 3.3V
☐ TB6612 VCC = 3.3V
☐ HC-SR04 VCC = 5.0V
☐ US Echo (met divider) < 3.3V tijdens trigger
☐ Encoder A na deler: 0 ↔ 3,3V bij draaien (GPIO 14/26)
☐ Bat divider uitgang < 0.5V bij 8.4V bat (op GPIO 33)
☐ Alle GND = 0Ω onderling (TB6612: drie GND-pinnen eerst doormeten; zie mounting.md §10)
☐ Geen kortsluiting VCC-GND
☐ Accu pack na BMS = 6,0-8,4V (op P+ / P-)
☐ Geen kortsluiting op P+ / P- (∞ Ω)

═════════════════════════════════════════════════════════════════════════
SOLDER VOLGORDE
═════════════════════════════════════════════════════════════════════════
1. Headers/connectoren op breakouts (TB6612 2×8: 9 socket + 7 direct = 16)
   Socket (9): VCC · GND · STBY · AIN1 · AIN2 · PWMA · BIN1 · BIN2 · PWMB
   Direct (7): VM · GND_VM · GND_AUX · AO1 · AO2 · BO1 · BO2
   (MPU6050 1×8, 4× TCRT via JST-XH 3p, 2× HC-SR04 via JST-XH 4p)
2. Spanningsdelers op perboard (1k/2k US, 200k/10k Bat)
3. Voeding: 2S houder → Buck IN + TB6612 VM
4. Buck OUT → ESP32 VIN + sensoren VCC; TB6612 VCC ← ESP32 3V3
5. Alle signaal-GND samen (GND-rail via −sterpunt); TB6612 vermogens-GND (GND_VM, GND_AUX) apart
6. Signaal draden ESP32 → breakouts
7. Motor draden TB6612 AO1/AO2/BO1/BO2 → motoren
8. Encoder draden → 1k/2k deler → GPIO 14/26 (A) + 25/27 (B)
9. Visuele inspectie + multimeter check
10. Eerste power-on: USB only (geen bat), check rails

═════════════════════════════════════════════════════════════════════════
WEBSOCKET PROTOCOL
═════════════════════════════════════════════════════════════════════════
Max. 8 gelijktijdige WS-clients (`WS_CLIENT_LIMIT`; gelijk aan
`DEFAULT_MAX_WS_CLIENTS` op de ESP32). De ESPAsyncWebServer-library begrenst
het aantal clients zelf NIET (`_newClient()` voegt altijd toe); daarom sluit de
firmware de 9e client in `WS_EVT_CONNECT` meteen en logt dat rate-limited
(max. 1/min, met reden en actueel aantal). Dat alleen is niet genoeg: de
library checkt `_status` niet vóór `WS_EVT_DATA`, dus na `close()`
(`WS_DISCONNECTING`) kan de geweigerde client nog data sturen zolang TCP open
blijft. Daarom blokkeert de pure guard `ws_data_should_process()` elk datapad
dat niet `WS_CONNECTED` is vóór `handle_ws_command()`; zo kan een geweigerde
client geen `T`/`S` zetten (native getest). Het datapad is dus net zo belangrijk
als de connect-grens. De replay-pump gebruikt een vaste pending-buffer van 8;
past daar onverwacht toch een pending client niet in, dan logt de firmware dat
expliciet i.p.v. hem stil over te slaan.

Waarom alleen het WS-closeframe en geen TCP-hard-close:
`client->client()->close(true)` kan via `onDisconnect` de `AsyncClient`-facade
synchroon vrijgeven (`delete c`) terwijl `_newClient()`/`_ack()` nog in de
connect-callback zitten. Die reentrancy/iterator-veiligheid is niet met
zekerheid vast te stellen; daarom is het datapad de veiligheidsgrens, niet de
snelheid van sluiten. Deze afweging staat ook als comment bij de reject-branch
in `comms.cpp`.

Restrisico halfopen verbinding (afgeleid uit de librarybron, **niet** empirisch
getest): een geweigerde client die de close-handshake niet afrondt, blijft in
`_clients` staan. `shouldBeDeleted()` is `!_client` (`AsyncWebSocket.h:212`),
de constructor zet `setRxTimeout(0)` (`AsyncWebSocket.cpp:283`) en
`cleanupClients()` verwijdert een client pas als de TCP-verbinding echt weg is.
Gevolg: `count()` blijft laag (telt alleen `WS_CONNECTED`), maar het geheugen
groeit per halfopen verbinding. Dit wordt samen met de eeuwige-`Retry`-kwestie
opgelost in **#59**.

Bij verbinden stuurt de rover EERST ALLEEN een begroeting (geen auto-replay):
  {"hello":1,"estop":false,"sim":false,"up":42,"fw":"0.1.0","id":1,
 "seq":123,"boot":3891869997}
  hello.seq = snapshot van de laatste seq, in dezelfde lock als de replay-cursor
  (issue #52 punt 3). Client start daarna met {"since":hello.seq}; bij reconnect
  gebruikt hij zijn laatst ONTVANGEN telemetrie-seq. Het groundstation stuurt
  alleen een since als hello.seq een geldige uint32 is: oude firmware heeft
  geen seq en leest {"since":N} als T=0,S=0,M=0 (motoren uit). Nieuw dashboard
  + oude firmware doet dus niets onbedoelds; oud dashboard + nieuwe firmware
  blijft werken via de normale since-verwerking.
  hello.boot = willekeurige uint32 per firmwarestart (esp_random() ^ micros(),
  pas NA WiFi.softAP() zodat de hardware-RNG met RF-ruis is gevoed; issue #54,
  review B2); het groundstation gebruikt dit als EXTRA reboot-signaal. Een
  lagere seq of dalende up telt altijd mee, ook bij een gelijke boot-id
  (review B1). Oudere firmware zonder `boot` gebruikt dezelfde fallback.

Pi -> Rover (10-50Hz):            Rover -> Pi (50Hz, instelbaar):
{"T":100,"S":0,"M":0}             {"v":1,"seq":124,"t":12345,"up":42,"cl":1,
                                  "fw":"0.1.0","id":1,
  T: throttle -100..100             "dF":45,"dR":120,"bat":11.3,
  S: steer -100..100                "imu":{"r":1,"p":-2,"y":0},
  M: mode 0=man/1=auto/2=wis estop  "enc":{"L":450,"R":448},
  E: true = estop wissen            "spd":{"L":450,"R":448,
  hb: 1 = hartslag (houdt de           "setL":450,"setR":450,
      verbinding levend, maar          "pwmL":0,"pwmR":0,
      ververst NIET de                 "outL":500,"outR":500},
      motortimeout en wijzigt         "line":0.0,"mode":0,"estop":false,
      GEEN mode/setpoints)           "sim":false,
  tlm:N = telemetrie-rate in Hz
      (default 50, bereik 1..100;   "obst":{"F":false,"R":false,"on":true}}
      alleen numeriek; anders negeren). Aanwezigheid tlm = ALTIJD controle:
      {"tlm":10,"T":50} rijdt NIET; geen cmd-reset/last_cmd/motor-actie.
  since:N = alleen DEZE client: frames seq>N uit de ring, in volgorde, voor
      nieuwe live. since:0 = alles bewaard. Alleen uint32-integer is geldig;
      ongeldige since is ook controle en valt nooit door naar het rijpad.
      Live wacht na hello op since; zo kan live replay niet inhalen.
      tlm én since in één bericht ({"tlm":10,"since":N}) worden BEIDE verwerkt:
      eerst de rate, daarna de replay (issue #52 punt 2). De client blijft dus
      niet in awaiting_since hangen.
  ramp:1   = PID-ramp test
  step:N   = PID-stap N mm/s
  sim:0|1  = simulatiemodus
  sim_v_bat:X = gesimuleerde accuspanning in V (> 0; default 7.4; issue #34).
      Alleen in simulatiemodus: spannings-bewuste sim + batterij-feed-forward
      (duty_ff = setpoint/MAX_SPEED * MOTOR_MAX_DUTY * BAT_NOMINAL/v_bat).
      Zie docs/pid_tuning.md -> Gesimuleerde accuspanning.
  obst:0|1 = obstakel-rem aan/uit

  v = telemetrie-schema-versie (huidig: 1; issue #30)
  seq = monotone uint32 in ELK frame; dashboard/ws_test onthouden hem voor
      reconnect; dashboard-CSV bevat seq en filtert duplicaten.
  cl = aantal verbonden clients (#20)
  mode = int16 in de binaire ring; het oude frame schreef cmd.mode ook
      ongewijzigd weg. M:-1 blijft dus -1 i.p.v. uint8-klem naar 0; buiten
      ±32767 satureren we bewust (review A1).
  Numerieke JSON-types: spd.* en enc.* zijn integers; bat/imu/line worden uit
      tienden/honderdsten als double opgebouwd. Beide blijven numeriek en
      protocol-compatibel (review: double -> int benoemen).

TELEMETRIE (#30, #52):
  * elk frame heeft "v":1 en "seq":N; rate instelbaar {"tlm":N}, 1..100 Hz,
    default 50. {"since":0} vraagt alles aan dat nog in de ring zit.
  * ring: laatste ~2 s EN max. 200 frames; oudere frames worden ge-evict.
    Herstel binnen dat venster kan een WiFi-dip zonder CSV-gat overbruggen;
    BUITEN het venster is replay BEST EFFORT (geen volledigheidsgarantie).
  * replay-pump op Core 1 (niet async_tcp), max. 8 frames/client/iteratie;
    cursor alleen na geslaagde enqueue, live gepauzeerd tot replay klaar is.
    De pure kern `replay_step()` in control_logic.h is native getest op
    chunking, stop-bij-falen en geen duplicaten (issue #52 punt 5). De pump
    kopieert één chunk (max. 8 x 60 B) onder de mutex en bouwt/serialiseert de
    JSON daarbuiten, zodat de live-producent niet wacht op de WS-queue
    (review A5). Een onverwacht te groot replay-frame (serialize = 0) wordt
    gelogd i.p.v. stil te blijven hangen (review A8).
    Een seq-gat betekent dus NIET automatisch dataverlies door WiFi: het kan
    (a) ring-evictie buiten het ~2 s-venster zijn of (b) een frame dat niet
    serialiseerbaar was en bewust is overgeslagen (#56/#57). In beide gevallen
    gaat de client verder zonder volledigheidsgarantie.
    LET OP (#58): de pending-vector is weg, maar `client->text()` alloceert in
    de library nog per verzonden frame een AsyncWebSocketSharedBuffer
    (`make_shared<vector>`). Het pump-pad is dus NIET volledig heap-vrij; dat
    vervolg staat in #58.
    Een client die eeuwig `Retry` bleef (volle queue) is opgelost in #59: de
    pump telt per client opeenvolgende Retry-passes ZONDER vooruitgang. Na
    `TLM_REPLAY_RETRY_LIMIT` (2000 passes = **minimaal ~2 s** zonder één
    geaccepteerd frame bij de 1 kHz-pump; onder belasting langer, want een pass
    is `vTaskDelay(1)` en geen exacte klok) breekt hij de replay expliciet af
    (overslaan: `replay_pending` uit) met één rate-limited log (max. 1/min per
    client). Een afgebroken client wordt niet opnieuw pending door een volle
    live-wachtrij; live hervat pas als er weer ruimte is. Reconnect of een
    nieuwe `since` reset de stall-status. De beslissingen zijn pure helpers:
    `replay_stall_update()`, `replay_step_made_progress()` (native getest op
    **echte `ReplayStep`-uitkomsten**: alleen Retry, Skip+Retry en Sent+Retry),
    `replay_note_connect()`, `replay_note_since()`, `replay_apply_pass()` (zet
    `replay_pending` uit bij afbreken/afronden) en
    `telemetry_live_plan()`/`telemetry_apply_live_result()` (de
    `!stalled`-guards). **Eerlijkheid:** `comms.cpp` wordt natief niet
    gecompileerd (`build_src_filter = -<*>`); de dunne aanroepen van die
    helpers in `comms.cpp` zijn daarom alleen door codereview geborgd, niet
    native getest.
    Na afbreken hervat de client (zodra er weer ruimte is) met **live** frames
    vanaf de huidige seq; de overgeslagen replay-frames worden niet nagestuurd.
    Dat is zichtbaar als een seq-sprong in de telemetrie. Alleen de
    rate-limited abandon-log meldt de onderbreking; er is geen apart
    protocol-marker. De replay-semantiek voor gezonde clients is ongewijzigd.
  * epoch (issue #52 punt 4): een ANDERE hello.boot is een reboot-signaal,
    maar een lagere hello.seq of een dalende hello.up telt ALTIJD mee (ook bij
    een gelijke boot-id; review B1). Zonder boot-id werkt dezelfde fallback.
    Het groundstation werkt `last_up` uit ELK telemetrieframe bij, zodat die
    fallback na een lange sessie niet verouderd is. Bij een herkende epoch
    reset het de replay/dedupe-cursors en laat de CSV-tijdas via een offset
    doorlopen; nieuwe frames worden dan niet verworpen en de CSV-`t` blijft
    monotoon.
    NUANCE: die monotonie is gegarandeerd zolang de reboot herkend wordt. Bij
    legacy-firmware zonder boot-id kan een reboot die zowel `up` als `seq`
    laat stijgen ongemerkt blijven; ook een millis()-wrap (`up` is uint32-
    seconden en wrap na ~49,7 dagen) of een reconnect waarbij de nieuwe epoch
    niet als zodanig te onderscheiden is, valt buiten de garantie. Zonder
    herkenning is de tijdas dus best effort.
  * bufferkosten (issue #54): de ring bewaart BINAIRE frames, geen JSON.
    Gemeten op de ESP32: sizeof(TelemetryFrame) = 60 B, dus 200 x 60 B =
    12.000 B = 12,0 kB (11,7 KiB), als vaste array in .bss. Dat is 12.020 B
    inclusief ringmetadata (`sizeof(TelemetryRingBuffer)`). De oude JSON-ring
    was 200 x 524 B = 104.800 B = 104,8 kB (102,3 KiB) en paste niet in DRAM.
    JSON wordt pas bij live-send/replay opgebouwd in een tijdelijke stackbuffer
    van 512 B; live deelt één WS-buffer over clients.
    Gemeten hardware-heap (ESP32 DevKitC, 2026-12-01, CH340):
      - vóór WiFi/WS: 267.656 B vrij (261,4 KiB / 267,7 kB)
      - ná `server.begin()`: 190.232 B vrij (185,8 KiB / 190,2 kB)
    De firmware logt daarnaast na elke afgeronde replay de vrije heap; die
    regel verschijnt bij de eerste echte WS-client (in deze meetomgeving was
    geen WiFi-adapter beschikbaar om zelf een client te verbinden).
  * concurrency (issue #52 punt 7): `ws.client()`/`availableForWrite()` lopen
    op Core 1 over de clientlijst, terwijl de AsyncTCP-taak op Core 0
    `_newClient` kan muteren; de library lockt dat niet. Dit is pre-existing.
    We cachen bewust geen client-pointer (die kan na disconnect dangling zijn).
  pwmL/R = werkelijk toegepaste PWM (0 op de bank, accu-noodstop;
      inclusief feed-forward + obstakel-clamp)
  outL/R = wat de PID WIL doen (gebruik dit bij het tunen;
      PID-uitgave EXCLUSIEF duty_ff)
  sim_v_bat = in simulatiemodus: echo van de gesimuleerde accuspanning
      (afgerond op 0,01 V; issue #34)

WiFi AP: Rover_AP / rover123  IP: 192.168.4.1  WS: ws://192.168.4.1:80/ws

═════════════════════════════════════════════════════════════════════════
TROUBLESHOOTING QUICK
═════════════════════════════════════════════════════════════════════════
Geen WiFi AP      → Buck 5V checken, ESP32 3.3V checken
Motor draait niet → STBY HIGH? PWM >0? VM spanning?
Encoder 0         → kanaal B aangesloten? (25/27) - zonder B telt hij netto 0!
                    1k/2k deler op alle 4? GPIO 14/26 (A) + 25/27 (B)?
                    10 wielomwentelingen met de hand = 28.800 ticks
                    Vooruit draaien moet spd POSITIEF geven (#14)
MPU6050 niet      → Wire1 (16/17)? I²C scanner draaien?
US meet niet      → Echo spanningsdeler? Trig puls 10µs?
Bat 0V            → Divider 21:1? GPIO 33 (ADC1)?
Noodstop werkt niet → GPIO 0 (pull-up, active LOW - NIET GPIO3=RX0)?

═════════════════════════════════════════════════════════════════════════
VEILIGHEID
═════════════════════════════════════════════════════════════════════════
⚠ Cellen zijn ONBESCHERMD (INR18650-35E, 8A) - 2S BMS verplicht!
☐ 2 losse houders in SERIE (niet de dubbele/parallelle houder)
☐ BMS BM-pin exact op het middenpunt tussen de cellen
☐ Nooit direct aan een 18650 solderen
☐ Laden in de EXTERNE lader, cellen buiten de rover
☐ Beide cellen altijd samen, zelfde lading
☐ Buck converter nameten (MP1584 vast 5V, gedaan: 5,0V op 2026-12-05; eerder 5,06V)
☐ Spanningsdelers HC-SR04 Echo GEEN 5V op ESP32!
☐ Noodstop knop (GPIO 0) getest
☐ Batterij < 6.6V = hard stop in firmware
☐ MOTOR_MAX_DUTY op 716 (70%) laten staan - motoren zijn 3-6V
☐ Alle GND verbonden voordat voeding aan
════════════════════════════════════════════════════════════════════════