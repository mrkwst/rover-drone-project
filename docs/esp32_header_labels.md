<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/logo_mini_transparent.png">
  <img src="images/logo_mini.png" alt="mini" width="300">
</picture>

# 🔖 ESP32 DevKitC — de opdruk op JOUW bord

> **Waarom dit bestand bestaat:** de bordopdruk wijkt af van de blote GPIO-nummers.
> Sommige pinnen heten anders dan je verwacht (`VP` = 36, `VN` = 39, `VIN` = 5 V,
> `RX0` = 3, `TX0` = 1). Dit is vastgelegd zodat we bij het aansluiten niet hoeven
> te gokken. **Opgegeven door de eigenaar op 2026-11-29.**

**Bord: 30-pins DevKitC (15 pinnen per rij).**

---

## De twee rijen — VOLLEDIG

```
RIJ 1:  VIN  GND  D13  D12  D14  D27  D26  D25  D33  D32  D35  D34  VN   VP   EN
RIJ 2:  3V3  GND  D15  D2   D4   D16  D17  D5   D18  D19  D21  RX0  TX0  D22  D23
```

> De eigenaar las de eerste pin als `VN`, maar hij staat **naast `GND`** — en daar
> hoort op dit bord **`VIN` (5 V)**.
>
> ✅ **Gemeten op 2026-11-29: 4,8 V** → bevestigd `VIN`. Iets onder 5,0 V is normaal
> met USB (diodelift van de CH340); op accu via de MP1584 is het **5,0 V**
> (2026-12-05; eerder 5,06 V).

---

## ⚠️ De valkuilen

### 1. `VN` vs `VIN` — 3 V-verschil, en het staat er bijna hetzelfde

| Opdruk | Is | Gebruik |
|---|---|---|
| **`VIN`** (eerste pin, naast `GND`) | **5 V ingang** | HC-SR04 `VCC`, encoderprintjes `VCC` |
| **`VN`** (naast `VP`) | **GPIO 39** | Lijnsensor L1 (digitaal, input-only; firmware leest via ADC — #18) |

De ene is **5 V**, de andere een **3,3 V-ADC-pin**. Verwisselen = de HC-SR04 krijgt
3,3 V (werkt niet) of een ADC-pin krijgt 5 V (kan de ESP32 slopen).

### 2. `VP` / `VN` zijn geen `D36` / `D39`

| Opdruk | GPIO | ADC |
|---|---|---|
| **`VP`** | **36** | ADC1_CH0 |
| **`VN`** | **39** | ADC1_CH3 |

### 3. `GPIO 0` zit NIET op een header 🔴

`D0` staat op **geen van beide rijen** (beide rijen zijn compleet: 15 + 15 = 30).
Er is alleen het **zwarte `BOOT`-knopje naast de USB-C**.

**Gevolg voor de noodstop:** die draait op GPIO 0, dus **alleen via dat knopje**.
Een externe knop (#16) kan niet zomaar op een header — dat vraagt een draad
rechtstreeks aan het `BOOT`-knopje solderen. Zie issue #16.

---

## Vertaaltabel — bordopdruk → GPIO → waarvoor wij het gebruiken

| Opdruk | GPIO | Onze functie | Opmerking |
|---|---|---|---|
| `3V3` | 3V3 | voeding | **Uitgang** naar de sensoren |
| `VIN` | **5 V** | voeding | HC-SR04 + encoderprintjes · gemeten **4,8 V** op USB |
| `GND` | GND | massa | meerdere, allemaal gelijk |
| `EN` | — | reset | niet gebruiken |
| `D13` | 13 | US voor `Trig` | |
| `D12` | 12 | US voor `Echo` | ⚠️ strapping — via 1k/2k deler |
| `D14` | 14 | Encoder LA | via 1k/2k deler |
| `D27` | 27 | Encoder RB | via 1k/2k deler |
| `D26` | 26 | Encoder RA | via 1k/2k deler |
| `D25` | 25 | Encoder LB | via 1k/2k deler |
| `D33` | 33 | Accu-ADC | ADC1, 21:1 deler |
| `D32` | 32 | Buzzer | |
| `D35` | 35 | Lijnsensor R2 | digitaal, input-only |
| `D34` | 34 | Lijnsensor R1 | digitaal, input-only |
| `VP` | **36** | Lijnsensor L2 | digitaal, input-only |
| `VN` | **39** | Lijnsensor L1 | digitaal, input-only |
| `D15` | 15 | US achter `Echo` | ⚠️ strapping — via 1k/2k deler |
| `D2` | 2 | US achter `Trig` | |
| `D4` | 4 | Motor STBY | |
| `D16` | 16 | I²C SDA (Wire1) | MPU6050 |
| `D17` | 17 | I²C SCL (Wire1) | MPU6050 |
| `D5` | 5 | Motor AIN1 | |
| `D18` | 18 | Motor AIN2 | |
| `D19` | 19 | Motor PWMA | |
| `D21` | 21 | Motor BIN1 | |
| `RX0` | **3** | — | ⚠️ **UART RX** — nooit als input! Gotcha 22 |
| `TX0` | **1** | — | ⚠️ **UART TX** — niet als input |
| `D22` | 22 | Motor BIN2 | |
| `D23` | 23 | Motor PWMB | |
| *(geen pin)* | **0** | **Noodstop** | Alleen het onboard `BOOT`-knopje |

---

## ✅ Gecontroleerd (2026-11-29)

- [x] **Eerste pin van rij 1 vs `GND`** → **4,8 V** op USB. Dat is `VIN` (5 V).
      De "VN" in de oorspronkelijke opgave was dus een leesfoutje van `VIN`.
- [x] De **`VN` naast `VP`** is **GPIO 39** (ADC, input-only) — daar hoort geen
      vaste voeding op.

> **Praktisch:** op USB staat er 4,8 V op `VIN`, op accu (via de MP1584) 5,0 V
> (2026-12-05; eerder 5,06 V).
> De HC-SR04's werken op beide (bewezen: ze meten correct aan `VIN`).

---

## ⚠️ Pinnen die je NIET moet gebruiken

| Pin | Waarom |
|---|---|
| `RX0` (GPIO 3) | UART-ontvangst — `pinMode()` erop sloopt de seriële RX (gotcha 22) |
| `TX0` (GPIO 1) | UART-zenden — idem |
| `D12` (GPIO 12) | strapping: **moet laag** bij boot (deler doet dat) |
| `D15` (GPIO 15) | strapping: laag bij boot onderdrukt de ROM-banner |
| `BOOT` (GPIO 0) | strapping: **niet ingedrukt** tijdens het opstarten |
| `EN` | reset-knop |

---

## Referentie
`docs/pinout_reference.md` (functie-overzicht) · `docs/wiring.md` (pinout-tabel + gotchas) · `firmware/src/pinout.h`
