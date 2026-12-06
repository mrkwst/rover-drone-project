# 🆘 Troubleshooting — mini (Rover → Drone)

Snelzoeken bij problemen. De achtergrond van de belangrijkste valkuilen staat in
[`wiring.md`](wiring.md); de bouwvolgorde en werkbankchecks in
[`build.md`](build.md). Het WebSocket-protocol en de telemetrievelden staan in
[`pinout_reference.md`](pinout_reference.md), PID-gedrag in
[`pid_tuning.md`](pid_tuning.md).

---

## Boot, voeding en WiFi

| Probleem | Oorzaak | Oplossing |
|---|---|---|
| ESP32 boot niet | GPIO 0/2/12/15 hoog tijdens boot (strapping-pinnen) | Check strapping-pinnen en spanningsdelers; de buzzer zit nu op GPIO 32. Zie de gotchas in [`wiring.md`](wiring.md) |
| AP start (`softAP()` OK) maar niet zichtbaar | **Eigen taak verhongert de WiFi** — de WiFi-taak van de ESP32 draait op **prioriteit 23**; een eigen taak met hogere prioriteit die blokkeert (bv. `pulseIn`) sloopt de beacons | Taakprioriteit **onder 23** zetten (nu 5). Zie plan §2G. Sinds 2026-11-29 is de ultrasoon **non-blocking** (interrupt op beide flanken), dus dit risico is structureel weg |
| Apparaten tonen geen enkel netwerk | **Locatievoorzieningen uit** — Windows én Android tonen de WiFi-lijst alleen met Locatie aan | Instellingen → Privacy → Locatie aan (Windows: `ms-settings:privacy-location`) |
| ESP32 niet herkend (geen `/dev/ttyUSB`) | CH340 op de **USB 1.1-controller** van een VM | VM op **USB 3.0/3.1** zetten; de CH340 komt dan op xHCI. Zie plan §2F |
| Netwerk verdwijnt uit de lijst zodra je verbindt | Normaal gedrag van je OS | Je zit erop — het staat dan bij "verbonden"/"huidige verbinding" |
| Geen WiFi AP | Voeding instabiel | Buck converter checken, 5 V nameten (MP1584: 5,0 V) |
| Ground station herstarten → rover staat op noodstop | **Bewust**: als de **laatste** client wegvalt stoppen de motoren en gaat de noodstop aan (veiligheid) | Wissen blijft een bewuste handeling (`c` in de client, of `M=2`). De client verbindt nu zelf opnieuw (backoff 1-15 s) en stuurt een hartslag (`hb`) |
| Meerdere ground stations tegelijk | — | Werkt: de rover telt de clients (`cl` in de telemetrie) en stopt pas als de **laatste** weg is |

---

## Motoren en encoders

| Probleem | Oorzaak | Oplossing |
|---|---|---|
| Motor draait niet | STBY laag, PWM 0, VM geen spanning | `digitalWrite(STBY,HIGH)`, buck→VM check; zie gotcha 9 in [`wiring.md`](wiring.md) |
| Encoder telt niet / dubbel | Pull-up ontbreekt, 1k/2k deler vergeten, beide kanalen geteld | `INPUT_PULLUP`, deler op **alle vier** (14/25/26/27), alleen kanaal A tellen — maar **B moet aangesloten zijn** voor de richting |
| Encoder telt half/onregelmatig | Magneet niet goed op de as, luchtspleet te groot | Magneet opnieuw persen, printje dichter bij de as (monteer **bord eerst, dan magneet**) |
| Snelheid/topsnelheid te laag | `MOTOR_MAX_DUTY` of lege accu | 70%-clamp is bewust; accu laden of 6V-rail overwegen |
| `spd` blijft 0 terwijl het wiel draait | **Encoder kanaal B niet aangesloten.** De teller telt dan +1/−1 en netto 0 | Sluit B aan (GPIO 25 links, 27 rechts) — zie #14 |
| `spd` is positief terwijl je achteruit draait | Richting verkeerd om | Teken in de encoder-ISR omdraaien, of A/B verwisselen |

---

## Lijnsensoren, afstand en obstakels

