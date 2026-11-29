# 🔖 ESP32 DevKitC — de opdruk op JOUW bord

> **Waarom dit bestand bestaat:** de bordopdruk wijkt af van de blote GPIO-nummers.
> Sommige pinnen heten anders dan je verwacht (`VP` = 36, `VN` = 39 of 5 V,
> `RX0` = 3, `TX0` = 1). Dit is vastgelegd zodat we bij het aansluiten niet
> hoeven te gokken. **Opgegeven door de eigenaar op 2026-11-29.**

---

## De twee rijen zoals opgegeven

```
RIJ 1:  VN   GND  D13  D12  D14  D27  D26  D25  D33  D32  D35  D34  VN   VP
RIJ 2:  3V3  GND  D15  D2   D4   D16  D17  D5   D18  D19  D21  RX0  TX0  D22  D23
```

> ⚠️ De **richting** (welk uiteinde links is) is niet vastgelegd. Tel het na bij
> het aansluiten — zie "Te verifiëren" onderaan.

---

## ⚠️ De twee valkuilen

### 1. `VN` staat er TWEE keer — en het zijn verschillende pinnen

| Waar | Is | Gebruik |
|---|---|---|
| **`VN` aan het begin van rij 1** (naast GND, bij 3V3/EN) | **VIN = 5 V** (ingang) | HC-SR04 `VCC`, encoderprintjes `VCC` |
| **`VN` aan het eind van rij 1** (naast `VP`) | **GPIO 39** | Lijnsensor L1 (ADC1) |

Zet hier niets op 3V3 en gebruik niet per ongeluk de verkeerde — de ene is
**5 V** en de andere is een **3,3 V-ADC-pin**.

### 2. `VP` en `VN` zijn geen `D36`/`D39`

Ze bestaan alleen als `VP`/`VN`:

| Opdruk | GPIO | ADC |
|---|---|---|
| **`VP`** | **36** | ADC1_CH0 |
| **`VN`** (de laatste) | **39** | ADC1_CH3 |

---

## Vertaaltabel — bordopdruk → GPIO → waarvoor wij het gebruiken

| Opdruk | GPIO | Onze functie | Opmerking |
|---|---|---|---|
| `3V3` | 3V3 | voeding | **Uitgang** naar de sensoren |
| `VN` (eerste) | **5 V (VIN)** | voeding | HC-SR04 + encoderprintjes |
| `GND` | GND | massa | meerdere, allemaal gelijk |
| `D13` | 13 | US voor `Trig` | |
| `D12` | 12 | US voor `Echo` | ⚠️ strapping — via 1k/2k deler |
| `D14` | 14 | Encoder LA | via 1k/2k deler |
| `D27` | 27 | Encoder RB | via 1k/2k deler |
| `D26` | 26 | Encoder RA | via 1k/2k deler |
| `D25` | 25 | Encoder LB | via 1k/2k deler |
| `D33` | 33 | Accu-ADC | ADC1, 21:1 deler |
| `D32` | 32 | Buzzer | |
| `D35` | 35 | Lijnsensor R2 | ADC1, input-only |
| `D34` | 34 | Lijnsensor R1 | ADC1, input-only |
| `VP` | **36** | Lijnsensor L2 | ADC1, input-only |
| `VN` (laatste) | **39** | Lijnsensor L1 | ADC1, input-only |
| `D15` | 15 | US achter `Echo` | ⚠️ strapping — via 1k/2k deler |
| `D2` | 2 | US achter `Trig` | |
| `D4` | 4 | Motor STBY | |
| `D16` | 16 | I²C SDA (Wire1) | MPU6050 |
| `D17` | 17 | I²C SCL (Wire1) | MPU6050 |
| `D5` | 5 | Motor AIN1 | |
| `D18` | 18 | Motor AIN2 | |
| `D19` | 19 | Motor PWMA | |
| `D21` | 21 | Motor BIN1 | |
| `RX0` | **3** | — | ⚠️ **UART RX** — nooit als input! Zie gotcha 22 |
| `TX0` | **1** | — | ⚠️ **UART TX** — niet als input |
| `D22` | 22 | Motor BIN2 | |
| `D23` | 23 | Motor PWMB | |

---

## ❓ Te verifiëren (bij het aansluiten)

- [ ] **Tel de pinnen per rij.** Rij 1 heeft er hier 14, rij 2 heeft er 15. Een
      30-pins bord heeft 15 per rij — dus er mist waarschijnlijk één (bijv. `EN`
      of een extra `GND`). Herlees de opdruk en vul aan.
- [ ] **Waar zit `D0` / `BOOT`?** Die staat **niet** in de opgegeven lijst, maar we
      gebruiken GPIO 0 voor de **noodstop**. Is die pin op een header naar buiten
      gebracht, of zit hij alleen als knop op het bord?
      - Alleen de knop → dan kan #16 (externe knop) niet zonder te solderen
      - Wel op een header → daar kan de externe knop op (#16)
- [ ] **Welk uiteinde is links?** Leg het bord met de USB-poort naar beneden en
      lees rij 1 van boven naar beneden; vul de volgorde hier in.

---

## ⚠️ Pinnen die je NIET moet gebruiken

| Pin | Waarom |
|---|---|
| `RX0` (GPIO 3) | UART-ontvangst — `pinMode()` erop sloopt de seriële RX (gotcha 22) |
| `TX0` (GPIO 1) | UART-zenden — idem |
| `D12` (GPIO 12) | strapping: **moet laag** bij boot (deler doet dat) |
| `D15` (GPIO 15) | strapping: laag bij boot onderdrukt de ROM-banner |
| `D0` (GPIO 0) | strapping: **niet ingedrukt** tijdens het opstarten |

---

## Referentie
`docs/pinout_reference.md` (functie-overzicht) · `docs/wiring.md` (pinout-tabel + gotchas) · `pinout.h` (de definities)
