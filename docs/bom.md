# 🧾 Bestellijst (BOM) — mini

Alles wat je nodig hebt om de rover te bouwen, met leverancier, link en prijs.
Ruwe data: [`bom.csv`](bom.csv). Peildatum: **nov 2026**, prijzen in €, **excl. verzendkosten**.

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
| [TCRT5000 1-kanaals IR-module](https://otronic.nl/en/tcrt5000-1-channel-ir-infrared-sensor-module-for-line-tracking) | 4 | OTRONIC | €5,60 | **Op 3V3 voeden** (GPIO34–39 zijn niet 5 V-tolerant) |
| [Samsung INR18650-35E 3400 mAh 8 A](https://otronic.nl/en/samsung-18650-rechargeable-battery-3-6v-3400mah-8a) | 2 | OTRONIC | €22,00 | **Onbeschermd** (8 A) → **2S BMS verplicht** |
| [18650 single houder (OT2095-B111)](https://otronic.nl/en/18650-single-battery-holder) | 2 | OTRONIC | €2,00 | Met contacten; 2 losse (de dubbele houder is parallel) |
| [Tuimelschakelaar KCD1 ON/OFF (OT3785)](https://otronic.nl/en/toggle-switch-rocker-switch-on-off-kcd1-6a-250.html) | 1 | OTRONIC | €1,99 | Hoofdschakelaar P+ → rover |
| [2S BMS laad-/beveiligingsbordje (OT3681)](https://otronic.nl/en/2s-bms-charging-and-protection-board-for-2x-18650) | 1 | OTRONIC | €2,00 | Over-ontladen / overladen / kortsluiting |
| [Lader 2× 18650 (OT6229)](https://otronic.nl/en/charger-for-2x-18650-lithium-batteries-36v-37v-42v.html) | 1 | OTRONIC | €15,00 | Cellen extern laden; ondersteunt flat-top |
| [Pololu Romi Chassis Kit — Black](https://opencircuit.nl/product/romi-chassis-kit-black) | 1 | Opencircuit | €36,40 | 2× 120:1 motor + 2× 70 mm wiel + caster |
| [Pololu Magnetic Encoder Paar 12 CPR](https://opencircuit.nl/product/magnetic-encoder-paar-mini-plastic-gearmotors) | 1 | Opencircuit | €15,10 | x2 kwadratuur → 2880 ticks/wielomwenteling |
| Buck **MP1584** (vast 5 V) | 1 | eigen voorraad | €0,00 | Gemeten **5,0 V** (2026-12-05; eerder 5,06 V); verving de defecte XH957 |

**Subtotaal op de rover: €121,91**

> **Nog niet in deze lijst maar wel nodig:** 1k- en 2k-weerstanden
> (spanningsdelers voor de 5 V-echo's), soldeertin en een multimeter. Draad en
> krimpkous staan nu in de sectie hieronder.

---

<a id="voeding-bekabeling"></a>
## 🔌 Voeding & bekabeling — fysiek aansluiten (#69, docs #70)

Deze onderdelen zijn nodig voor het **voedingspad**: accu → zekering → schakelaar
→ sterpunten → buck / TB6612 / spanningsdeler. Ze zijn nog niet besteld, dus de
prijs is **n.n.b.** en deze regels tellen **niet** mee in de totalen onderaan.
Werk de status bij zodra ze besteld of binnen zijn. De aansluitdetails
(topologie, kabeldiktes, stapvolgorde en meetcontroles) staan in
[`wiring.md` §Fysiek aansluiten — voeding](wiring.md#fysiek-aansluiten-voeding).

| Onderdeel | Aantal | Doel | Status | Prijs |
|---|---:|---|---|---:|
| Siliconesnoer **20 AWG** rood/zwart, 1 m | 2 | motortak (`VM`/`GND`) | Te bestellen | n.n.b. |
| Siliconesnoer **22 AWG** rood/zwart, 1 m | 2 | buck/ESP | Te bestellen | n.n.b. |
| **26 AWG** of dupont-draad | 1 set | deler/signaal | Te bestellen | n.n.b. |
| **XT30** male + female | 2 paar | pack loskoppelen | Te bestellen | n.n.b. |
| Inline **zekeringhouder** 5×20 mm + **5 A traag** | 1 | kortsluitbeveiliging | Te bestellen | n.n.b. |
| **WAGO 221**-413 (of 221-415) | 5 | sterpunten | Te bestellen | n.n.b. |
| **ca. 4,8 mm** female spade + isolatiehuls | 10 | KCD1 | Te bestellen | n.n.b. |
| **JST-XH** 2-pin | 5 paar | buck-uit, deler | Te bestellen | n.n.b. |
| **Krimpkous** assortiment 2:1 | 1 set | isolatie/trekontlasting | Te bestellen | n.n.b. |
| **Perfboard** 5×7 cm | 1 | deler vast | Te bestellen | n.n.b. |
| **Tie-wraps** / P-clips / dubbelzijdig tape | 1 set | kabelmanagement | Te bestellen | n.n.b. |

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
| [40-pin headers (breekbaar)](https://otronic.nl/en/jumpers-and-headers) | 2 | OTRONIC | €1,30 | Alleen TB6612 + MPU6050 nodig |
| [M3 standoff/screw/nut set (200-delig)](https://otronic.nl/en/enclosures-and-mounting) | 1 | OTRONIC | €19,25 | Montage |
| [Mini sleutel M2.5/M3/M4](https://otronic.nl/en/tools) | 1 | OTRONIC | €1,80 | |
| [12 V 2 A adapter + DC-jack](https://otronic.nl/en/12v-2a-power-adapter-5-5mm-x-2-5mm-jack) | 1 | OTRONIC | €6,99 | *Optioneel* — buck testen zonder labvoeding |

**Subtotaal werkbank: €23,30** (excl. de optionele adapter van €6,99)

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
| Werkbank & gereedschap | €23,30 |
| **Totaal gebruikt** | **€145,21** |
| Niet besteed / retour (bovenstaand) | €15,95 |

- Exclusief verzendkosten en de optionele 12 V-adapter.
- De onderdelen uit **Voeding & bekabeling** (n.n.b.) zitten **niet** in deze
  totalen; ze worden pas opgeteld zodra de prijzen bekend zijn.
- De accu-onderdelen (houders + BMS + lader, €19,00) zijn **29-11** besteld en
  **binnen**; het accupack is **gebouwd** (cellen 4,00/4,00 V, pack 8,0 V, buck
  5,0 V). De Romi-aandrijflijn + encoders (€51,50) zijn **onderweg** (verwacht
  **2026-12-05**).
