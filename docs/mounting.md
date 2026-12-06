<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/logo_mini_transparent.png">
  <img src="images/logo_mini.png" alt="mini" width="360">
</picture>

# Montageplan — carrier-board (Rover)

Dit document legt de **mechanische indeling en de hoofdverbindingen** van de rover
vast. We gebruiken de eigen grote perfboard (**kaal, 30 × 42 gaten ≈ 76 × 107 mm**)
als **drager + dek**: alle modules erop, alle bedrading erop/eronder, en het board
met **M3** op de Romi (Ø165 mm). Het carrier-board is **in bezit** (eigen
voorraad) en staat daarom niet als bestelregel in [`bom.md`](bom.md).

> **Status:** dit is het **vastgelegde ontwerp**; de fysieke montage is nog niet
> uitgevoerd. De pin-nummers in dit document zijn gecontroleerd tegen
> [`firmware/src/pinout.h`](../firmware/src/pinout.h). De elektrische details
> (kabeldiktes, koppelstukken, meetcontroles) staan in
> [`wiring.md` §Fysiek aansluiten — voeding](wiring.md#fysiek-aansluiten-voeding);
> de pinout-kaart in [`pinout_reference.md`](pinout_reference.md). Dit plan
> vervangt die documenten niet.

De bijbehorende schema's zijn twee SVG's:

![Montage-overzicht: bovenaanzicht van de carrier-board op de Romi, met zones, rails, sterpunten, de voornaamste verbindingen en detail A van het accupack in de Romi-accubox](images/mounting_layout.svg)

![Modulaire stapelmontage: zijaanzicht van de drie niveaus (Romi-basis, accupack, carrier-module), de quick-release met uitlijnpinnen en thumbscrews, de accupack-borgstrip en het connector-plan op de boardrand (J1 board-voeding, J3–J7 off-board; J2 = KCD1 op het chassis)](images/mounting_stack.svg)

---

## 1. Oriëntatie en gatenraster

| | |
|---|---|
| **Board** | 30 gaten **breed** × 42 gaten **lang** (≈ 76 × 107 mm) |
| **Breedte** | **links ↔ rechts**; opdruk **a–z + 1–4** (30 kolommen) |
| **Lengte** | **voor ↔ achter**; opdruk **a–z + a–p** (42 rijen) |
| **Voorkant** | de kant met de **HC-SR04 voor**; pijl **VOOR** in het schema |
| **Achterkant** | de kant met de **sterpunten**, de accu-aansluiting en **KCD1** |
| **Links/rechts** | gezien **vanuit de rover**, met de neus vooruit |

De **interface-randen wijzen naar buiten**: de sonars naar de voor-/achterrand, de
encoders naar de motorzijde (links/rechts), de **USB richting de rechterrand** en
de **antenne over de linkerrand**, en KCD1 naar de achter-/zijkant. Zo steekt geen
connector of antenne boven het midden van het board uit.

Het board ligt met de **lengte-as voor↔achter** op de Romi. De gatenopdruk is
alleen een hulpmiddel: tel in het schema en in de tabel hieronder **kolommen van
links naar rechts** en **rijen van voor naar achter**. De opdruk `a–z + 1–4` en
`a–z + a–p` loopt mee met die richting.

> **Let op:** de ESP32 ligt **midden/links** met de **antenne over de linker rand**
> en de **USB-connector naar de rand** (rechterzijde). Houd de USB met een korte
> kabel of een uitsparing in het dek bereikbaar. Schuif de module niet naar rechts
> om de USB precies op de rand te leggen — dan verliest de antenne zijn vrije ruimte.

> **Nominale ESP32-maten — meet na en corrigeer.** Dit plan rekent met een
> **30-pins (2×15)** DevKitC van **≈48,5 × 25,4 mm** (incl. USB) en een
> **rijafstand van ≈22,86 mm**; de socket-hart-op-hart is **35,56 mm**. Dat zijn
> **nominale** maten: **meet het eigen bord na** en corrigeer de socket- en
> boorposities vóór het solderen. De antenne-richting wordt **vóór het solderen**
> geverifieerd (zie §2.1).

---

## 2. Zones op het board

De zones zijn **schematisch** en mogen enkele gatenopschuiven zolang de
interface-randen naar buiten blijven wijzen en de motor-/signaalscheiding blijft
kloppen.

> **Kolom en rij** verwijzen naar het **gatenraster (pin-rijen)** van het board,
> niet naar millimetercoördinaten. De SVG gebruikt dezelfde nummering en labelt
> socketposities expliciet als **pin-rij**.

| Zone | Plaats (kolom × rij) | Waarom daar |
|---|---|---|
| **ESP32 DevKitC V1** | kolom **2–23**, rij **24–35** | midden/links; alle signaaldraden komen hier samen; USB richting de rand, antenne over de linker rand |
| **TB6612FNG** | kolom **22–29**, rij **13–20** | rechterzijde bij de motoraansluitingen; korte motorleidingen; het **2×8-raster** heeft acht kolommen nodig: **9 socket** (`VCC`, logica-`GND`, `STBY`, `AIN1`, `AIN2`, `PWMA`, `BIN1`, `BIN2`, `PWMB`) + **7 direct** (`VM`, `GND_VM`, `GND_AUX`, `AO1`, `AO2`, `BO1`, `BO2`) = **16** |
| **MPU-6050** | kolom **12–19**, rij **17–22** | centraal op het board, zo dicht mogelijk bij het draaipunt |
| **Deler-bank (6× 1k/2k)** | kolom **2–9**, rij **12–20** | links/voor, vlak bij de ESP32 en de binnenkomende 5 V-sensordraden |
| **MP1584 buck** | kolom **4–12**, rij **35–42** | achter/links, bij de voeding en de +sterpunt; kolom 2–3 blijven vrij voor het M3-hoekgat. De **22 × 17 mm**-footprint en **8 pinnen (2 per hoek)** zijn nominaal; houd de M3-kop vrij. |
| **Accu-deler (200k/10k)** | kolom **12–20**, rij **35–41** | achteraan bij de sterpunten; meetpunt kort naar GPIO33 |
| **Sterpunten + en −** | **+**: kolom **23**, rij **40** (x ≈ 796); **−**: kolom **27**, rij **39** (x ≈ 847) | achteraan; alle voedingstakken komen hier samen. Het −sterpunt houdt **≥ 5,5 mm hart-op-hart** afstand tot het M3-gat (kop/ring ≈ 5,5 mm). |
| **5V-rail** | langs de achterrand | vanaf de buck naar ESP32, sonars en encoderprintjes |
| **3V3-rail** | langs de voor-/middenrand | vanaf de ESP32 naar TB6612 `VCC`, MPU-6050 en TCRT5000's |
| **GND-rail** | langs de achter-/zijkant | signaal- en sensor-GND; **niet** de motorgnd |
| **Motorgnd** | aparte 20 AWG van TB6612 **vermogens-GND** (`GND_VM`, `GND_AUX`) naar −sterpunt | motorstroom mag niet door de signaal-GND lopen |

> **Buck-zone en M3-gat:** de buck begint op **kolom 4** (nominaal; de
> **22 × 17 mm**-footprint loopt tot **kolom 12**) en blijft daarmee naast het
> achterste linkse M3-gat op **kolom 2, rij 40**. Houd de **M3-kop/ring vrij**;
> verschuif de buck zo nodig één kolom. Zie §8 voor het boorpatroon.

> **MPU-6050:** de module heeft haakse headers en kan niet plat op het board
> liggen. De definitieve as-mapping en oriëntatie worden apart vastgelegd (issue
> #13); dit plan legt alleen de **plaats** centraal vast.

### 2.1 Bevestiging met female headers (sockets)

De modules worden **niet direct** op het carrier-board gesoldeerd. Op het board
komen **2,54 mm female headers (sockets)** voor de modules die **op het board**
zitten; de modules prikken we daarin. Zo blijven ze uitwisselbaar en is een
defecte module te vervangen zonder het board los te nemen. **De sockets worden
gesoldeerd; de signaalpinnen zijn plugbaar; er komen geen losse jumpers of
Dupont-stekkertjes op de rijdende rover.** Uitzondering: de **voedings- en
motorstromen** van de TB6612 gaan **buiten de socket** om (zie de regel hieronder).

#### On-board sockets en soldeerpads (2,54 mm)

Alleen deze vier modules komen **op** het carrier-board. **Signaal via socket,
voedings-/motorstromen direct:** zware stroom gaat nooit door socketcontacten.

| Module | Modulepinnen | Socketcontacten op board | Bijzonderheden |
|---|---:|---:|---|
| **ESP32 DevKitC V1** | 2× 15 = **30** | **30** (2× 15) | **Nominaal 30-pins board ≈48,5 × 25,4 mm (incl. USB); rijafstand ≈22,86 mm; socket-hart-op-hart 35,56 mm.** Pin 1 = **`VIN`-kant**; **verifieer de antenne-richting vóór het solderen**. USB naar de rechterrand, antenne over de linkerrand. Zie [`esp32_header_labels.md`](esp32_header_labels.md). |
| **TB6612FNG** | 2× 8 = **16** | **9** | **Regel: signaal via socket, voeding/motor direct.** In de socket: `VCC`, logica-`GND`, `STBY`, `AIN1`, `AIN2`, `PWMA`, `BIN1`, `BIN2`, `PWMB` (9 pinnen). **Direct gesoldeerd (20 AWG):** `VM` + **twee vermogens-GND-pinnen** `GND_VM` en `GND_AUX` via een **aparte klem of carrier-pads**, en `AO1/AO2/BO1/BO2` via **pads** naar de motordraden (7 pinnen). **9 socket + 7 direct = 16.** **De exacte pin-namen en -posities van socket en pads volgen de moduleopdruk** — de module kan de twee vermogens-GND's anders labelen; verifieer die vóór het solderen. Ga niet uit van een oude aanname met zes pinnen per rij. |
| **MPU-6050 (GY-521)** | 1× 8 = **8** | **8** (1× 8) | 4 pinnen gebruikt (`VCC`, `GND`, `SDA`, `SCL`); overige 4 vrij. |
| **MP1584 buck** | **8** (**2 per hoek**) | **8** (4× 2) | Vier netten, elk op twee pinnen: **`IN+`/`IN−`** aan de ingangszijde en **`OUT+`/`OUT−`** aan de uitgangszijde. De buck zit in de socket; de **5V-uitgang** naar ESP32 `VIN` en de sensoren via **JST-XH 2p**. **Pinvolgorde en net-per-pin op de moduleopdruk verifiëren.** |

**On-board totaal: 62 modulepinnen** = **55 socketcontacten** (30 + 9 + 8 + 8)
\+ **7 direct gesoldeerde TB6612-pinnen** (`VM`, `GND_VM`, `GND_AUX`, `AO1`,
`AO2`, `BO1`, `BO2`). De 62 is het aantal moduleposities; alleen 55 daarvan
krijgen een socketcontact.

> **Pin-layouts zijn module-specifiek.** De aantallen hierboven (ESP32 **2×15**,
> TB6612 **2×8 = 16 modulepinnen: 9 socket + 7 direct = 16**, MPU **1×8**, buck
> **8 = 2 per hoek**) horen bij de **bestelde modules**. De **exacte pinvolgorde
> staat op de module opgedrukt**; controleer die vóór het solderen. Een oude
> aanname van **zes pinnen per rij** voor de TB6612 geldt hier niet.

**Pin-splitsing TB6612 (2×8 = 16):**

| Groep | Aantal | Pinnen |
|---|---:|---|
| **Socket (9)** | **9** | `VCC`, logica-`GND`, `STBY`, `AIN1`, `AIN2`, `PWMA`, `BIN1`, `BIN2`, `PWMB` |
| **Direct (7)** | **7** | `VM`, `GND_VM`, `GND_AUX`, `AO1`, `AO2`, `BO1`, `BO2` |
| **Totaal** | **16** | **9 socket + 7 direct = 16** |

> **Pin-namen op de moduleopdruk zijn leidend.** `GND_VM` en `GND_AUX` zijn
> werkmamen voor de **twee vermogens-GND-pinnen**; de module kan ze anders
> labelen. Verifieer de exacte namen en posities vóór het solderen.

#### Off-board aansluitingen (geen 2,54-socket op het board)

Deze modules zitten **niet op het carrier-board**; ze komen via een **JST-XH- of
randconnector** binnen. Ze krijgen dus **geen female socket** op het board:

| Module | Pinnen | Aansluiting | Bijzonderheden |
|---|---:|---|---|
| **HC-SR04 ×2** | 1× 4 per stuk | 2× **JST-XH 4p** (of 1× 4-pins randheader) | `VCC` op de **5V-rail** (ESP32 `VIN`), niet op 3V3. |
| **TCRT5000 ×4** | 1× 3 per stuk | 4× **JST-XH 3p** (of 1× 3-pins randheader) | **3-pins digitaal** (`VCC`/`GND`/`OUT`). `VCC` op **3V3**, `OUT` **direct op de GPIO** (34/35/36/39), **geen deler**. `OUT` is **binair 0/1**; er is **geen `AO`-pin**. |
| **Encoders ×2** | 1× 4 per stuk | 2× **JST-XH 4p** | 5 V; A/B via de **1k/2k-deler**. |

#### Strips en aantallen

Gebruik **breekbare female header-strips 2,54 mm, 40-pins**. Nodig voor de
on-board sockets: **55 socketcontacten** (30 + 9 + 8 + 8). De TB6612 krijgt
**9 signaalcontacten in het 2×8-raster** (`VCC`, logica-`GND`, `STBY`, `AIN1`,
`AIN2`, `PWMA`, `BIN1`, `BIN2`, `PWMB`); de **7 overige posities zijn
soldeerpads**, geen socket (`VM`, `GND_VM`, `GND_AUX`, `AO1`, `AO2`, `BO1`,
`BO2`; **9 socket + 7 direct = 16**). **Twee strips van 40 pinnen (80
beschikbaar) volstaan** (25 reserve); een derde strip is alleen reserve voor
knipverlies en toekomstige modules. De **male pin-strips** (2× 40-pins,
OTRONIC) zijn al in bezit; gebruik ze alleen als de buck geen eigen pinnen
heeft.

**Hoogte en vrijloop.** Een female socket voegt **≈ 8,5 mm** hoogte toe (het
plastic lichaam; de pinlengte valt in de socket). Daarbovenop komt de hoogte van
de module zelf. Houd daarom:
- **≈ 5 mm vrije ruimte** boven de hoogste module (meestal de ESP32 of de buck)
  voordat het dek erop gaat;
- de **antenne** vrij: geen socket, draad of metalen standoff in de buurt;
- de **USB-connector** van de ESP32 bereikbaar via de rand of een uitsparing;
- de **motordraden** vrij van de sockets en van de encoderdraden;
- voldoende ruimte onder het board voor de M3-standoffs en nylon spacers.

**Soldeer- en montagevolgorde.**
1. Knip de strips op maat: **2×15** (ESP32), **9 signaalcontacten in het
   2×8-raster** (TB6612), **1×8** (MPU-6050) en **4×2** (buck) = **55
   socketcontacten**; schuif ze **haaks en vlak** op het board en controleer de
   2,54 mm-rastermaat vóór het solderen. De off-board modules krijgen
   **JST-XH/randconnectoren**, geen socket op het board.
2. Soldeer **alleen de sockets en de TB6612-soldeerpads** op het board. Soldeer
   **nooit** de overige modulepinnen vast en steek de modules pas in na de
   continuïteits- en isolatiecontrole.
3. Markeer **pin 1** op elke socket (stip of stift) en laat de pin-1-markering
   van de module daarop aansluiten. Bij de ESP32 is pin 1 de **`VIN`-kant**
   (benoemde referentiepin); **verifieer de antenne-richting vóór het solderen**
   en leg die zo vast dat de antenne over de linker rand steekt. Bij de overige
   modules geldt de **pin-1-markering op de module zelf**.
4. Soldeer de **7 voedings-/motorspinnen** van de TB6612 direct: `VM` +
   **`GND_VM` en `GND_AUX`** (de twee vermogens-GND's) via een **aparte klem
   of carrier-pads** (20 AWG; een 2-pins klem mag als beide GND's op dezelfde
   GND-aansluiting zitten), en `AO1/AO2/BO1/BO2` via **pads** naar de
   motordraden (20 AWG). Die 7 pinnen gaan **niet** door de socket
   (**9 socket + 7 direct = 16**). De **pinposities en -namen** van socket en
   pads staan op de **moduleopdruk**; verifieer die vóór het solderen.
5. Zet kabels met **trekontlasting** vast aan het board, nooit aan een module:
   een module mag niet als trekpunt dienen.

> **Waarom sockets?** Een socket maakt de module servicebaar en voorkomt dat een
> defecte module het hele board meesleept. De keerzijde is **8,5 mm extra
> hoogte** en een iets mindere trillingsvastheid dan direct solderen; daarom
> blijven de sockets zelf gesoldeerd en gebruiken we **geen** losse jumpers.
> Voor de TB6612 geldt de splitsing: **9 socket + 7 direct = 16**. De 9
> socketpinnen zijn `VCC`, logica-`GND`, `STBY`, `AIN1`, `AIN2`, `PWMA`,
> `BIN1`, `BIN2`, `PWMB`; de 7 directe pinnen zijn `VM`, `GND_VM`, `GND_AUX`,
> `AO1`, `AO2`, `BO1`, `BO2` (zware stroom niet door socketcontacten).

---

<a id="3-board-rails"></a>
## 3. Board-rails

Er zijn drie rails op het board, plus één aparte motorretour:

| Rail | Bron | Verbruikers | Regel |
|---|---|---|---|
| **5V-rail** | buck `OUT+` (gemeten 5,0 V) | ESP32 `VIN` (5 V-ingang; **niet** `VN` = GPIO39), HC-SR04 `VCC` ×2, encoderprintjes `VCC` ×2 | nooit op de 3V3-rail of op `VM` aansluiten |
| **3V3-rail** | ESP32 `3V3`-pin | TB6612 `VCC`, MPU-6050 `VCC`, TCRT5000 `VCC` ×4 | alleen 3,3 V-logica en 3,3 V-sensoren |
| **GND-rail** | −sterpunt via **22 AWG**; buck `OUT−` en ESP32 `GND` sluiten daarop aan | ESP32, TB6612 **logica-GND**, MPU-6050, TCRT5000's, 1k/2k-delerbodems | alle signaal-GND's; geen motorstroom |
| **Motorgnd** | TB6612 **vermogens-GND** (`GND_VM`, `GND_AUX`) via **aparte klem/carrier-pads** | alleen TB6612 vermogens-GND (`GND_VM`, `GND_AUX`) → **−sterpunt** (20 AWG) | **apart** houden van de GND-rail; **niet** door de 2,54-socket |

- Elk verbruik krijgt een **eigen draad** vanaf de rail of het sterpunt; er wordt
  niets doorgefutseld of doorgelust.
- De **5V-rail** komt van de buck en gaat **niet** naar TB6612 `VM`. De motoren
  hangen via `VM` direct aan de accu (via zekering, KCD1 en +sterpunt).
- **`VM`, de twee vermogens-GND's (`GND_VM`, `GND_AUX`) en
  `AO1/AO2/BO1/BO2` lopen niet door de 2,54-mm socket.** Een 20 AWG-ader past
  niet betrouwbaar in een female header en zware stroom hoort niet door
  socketcontacten. Gebruik een **aparte klem of header** naast het raster, of
  soldeer de draden op **carrier-pads**; een 2-pins klem mag als beide GND's op
  dezelfde GND-aansluiting zitten. Het **2×8-raster** heeft **9 socketcontacten**
  (logica/control: `VCC`, logica-`GND`, `STBY`, `AIN1`, `AIN2`, `PWMA`, `BIN1`,
  `BIN2`, `PWMB`) en **7 directe soldeerposities** (voeding/motor: `VM`,
  `GND_VM`, `GND_AUX`, `AO1`, `AO2`, `BO1`, `BO2`); samen **9 + 7 = 16**. De
  **moduleopdruk** is leidend voor de exacte namen/posities van de twee
  vermogens-GND's.
- De **5 V-ingang van de ESP32 heet op dit bord `VIN`**, niet `5V`: het is de
  eerste pin naast `GND`. **`VN` is GPIO39** en zit op de TCRT-ingang L1. Zie
  [`esp32_header_labels.md`](esp32_header_labels.md).
- De **5V-route naar de voorste HC-SR04** loopt vanaf de 5V-rail langs de
  linkerzijde naar de voorrand; de achterste sonar krijgt zijn 5 V langs de
  rechter-/achterzijde. Houd die draden naast hun GND-retour en weg van de
  motordraden.
- De **3V3-rail** is de uitgang van de ESP32-regelaar. Hij voedt geen sonars en
  geen encoderprintjes; die staan op 5 V.
- De **GND-rail** is het signaalreferentiepunt. De onderkant van elke 1k/2k-deler
  gaat hiernaar terug.
- De **TB6612FNG heeft drie GND-pinnen:** **één logica-GND** (naast
  `VCC`/`STBY`/`AIN`/`PWM`) en **twee vermogens-GND's** (`GND_VM`, `GND_AUX`,
  naast `VM`/`AO`/`BO`). De **logica-GND** is een van de **9 socketcontacten**
  en gaat naar de **GND-rail**; zo deelt hij de referentie met de ESP32. De
  **twee vermogens-GND's** zijn twee van de **7 directe soldeerposities** en
  gaan als dikke, **aparte 20 AWG-ader** naar het **−sterpunt** (motorgnd).
  Verbind de logica-GND en de vermogens-GND's op het board **niet extra** door:
  zo veroorzaakt de motorstroom geen spanningsval over de signaal-GND en blijven
  de ADC-waarden stabiel.
- **Meet eerst de continuïteit van de logica-GND tegen elk van de twee
  vermogens-GND's** (§10.2/§10.3); de uitkomst bepaalt de bedrading. Zie de
  fallback hieronder.

> **Drie GND-pinnen.** Meet eerst de continuïteit: logica-`GND` tegen `GND_VM`
> en tegen `GND_AUX`:
> - **∞ Ω (gescheiden):** de twee vermogens-GND's → −sterpunt (20 AWG) en
>   logica-GND → GND-rail (22 AWG).
> - **beide 0 Ω (intern verbonden):** er is dan **geen** aparte
>   logica-GND-aansluiting. Gebruik **één 20 AWG** van de
>   TB6612-vermogens-GND's naar het **−sterpunt** en leg **géén** 22 AWG van de
>   GND-rail naar de logica-GND. De logica-referentie loopt via het −sterpunt en
>   de GND-rail en neemt het spanningsverschil over die 20 AWG mee: ongeveer
>   **10–15 mV** bij ~3 A en ~15 cm 20 AWG.
>   Meet daarom `GND-rail – −sterpunt = 0 Ω` (niet `GND-rail – logica-GND`).
>
> Meet beide pinnen afzonderlijk. Bij een **gemengde uitkomst** (één 0 Ω, één
> ∞ Ω) volg je voor de niet-doorverbonden pin de gescheiden route en verifieer
> je de aansluiting op de **moduleopdruk**.
>
> Zie §[10.2](#10-montagevolgorde-en-controle) voor de meetcontrole.

Kleur is een hulpmiddel, geen bewijs: label de rails daarnaast met **5V**,
**3V3**, **GND** en **MOTOR-GND**. Gebruik voor de motorretour bij voorkeur een
andere kleur dan de signaal-GND.

---

## 4. Voeding en sterpunten

De voeding volgt de ster-topologie uit
[`wiring.md` §Fysiek aansluiten — voeding](wiring.md#fysiek-aansluiten-voeding):

```
accu/BMS P+ ──[XT30 pen 1]── zekering → KCD1 → +sterpunt
                                                ├── 20 AWG ── TB6612 VM
                                                ├── 22 AWG ── buck IN+
                                                └── 26 AWG ── deler-top (200k)

accu/BMS P− ──[XT30 pen 2]────────────────────── −sterpunt
                                                ├── 20 AWG ── TB6612 vermogens-GND (GND_VM, GND_AUX)
                                                ├── 22 AWG ── buck IN−
                                                ├── 26 AWG ── deler-10k
                                                └── 22 AWG ── GND-rail
                                                                ├── ESP32 GND
                                                                ├── TB6612 logica-GND (22 AWG)
                                                                ├── sensoren GND (HC-SR04 ×2, encoderprintjes ×2)
                                                                └── 1k/2k-delerbodems (26 AWG)
```

De **enige XT30** is het pack-connectorpaar in de **boxwand/chassis**, tussen
BMS en zekering (pen 1 = `P+`, pen 2 = `P−`). **J1 op het board is de
board-voedingsingang** (2-pins) en **geen XT30**; de geschakelde `P+` en `P−`
van KCD1/BMS gaan via J1 naar de +/−sterpunten. Zie §7.2 en §11.4.

| Van → naar | Kabel | Op het board |
|---|---|---|
| `+sterpunt` → TB6612 `VM` | **20 AWG** | rechtstreeks naar **klem/carrier-pad**, niet via de socket |
| `+sterpunt` → buck `IN+` | **22 AWG** | rechtstreeks |
| `+sterpunt` → deler-top (200 kΩ) | **26 AWG** | naar de accu-deler |
| `−sterpunt` → TB6612 **vermogens-GND** (`GND_VM`, `GND_AUX`) | **20 AWG** | **motorgnd apart**, via **klem/carrier-pads** |
| `−sterpunt` → buck `IN−` | **22 AWG** | rechtstreeks |
| `−sterpunt` → GND-rail | **22 AWG** | voeding voor alle signaal-GND's |
| GND-rail → ESP32 `GND` | **22 AWG** | signaalreferentie |
| GND-rail → TB6612 **logica-GND** | **22 AWG** | referentie voor STBY/AIN/PWM |
| GND-rail → sensoren `GND` | **22 AWG** | HC-SR04 ×2, encoderprintjes ×2 |
| GND-rail → 1k/2k-delerbodems | **26 AWG** | onderkant van de zes delers |
| `−sterpunt` → deler-10k | **26 AWG** | naar de accu-deler |

- De **sterpunten zitten achteraan** op het board, vlak bij de buck en de
  accu-deler. Het **−sterpunt** staat op **kolom 27, rij 39** en houdt daarmee
  **≥ 5,5 mm hart-op-hart** afstand tot het M3-gat (kop/ring ≈ 5,5 mm). Gebruik
  WAGO 221 of een goed gesoldeerd koperpunt; zet ze vast zodat
  ze niet kunnen bewegen. De **GND-rail wordt vanaf het −sterpunt gevoed**
  (22 AWG); ESP32 GND, TB6612 logica-GND, sensoren en delerbodems takken daar
  ieder met een eigen draad van af. De motorretour gaat **niet** via deze rail.
- De **zekering zit in `P+`**, direct na de BMS en **ná de XT30**. KCD1 zit
  daarna in de `P+`-lijn. Nooit een zekering in `P−` of in de `BM`-lijn.
- De **XT30** is het **enige pack-connectorpaar** (boxwand/chassis, tussen BMS
  en zekering; pen 1 = `P+`, pen 2 = `P−`). De **male pigtail** is op het
  châssis geankerd; **J1** op het board is de **voedingsingang** (2-pins,
  geschakelde `P+` en `P−`), **geen XT30**. Zie §7.2 en §11.4.
- De **accu-deler** is `+sterpunt ──[200k]──●──[10k]── −sterpunt` (200k =
  **2 × 100k in serie**), met de tap naar **GPIO33**. Met 10 kΩ erbij is de deler
  210 kΩ / 10 kΩ = **21:1**, gelijk aan `BAT_DIVIDER_RATIO 21.0` in `pinout.h`.
  Bij 8,4 V staat er ≈ **0,40 V** op de tap.
- De deler zit **ná KCD1**, zodat hij **0 V** meet als de rover uit staat.
- **Nooit USB én buck tegelijk** op de ESP32. Bij programmeren gaat de JST-XH van
  de buck los.

---

## 5. Signalen — ESP32 is het knooppunt

Alle signaaldraden komen bij de ESP32 samen. De pin-nummers hieronder zijn
**GPIO-nummers**, geen fysieke headerpinnen.

| Module | Verbinding | ESP32 |
|---|---|---|
| **TB6612FNG** | **9 socketpinnen:** `VCC` 3V3 · `STBY` **4** · `AIN1` **5** · `AIN2` **18** · `PWMA` **19** · `BIN1` **21** · `BIN2` **22** · `PWMB` **23** · **logica-GND → GND-rail**. **7 direct gesoldeerd:** `VM` → +sterpunt · `GND_VM` + `GND_AUX` → −sterpunt · `AO1/AO2/BO1/BO2` → motoren. Samen **9 socket + 7 direct = 16**. | 3V3 + 4/5/18/19/21/22/23 + GND |
| **MPU-6050** | `SDA` **16** · `SCL` **17** · `VCC` 3V3 · **Wire1** · **4,7 kΩ pull-ups** naar 3V3 | 16/17 |
| **HC-SR04 voor** | `Trig` **13** · `Echo` → **1k/2k-deler** → **12** | 13/12 |
| **HC-SR04 achter** | `Trig` **2** · `Echo` → **1k/2k-deler** → **15** | 2/15 |
| **Encoder L** | `A` → deler → **14** · `B` → deler → **25** | 14/25 |
| **Encoder R** | `A` → deler → **26** · `B` → deler → **27** | 26/27 |
| **TCRT5000 ×4** | **3-pins digitaal**: `VCC` 3V3 · `GND` · `OUT` **binair** · `L2` **36** · `L1` **39** · `R1` **34** · `R2` **35** · **geen deler** | 36/39/34/35 |
| **Accu-deler** | tap → **GPIO33** (200k/10k) | 33 |
| **Noodstop** | **GPIO0** (BOOT-knop, actief LOW) · `Buzzer` **32** (optioneel) | 0/32 |

De **TB6612-logica-GND** deelt de referentie met de ESP32 via de GND-rail; de
**vermogens-GND's** (`GND_VM`, `GND_AUX`) gaan alleen naar het −sterpunt (zie
§3). De GND-rail wordt
zelf vanaf het **−sterpunt** gevoed (22 AWG), niet vanaf de ESP32. De **MPU-6050**
hangt op **Wire1 (GPIO16/17)** met **4,7 kΩ pull-ups** naar 3V3, zoals in de
pinout-tabel van [`wiring.md`](wiring.md).

De **ADC2-pinnen** (GPIO **25/26/27/14/12/15/2**) gebruiken we alleen
**digitaal**. Alleen de accu op **GPIO33** (ADC1) wordt als **continue
meetwaarde** gebruikt.

De **TCRT5000's** zijn **3-pins digitale modules** en zitten op GPIO
**34/35/36/39** (input-only). De firmware leest die pin met de **ADC
(0/≈4095)** — **binair bruikbaar**; de eigenlijke leeswijze/threshold is
**#18** en vraagt **geen** wijziging in deze documentatie.

### 5.1 Controle tegen `firmware/src/pinout.h`

Steekproef **en** volledige controle: alle gebruikte macro's uit `pinout.h` staan
hieronder met hun waarde. Wijkt dit ooit af, dan is `pinout.h` leidend en moet
dit document mee.

| Macro | Signaal | GPIO |
|---|---|---:|
| `PIN_MOTOR_STBY` | TB6612 `STBY` | **4** |
| `PIN_MOTOR_AIN1` | TB6612 `AIN1` | **5** |
| `PIN_MOTOR_AIN2` | TB6612 `AIN2` | **18** |
| `PIN_MOTOR_PWMA` | TB6612 `PWMA` | **19** |
| `PIN_MOTOR_BIN1` | TB6612 `BIN1` | **21** |
| `PIN_MOTOR_BIN2` | TB6612 `BIN2` | **22** |
| `PIN_MOTOR_PWMB` | TB6612 `PWMB` | **23** |
| `PIN_ENC_LA` | Encoder L `A` | **14** |
| `PIN_ENC_LB` | Encoder L `B` | **25** |
| `PIN_ENC_RA` | Encoder R `A` | **26** |
| `PIN_ENC_RB` | Encoder R `B` | **27** |
| `PIN_US_FRONT_TRIG` | HC-SR04 voor `Trig` | **13** |
| `PIN_US_FRONT_ECHO` | HC-SR04 voor `Echo` | **12** |
| `PIN_US_REAR_TRIG` | HC-SR04 achter `Trig` | **2** |
| `PIN_US_REAR_ECHO` | HC-SR04 achter `Echo` | **15** |
| `PIN_I2C_SDA` | MPU-6050 `SDA` | **16** |
| `PIN_I2C_SCL` | MPU-6050 `SCL` | **17** |
| `PIN_LINE_L2` | TCRT5000 `L2` (linksbuiten) | **36** |
| `PIN_LINE_L1` | TCRT5000 `L1` (linksbinnen) | **39** |
| `PIN_LINE_R1` | TCRT5000 `R1` (rechtsbinnen) | **34** |
| `PIN_LINE_R2` | TCRT5000 `R2` (rechtsbuiten) | **35** |
| `PIN_BAT_VOLTAGE` | Accu-deler tap | **33** |
| `PIN_BUZZER` | Buzzer (optioneel) | **32** |
| `PIN_EMERGENCY_STOP` | Noodstop (BOOT-knop) | **0** |

> **GPIO0 is de BOOT-knop.** Houd hem niet ingedrukt tijdens het opstarten: dan
> gaat de ESP32 in download-modus. GPIO1/GPIO3 (TX0/RX0) worden **niet** gebruikt.

---

<a id="6-delers"></a>
## 6. Delers

Alle delers zitten op het **carrier-board** (de deler-bank en de accu-deler);
er is geen apart 5×7 cm-board nodig. Zie ook
[`wiring.md` §Fysiek aansluiten — voeding](wiring.md#fysiek-aansluiten-voeding).

### 6.1 5V-signalen: 1k/2k (×6)

De HC-SR04-Echo's en de vier encoderkanalen zijn **5V-uitgangen** en mogen niet
direct op de ESP32. Elk signaal krijgt dezelfde deler:

```
5V-signaal ──[1kΩ]──┬──[2kΩ]── GND
                    │
                    └──▶ ESP32-GPIO (max 3,3 V)
```

`Vout = 5 V × 2k / (1k + 2k) = 3,33 V`. Draai de weerstanden **niet** om: met
1k naar GND en 2k in serie wordt het knooppunt ≈1,67 V en ziet de ESP32 geen
betrouwbare puls.

| Deler | Signaal | Van | Naar |
|---|---|---|---|
| 1 | HC-SR04 voor Echo | 5V Echo | **GPIO12** |
| 2 | HC-SR04 achter Echo | 5V Echo | **GPIO15** |
| 3 | Encoder L `A` | 5V A | **GPIO14** |
| 4 | Encoder L `B` | 5V B | **GPIO25** |
| 5 | Encoder R `A` | 5V A | **GPIO26** |
| 6 | Encoder R `B` | 5V B | **GPIO27** |

De zes delers zitten in de **deler-bank** links/voor. De 1k zit in de
signaalleiding, de 2k van het knooppunt naar de **GND-rail**. Soldeer ze vast,
met krimpkous over de solderingen; geen breadboard of losse jumpers op de rover.

<a id="62-accu-200k10k"></a>
### 6.2 Accu: 200k/10k

```
+sterpunt ──[200kΩ]──●──[10kΩ]── −sterpunt
                     │
                     └──▶ GPIO33 (ADC1)
```

- Deze deler heet **200k/10k**: 200 kΩ = **2 × 100 kΩ in serie**, plus 10 kΩ;
  totaal 210 kΩ, ratio **21:1**.
- Bij 8,4 V: tap ≈ **0,40 V**; bij 6,6 V: ≈ **0,31 V**. Ruim onder de 3,3 V.
- De **10k** gaat naar het **−sterpunt** (zoals in de voedingstabel), niet naar de
  signaal-GND-rail. De bovenkant zit **ná KCD1**.
- De accu-deler zit achteraan, vlak bij de sterpunten; de tap is één korte draad
  naar **GPIO33**. Meet de tap na het solderen met de multimeter vóór je de
  ESP32 aansluit.

> **TCRT5000's krijgen géén deler.** De bestelde modules zijn **3-pins
> digitaal** (`VCC`/`GND`/`OUT`). Ze staan op **3V3**, dus `OUT` is een
> **0/1-signaal** van 3,3 V-niveau en gaat **direct op de GPIO**. GPIO34/35/36/39
> zijn input-only en niet 5 V-tolerant; 5 V op deze modules zou de 3,3 V-rail
> via de beschermdiodes omhoog trekken. Zie ook #18: de uitgang slaat praktisch
> binair om.

---

## 7. Off-board

| Onderdeel | Plaats | Montage / bekabeling |
|---|---|---|
| **4× TCRT5000** | **onder de bodemplaat**, array vóór | **3–5 mm boven de vloer**; **15 mm tussen de middelpunten**; L2/L1/R1/R2 van links naar rechts; **3-pins digitaal** (`VCC`/`GND`/`OUT`), 3V3, `OUT` direct op de GPIO (**geen deler**), **JST-XH 3p**; draden met trekontlasting naar het board |
| **2× HC-SR04** | **bracket of rand buiten de Ø165-cirkel**, voor en achter | voor: Trig 13 / Echo → deler → 12; achter: Trig 2 / Echo → deler → 15; VCC **5 V**; kegel vrijhouden; overstek ≤ **25 mm** |
| **2× encoders** | op de motoren (achteras) | **eerst encoderprintje, dan magneet** (Pololu); VCC 5 V; A/B via 1k/2k naar 14/25 (L) en 26/27 (R) |
| **Accupack (2S)** | **in de Romi-accubox, laag op de basis** (tussen de wielen), niet op het carrier-board | **enige XT30** aan de boxwand (tussen BMS en zekering); zekering en KCD1 in `P+` op het châssis; **J1** = board-voedingsingang; houders met klittenband/tie-wrap in de box; cellen niet solderen; **ribben/tussenwand weg** → §7.2 |
| **KCD1** | in de **rand** van het dek / zijpaneel, **buiten de Ø165-cirkel** | paneelmontage, 4,8 mm spades + isolatiehulzen; alleen `P+` onderbreken |

- De **TCRT5000's hangen onder de bodemplaat**, niet op het dek: op 3–5 mm boven
  de vloer zien ze de lijn, op het dek zien ze niets. Houd **15 mm tussen de
  middelpunten** aan.
- De **HC-SR04's** zitten op een **bracket of rand buiten de Ø165 mm-cirkel**
  van de Romi. De voorkant heeft geen Romi-bracket (gotcha 14 in
  [`wiring.md`](wiring.md)): maak een bracket of een randje aan het dek, met een
  overstek van **maximaal ≈25 mm**. Houd de kegelbreedte vrij van standoffs en
  draden.
- **KCD1** zit in de rand of het zijpaneel, **buiten de Ø165 mm-cirkel** en
  bereikbaar zonder het dek te lossen. Label de schakelaar met **AAN/UIT** en
  houd de `P+`-zijde kort.
- De **encoders** zitten aan de motorzijde. De signaaldraden gaan via de
  **deler-bank** naar de ESP32; de motordraden blijven aan de andere kant van
  het board.
- Het **accupack** ligt **in de Romi-accubox**, laag op de basis voor een lager
  zwaartepunt. Het is servicebaar via de XT30-connector en zit niet vast aan het
  carrier-board. Zie §7.2 voor de ombouw van de box.

### 7.1 Kabelroutes

- **Motordraden** (TB6612 `AO1/AO2/BO1/BO2` → motoren) lopen langs de
  **zijkanten/achterkant**, gescheiden van de signaaldraden. Kruis een
  signaaldraad zo nodig haaks; nooit parallel over een lange afstand.
- **Signaaldraden** (encoder A/B, Echo's, TCRT, I²C) lopen gebundeld naar de
  ESP32. Houd ze uit de buurt van de motordraden en de buck-spoel.
- **Voedingsdraden** van de sterpunten naar buck/TB6612 zijn kort en dik; de
  5V- en 3V3-aftakkingen zijn dunner.
- Elke kabel heeft **trekontlasting** binnen enkele centimeters van de soldering
  (tie-wrap, P-clip of kabelbinder op een vast punt). De connector of soldering
  mag nooit als trekpunt dienen.
- Houd de **antenne** vrij: geen draden, metalen standoffs of accudelen direct
  boven/naast de antenne.

### 7.2 Accupack in de Romi-accubox (optie A)

Beslissing (2026-12-06): het 2S-accupack gaat in de **Romi-accubox** — laag en
gecentreerd, tussen de wielen. Optie A is gekozen boven **optie B** (pack bovenop
de box) en **optie C** (pack naast de box), omdat A het zwaartepunt laag en
gecentreerd houdt. De box is daar niet leeg voor: de binnenkant wordt **omgebouwd
tot een tray** voor twee losse 18650-houders. Zie **detail A** in
[`images/mounting_layout.svg`](images/mounting_layout.svg).

#### Maten en plaatsing

| | |
|---|---|
| **Box binnenwerk** | **≈ 87 × 50,5 × 16 mm** (lengte × breedte × hoogte); Romi-accubox, oorspronkelijk **6× AA** (4-vaks + 2-vaks) |
| **Eén houder** | `OT2095-B111` single 18650-houder: **≈ 77 × 21 × 19 mm** (lengte × breedte × hoogte) |
| **Twee houders** | **naast elkaar** over de breedte gelegd: **≈ 77 × 42 × 19 mm** (2 × 21 mm breed) |
| **Oriëntatie** | de **77 mm**-lengte van elke houder ligt **mee met de lengte van de box** (87 mm); de twee houders liggen **naast elkaar** in de breedte (42 mm) |
| **Fit lengte** | **77 < 87** ✓ → ≈ 10 mm speling |
| **Fit breedte** | **42 < 50,5** ✓ → ≈ 8,5 mm speling |
| **Fit hoogte** | **19 > 16** → de houders steken **≈ 3 mm boven de rand** uit |
| **Deksel** | **weg**: hij sluit niet meer (cellen Ø18 > AA Ø14,5 én de houders steken uit); **check de vrijloop naar het dek** |
| **Gewicht** | **≈ 120 g** (*schatting*) incl. cellen en BMS; laag en centraal → gunstig voor de stabiliteit |
| **Positie** | **laag op de basis, tussen de wielen**, niet op het carrier-board |

- De **buitenwand van de box blijft staan**; die vormt de **tray** die de twee
  houders op hun plek houdt.
- De **deksel gaat eraf**: de houders (19 mm) steken ≈ 3 mm boven de 16 mm hoge
  rand uit. **Controleer de vrijloop naar het dek** vóór de definitieve montage —
  minstens die 3 mm plus marge voor draden, tie-wraps en het schuimpad. Dek de
  cellen niet af met metaal of kabelbundels.
- De **antenne** blijft vrij: geen accudeel of draad boven/naast de antenne.
- **Bestaande box-draden/contacten:** controleer op de **fysieke box** of er nog
  draden of een terminal aan de binnenkant zitten (sommige AA-boxen hebben een
  uitgang). Verwijder die volledig of isoleer ze met tape/krimpkous; er blijft
  geen los draaduiteinde of contact in de tray achter.

#### Materiaal verwijderen (destructief, onherroepelijk)

> **Dit is definitief.** Doe dit **buiten** (plastic spanen), met de **cellen uit
> de houders** en de box **los van de rover**. Plastic is niet-geleidend; werk de
> randen daarna glad zodat er geen scherpe kanten achterblijven.

1. **Tussenwand 4/2-vaks wegknippen** — de wand tussen het 4-vaks- en het
   2-vaks-deel, vlak met de vloer, geen richel.
2. **Celwiegen/ribben op de bodem** vlak afsnijden.
3. **AA-contacten verwijderen** en de **opstaande contactgleufjes** vlak
   afsnijden/schuren.
4. **Buitenwand laten staan** → dat is de tray.
5. **Vlakschuren** en de spanen verwijderen.

**Gereedschap:** **zijkniptang** + **hobby-/stanleymes**, daarna **vlakschuren**
(schuurpapier of schuurbalk). Werk buiten, bij voorkeur met werkhandschoenen en
een bril.

#### Bevestiging en details

- **Klittenband + tie-wrap** om de twee houders; **schuim-/rubberpad** op de
  bodem en tegen de wanden tegen rammelen.
- **BMS** (`OT3681`) **naast de houders in de box**; draden via een **klein gat**
  of **over de rand** naar het carrier-board.
- **XT30 — het enige pack-connectorpaar:** de **female (bus)** zit in de
  **boxwand** (in detail A **binnen de buitenwand** getekend), in `P+`
  **tussen BMS en zekering**; pen 1 = `P+`, pen 2 = `P−`. De **male** zit op een
  **korte XT30-pigtail** (≈10–15 cm, 20 AWG) die op het **châssis** is geankerd.
  Het pack blijft **uitneembaar** en de cellen worden **extern** geladen met de
  lader (`OT6229`), nooit via de BMS. **Het board heeft geen eigen XT30: J1 is
  de board-voedingsingang** (2-pins, geschakelde `P+` en `P−`). Zie §11.4.
- **20 AWG** van de box (`P−`) via de **XT30-pigtail** en **J1 pen 2** naar het
  **−sterpunt** is kort → lage spanningsval. De **motorgnd van de TB6612 blijft
  een aparte 20 AWG-ader** naar hetzelfde −sterpunt; hij loopt niet via de
  accubox of de GND-rail. Zie
  [`wiring.md` §Fysiek aansluiten — voeding](wiring.md#fysiek-aansluiten-voeding)
  en §4.
- De **zekering (5 A traag)** en **KCD1** zitten in `P+` **ná de BMS** en **ná
  de XT30**, op het **châssis**; de **geschakelde `P+`** gaat daarna via **J1
  pen 1** naar het board. Zo blijven de XT30-pigtail, zekering en KCD1 aan de
  châssiszijde en steekt alleen de korte **J1-kabel** de kabel-gap over.
- De **batterij-deler** tikt af **ná KCD1**; hij zit op het carrier-board, niet
  in de box.
- Onderdelen: `OT2095-B111` (houders), `OT3681` (BMS), XT30, 20 AWG en de
  zekering — zie [`bom.md` §Voeding & bekabeling](bom.md#voeding-bekabeling).

#### Veiligheid

- **Cellen zijn onbeschermd** (INR18650-35E, 8 A): nooit kortsluiten, nooit
  verkeerd om, nooit mixen. De **2S BMS is verplicht**.
- **Open cellen, geen deksel:** isoleer **BMS, draden en pack-contacten** met
  tape of krimpkous; er liggen **geen losse metalen delen** (schroefjes,
  veertjes, restanten AA-contact) in de box. Een **beschadigde of gezwollen cel**
  gebruik je niet: apart en droog bewaren (en afvoeren), niet in het pack.
- **Nooit direct aan een 18650 solderen**; gebruik de houdercontacten en haal de
  cellen eruit vóór het knippen/solderen.
- **`BM` exact tussen de cellen** (balanceerpunt) — verkeerd aansluiten
  beschadigt de BMS.
- **Eerst meten, dan aansluiten:** pack los, zekering eruit, controleren op
  kortsluiting; daarna pas spanning erop (zie §10.3).

---

## 8. Board op de Romi

- **4× M3-standoff** in de hoekgaten van het board, met **nylon spacers** tussen
  board en chassis. Gebruik eventueel **1–2 extra middensteunen** onder het board
  tegen doorbuigen; zet die niet onder de antenne of onder een connector.
- De **sockets** voegen **≈8,5 mm** hoogte toe (plus de module zelf). Controleer
  vóór het vastzetten dat het dek vrijloopt boven de hoogste module, dat de
  **antenne** vrij blijft en dat de **USB-connector** en **KCD1** bereikbaar
  blijven. Zie §2.1.
- De bordgaten zijn ≈ **1 mm**; voor **M3** boor je **3,2 mm**. Concreet
  boorpatroon: **kolom 2 en 29, rij 3 en 40** (kolommen van links naar rechts,
  rijen van voor naar achter). Boor alleen die vier gaten op. Controleer vóór
  het boren dat er geen koperbaan of soldeereiland binnen ≈1,6 mm van het
  hart ligt en dat de **2,54 mm**-rastermaat (pad-/gatafstand) klopt; verschuif
  zo nodig één kolom of rij. Het achterste linkse gat (**kolom 2, rij 40**)
  blijft vrij: de buck-zone begint op **kolom 4** en loopt tot **kolom 12**.
- Draai de M3-bouten **vast maar niet door**: de perfboard-print mag niet
  barsten en de nylon spacer mag niet platgedrukt worden.
- Het board ligt **gecentreerd** op de Romi (Ø165 mm), met de lengte-as
  voor↔achter. De wielen, caster en motorbeugels blijven vrij.
- Gebruik **nylon ringetjes** of isolerende spacers waar een bout door een
  koperbaan zou kunnen gaan. Geen metalen standoff direct op een rail.
- De **antenne** steekt over de linker rand en blijft vrij van het chassis en de
  accu. Dek de antenne niet af met metaal of kabelbundels.
- De **USB-connector** blijft bereikbaar via de rand of een uitsparing; hij is
  alleen voor programmeren en mag tijdens het rijden los zijn.
- Het board is **geen dragend deel**: oefen geen kracht uit op de print en gebruik
  de kabels niet als trekontlasting.

---

## 9. Regels en veiligheid

1. **Sockets gesoldeerd; signaalpinnen plugbaar.** De female headers zitten vast
   op het board; de signaalpinnen prikken we erin. De **7 voedings-/motorspinnen
   van de TB6612** (`VM`, `GND_VM`, `GND_AUX`, `AO1`, `AO2`, `BO1`, `BO2`)
   **zijn direct gesoldeerd**; samen met de 9 socketpinnen is dat
   **9 + 7 = 16** (zie §2.1). Geen breadboard, geen losse
   jumperwires en geen Dupont-stekkertjes op de rijdende rover. Trillingen geven
   contactweerstand → rare ADC-waarden, wegvallende encoderpulsen en valse
   noodstops. Zie §2.1 voor de socket-methode en de hoogte/vrijloop.
2. **Krimpkous + trekontlasting** over elke soldering. Gebruik JST-XH of een
   andere vergrendelde connector voor wat los moet kunnen (buck-uitgang, deler).
3. **Motordraden gescheiden** van signaaldraden; motor-GND apart naar het
   −sterpunt.
4. **Zekering in `P+`** (5 A traag), direct na de BMS. Nooit overbruggen.
5. **Nooit USB én buck tegelijk** op de ESP32; buck los bij programmeren.
6. **Geen ompoolbeveiliging:** controleer `IN+`/`IN−` en de XT30-polariteit twee
   keer vóór het inschakelen.
7. **Geen 18650 solderen** en geen cellen mixen; gebruik de houdercontacten.
8. **Noodstop blijft bereikbaar:** GPIO0 = BOOT-knop, actief LOW. Houd hem niet
   ingedrukt tijdens het opstarten (download-modus).
9. **Antenne vrij** en **geen metaal** op de print of onder de antenne.
10. **Eerst meten, dan aansluiten:** bouw zonder accu/ESP, controleer op
    kortsluiting en pas daarna spanning erop.

---

<a id="10-montagevolgorde-en-controle"></a>
## 10. Montagevolgorde en controle

### 10.1 Volgorde

1. **Dry-fit:** board op de Romi leggen, zones uitleggen, controleren dat de
   antenne, USB, wielen en caster vrij blijven.
2. **Standoffs:** 4× M3 met nylon spacers; middensteun(en) plaatsen.
3. **Sockets en modules:** female headers op maat solderen (2×15, **9
   TB6612-signaalcontacten in het 2×8-raster**, 1×8, 4×2 = **55 contacten**) en
   **pin 1** markeren (ESP32: **`VIN`-kant**; antenne-richting eerst verifiëren;
   overige modules volgens de **moduleopdruk**). De **7 TB6612-soldeerpads**
   (`VM`, `GND_VM`, `GND_AUX`, `AO1`, `AO2`, `BO1`, `BO2`) direct solderen;
   samen met de 9 socketpinnen is dat **9 + 7 = 16**. Off-board modules
   voorbereiden met **JST-XH/randconnectoren** (TCRT: **3p**). Modules pas
   insteken na de continuïteitscontrole (stap 8). Nog geen voeding aansluiten.
4. **Rails en sterpunten:** 5V/3V3/GND-rails, +/−sterpunten en motorgnd leggen.
5. **Delers:** 6× 1k/2k en de accu-deler solderen; doormeten zonder ESP.
6. **Signaalbekabeling:** encoder A/B, Echo's, Trig, I²C, TCRT en batterijtap.
7. **Off-board:** TCRT-array, sonars, encoders, accupack in de accubox
   (ribben/tussenwand verwijderd, §7.2) en KCD1 monteren.
8. **Continuïteit en isolatie:** geen kortsluiting, alle GND's verbonden,
   motorgnd apart van signaal-GND. Meet ook de **drie GND-pinnen van de
   TB6612** (logica-GND tegen `GND_VM` en `GND_AUX`); zijn ze intern
   doorverbonden, dan is scheiding op het bord niet mogelijk.
9. **Eerste power-on:** zonder USB, met de wielen vrij; **5V-rail (buck) meten
   vóór de ESP-aansluiting**, daarna **3V3 meten bij de eerste power-on**.
10. **Sensorcheck:** sonars, encoders, TCRT en accu-deler controleren; pas daarna
    de rijtest.

### 10.2 Checklist

- [ ] Board 30 × 42 met de lengte-as voor↔achter op de Romi.
- [ ] 4× M3-gaten (kolom 2/29, rij 3/40) op **3,2 mm** geboord; pad-/gatafstand
      (2,54 mm-raster) gecontroleerd. Het gat op **kolom 2, rij 40** valt buiten
      de buck-zone (kolom **4–12**).
- [ ] ESP32 midden/links; antenne over de linker rand; USB richting de rechterrand
      en bereikbaar.
- [ ] TB6612 bij de motorzijde; MPU-6050 centraal; buck en sterpunten achteraan.
- [ ] 5V-rail, 3V3-rail en GND-rail apart; TB6612-logica-GND op de GND-rail,
      vermogens-GND (`GND_VM`, `GND_AUX`) apart naar −sterpunt.
- [ ] `+sterpunt` → TB6612 `VM` (20 AWG), buck `IN+` (22), deler-top (26).
- [ ] `−sterpunt` → TB6612 **vermogens-GND** (`GND_VM`, `GND_AUX`; 20), buck
      `IN−` (22), GND-rail (22); GND-rail → ESP GND/TB6612 logica-GND/sensoren
      GND (22) en delerbodems (26); deler-10k (26).
- [ ] Continuïteit van de **drie GND-pinnen van de TB6612** gemeten (logica-GND
      tegen `GND_VM` en `GND_AUX`); bij **0 Ω** geldt de fallback onderaan deze
      checklist.
- [ ] Alle pin-nummers gecontroleerd tegen `firmware/src/pinout.h`.
- [ ] 6× 1k/2k-deler (US ×2 + encoder A/B ×4) en accu-deler 200k/10k.
- [ ] TCRT5000's onder de bodemplaat, 3–5 mm boven de vloer.
- [ ] HC-SR04's aan de voor-/achterrand; encoders op de motoren.
- [ ] Accupack in de Romi-accubox op de basis (2 houders naast elkaar,
      ribben/tussenwand weg, **enige XT30** tussen BMS en zekering, BMS,
      tie-wrap); deksel weg, ≈ 3 mm boven de rand, vrijloop naar het dek
      gecontroleerd. **J1** = board-voedingsingang; KCD1 in de rand.
- [ ] Sockets gesoldeerd, signaalpinnen plugbaar, TB6612-voedings-/motorspinnen
      direct gesoldeerd; krimpkous en trekontlasting; geen losse
      jumpers/breadboard.
- [ ] On-board sockets 2,54 mm op maat gesoldeerd: **55 socketcontacten**
      (**2×15, 9 TB6612-socketcontacten in het 2×8-raster, 1×8, 4×2**); de
      **7 TB6612-voedings-/motorposities** (`VM`, `GND_VM`, `GND_AUX`, `AO1`,
      `AO2`, `BO1`, `BO2`) zijn **soldeerpads** (**9 socket + 7 direct = 16**;
      62 modulepinnen totaal). Off-board modules via **JST-XH/randconnector**
      (TCRT: **JST-XH 3p**), niet via een 2,54-socket.
- [ ] **Pin 1** gemarkeerd (ESP32: **`VIN`-kant**, antenne-richting vóór
      solderen geverifieerd; overige modules volgens de modulemarkering);
      modules pas na de meetcontrole ingestoken.
- [ ] ESP32-footprint **nominaal** aangehouden (30-pins, ≈48,5 × 25,4 mm,
      rijafstand ≈22,86 mm) en op het eigen bord **nagemeten/gecorrigeerd**.
- [ ] TB6612 `VM` + de twee vermogens-GND's (`GND_VM`, `GND_AUX`) via een
      **aparte klem/carrier-pads** en `AO1/AO2/BO1/BO2` via **pads**; die 7
      pinnen gaan **niet** via de 2,54-socket.
- [ ] Hoogte: ≈8,5 mm socket + module; vrijloop boven de hoogste module,
      antenne en USB-connector vrij.
- [ ] Motordraden gescheiden van signaaldraden.
- [ ] Antenne vrij; geen metalen standoff op een rail.
- [ ] Geen kortsluiting `+`/`−`; 5V-rail (buck) gemeten vóór de ESP-aansluiting
      en 3V3 gemeten bij de eerste power-on.

> **Drie GND-pinnen.** Meet de continuïteit (logica-GND tegen `GND_VM` en
> `GND_AUX`) en volg de fallback in §[3](#3-board-rails). De logica-GND hoort
> bij de **9 socketcontacten**; de twee vermogens-GND's zijn twee van de **7
> directe soldeerposities**. Zie
> §[10.3](#103-metingen-zonder-esp-aangesloten) voor de meetwaarden.

<a id="103-metingen-zonder-esp-aangesloten"></a>
### 10.3 Metingen (zonder ESP aangesloten)

| Meting | Verwacht |
|---|---|
| `+sterpunt` – `−sterpunt` (KCD1 aan) | **6,6–8,4 V** (vol ≈8,4 V) |
| Buck `OUT+` – `OUT−` | **5,0 V** ±0,1 V |
| Accu-deler-tap – `−sterpunt` | **≈0,40 V** bij 8,4 V (≈0,31 V bij 6,6 V) |
| GND-rail – ESP GND – TB6612 **logica-GND** – buck `OUT−` | **0 Ω** |
| −sterpunt – TB6612 **vermogens-GND** (`GND_VM`, `GND_AUX`) | **0 Ω** (aparte 20 AWG) |
| Motorgnd – GND-rail | **0 Ω via het sterpunt**, maar **aparte aders** |
| TB6612 logica-GND – `GND_VM` / `GND_AUX` | **0 Ω of ∞ Ω**; **0 Ω = intern doorverbonden → scheiding op het bord niet mogelijk** |
| `+sterpunt` – `−sterpunt` in ohms | **geen 0 Ω** (nooit een directe kortsluiting) |
| 5V-rail – 3V3-rail | **geen 0 Ω** |

> **3V3 bestaat pas ná power-on.** Meet de 5V-rail (buck) daarom **vóór** je de
> ESP32 aansluit, en meet 3V3 pas bij de **eerste power-on** (ESP gevoed via USB
> of buck). De 3V3-pin is een uitgang van de ESP32-regelaar, geen bron op zich.

---

<a id="11-modulaire-stapelmontage"></a>
## 11. Modulaire stapelmontage

Beslissing (2026-12-06): het carrier-board wordt **modulair** van het châssis,
als een **gestapelde module**. Het board is één geheel (ESP32 · TB6612 ·
MPU-6050 · buck · delers) dat met een **quick-release** van de Romi gaat. Zo is
de module te servicen zonder de bedrading op het châssis los te nemen en komt
het board steeds op **exact dezelfde plek** terug. Het bijbehorende zijaanzicht
en het connector-plan staan in
[`images/mounting_stack.svg`](images/mounting_stack.svg). Dit vervangt §8
(«Board op de Romi») niet: §8 beschrijft het bord zelf, deze sectie de
**stapeling** en de **aansluitingen aan de rand**.

### 11.1 De drie niveaus

| Niveau | Wat | Bevestiging |
|---|---|---|
| **Niveau 2** — carrier-module | carrier-board met ESP32 · TB6612 · MPU-6050 · buck · delers | **lange standoffs ≥ ~25–35 mm** boven de **encoder-as**, 4 (of 6) stuks + **2 uitlijnpinnen** + **thumbscrews** |
| **Niveau 1** — accupack | 2× 18650 + BMS | **op het châssis**, laag & centraal; **enige XT30 uitneembaar**; board-voeding via **J1** |
| **Niveau 0** — Romi-basis | motoren + **encoders op de achteras** | vast |
| tussen 1 en 2 | **kabel-gap** = connectors + trekontlasting | board-rand **J1 + J3…J7** (J2 = KCD1 op het châssis) |

- **Niveau 0** is de Romi-basis: de motoren en de encoders op de **achteras**
  zitten vast en worden niet gedemonteerd. De **encoder-as** is het
  referentievlak: het board moet daar **≥ ~25–35 mm boven** liggen, zodat de
  encoderprintjes, de magneet en de motordraden vrij blijven. Het
  **hoogtebudget** staat in §11.6.
- **Niveau 1** is het accupack in de Romi-accubox, **laag en centraal op het
  châssis** (zie §7.2). Het pack blijft via de **XT30** losneembaar.
- **Niveau 2** is de carrier-module. Die staat op **lange standoffs** (4, of 6
  voor extra steun) en wordt met **2 uitlijnpinnen** en **2 thumbscrews**
  geborgd.
- **Tussen 1 en 2** zit de **kabel-gap**: alle kabels van het board naar de
  off-board modules lopen hier met **connectors en trekontlasting**. Zo draagt
  geen enkele kabel het board en kan de module omhoog zonder gesoldeer.

### 11.2 Mechanische quick-release

- **2 vaste uitlijnpinnen** wijzen naar boven en vallen in **2 passing-gaten**
  in het board. Daarmee landt het board **altijd op exact dezelfde plek** — dat
  is nodig voor de **IMU-assen (#13)**: een verschoven board verandert de
  oriëntatie van de MPU-6050 en dus de regellus.
- **2 thumbscrews** (of **keyhole-slots**) borgen het board. Ze zijn met de hand
  los en vast te draaien: **tool-less** wisselen, geen schroevendraaier nodig
  langs de baan.
- De **standoffs** dragen het gewicht; de **uitlijnpinnen** bepalen de positie en
  de **thumbscrews** klemmen het board. Draai de thumbscrews **vast maar niet
  door**: de perfboard-print mag niet barsten.
- De pinnen en thumbscrews zitten **buiten de antennebaan** en buiten de
  connector-rand, zodat ze geen signaal of kabel raken. Zie §8 voor de
  M3-gaten en de vrije zones.

### 11.3 Accupack-borging (gedegen, geen lijm)

**Voorkeur — Romi-box als tray + borgstrip:**

- **Ribben/tussenwand eruit** (optie A, §7.2); de **buitenwand = tray**.
- **Borgstrip** (3 mm acryl/MDF, **60 × 20 mm**) over de twee houders, aan beide
  uiteinden vast in de boxwand (2× M2,5/M3 zelftappend of in gelijmde
  moertjes) → **trillingsvast**.
- **Cellen blijven verticaal uitneembaar**: de strip klemt de **houders**, niet
  de cellen. Je kunt de cellen er dus recht omhoog uit nemen zonder de strip of
  de box te lossen.
- **BMS** naast de houders (tape + tie-wrap); **XT30 — het enige paar —** in de
  **boxwand** (tussen BMS en zekering) en blijft **uitneembaar**; **schuimrand**
  tegen rammelen. Het board krijgt zijn voeding via **J1**, niet via een eigen
  XT30 (zie §11.4).
- De **borgstrip** is geen elektrisch deel: hij raakt geen celcontact en geen
  draad. Isoleer BMS en pack-contacten zoals in §7.2.

**Alternatief — eigen dragertje:** 3 mm acryl/MDF **≈ 90 × 55 mm**, met 4× M3
op de Romi-gaten en **2 L-klemmetjes** aan de korte zijden. Ook hier blijven de
cellen verticaal uitneembaar en blijft de XT30 losneembaar.

### 11.4 Connector-plan — board-rand (J-reeks) en begrenzing

De **J-reeks is de off-board I/O op de boardrand**. De kabels worden **op het
board én op het châssis** geankerd, met **speling** tussen beide ankerpunten.
**JST-XH = signalen** (gepolariseerd + klik), **XT30 = het enige
pack-vermogen** (chassis), **J1 = board-voedingsingang** met een **2-pins
schroefklem** (geschikt voor de packstroom). **Geen losse Dupont-stekkers op de
rover.**

#### Board-intern — geen J-connector

Deze netten blijven **op het board** en gaan **niet** via J1…Jn:

| Net | Waar |
|---|---|
| **`P+`, `P−`, +sterpunt, −sterpunt** | op het board (WAGO 221 of gesoldeerd koperpunt) |
| **Buck `IN+`/`IN−` en `OUT+`/`OUT−`** | op het board; 5V-rail naar ESP en sensoren |
| **TB6612 `VM`, `GND_VM`, `GND_AUX`** | op het board via klem/carrier-pads; niet via een J-connector |
| **200k/10k accu-deler → GPIO33** | op het board (deler-bank); de tap is een korte boarddraad |
| **1k/2k-delerbank** (Echo's, encoder A/B) | op het board; de connector ziet dus **5 V**, de deler maakt er 3,3 V van |
| **3V3-, 5V- en GND-rails** | op het board |

De **motoren** en **off-board modules** zijn de uitzondering: die gaan via de
J-reeks. `AO1/AO2/BO1/BO2` van de TB6612 gaan via **J3** naar de motoren; de
board-interne `VM`/`GND_VM`/`GND_AUX` blijven op het board.

#### J-reeks — board-rand + J2 (chassis-side)

| Ref | Plaats | Interface | Connector | Pinnen | Signalen |
|---|---|---|---|---:|---|
| **J1** | board-rand | **voeding in** (van pack, ná KCD1) | **2-pins schroefklem** (of 2-pins high-current connector) | 2 | geschakelde `P+`, `P−` |
| **J2** | **chassis** (niet op board) | **KCD1** hoofdschakelaar in `P+` | **KCD1 2-pins**, 4,8 mm spades | 2 | `P+` in/uit (alleen `P+`) |
| **J3** | board-rand | motoren ×2 | **4-pins schroefklem** (of 4-pins high-current connector) | 4 | `AO1`, `AO2`, `BO1`, `BO2` |
| **J4** | board-rand | encoders ×2 | **8-pins JST-XH** (of 2× 4-pins) | 8 | per encoder: `VCC` 5 V, `A` 5 V, `B` 5 V, `GND` |
| **J5** | board-rand | sonars ×2 | **8-pins JST-XH** (of 2× 4-pins) | 8 | per sonar: `VCC` 5 V, `Trig` 3,3 V, `Echo` 5 V, `GND` |
| **J6** | board-rand | TCRT5000 ×4 | **12-pins JST-XH** (of 4× 3-pins) | 12 | per module: `VCC` 3V3, `OUT` 3,3 V, `GND` |
| **J7** | board-rand | externe noodstop (#16) | **2-pins JST-XH** | 2 | `GPIO0` (actief LOW, **NO-contact**), `GND` |

**Telling:** de board-rand heeft **6 connectoren, 36 pinnen**: J1 + J3 + J4 +
J5 + J6 + J7 = 2 + 4 + 8 + 8 + 12 + 2 = **36**. **J2 telt niet mee**: dat is de
KCD1 op het **châssis**, geen boardconnector. Tel je J2 toch mee, dan kom je
onterecht op 7 connectoren/38 pinnen.

#### Pack- en châssiszijde — geen boardconnector

| Ref | Plaats | Interface | Connector | Pinnen |
|---|---|---|---|---:|
| **XT30** | boxwand/chassis | **enige pack-connector**, tussen BMS en zekering | **XT30 2-pins** (female pack, male pigtail) | 2 |
| **F1** | chassis | zekering **5 A traag** in `P+` | inline 5×20 mm | 2 |

**J2 (KCD1)** staat in de J-reeks-tabel hierboven expliciet als **chassis-side**
en telt niet mee voor de board-rand.

- **J1 is de board-voedingsingang, geen XT30.** De **enige XT30** is het
  pack-paar in de **boxwand**, **tussen BMS en zekering** (pen 1 = `P+`, pen 2 =
  `P−`). De male pigtail, de zekering en KCD1 blijven aan de **châssiszijde**.
- **Keten:** pack → **XT30** (enige paar, boxwand) → **korte XT30-pigtail** →
  zekering → KCD1 (chassis) → **J1** (board). De XT30-pigtail en de
  zekering/KCD1 blijven aan de **châssiszijde**.
- **Welke draden de kabel-gap oversteken:** alleen de **geschakelde `P+`** (van
  KCD1 naar J1 pen 1) en **`P−`** (van BMS/XT30 pen 2 naar J1 pen 2). Meer niet:
  de XT30-pigtail, zekering en KCD1 zakken niet mee omhoog.
- **J4/J5 voeren 5 V-signalen.** De **1k/2k-delers** voor encoder A/B en de
  HC-SR04-Echo's zitten **op het board** (§6.1); de connector ziet dus de
  **5 V**-uitgang van de encoder/sonar, en de deler maakt daar **3,3 V** van
  naar de GPIO. De **TCRT5000's** zijn **3-pins digitaal** op 3V3, `OUT` direct
  op de GPIO, **geen deler**.
- **J7 (externe noodstop #16)** is **actief LOW op GPIO0**, met een
  **NO-contact** (in rust open). **GPIO0 is een strapping-pin:** staat hij bij
  het opstarten **laag**, dan gaat de ESP32 in **download-modus**. De
  noodstop-lus mag bij **boot/power-up dus niet ingedrukt of laag** zijn; houd
  hem open/hoog en druk pas daarna in. Zie
  [`wiring.md`](wiring.md) (GPIO0/BOOT) en §5.1.
- **Trekontlasting** op het board én op het châssis, met speling ertussen:
  een connector of soldering mag **nooit** als trekpunt dienen. Bundel de kabels
  met tie-wraps/P-clips en houd ze uit de buurt van de motordraden en de
  antenne.
- **Optionele buzzer (GPIO32)** valt buiten dit plan; die krijgt zo nodig een
  eigen J-nummer. Nieuwe off-board interfaces worden **niet** zonder meer in
  J1…J7 gepropt.

### 11.5 Montagevolgorde (quick-release)

1. **Niveau 0 controleren:** motoren en encoders vast; encoder-as vrij.
2. **Niveau 1 plaatsen:** accupack in de tray, borgstrip monteren, BMS en de
   **enige XT30-pigtail** aansluiten; cellen er pas in na de bedradingscontrole.
3. **Uitlijnpinnen en standoffs** op het châssis monteren; hoogte afstellen op
   **≥ ~25–35 mm boven de encoder-as** (zie §11.6).
4. **Niveau 2 laten zakken:** board over de uitlijnpinnen, **J1 + J3…J7**
   aansluiten met voldoende speling (J2/KCD1 blijft op het châssis), daarna de
   **thumbscrews** vastdraaien.
5. **Controleren:** board zit op dezelfde plek (IMU-assen #13), antenne vrij,
   geen kabel op trek, cellen uitneembaar en XT30 losneembaar.

### 11.6 Hoogtebudget (nominaal — meet na)

Het board moet **≥ ~25–35 mm boven de encoder-as** liggen. Dat is geen los getal:
het volgt uit de stapel. De waarden hieronder zijn **nominaal**; meet ze op de
eigen rover na en corrigeer de standofflengte.

| Hoogte (van → naar) | Nominaal | Toelichting |
|---|---:|---|
| **Encoder-as → bovenkant Romi-chassis (dek)** | **0 mm** (referentievlak) | De as is hier als 0 genomen. Ligt de as lager t.o.v. het chassis, dan wordt de marge groter; meet na. |
| **Chassis/dek → pack-top** | **≈ 22 mm** | Box 16 mm + houders ≈3 mm boven de rand + BMS/draden/schuim ≈3 mm (§7.2). |
| **Pack-top → board-onderkant (vrijloop)** | **≈ 10 mm** nominaal, **min. 8 mm** | Ruimte voor de J1…J7-connectors, kabelbochten en tie-wraps; **meet na**. |
| **Board-onderkant → encoder-as (totaal)** | **≈ 32 mm** | 0 + 22 + 10 = 32 mm; valt binnen **≥ ~25–35 mm**. |
| **Board-onderkant → board-top** | **≈ 1,6 mm** | Perfboard. |
| **Board-top → hoogste module** | **≈ 8,5 mm socket + module** | ESP32/buck; plus ≈5 mm vrije ruimte vóór het dek (§2.1). |

De **vrijloop tussen pack-top en board-onderkant** is de regelbare marge: kies de
standoffs zo dat die **≥ 8 mm** blijft en het totaal **≥ ~25–35 mm** haalt. Meet
de vrijloop na met een staal- of schuifmaat; de getallen hierboven zijn
**nominaal**.

---

## 12. Zie ook

- Voedingspad, kabeldiktes, koppelstukken en meetcontroles:
  [`wiring.md` §Fysiek aansluiten — voeding](wiring.md#fysiek-aansluiten-voeding)
- Pinout-kaart en WebSocket-protocol: [`pinout_reference.md`](pinout_reference.md)
- Bordopdruk (`VIN` vs `VN`, USB-zijde): [`esp32_header_labels.md`](esp32_header_labels.md)
- Bouwvolgorde en testpunten: [`build.md`](build.md)
- Onderdelen en bestelstatus: [`bom.md`](bom.md) ·
  [`bom.md` §Voeding & bekabeling](bom.md#voeding-bekabeling)
- Encoder-montage (bord eerst, dan magneet): [`wiring.md`](wiring.md)
- TCRT5000-montage en MPU-oriëntatie: [`wiring.md`](wiring.md)
