# 🧾 Bestellijst (BOM) — mini

Alles wat je nodig hebt om de rover te bouwen, met leverancier, link en prijs.
Ruwe data: [`bom.csv`](bom.csv). Peildatum: **5 dec 2026**; header-prijzen
gecontroleerd op **6 dec 2026**. Prijzen in € **incl. btw**, **excl.
verzendkosten**.

> **Let op:** dit is de lijst met wat we *daadwerkelijk gebruiken*. Onderaan staat
> wat we hebben geprobeerd en **niet** gebruiken, met de reden — zodat je die
> valkuilen overslaat.
>
> 💰 **Goedkopere variant voor verkoop/bouwpakketten:** zie
> [`bom-cheap.md`](bom-cheap.md).

---

## 🚗 Op de rover

| Onderdeel | Aantal | Leverancier | Prijs | Toelichting |
|---|---:|---|---:|---|
| [ESP32 DevKitC V1 (USB-C, WROOM 4 Mb)](https://otronic.nl/en/esp32-usb-c-wroom-4mb-devkit-v1-board-with-wifi-bluetooth-and-dual-core-processor) | 1 | OTRONIC | €8,99 | Headers voorgsoldeerd; **past niet in een breadboard** |
| [TB6612FNG motor driver](https://otronic.nl/en/motor-driver-module-tb6612fng-voor-arduino) | 1 | OTRONIC | €3,30 | Headers zelf solderen |
| [HC-SR04 ultrasoon](https://otronic.nl/en/hc-sr04-ultrasonic-distance-sensor) | 2 | OTRONIC | €5,78 | Voor + achter; Echo via **1k/2k-deler** |
| [MPU-6050 IMU](https://otronic.nl/en/acceleration-accelerometer-and-gyroscope-i2c-mpu-6050) | 1 | OTRONIC | €3,75 | I²C op **Wire1** (GPIO16/17) |
| [TCRT5000 1-kanaals IR-module](https://otronic.nl/en/tcrt5000-1-channel-ir-infrared-sensor-module-for-line-tracking) | 4 | OTRONIC | €5,60 | **1×3 digitaal** (`VCC`/`GND`/`OUT`), **op 3V3 voeden**; `OUT` direct op de GPIO, geen deler (GPIO34–39 zijn niet 5 V-tolerant) |
| [Samsung INR18650-35E 3400 mAh 8 A](https://otronic.nl/en/samsung-18650-rechargeable-battery-3-6v-3400mah-8a) | 2 | OTRONIC | €22,00 | **Onbeschermd** (8 A) → **2S BMS verplicht** |
| [18650 single houder (OT2095-B111)](https://otronic.nl/en/18650-single-battery-holder) | 2 | OTRONIC | €2,00 | Met contacten; 2 losse (de dubbele houder is parallel) |
| [Tuimelschakelaar KCD1 ON/OFF (OT3785)](https://otronic.nl/en/toggle-switch-rocker-switch-on-off-kcd1-6a-250.html) | 1 | OTRONIC | €1,99 | Hoofdschakelaar P+ → rover |
| [2S BMS laad-/beveiligingsbordje (OT3681)](https://otronic.nl/en/2s-bms-charging-and-protection-board-for-2x-18650) | 1 | OTRONIC | €2,00 | Over-ontladen / overladen / kortsluiting |
| [Lader 2× 18650 (OT6229)](https://otronic.nl/en/charger-for-2x-18650-lithium-batteries-36v-37v-42v.html) | 1 | OTRONIC | €15,00 | Cellen extern laden; ondersteunt flat-top |
| [Pololu Romi Chassis Kit — Black](https://opencircuit.nl/product/romi-chassis-kit-black) | 1 | Opencircuit | €36,40 | 2× 120:1 motor + 2× 70 mm wiel + caster |
| [Pololu Magnetic Encoder Paar 12 CPR](https://opencircuit.nl/product/magnetic-encoder-paar-mini-plastic-gearmotors) | 1 | Opencircuit | €15,10 | x2 kwadratuur → 2880 ticks/wielomwenteling |
| Buck **MP1584** (vast 5 V) | 1 | eigen voorraad | €0,00 | Gemeten **5,0 V** (2026-12-05; eerder 5,06 V); verving de defecte XH957 |

**Subtotaal op de rover: €121,91**

> **In bezit:** 1k- en 2k-weerstanden voor de 5 V-delers van de HC-SR04-echo's
> én de vier encoderkanalen; 2× 100k + 10k voor de accu-deler.
> **Nog nodig:** soldeertin en een multimeter. Draad en krimpkous staan in de
> sectie hieronder.

---

<a id="montage-sockets"></a>
## 🔌 Montage & sockets (#81)

Alleen de modules **op** het carrier-board zitten in **2,54 mm female headers
(sockets)**; HC-SR04, TCRT5000 en encoders komen via **JST/randconnectoren**
binnen. De sockets worden gesoldeerd, de modules zijn plugbaar. Zie
[`mounting.md` §2.1](mounting.md#21-bevestiging-met-female-headers-sockets).
Een socket voegt **≈8,5 mm** hoogte toe; houd boven de hoogste module ≈5 mm
vrijloop en laat de antenne en USB-connector vrij.

> **Pin-layouts: moduleopdruk is leidend, niet een aanname.** De bestelde
> modules geven: ESP32 **2×15 = 30**, TB6612 **2×8 = 16**
> (**9 socket + 7 direct = 16**), MPU-6050 **1×8 = 8** en buck
> **8 pinnen (2 per hoek, netten
> `IN±`/`OUT±`) = 8** → **62 modulepinnen**, waarvan **55 socketcontacten**.
> De **exacte pinvolgorde en pin-namen** staan op de module opgedrukt;
> verifieer die vóór het solderen. De TCRT5000 is **1×3 digitaal**
> (`VCC`/`GND`/`OUT`) en zit off-board via **JST-XH 3p**. Zie
> [`mounting.md` §2.1](mounting.md#21-bevestiging-met-female-headers-sockets).
>
> **TB6612-pin-splitsing:** **Socket (9):** `VCC`, logica-`GND`, `STBY`, `AIN1`, `AIN2`, `PWMA`, `BIN1`, `BIN2`, `PWMB`. **Direct (7):** `VM`, `GND_VM`, `GND_AUX`, `AO1`, `AO2`, `BO1`, `BO2`. De module kan de twee vermogens-GND's anders labelen; de **moduleopdruk is leidend**.

| Onderdeel | Aantal | Leverancier | Doel | Status | Prijs |
|---|---:|---|---|---|---:|
| [40-pins header Female 2,54 mm](https://www.tinytronics.nl/nl/kabels-en-connectoren/connectoren/pin-headers/female/40-pins-header-female) | 2 | Tinytronics | on-board sockets op het carrier-board (**55 socketcontacten**; **62 modulepinnen** incl. 7 TB6612-soldeerpads; 2× 40 = 80 beschikbaar; 3e strip alleen reserve) | Te bestellen | €0,92 |
| [40-pins header Male 2,54 mm](https://www.otronic.nl/en/40-pin-header-male-254mm-black.html) | 2 | OTRONIC | buck-pinnen (alleen als de buck geen pinnen heeft); set van 2× 40-pins | **In bezit** | €1,30 |

**Subtotaal montage & sockets: €2,22** (2× female €0,92 + 2× male €1,30; de
male strips zijn al in bezit en zijn daarom niet dubbel geteld).

> **Link- en prijscheck (2026-12-06):** de bevestigde OTRONIC-EN-pagina
> [`40-pin-header-male-254mm-black.html`](https://www.otronic.nl/en/40-pin-header-male-254mm-black.html)
> werkt en noemt **€0,65 per 40-pins male strip**; de set van 2 is dus **€1,30**.
> De Tinytronics-female-strip staat op **€0,46 per stuk** (2 stuks = **€0,92**).
> Controleer de prijs bij bestellen; de status blijft leidend.

---

<a id="voeding-bekabeling"></a>
## 🔌 Voeding & bekabeling — fysiek aansluiten (#69, docs #70)

Deze onderdelen zijn nodig voor het **voedingspad**: accu → zekering → schakelaar
→ sterpunten → buck / TB6612 / spanningsdeler. De prijzen zijn **incl. btw** en
**excl. verzendkosten** (peildatum **5 dec 2026**) en tellen mee in de totalen
onderaan. Werk de status bij zodra ze besteld of binnen zijn. De aansluitdetails
(topologie, kabeldiktes, stapvolgorde en meetcontroles) staan in
[`wiring.md` §Fysiek aansluiten — voeding](wiring.md#fysiek-aansluiten-voeding).

| Onderdeel | Aantal | Leverancier | Doel | Status | Prijs |
|---|---:|---|---|---|---:|
| [PVC draad 0,5 mm² (20 AWG) rood, 1 m](https://www.tinytronics.nl/nl/kabels-en-connectoren/kabels-en-adapters/prototyping-draden/losse-draden/draad-enkeladerig-soepel-%C3%B82.15mm-0.5mm2-rood-1m) | 1 m | Tinytronics | motortak `VM`/`+` | Te bestellen | €1,00 |
| [PVC draad 0,5 mm² (20 AWG) zwart, 1 m](https://www.tinytronics.nl/nl/kabels-en-connectoren/kabels-en-adapters/prototyping-draden/losse-draden/draad-enkeladerig-soepel-%C3%B82.15mm-0.5mm2-zwart-1m) | 1 m | Tinytronics | motortak `GND` | Te bestellen | €1,00 |
| [PVC draad 0,33 mm² (22 AWG) rood, 1 m](https://www.tinytronics.nl/en/cables-and-connectors/cables-and-adapters/prototyping-wires/loose-wires/alpha-wire-single-core-solid-%C3%B81.5mm-0.33mm2-red-1m) | 1 m | Tinytronics | buck/ESP `+` | Te bestellen | €1,25 |
| [PVC draad 0,33 mm² (22 AWG) zwart, 1 m](https://www.tinytronics.nl/en/cables-and-connectors/cables-and-adapters/prototyping-wires/loose-wires/alpha-wire-single-core-solid-%C3%B81.5mm-0.33mm2-black-1m) | 1 m | Tinytronics | buck/ESP `GND` | Te bestellen | €1,25 |
| [PVC draad 0,14 mm² (26 AWG) rood, 1 m](https://www.tinytronics.nl/nl/kabels-en-connectoren/kabels-en-adapters/prototyping-draden/losse-draden/draad-enkeladerig-soepel-%C3%B81.2mm-0.14mm2-rood-1m) | 1 m | Tinytronics | deler/signaal (`GPIO33`) | Te bestellen | €0,60 |
| [XT30U connector set (male + female)](https://www.tinytronics.nl/en/cables-and-connectors/connectors/others/xt30u-connector-set) | 2 sets | Tinytronics | pack loskoppelen | Te bestellen | €1,70 |
| [Zekeringhouder 5×20 mm, paneel/inline (draden solderen)](https://www.tinytronics.nl/en/components/fuses/mountable-fuse-holder-5x20mm) | 1 | Tinytronics | kortsluitbeveiliging in `P+` | Te bestellen | €1,00 |
| Zekering 5×20 mm, **5 A traag (Type T)** | 1 | — | kortsluitbeveiliging in `P+` | Te bestellen (elders) | n.v.t. |
| [WAGO 221-413, 5 stuks](https://www.hornbach.nl/p/wago-verbindingsklem-compact-221-413-5-stuks/6142773) | 1 pak | Hornbach | sterpunten `+` en `−` | Te bestellen | €3,20 |
| [HAUPA vlakstekkerhuls 0,25–1,5 mm² rood, 25 stuks](https://www.hornbach.nl/p/haupa-vlakstekkerhuls-0-25-1-5-mm-rood-25-stuks/6093971) | 1 pak | Hornbach | ca. 4,8 mm voor KCD1 | Te bestellen | €2,90 |
| [JST-XH 2p set (kabel + PCB-connector)](https://www.tinytronics.nl/en/cables-and-connectors/cables-and-adapters/jst-compatible/jst-connector-with-cable-and-pcb-connector) | 5 sets | Tinytronics | buck-uit, deler | Te bestellen | €2,00 |
| [Krimpkous kit zwart (2:1, assortiment)](https://www.tinytronics.nl/nl/gereedschap-en-montage/installatie-en-montagemateriaal/krimpkousen/krimpkous-kit-zwart) | 1 set | Tinytronics | isolatie/trekontlasting | Te bestellen | €4,00 |
| [Perfboard 5×7 cm dubbelzijdig](https://www.tinytronics.nl/nl/gereedschap-en-montage/prototyping-toebehoren/experimenteer-printplaten/experimenteer-printplaat-5cm*7cm-dubbelzijdig) | 1 | Tinytronics | optioneel (werkbank); delers zitten op het carrier-board | Te bestellen | €0,80 |
| [Tyraps set 75 stuks zwart](https://www.tinytronics.nl/en/tools-and-mounting/installation-and-mounting-material/cable-ties-zip-ties-tyraps/perel-set-with-nylon-cable-ties-tyraps-75-pieces-black) | 1 set | Tinytronics | kabelmanagement | Te bestellen | €1,75 |
| P-clips / dubbelzijdig tape | 1 set | — | kabelmanagement | Te bestellen (lokaal) | n.v.t. |
| 1k-weerstanden (1kΩ, 1/4 W) | 6 | eigen voorraad | 5 V-deler: HC-SR04 Echo ×2 + encoder A/B ×4 | **In bezit** | €0,00 |
| 2k-weerstanden (2kΩ, 1/4 W) | 6 | eigen voorraad | 5 V-deler: HC-SR04 Echo ×2 + encoder A/B ×4 | **In bezit** | €0,00 |
| 100k-weerstanden (100kΩ, 1/4 W) | 2 | eigen voorraad | accu-deler: 2× 100k in serie = 200k | **In bezit** | €0,00 |
| 10k-weerstand (10kΩ, 1/4 W) | 1 | eigen voorraad | accu-deler: onderkant, 21:1 | **In bezit** | €0,00 |

**Subtotaal voeding & bekabeling: €22,45** (excl. de 5 A Type T-zekering en het
lokale P-clips/tape-materiaal, die nog geen prijs hebben).

> **Kanttekeningen bij de leverancier**
>
> - **Prijzen:** de Tinytronics-**hoofdprijs** is de **incl.-btw-prijs**. De
>   aparte **Ex Tax**-regel op de productpagina wordt hier niet gebruikt.
>   Hornbach toont eveneens incl. btw.
> - **Draad is PVC, geen silicone.** Voor de motortak is 0,5 mm² PVC prima;
>   silicone alleen als je dat expliciet wilt. De 22 AWG-variant is massief:
>   gebruik die alleen voor vaste routes en neem bij beweging 0,5 mm² soepel.
> - **20 AWG (0,5 mm²) rood én zwart zijn 2–4 weken levertijd** (peildatum
>   2026-12-05). Direct leverbaar in 0,5 mm² zijn blauw, wit en geel
>   (€1,00/m); 0,33 mm² zwart is direct leverbaar maar massief (alleen vaste
>   route).
> - **Zekeringhouder:** kies een **paneel/inline**-model (5×20 mm) en soldeer
>   de draden aan de aansluitingen. De SCI R3-32A3A is **printmontage** en
>   daardoor niet geschikt.
> - **5 A traag (Type T)** is niet bij Tinytronics (alleen snel/F) → apart
>   bestellen.
> - **Hornbach** is de gekozen leverancier voor de WAGO 221-413 en de 4,8 mm
>   vlakstekkerhuls.

**Waarom een zekering én een BMS?** De BMS bewaakt de cellen, maar een harde
kortsluiting wil je niet alleen van de BMS-MOSFET's laten afhangen. De zekering
begrenst de stroom fysiek en zit daarom in de **`P+`-lijn**, direct na de BMS.
Kies **5 A traag** als de rover regelmatig tegen een obstakel aanloopt
(schatting: motoren samen ~3 A bij stall + elektronica); 3 A is dan aan de
krappe kant.

---

## 🔧 Werkbank & gereedschap

| Onderdeel | Aantal | Leverancier | Prijs | Toelichting |
|---|---:|---|---:|---|
| [Mini breadboard 170](https://otronic.nl/en/breadboards) | 1 | OTRONIC | €0,95 | **Alleen werkbank** — niet op de rover (trillingen, #22) |
| [M3 standoff/screw/nut set (200-delig)](https://otronic.nl/en/enclosures-and-mounting) | 1 | OTRONIC | €19,25 | Montage |
| [Mini sleutel M2.5/M3/M4](https://otronic.nl/en/tools) | 1 | OTRONIC | €1,80 | |
| [12 V 2 A adapter + DC-jack](https://otronic.nl/en/12v-2a-power-adapter-5-5mm-x-2-5mm-jack) | 1 | OTRONIC | €6,99 | *Optioneel* — buck testen zonder labvoeding |

**Subtotaal werkbank: €22,00** (excl. de optionele adapter van €6,99; de male
header-strips staan nu bij **Montage & sockets**)

---

## ⛔ Wat we NIET gebruiken (en waarom)

Bewaard zodat je dezelfde fouten niet maakt:

| Onderdeel | Prijs | Waarom niet |
|---|---:|---|
| 2×18650 houder "switchable clamp" | €0,65 | Bleek **alleen plastic** — geen contacten → onbruikbaar |
| Buck XH957 5 V 3 A (OT253-B47) | €2,35 | **Defect**: 0 V uit bij 12 V in, `EN` hoog |
| ~~2WD Smart Car Chassis (DollaTek)~~ | €12,95 | **Retour** — encoderprintjes ontbraken |
| XL4015 buck | — | **Vervallen**: instelbaar via potmeter (één verkeerde stand = te veel spanning). Vervangen door de MP1584 (vast 5 V) |

**Subtotaal niet besteed / terugbetaald: €15,95**

---

## 💶 Totalen

| | Bedrag |
|---|---:|
| Op de rover | €121,91 |
| Montage & sockets | €2,22 |
| Voeding & bekabeling | €22,45 |
| Werkbank & gereedschap | €22,00 |
| **Totaal gebruikt** | **€168,58** |
| Niet besteed / retour (bovenstaand) | €15,95 |

- Inclusief de montage/sockets (€2,22) en de voeding/bekabeling (€22,45);
  exclusief verzendkosten en de optionele 12 V-adapter.
- De **5 A Type T-zekering** en het lokale P-clips/tape-materiaal zijn nog niet
  geprijsd en zitten dus niet in dit totaal.
- De accu-onderdelen (houders + BMS + lader, €19,00) zijn **29-11** besteld en
  **binnen**; het accupack is **gebouwd** en **definitief gemeten**: cellen
  **4,22 / 4,19 V** (2026-12-06), pack **≈8,4 V** vol, buck **5,0 V**;
  **#1 gesloten**. De Romi-aandrijflijn + encoders (€51,50) zijn **binnen**
  (geverifieerd **2026-12-05**).