| Probleem | Oorzaak | Oplossing |
|---|---|---|
| Lijnsensor leest **0** op alle kanalen | **Normaal** als er niets voor de lens is — geen reflectie = `OUT` laag, geen fout. Hand of papier ervoor → `OUT` hoog | Pas bij 0 **met** een wit oppervlak 3–5 mm ervoor is er een probleem |
| Lijnsensor geeft geen verschil tussen zwart en wit | Montagehoogte verkeerd (te hoog/te laag) of IR-LED stuk | Check met telefooncamera of de LED brandt; zie de TCRT5000-sectie in [`wiring.md`](wiring.md) |
| **Beide HC-SR04's TIMEOUT** | **VCC op 3,3 V i.p.v. 5 V** — dan wordt het knooppunt 2,2 V en dat is onder de 2,5 V-drempel van de ESP32 | Zet VCC op `VN` (VIN) |
| HC-SR04 TIMEOUT, VCC = 5 V | 1 kΩ en 2 kΩ omgewisseld (knooppunt 1,67 V) of Echo-draad niet op de deler | Controleer de 1k/2k-deler en de Echo-aansluiting |
| ROM-banner (`ets Jul 29…`) verdwenen uit de bootlog | **Normaal** — GPIO 15 (achter-Echo) is laag bij boot | Onze eigen output blijft werken |
| Afstand springt tussen 2 en 20 cm | **Valse echo's** van de HC-SR04 (losse uitschieters) | Opgelost met `median3()` — mediaan over 3 metingen |
| `SAFETY: Front obstacle` herhaalt zich | **Opgelost**: hysterese (10 cm trigger / 15 cm release) + mediaanfilter | Zonder dat kantelt elke losse uitschieter de noodstop |
| Je kunt niet **vooruit** (of niet achteruit) terwijl de wielen vrij zijn | **Obstakel-rem** actief: er zit iets binnen 10 cm aan die kant | Je kunt altijd wegrijden/wegdraaien (alleen díe richting blokkeert). Op de bank: **`Z`** om de rem uit te zetten |
| Rover **stopt niet** voor een muur tijdens rijden | Obstakel-rem uitgeschakeld (`obst.on:false` in de telemetrie) | Zet hem aan met **`z`** |
| HC-SR04 meet niet | Echo-pin 5 V op ESP32 | **Spanningsdeler 1k/2k!** |

---

## IMU

| Probleem | Oorzaak | Oplossing |
|---|---|---|
| MPU6050 niet gevonden | I²C-adres, verkeerde Wire | `Wire1.begin(16,17)`, I2C-scanner draaien; zie gotcha 8 in [`wiring.md`](wiring.md) |
| Yaw loopt weg bij stilstand | Ongekalibreerde **gyro-offset** (~−8,7 °/s op deze module) | Kalibreren: stuur **`C`** over de seriële poort binnen 3 s na boot, draai langs 6 standen — zie de MPU6050-kalibratie in [`wiring.md`](wiring.md) |
| Roll/pitch staan er een paar graden naast | **Accel-offsets + versterking** (vectorlengte 0,85 g i.p.v. 1,00 g) | Idem — dezelfde 6-standen-kalibratie |
| Wil je de IMU live zien | — | Stuur **`i`** over de seriële poort → 1 Hz print met vectorlengte en gyro |

---

## Accu, noodstop en rijden

| Probleem | Oorzaak | Oplossing |
|---|---|---|
| Bat 0V | Divider 21:1? GPIO 33 (ADC1)? | Check spanningsdeler, ADC-pin 33 |
| WiFi instabiel / disconnect | ADC2-lezing tijdens WiFi | **Opgelost:** alle sensors nu op ADC1 |
| Noodstop werkt niet | Verkeerde pin — zat eerder op **GPIO3 = RX0** (dat sloopte de seriële RX) | Noodstop zit op **GPIO0** = de `BOOT`-knop, pull-up, actief LOW. **Nooit** op GPIO1/GPIO3 |
| Rover rijdt niet met `T`/`S` (wel met `step`/`ramp`) | Noodstop actief (bv. na 500 ms stilte of een verbroken client) | Eerst bewust wissen: **`M:2`** of **`E`**. Daarna zet de firmware `STBY` hoog en rijdt hij (#37) |
| Seriële commando's werken alleen direct na het opstarten | **GPIO3 (RX0) als input gebruikt** (bv. de oude noodstop). `pinMode()` erop sloopt de UART-ontvangst — tekens die al in de buffer stonden worden nog gelezen, later niet meer | Zet niets op GPIO1/GPIO3. Noodstop zit nu op GPIO0 — zie gotcha 22 in [`wiring.md`](wiring.md) |

---

## Zie ook

- Bouwvolgorde, testpunten en werkbankcommando's: [`build.md`](build.md)
- Alle gotchas met achtergrond: [`wiring.md`](wiring.md)
- Protocol en telemetrievelden: [`pinout_reference.md`](pinout_reference.md)
- PID tunen en testmodi: [`pid_tuning.md`](pid_tuning.md)
