# 🧾 Goedkope BOM — verkoopvariant (validatie)

Voor het doel om later **bouwpakketten te verkopen**: een zo goedkoop mogelijke
samenstelling. Aanpak: **eerst 1-5 stuks valideren**, dan pas opschalen.

**Uitgangspunten**
- Inkoop: **China** (AliExpress) — laagste stukprijs, langere levertijd.
- Kwaliteit: **beste-kwaliteit-per-euro** (bekende clones, minder retours).
- **Zonder accu** (Li-ion verzenden = gevaarlijke goederen; zie onderaan).
- **Frame en wielen optioneel** (het prototype gebruikte de Romi-kit).

> Prijzen zijn **indicatief** (nov 2026, geleverd, incl. VAT/IOSS) en fluctueren;
> verifieer vóór bestellen. Zoektermen staan erbij.

---

## 🛒 Samenstelling (1-5 stuks)

| Functie | Aanbevolen keuze | Richtprijs p/s | Zoekterm |
|---|---|---|---|
| MCU | ESP32 DevKit V1-clone (38-pin, CP2102/CH340) | €3–4 | `ESP32 DevKit V1 38 pin` |
| Motordriver | **TB6612FNG-clone** (zie §"waarom") | €1,5–2,5 | `TB6612FNG module` |
| Aandrijving | 2× **N20 gearmotor mét magneet-encoder** (6 V, ~1:120) | €6–8 p/s | `N20 motor encoder 6V` |
| Frame + wielen | acrylic/PCB-base + 2 passende wielen *(optioneel)* | €3–5 | `2WD acrylic chassis` |
| Afstand | 1–2× HC-SR04 | €1,5–3 | `HC-SR04` |
| IMU | MPU6050 (GY-521) | €2–3 | `GY-521 MPU6050` |
| Lijn | **4× TCRT5000-module** (1×3 digitaal, zie §"waarom") | €1,5–2,5 | `TCRT5000 module` |
| Voeding | mini360/MP1584 buck + 4×AA-houder (6 V) | €1–2 | `mini360 buck` |
| Overig | headers, dupont-draad, boutjes | €2–4 | — |

**Richtprijs per stuk (1-5 geleverd): ~€28–40**, excl. accu.
(In productie bij ~100 stuks zakt dit naar ~€15–25.)

---

## ⚖️ Bewuste keuzes: goedkoop ≠ minste totaalwerk

Twee onderdelen blijven bewust hetzelfde als het prototype, om **firmware-herwerk
te vermijden** (dat is óók kosten):

1. **TB6612FNG-clone i.p.v. DRV8833/MX1508.** De DRV8833 is ~even duur maar
   gebruikt **2 PWM-pinnen per kanaal** (i.p.v. 1 PWM + richterpinnen) → andere
   `motor_set_pwm()`. De TB6612-clone houdt de firmware **identiek**. De MX1508
   is goedkoper (~€0,3) maar zwakker én vereist ook herwerk.
2. **4× losse TCRT5000-modules i.p.v. een 5-kanaals array.** De array is
   goedkoper/strakker, maar heeft een **andere pin-layout/leeswijze**. De losse
   **1×3 digitale** modules (`VCC`/`GND`/`OUT`) passen bij de bestaande
   `control_logic.h` en de pinout van het prototype.

---

## 🧮 Firmware-impact van deze variant

Dank zij de modulaire opzet (#32) + native tests (#24) is dit klein — vooral
constanten in `pinout.h`, daarna `pio test -e native` en de nep-rover (#25):

| Wijziging | Waar | Werk |
|---|---|---|
| Encoder-constanten (N20: CPR × gearratio) | `pinout.h` `ENCODER_PPR`, `GEAR_RATIO`, `WHEEL_DIAMETER_MM` | klein + native test |
| Snelheid / duty-clamp | `pinout.h` `MAX_SPEED_MM_S`, `MOTOR_MAX_DUTY` | klein |
| Accu-monitor (geen 2S) | `pinout.h` deler/drempels, of uitschakelen | klein |
| Pinout zelf | ongewijzigd (dezelfde GPIO's) | — |

---

## 🚀 Als je later écht wilt schrapen

| Alternatief | Voordeel | Nadeel / wanneer |
|---|---|---|
| **PCB-als-chassis** (JLCPCB) | één print vervangt frame + motorhouders + sensormontage | pas zinvol bij ~>50 stuks |
| **ESP32-C3** (~€1) | goedkoper, kleiner | **single-core** → raakt de Core-0/1-splitsing |
| **DRV8833/MX1508** | iets goedkoper | firmware-herwerk (2 PWM/kanaal) |
| **5-kanaals TCRT-array** | strakker, minder soldeerwerk | digitale uitgangen → nieuw leesalgoritme |
| **TT-motor + encoder** | goedkoper dan N20 | groter, andere montage/wielen |

---

## 📦 Verkoop-randvoorwaarden (geen onderdelen, maar wel kosten)

- **Li-ion niet in de kit.** Losse 18650's = gevaarlijke goederen (UN38.3,
  transportregels). Zonder accu voorkom je dit én WEEE-gedoe met cellen.
- **CE / RoHS + WEEE:** bij verkoop in de EU horen daar verplichtingen bij; reken
  op administratieve overhead naast de onderdelen.
- **Clones en retours:** de allergoedkoopste clones hebben meer uitval →
  support-/retourkosten. Vandaar "beste-kwaliteit-per-euro".

## Links
- Volledige (huidige) bestellijst: [`bom.md`](bom.md)
- Bouwgids: [`build.md`](build.md)
