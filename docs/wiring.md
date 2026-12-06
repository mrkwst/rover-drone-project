<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/logo_mini_transparent.png">
  <img src="images/logo_mini.png" alt="mini" width="360">
</picture>

# Rover Wiring Diagram & Pinout Reference

## 📌 Overzicht Alle Verbindingen

```
┌─────────────────────────────────────────────────────────────────────────────┐
│                         ESP32 DevKitC V1 (USB-C)                            │
│                   (30-pin, WROOM-32, 3.3V logic)                            │
│        ⚠️ bordopdruk wijkt af — zie docs/esp32_header_labels.md             │
└─────────────────────────────────────────────────────────────────────────────┘
```

---

## 🔌 Pinout Tabel (Definitief - Option B: Encoders verplaatst voor ADC1 vrij)

| Functie | Component | ESP32 GPIO | Type | Opmerking |
|---------|-----------|------------|------|-----------|
| **Motor Driver (TB6612FNG)** | | | | |
| STBY | Motor driver | **GPIO 4** | Output | HIGH = enabled |
| AIN1 | Motor driver | **GPIO 5** | Output | Richting Linker motor |
| AIN2 | Motor driver | **GPIO 18** | Output | Richting Linker motor |
| PWMA | Motor driver | **GPIO 19** | PWM (LEDc Ch 0) | 20kHz PWM |
| BIN1 | Motor driver | **GPIO 21** | Output | Richting Rechter motor |
| BIN2 | Motor driver | **GPIO 22** | Output | Richting Rechter motor |
| PWMB | Motor driver | **GPIO 23** | PWM (LEDc Ch 1) | 20kHz PWM |
| **Encoders (Pololu magnetisch, 12 CPR, 120:1)** | | | | |
| Enc LA | Linker encoder A | **GPIO 14** | Input, interrupt | Kanaal A - snelheid, **via 1k/2k deler** |
| Enc LB | Linker encoder B | **GPIO 25** | Input | Kanaal B - **RICHTING** (verplicht!), via 1k/2k deler |
| Enc RA | Rechter encoder A | **GPIO 26** | Input, interrupt | Kanaal A - snelheid, **via 1k/2k deler** |
| Enc RB | Rechter encoder B | **GPIO 27** | Input | Kanaal B - **RICHTING** (verplicht!), via 1k/2k deler |
| **Ultrasonic (HC-SR04)** | | | | |
| US Front Trig | Voor sensor | **GPIO 13** | Output | |
| US Front Echo | Voor sensor | **GPIO 12** | Input | **met 1k/2k spanningsdeler!** |
| US Rear Trig | Achter sensor | **GPIO 2** | Output | |
| US Rear Echo | Achter sensor | **GPIO 15** | Input | **met 1k/2k spanningsdeler!** |
| **MPU6050 (I²C via Wire1)** | | | | |
| SDA | IMU | **GPIO 16** | I2C SDA | Wire1 (4.7k pull-up) |
| SCL | IMU | **GPIO 17** | I2C SCL | Wire1 (4.7k pull-up) |
| VCC | IMU | 3.3V | | |
| GND | IMU | GND | | |
| **TCRT5000 Line Sensors (4x) - 3-pins digitaal op input-only pinnen** | | | | |
| Line L2 (linksbuiten) | Lijnsensor | **GPIO 36** | Digitaal (input-only) | `OUT` direct op de GPIO, geen deler |
| Line L1 (linksbinnen) | Lijnsensor | **GPIO 39** | Digitaal (input-only) | `OUT` direct op de GPIO, geen deler |
| Line R1 (rechtsbinnen) | Lijnsensor | **GPIO 34** | Digitaal (input-only) | `OUT` direct op de GPIO, geen deler |
| Line R2 (rechtsbuiten) | Lijnsensor | **GPIO 35** | Digitaal (input-only) | `OUT` direct op de GPIO, geen deler |
| **Battery Monitor** | | | | |
| Bat Voltage | 2S 18650 via divider | **GPIO 33** | ADC1_CH5 | **ADC1 - werkt met WiFi!** |
| **Status & Control** | | | | |
| ~~Status LED~~ | ~~Onboard~~ | ~~GPIO 2~~ | — | **Vervallen**: GPIO2 = US Rear Trig |
| Emergency Stop | Noodstop (BOOT-knop) | **GPIO 0** | Input pull-up | Actief LOW. **NIET GPIO 3** — dat is RX0 |
| Buzzer | Piezo | **GPIO 32** | Output, PWM | Geen boot conflict |
| ~~I²C Wire0 (standaard)~~ | — | ~~GPIO 21, 22~~ | — | **NIET vrij**: die pinnen zijn `BIN1`/`BIN2` van de motor driver. Daarom zit de MPU6050 op **Wire1** (16/17) |

---

## ⚡ Voedingschema

```
                    ┌─────────────────────────┐
                    │   2x 18650 (2S)         │
                    │   INR18650-35E          │
                    │   7.4V nominal 8.4V max │
                    │   ⚠ ONBESCHERMD (8A)    │
                    └───────────┬─────────────┘
                                │
                    ┌───────────▼─────────────┐
                    │   2S BMS (OT3681)       │
                    │   over-ontladen /       │
                    │   overladen / kortsluit │
                    └───────────┬─────────────┘
                                │
                    ┌───────────▼─────────────┐
                    │   schakelaar            │
                    └───────────┬─────────────┘
                                │
              ┌─────────────────┼─────────────────┐
              ▼                 ▼                 ▼
       ┌─────────────┐   ┌─────────────┐   ┌─────────────┐
       │  TB6612FNG  │   │ MP1584 Buck │   │ Spannings-  │
       │  VM (motor) │   │  (vast 5V)  │   │ deler (bat) │
       │  ~7.4V      │   │  IN: ~7.4V  │   │  200k/10k   │
       └──────┬──────┘   │  OUT: 5.0V  │   └──────┬──────┘
              │          └──────┬──────┘          │
              ▼                 ▼                 ▼
       ┌─────────────┐   ┌─────────────┐   ┌─────────────┐
       │ 2x Romi     │   │  ESP32      │   │  ESP32 ADC  │
       │ 120:1 motor │   │ VIN (5 V)   │   │  GPIO33     │
       │ (via TB6612)│   │             │   │             │
       └─────────────┘   └─────────────┘   └─────────────┘
              │                 │                 │
              └─────────────────┼─────────────────┘
                                ▼
                         ┌─────────────┐
                         │  GND COMMON │
                         │ (alle massa's│
                         │   verbonden) │
                         └─────────────┘
```

### Sensorvoeding — **beslissing vastgelegd 2026-11-28**

| Component | Voeding | Waarom |
|---|---|---|
| **HC-SR04 ×2** | **5 V** | werkt niet betrouwbaar op 3,3 V. **Echo verplicht via 1k/2k deler** |
| **TCRT5000 ×4** | **3V3** ⭐ | **3-pins digitaal** (`VCC`/`GND`/`OUT`): `OUT` is 0/1 van 3,3 V-niveau → **direct op de GPIO**, **geen deler** |
| Encoderprintjes ×2 | 5 V | mag 2,7–18 V; uitgang via 1k/2k deler |
| MPU6050 | 3V3 | I²C-niveau's blijven 3,3 V |
| TB6612FNG VCC | 3V3 | logica |

**Waarom 3V3 voor de lijnsensoren:** ze hangen straks **3–5 mm boven de grond**, dus het
gereflecteerde IR-signaal is ruim sterk genoeg op 3,3 V. 5 V zou **8 extra weerstanden**
(4 delers) en een reëel risico op een kapotte pin kosten — voor bereik dat we niet nodig
hebben.

**Waarom 5 V op een ESP32-pin geen "beetje te veel" is:** de lekstroom via de interne
beschermdiode tilt de **hele 3,3 V-rail** op → instabiel bord, resets, rare ADC-waarden.
Het is niet één pin die het niet leuk vindt; je kunt het hele bord slopen.

**Ruwe 3V3-stroomschatting:** MPU-6050 ≈ 4 mA + 4× TCRT5000 ≈ 10–20 mA elk +
TB6612-logica ≈ 1–2 mA → samen ≈ **50–80 mA**, ruim binnen de ESP32-regelaar.

---

## ⚡ Motorspanning: 2S (8,4 V) vs motor (3–6 V)

De TB6612FNG geeft `VM` **1:1** door aan de motoren. Volle 2S = 8,4 V, maar de
Romi 120:1 motoren zijn 3–6 V. Daarom begrenst de firmware de duty cycle:

| | Waarde |
|---|---|
| PWM-resolutie | 10-bit (0–1023) |
| `MOTOR_MAX_DUTY` | **716** (70 %) |
| Motorspanning bij volle accu | 8,4 × 0,70 = **5,9 V** |
| Motorspanning bij 6,6 V (leeg) | 4,6 V |
| `MAX_SPEED_MM_S` | 350 mm/s |

Gevolg: de topsnelheid zakt mee met de accu. De PID compenseert dat tot het
setpoint niet meer haalbaar is.

**Niet doen:** `MOTOR_MAX_DUTY` op 1023 zetten "voor meer snelheid". Bij 8,4 V
staat er dan 40 % te veel op de motor; borstels en gearbox slijten snel en de
motor wordt heet.

**Nette oplossing later:** een aparte 6 V-rail voor `VM` (buck of DC-DC),
buiten het huidige budget.

---

## 🔌 Buck Converter — MP1584 (vast 5 V, **in bezit**)

> **Geschiedenis:** de oorspronkelijk bestelde **XH957** (`OT253-B47`) bleek **defect**
> (geen uitgang, ook niet met 12 V in en `EN` hoog). Daarna stond de **XL4015** op de
> bestellijst — maar er bleek een **MP1584-module** in voorraad te liggen. Die is
> **vast op 5 V** en op **2026-11-29 gemeten op 5,06 V** (12 V in); met het
> accupack **5,0 V** (2026-12-05). De XL4015 is
> daarmee van de bestellijst. Zie de meetcontroles in
> §[Fysiek aansluiten — voeding](#fysiek-aansluiten-voeding).

| | MP1584 |
|---|---|
| Chip | `MP1584EN` |
| Ingang | 4,5–28 V |
| Uitgang | **vast 5 V** — geen potmeter. Gemeten: **5,0 V** (2026-12-05; eerder 5,06 V) |
| Stroom | 3 A piek, praktisch ~1,5–2 A continu zonder koelplaat (wij: ~0,5 A) |
| Rimpel | < 30 mV |
| Afmeting | 22 × 17 × 6 mm |
| Aansluiting | **soldeereilandjes / pinheader** — geen schroefklemmen |

### ✅ Vast 5 V is hier een voordeel

De XL4015 was instelbaar van **1,25–36 V via een potmeter**. Eén verkeerde stand en er
staat 20 V op de ESP32. Deze module kan dat niet: er is niets om te verstellen.
Gemeten 5,0 V is ruim binnen spec voor de ESP32-regelaar, de HC-SR04's en de
TB6612-logica.


### Aansluiten

```
accu +  (via schakelaar) ─────────────► IN+
accu −  ──► −sterpunt ───────────────► IN−
                │
                ├── 20 AWG ──────────► TB6612 vermogens-GND (GND_VM, GND_AUX)
                └── 22 AWG ──────────► GND-rail
                                          ├── ESP32 GND
                                          ├── TB6612 logica-GND (22 AWG)
                                          └── sensoren GND

ESP32 VIN   ◄──────────────────────── OUT+
                                      OUT− ──► GND-rail (5 V-retour)
```

- **`accu −` → −sterpunt → buck `IN−`** (22 AWG). Het −sterpunt is het enige punt waar de voedingstakken samenkomen.
- **`buck OUT−` → GND-rail** (5 V-retour); hij gaat **niet** terug naar `IN−`.
- **`IN−` en `OUT−` zijn intern beide GND**, maar horen in deze ster-topologie niet op dezelfde plek: `IN−` aan het −sterpunt, `OUT−` aan de GND-rail.
- **TB6612 vermogens-GND** (`GND_VM`, `GND_AUX`) **→ −sterpunt** (20 AWG); **TB6612 logica-GND → GND-rail** (22 AWG).
- **Geen `EN`-pin, geen jumpers, geen potmeter** — alleen in en uit.
- Geen schroefklemmen: soldeer aders aan de eilandjes of gebruik een pinheader.
- Gebruik aders van 0,5–1,5 mm².

> **Waarom 3 A ruim genoeg is:** de buck voedt alleen ESP32 + sensoren + encoderprintjes
> (~0,5 A samen). De motoren hangen **direct aan de accu** via de TB6612, niet aan de buck.
> Koeling is bij 0,5 A niet nodig.

### ⚠️ Twee regels die blijven gelden

**1. Nooit USB én buck tegelijk.**
De buck voedt `VIN`, USB doet dat ook. Bij ~5,0 V loopt er stroom **terug je
USB-poort in**. Op accu = USB eruit · aan het programmeren = buck los.

**2. Geen ompoolbeveiliging.**
Accu verkeerd om = module dood, en mogelijk de ESP32 erachter. Dit geldt voor vrijwel
elke buck. Controleer `IN+` / `IN−` twee keer voordat je inschakelt.

### ✅ Eerste test — gedaan
12 V op `IN`, multimeter op `OUT+` vs `OUT−` → **5,06 V** (2026-11-29). Met het
accupack (**8,0 V**, pre-charge) gemeten: **5,0 V** (2026-12-05). Module is goedgekeurd.

---

## 🔧 TB6612FNG Breakout Pinout

```
TB6612FNG Breakout (top view, 2×8 = 16 modulepinnen; volgorde volgens moduleopdruk)

  ┌───────────────────────────────────────┐
  │  ●  ●  ●  ●  ●  ●  ●  ●   ← rij 1     │
  │  ●  ●  ●  ●  ●  ●  ●  ●   ← rij 2     │
  └───────────────────────────────────────┘
   2×8-raster: 9 socketcontacten (signaal) + 7 soldeerposities (voeding/motor)
   = 16 modulepinnen. Geen losse 6+6+4-indeling.

Pin-splitsing: 9 socket + 7 direct = 16
Socket (9): VCC · GND (logica) · STBY · AIN1 · AIN2 · PWMA · BIN1 · BIN2 · PWMB
Direct (7): VM · GND_VM · GND_AUX · AO1 · AO2 · BO1 · BO2

Signaalgroep (9 pinnen, via de 2,54-mm socket op het carrier-board):
  VCC · logica-GND · STBY · AIN1 · AIN2 · PWMA · BIN1 · BIN2 · PWMB

Direct gesoldeerd (7 pinnen, niet via de socket; 20 AWG):
  VM + GND_VM + GND_AUX → aparte klem of gesoldeerde carrier-pads naast
  het 2×8-raster. GND_VM en GND_AUX zijn de twee vermogens-GND's; een
  2-pins klem mag als beide GND's op dezelfde GND-aansluiting zitten.
  AO1/AO2/BO1/BO2 zijn de motoruitgangen. Soldeer de motordraden direct op
  de bijbehorende pinnen/pads (Romi-motordraden). Er komt geen aparte
  4-pins connector naast de module.

Onze wiring:
  VM       → 2S Battery (7.4V) direct (klem/pad, niet via socket)
  VCC      → ESP32 3V3 (3,3 V-logica; geen aparte regulator)
  GND      → drie GND-pinnen: logica-GND → GND-rail (22 AWG, via socket);
             GND_VM + GND_AUX (vermogens-GND) → −sterpunt (20 AWG, direct)
  STBY     → GPIO 4
  AIN1     → GPIO 5
  AIN2     → GPIO 18
  PWMA     → GPIO 19 (LEDc Ch 0)
  BIN1     → GPIO 21
  BIN2     → GPIO 22
  PWMB     → GPIO 23 (LEDc Ch 1)
  AO1/AO2 → Linker motor (rood/zwart), direct gesoldeerd
  BO1/BO2 → Rechter motor (rood/zwart), direct gesoldeerd
```

> **De pinvolgorde is module-specifiek.** Dit breakout is **2×8 (16
> modulepinnen)**: **9 socket + 7 direct = 16**. De 9 socketpinnen zijn `VCC`,
> logica-`GND`, `STBY`, `AIN1`, `AIN2`, `PWMA`, `BIN1`, `BIN2`, `PWMB`; de 7
> directe pinnen zijn `VM`, `GND_VM`, `GND_AUX`, `AO1`, `AO2`, `BO1`, `BO2`.
> De **opdruk op de module is leidend**, ook voor de namen van de twee
> vermogens-GND's (`GND_VM`/`GND_AUX`). Ga niet uit van de oude 6+6+4-aanname.
> Markeer `AO1/AO2/BO1/BO2` als **pad/gesoldeerd**, niet als losse rij.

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
> Zie [`mounting.md` §3](mounting.md#3-board-rails) en §10.

---

## 📏 HC-SR04 Spanningsdeler (NOODZAKELIJK!)

**HC-SR04 werkt op 5V, Echo pin geeft 5V uit. ESP32 GPIO is 3.3V max!**

```
HC-SR04 Echo pin (5V) ──┬──▶ ESP32 GPIO (3.3V max)
                        │
                       [1kΩ]
                        │
                       [2kΩ]
                        │
                       GND

Berekening: Vout = 5V × (2k / (1k+2k)) = 3.33V ✓ Veilig!

Doe dit voor BEIDE sensoren:
  - Front Echo (GPIO 12) → 1k/2k divider
  - Rear Echo  (GPIO 15) → 1k/2k divider
```

### ✅ Geverifieerd op de bank — 2026-11-29

| | Trig | Echo | Gemeten |
|---|---|---|---|
| **Voor** | 13 | 12 (via deler) | 530–630 µs → **9–10 cm** |
| **Achter** | 2 | 15 (via deler) | 457–532 µs → **7–9 cm** |

Beide werken: Trig, deler en Echo zijn allemaal bewezen. In de
rover-firmware verscheen meteen `SAFETY: Front obstacle < 10cm` — de eerste
keer dat de firmware op echte sensordata reageert.

> Dit was de test met `pulseIn`. Die is later **vervangen** door een
> interrupt-gebaseerde meting (non-blocking) — zie de sectie "Non-blocking"
> verderop.

> **Trig op 3,3 V werkt op deze modules.** Dat was de theorie-zorg (drempel
> officieel ~3,5 V). Geen level shifter nodig.

### ⚠️ De valkuil die ons een ronde kostte: VCC op 3V3

De HC-SR04's **moeten op 5 V** — de pin die op dit bord **`VIN`** heet (eerste pin
van rij 1, naast `GND`; gemeten **4,8 V** op USB, **5,0 V** op accu). Let op: er
staat ook een **`VN`** op het bord, maar dat is **GPIO 39** (ADC) — zie
`docs/esp32_header_labels.md`.

Op de 3,3 V-rail krijg je dit:

```
   VCC = 3,3 V  →  Echo hoog = 3,3 V
   deler 1k/2k  →  knooppunt = 3,3 × 2/3 = 2,2 V
   ESP32 VIH    →  0,75 × 3,3 = 2,5 V
                 →  2,2 V < 2,5 V  =  LAAG
                 →  pulseIn ziet nooit een puls  =  TIMEOUT
```

**Beide sensoren falen dan identiek met TIMEOUT** — en dat lijkt op een
bedradingsfout, terwijl de bedrading perfect is. De deler "werkt" ook: hij
verzwakt alleen te veel, omdat de ingangsspanning al te laag was.

### ⚠️ Twee strapping-pinnen in het spel

| Pin | Effect |
|---|---|
| **GPIO 12** (voor-Echo) | Moet **laag** bij boot, anders zet de ESP32 de flash op 1,8 V en **start hij niet meer**. De 2 kΩ naar GND doet dat automatisch — de deler beschermt hier. |
| **GPIO 15** (achter-Echo) | **Laag bij boot onderdrukt de ROM-banner** (`ets Jul 29 2019…`, `rst:0x…`). Onze eigen `=== ESP32 ROVER STARTING ===` blijft gewoon zichtbaar. Cosmetisch, geen fout. |

> **Restrisico bij GPIO 12:** als er een reset plaatsvindt *precies tijdens* een
> meting (~0,5 ms), staat de pin hoog en start de ESP32 in de verkeerde
> flash-modus. Oplossing is dan simpel: **stroom eraf en weer op** terwijl de
> sensor niets ziet. Er is geen vrije pin meer om naar uit te wijken (alleen
> RX0/TX0 zijn over), dus we accepteren dit en documenteren het.

### ⚠️ Valse echo's — opgelost met een mediaanfilter

Tijdens de eerste meting met de rover-firmware bleek de HC-SR04 **af en toe een
losse uitschieter** te geven:

```
dF = 11, 12, 11, 12, ...   ← stabiel
dF = 2 of 20                ← 1-2% van de metingen, volledig fout
```

Eén zo'n waarde was genoeg om de obstakel-noodstop te laten omklappen — vandaar
de flikkerende `SAFETY`-regels. De afstand zelf was nooit het probleem.

**Oplossing:** `median3()` in `main.cpp` — mediaan over de laatste 3 metingen.
Een losse uitschieter verdwijnt, en 2 van 3 timeouts komen er nog steeds door
(dus een echt kapotte sensor wordt niet gemaskeerd).

**En hysterese** op de noodstop: trigger onder **10 cm**, pas vrijgeven boven
**15 cm**. Zonder hysterese flikkert de melding zodra de afstand op de grens
staat.

### ✅ Non-blocking sinds 2026-11-29

De sensoren worden **niet meer met `pulseIn`** gelezen. Dat blokkeerde Core 0 tot
**2 × 30 ms per 10 ms-cyclus** — de 1 kHz-loop stond stil, en dat was eerder de
oorzaak van het onzichtbare AP (plan §2G).

Nu:

| | |
|---|---|
| **Trigger** | 10 µs puls — de enige blokkade die overblijft |
| **Meten** | interrupt op **beide flanken** van de Echo (`micros()` op rising/falling) |
| **Timeout** | bewaakt in de 1 kHz-loop, niet met een blokkerende wachtlus |
| **Volgorde** | sensoren wisselen elkaar af (`US_INTERVAL_MS 40`) → elk om de 80 ms, boven de 60 ms die de datasheet voorschrijft |

Geverifieerd: dezelfde afstanden als met `pulseIn` (voor 11–13 cm, achter 6 cm),
zonder één valse melding.

---

## 🔋 Accu, BMS en laden — **de cellen zijn ONBESCHERMD**

> ⚠️ **Dit is de gevaarlijkste sectie van het project. Lees hem helemaal.**

De bestelde cellen zijn **Samsung INR18650-35E** (art. `OT8081`): 3400 mAh, 8 A
continue ontlading, flat top, **`Protected: No`**. Er zit dus géén
beschermingsprintje in de cel.

| Bescherming | Aanwezig |
|---|---|
| Over-ontlading | ❌ (firmware-grens 6,6 V is de enige actieve rem) |
| Over-laden | ❌ |
| Kortsluiting | ❌ — de cel levert **8 A**, een kortsluiting wordt heet en snel gevaarlijk |

### Wat er daarom tussen moet: 2S BMS (`OT3681`, €2,00)

Het 2S BMS-bordje (17,5 × 17,5 mm) beveiligt tegen over-ontladen, overladen en
kortsluiting. Ondanks de naam gebruiken **wij hem alleen als beveiliging**, niet
om te laden.

```
   Houder 1: [+] ●────────────────● P+ ──[ schakelaar ]──► de rest van de rover
             [-] ●──┐
                  │  ← serie
   Houder 2: [+] ●──┘            ┌─ BM  (middenaftakking — verplicht!)
             [-] ●────────────────● P− ────────────────────► GND
```

**Hoofdschakelaar:** tuimelschakelaar **KCD1 ON/OFF, 6 A/250 V, 2-pin** (`OT3785`,
€1,99). SPST, paneelmontage, 21 × 15 × 13 mm. De BMS mag max **5 A** leveren, dus
deze 6 A-schakelaar heeft genoeg marge (schatting: de motoren trekken samen ~3 A
bij stall). Zet hem in de **`P+`-lijn**, ná de BMS.

| Onderdeel | SKU | Prijs |
|---|---|---|
| 18650 single houder (×2) | `OT2095-B111` | €1,00/st |
| 2S BMS | `OT3681` | €2,00 |
| Tuimelschakelaar KCD1 6 A | `OT3785` | €1,99 |
| Lader 2× 18650 (flat top ✅) | `OT6229` | €15,00 |

- **`BM` moet exact tussen de twee cellen.** Dat is het balanceerpunt. Verkeerd
  aangesloten = de BMS werkt niet of wordt beschadigd.
- Gebruik **twee losse 18650-houders met contacten**, niet de dubbele houder:
  die zet de cellen meestal **parallel** (3,7 V) en dan klopt de hele rover niet meer.
- **Nooit direct aan een 18650 solderen.** Hitte beschadigt de cel. Gebruik houdercontacten.
- **Cellen uit de houder halen:** gebruik een **pull-tab** (een strookje tape of
  een lusje om de cel) en trek recht omhoog. Wrik ze niet met een schroevendraaier
  of mes los — dat beschadigt de celwrap, de isolatie en de contacten.

### ✅ Gemeten (2026-12-06)

| Meting | Waarde |
|---|---|
| Cel 1 (rust) | **4,22 V** |
| Cel 2 (rust) | **4,19 V** |
| Verschil tussen de cellen | **0,03 V** |
| Pack, `P+` vs `P−` (schakelaar aan) | **≈8,4 V** (vol) |
| Buck OUT | **5,0 V** (eerder 5,06 V gemeten) |

> De eerdere meting van **4,00 / 4,00 V** (pack 8,0 V) op **2026-12-05** was de
> **pre-charge**-meting. De definitieve meting is **4,22 / 4,19 V** op
> **2026-12-06**; **#1 is gesloten**.

Het accupack is **gebouwd en gemeten** (BMS aangesloten: `B+` → pack `+`,
`B−` → pack `−`, `BM` → middenpunt).
De **spanningsdeler → GPIO33 is nog open** (#4/#21).

### Laden: externe lader, niet via de BMS

Gebruik de **lader voor 2× 18650 (`OT6229`, €15,00)**: stop beide cellen erin, klaar.
Overlaad- en kortsluitbeveiliging zit erin, en hij werkt met flat-top.

- Laad de cellen **buiten de rover**, in de lader.
- **Beide cellen altijd samen**, zelfde lading, zelfde paar. Nooit mixen.
- De BMS wordt dus niet gebruikt om te laden; hij is de beveiliging tijdens het rijden.
- Het bordje accepteert ook laden op 8,4–9 V, maar daar is een aparte 9 V-bron voor nodig — niet nodig met de externe lader.

### De firmware-grens

De firmware stopt bij **6,6 V** (3,3 V/cel). Dat is *hoger* dan waar de BMS ingrijpt
(~2,5–3,0 V/cel), dus de firmware is de eerste rem. Dat is bewust: de BMS is het
achtervangnet als de code zou vastlopen terwijl de motoren nog draaien.

---

## 🔋 Batterij Spanningsdeler

```
2S 18650 (max 8.4V) ──┬──▶ ESP32 ADC (max 3.3V)
                      │
                     [100kΩ]
                      │
                     [100kΩ]
                      │
                     [10kΩ]
                      │
                     GND

Boven: 200kΩ (2× 100kΩ in serie), onder: 10kΩ
Ratio: 21:1
Vout = Vin × 10/210 → Vout_max = 8.4V / 21 = 0.4V ✓ Veilig voor ESP32 ADC (0-3.3V)

Meet op GPIO 33 (ADC1_CH5, input only)
✅ ADC1 - werkt NORMAAL met actieve WiFi, geen workaround nodig!

De deler tikt af op de pack-spanning **ná de schakelaar** (en ná de BMS), zodat
hij **0 V** leest als de rover uit staat.
```

De 200k/10k-deler zit op het **carrier-board** (deler-bank); zie
[`mounting.md` §6.2](mounting.md#62-accu-200k10k).

> De 200k/10k-keten (2× 100k in serie + 10k) is hoogohmig (~40 µA). Prima voor
> een indicatie, maar verwacht geen laboratoriumnauwkeurigheid — de ESP32-ADC is
> ruisig. Kalibreren met een multimeter is sprint 2-werk.

---

<a id="fysiek-aansluiten-voeding"></a>
## 🔌 Fysiek aansluiten — voeding

Dit is de **verdeelbekabeling van de voeding** (`P+`/`P−`): zekering, schakelaar,
sterpunten en de aftakkingen naar TB6612, buck, ESP en spanningsdeler. De
signaalbekabeling (encoders, sensoren) staat in de rest van dit document en in
#22. Onderdelen: zie [`bom.md` §Voeding & bekabeling](bom.md#voeding-bekabeling).

> ⚠️ **Geen breadboard of losse jumpers in het voedingspad** — gotcha 23. Alles
> gesoldeerd, met krimpkous en trekontlasting.

### Topologie

```
BMS P+ ──[XT30 pen 1]──[zekering]──[KCD1]──● STERPUNT + ●── 20AWG ── TB6612 VM
                                             ├── 22AWG ── buck IN+
                                             └── 26AWG ── deler-top (200k)

BMS P− ──[XT30 pen 2]──20AWG─────────────────● STERPUNT − ●── 20AWG ── TB6612 vermogens-GND (GND_VM, GND_AUX)
                                             ├── 22AWG ── buck IN−
                                             ├── 22AWG ── GND-rail
                                             │             ├── ESP32 GND
                                             │             ├── TB6612 logica-GND (22AWG)
                                             │             ├── sensoren GND (HC-SR04 ×2, encoderprintjes ×2)
                                             │             └── 1k/2k-delerbodems (26AWG)
                                             └── 26AWG ── deler-10k

Buck OUT+ ──JST-XH── ESP32 VIN
           ├── 22AWG ── HC-SR04 VCC ×2
           └── 22AWG ── encoderprintjes VCC ×2

Buck OUT− ──JST-XH── GND-rail (ESP GND)   (5 V-retour)
```

De sterpunten zijn de **enige** plek waar de voedingstakken samenkomen. Elk
verbruik heeft een eigen draad vanaf het sterpunt of (voor signaal-GND) vanaf de
GND-rail; er wordt niets doorgelust. Zo loopt de motorstroom niet door de GND van
de ESP of de spanningsdeler. De **GND-rail** wordt vanaf het −sterpunt gevoed
(22 AWG) en verdeelt alleen signaal-GND. De **5 V-aftakking** loopt vanaf
`Buck OUT+` naar de ESP, de twee HC-SR04's en de twee encoderprintjes; de retour
van die 5 V-rail loopt via `Buck OUT−` naar de GND-rail.

Zie [`mounting.md` §3–4](mounting.md#3-board-rails) voor de board-rails,
sterpunten en de montage op de Romi. Het pack zelf zit in de **Romi-accubox**: de
BMS zit in de box en `P−` gaat met **20 AWG** via de **XT30** en **J1** naar het
−sterpunt — zie
[`mounting.md` §7.2](mounting.md#72-accupack-in-de-romi-accubox-optie-a).

> **Eén XT30, één board-voedingsingang.** De **enige XT30** is het
> pack-connectorpaar in de **boxwand/chassis**, tussen BMS en zekering (pen 1 =
> `P+`, pen 2 = `P−`). De **male pigtail** is op het châssis geankerd; **J1 op
> het board is de voedingsingang** (2-pins, geschakelde `P+` en `P−`) en **geen
> XT30**. Alleen de korte J1-kabel steekt de kabel-gap over. Zie
> [`mounting.md` §11.4](mounting.md#114-connector-plan--board-rand-j-reeks-en-begrenzing).

### Kabeldiktes

| Traject | Dikte | Waarom |
|---|---|---|
| Accu → XT30 → zekering → KCD1 → J1 → sterpunt → TB6612 `VM`/`vermogens-GND` (`GND_VM`, `GND_AUX`) | **20 AWG** (≈0,5 mm²) | motorstroom (schatting: samen ~3 A bij stall); korte lengte, verwaarloosbare spanningsval |
| Sterpunt → buck `IN±`, GND-rail (ESP/logica/sensoren) | **22 AWG** (≈0,33 mm²) | schatting: buck/ESP samen ~0,5 A continu |
| Deler (200k/10k) en meetpunt → GPIO33 | **26 AWG** (≈0,14 mm²) | < 1 mA; dun en soepel |
| `AO1/AO2/BO1/BO2` → motoren | **22 AWG** | kort, max ~1,2 A per kanaal continu |

Gebruik **soepel siliconesnoer met fijne litze**, geen massieve installatiedraad:
dat breekt na verloop van tijd door trillingen. Houd de draden zo kort mogelijk.

### Koppelstukken

| Koppelstuk | Waar | Let op |
|---|---|---|
| **XT30** male + female (2 paar besteld; **1 paar gebruikt**) | **boxwand/chassis**, tussen BMS en zekering; pen 1 = `P+`, pen 2 = `P−` | enige pack-connector; **female aan de accuzijde** (geen blootliggende pinnen), male op korte pigtail; **J1 op het board is geen XT30** (board-voedingsingang) |
| **Inline zekeringhouder** 5×20 mm + **5 A traag** | in `P+`, direct na de BMS | traag i.v.m. motor-inrush; nooit overbruggen |
| **WAGO 221**-413/415 | +sterpunt en −sterpunt | ca. 11 mm strippen (handleiding controleren); adereindhuls bij fijn litze; **aders niet vertinnen** (tin is koudvloeibaar en de klem wordt los) |
| **ca. 4,8 mm female spade** + isolatiehuls | KCD1 (2-pin) | breedte op de schakelaar controleren; tang goed knijpen, daarna isolatiehuls erover |
| **JST-XH 2-pin** | buck-uitgang, deler | label **"USB óf buck"** op de buck-uitgang |
| **klem/header of carrier-pads** | TB6612 `VM` + `GND_VM`/`GND_AUX` | 20 AWG past niet betrouwbaar in een 2,54-mm female socket; monteer dit **naast** het 2×8-raster (**9 socket + 7 direct = 16**). Een 2-pins klem mag als beide GND's op dezelfde GND-aansluiting zitten. |
| **Krimpkous 2:1** | elke soldering | richtlijn ca. 2× de aderdikte, volledig over de soldering |
| **Carrier-board (30×42, in bezit)** | alle delers | deler-bank en accu-deler op het carrier-board; zie [`mounting.md` §6](mounting.md#6-delers); geen los 5×7-board nodig |
| **Tie-wraps / P-clips / tape** | kabelmanagement | trekontlasting binnen enkele cm van elke soldering |

### Aansluittabel

| Van → naar | Kabel | Koppelstuk |
|---|---|---|
| BMS `P+` → XT30 pen 1 (female) | 20 AWG rood | XT30 (female aan de accuzijde) |
| BMS `P−` → XT30 pen 2 (female) | 20 AWG zwart | XT30 (female aan de accuzijde) |
| XT30 pen 1 (male) → zekering | 20 AWG rood | gesoldeerd |
| XT30 pen 2 (male) → J1 pen 2 (`P−`) | 20 AWG zwart | J1 = board-voedingsingang |
| Zekering → KCD1 | 20 AWG | ca. 4,8 mm female spade |
| KCD1 → J1 pen 1 (geschakelde `P+`) | 20 AWG rood | J1 = board-voedingsingang |
| J1 pen 1/2 → +/−sterpunt | 20 AWG | op het board (WAGO/soldeerpunt) |
| +sterpunt → TB6612 `VM` | 20 AWG | **klem/header of carrier-pad naast het 2×8-raster** (niet via de 2,54-socket) |
| +sterpunt → buck `IN+` | 22 AWG | soldeereilandje |
| −sterpunt → TB6612 **vermogens-GND** (`GND_VM`, `GND_AUX`) | 20 AWG | **klem/header of carrier-pads naast het 2×8-raster** (niet via de 2,54-socket); motorgnd apart |
| −sterpunt → buck `IN−` | 22 AWG | soldeereilandje |
| −sterpunt → GND-rail | 22 AWG | WAGO/soldeereilandje |
| GND-rail → ESP `GND` | 22 AWG | dupont/JST |
| GND-rail → TB6612 **logica-GND** | 22 AWG | referentie voor STBY/AIN/PWM |
| GND-rail → sensoren `GND` (HC-SR04 ×2, encoderprintjes ×2) | 22 AWG | JST-XH / soldeereilandje |
| −sterpunt → deler-10k | 26 AWG | perfboard |
| Buck `OUT+` → ESP `VIN` | 22 AWG | JST-XH (label "USB óf buck") |
| Buck `OUT+` → HC-SR04 `VCC` ×2 | 22 AWG | JST-XH / soldeereilandje |
| Buck `OUT+` → encoderprintjes `VCC` ×2 | 22 AWG | JST-XH / soldeereilandje |
| Buck `OUT−` → ESP `GND` / GND-rail (5 V-retour) | 22 AWG | JST-XH (label "USB óf buck") |
| Deler-meetpunt → GPIO33 | 26 AWG | dupont female 1-pin |
| TB6612 `AO1/AO2/BO1/BO2` → motoren | 22 AWG | motortabs + krimpkous |

### Stapvolgorde

> ⚠️ **Li-ion en solderen: alleen door een volwassene.** Haal de cellen uit de
> houders voordat je gaat solderen.

1. **Voorbereiden:** cellen uit het pack, pack losgekoppeld, multimeter bij de hand.
2. **Zekering in `P+`:** monteer de inline zekeringhouder direct na de BMS. Zet
   de **enige XT30** tussen BMS en zekering: female (bus) in de boxwand/aan de
   accuzijde, male op een korte pigtail aan de zekeringzijde. De XT30 is
   **2-pins**: pen 1 = `P+`, pen 2 = `P−`. Na de zekering en KCD1 gaan de
   **geschakelde `P+`** en **`P−`** naar **J1** op het board; J1 is de
   board-voedingsingang en **geen XT30**.
3. **KCD1:** ca. 4,8 mm spades aan beide aders (breedte op de schakelaar
   controleren), isolatiehulzen erover, schakelaar in het paneel. Controleer met
   de multimeter dat hij echt onderbreekt.
4. **Sterpunten maken:** +sterpunt en −sterpunt met WAGO's, vastgezet zodat ze
   niet kunnen bewegen.
5. **`+`-pad:** KCD1 → **J1 pen 1** (geschakelde `P+`); J1 pen 1 → +sterpunt.
   Vanaf het +sterpunt 20 AWG naar TB6612 `VM`, 22 AWG naar buck `IN+`, 26 AWG
   naar de bovenkant van de deler (200k).
6. **`−`-pad:** BMS `P−` → **XT30 pen 2** → **J1 pen 2** → −sterpunt met
   **20 AWG** (kort; het pack zit in de Romi-accubox — zie
   [`mounting.md` §7.2](mounting.md#72-accupack-in-de-romi-accubox-optie-a)).
   Vanaf het −sterpunt 20 AWG naar TB6612
   **vermogens-GND** (`GND_VM`, `GND_AUX`), 22 AWG naar buck `IN−` en de
   **GND-rail**, 26 AWG naar de deler-10k. De GND-rail voedt ESP `GND`, TB6612
   **logica-GND** en de sensoren.
7. **Buck-uitgang:** `OUT+`/`OUT−` op een JST-XH, label **"USB óf buck"**.
   `OUT+` gaat naar ESP `VIN`, HC-SR04 `VCC` (×2) en encoderprintjes `VCC` (×2);
   `OUT−` is de 5 V-retour naar de GND-rail.
8. **Deler:** **200k/10k** (2× 100k in serie + 10k) op het **carrier-board**
   (deler-bank, zie [`mounting.md` §6.2](mounting.md#62-accu-200k10k)); meetpunt
   als losse draad naar GPIO33 (nog niet aansluiten).
9. **Afwerken:** krimpkous over elke soldering, trekontlasting met tie-wrap/P-clip,
   draden bundelen zodat niets de wielen raakt.
10. **Meten zonder ESP** (tabel hieronder). Pas als alles klopt: ESP `VIN` en
    GPIO33 aansluiten en de eerste power-on doen.

### Meetcontroles (zonder ESP aangesloten)

| Meting | Verwacht | Werkwijze |
|---|---|---|
| Pack `P+` – `P−`, schakelaar aan | **8,0 V** (6,6–8,4 V) | multimeter op de sterpunten |
| Buck `OUT+` – `OUT−` | **5,0 V** ±0,1 V | op de JST-XH |
| Deler-meetpunt – GND | **0,38 V** bij 8,0 V (0,40 V bij 8,4 V) | 8,0 × 10/210 = 0,381 V |
| `P+` – `P−` vóór inschakelen | **∞ Ω** (alleen met het pack losgekoppeld; anders meet je de BMS/accuspanning) | continuïteit op de bedrading; XT30 los, zekering eruit, schakelaar uit |
| −sterpunt – buck `IN−` | **0 Ω** | 22 AWG vanaf het −sterpunt |
| −sterpunt – GND-rail | **0 Ω** | 22 AWG; voedt ESP, logica-GND en sensoren |
| GND-rail – ESP GND – TB6612 **logica-GND** – buck `OUT−` | **0 Ω** | signaalreferentie; logica-GND via de GND-rail |
| −sterpunt – TB6612 **vermogens-GND** (`GND_VM`, `GND_AUX`) | **0 Ω** | aparte 20 AWG; **eerst de drie GND-pinnen van de TB6612 doormeten** (logica-GND tegen `GND_VM` en `GND_AUX`; zie [`mounting.md` §10](mounting.md#10-montagevolgorde-en-controle)) |
| +sterpunt – −sterpunt | **geen 0 Ω** | nooit een directe kortsluiting |

> De deler meet **0 V** als de schakelaar uit staat: hij zit ná de KCD1. Dat is
> gewenst (rover uit = geen acculezing).

### Valkuilen

- **Zekering alleen in `P+`.** Nooit in `P−` of in de `BM`-lijn; dan werkt de
  BMS-balancering niet meer.
- **Geen ompoolbeveiliging.** Accu verkeerd om = buck en mogelijk ESP dood.
  Controleer `IN+`/`IN−` en de XT30-polariteit twee keer vóór het inschakelen.
- **Nooit USB én buck tegelijk** op de ESP32. Bij programmeren: JST-XH van de
  buck los.
- **Motor-GND niet door de signaal-GND laten lopen.** Eigen 20 AWG vanaf het
  −sterpunt; anders verspringen de ADC-waarden zodra de motoren starten.
- **Geen breadboard/jumpers in het voedingspad** (gotcha 23): contactweerstand
  door trillingen geeft resetten en valse noodstops.
- **Nooit direct aan een 18650 solderen** — gebruik de houdercontacten.
- **Eerste inschakeling zonder ESP** en met de wielen vrij; daarna pas de
  signaal- en sensorbekabeling aansluiten.

---

## 🎯 Encoder Wiring (Pololu magnetisch, 12 CPR) — **Nieuwe pinnen (Option B)**

```
Romi 120:1 motor (extended backshaft):
  Vooras   → Wiel
  Achteras → magneetje (opgeperst op de as)
                ↑
          encoderprintje (hall-sensor)

> **Montage-orde (Pololu): bord eerst, dan magneet.** Zet **eerst het
> encoderprintje** op de motorbeugel vast en pers **daarna pas de magneet** op de
> achteras. Zo bepaalt het bord de positie van de magneet en blijft de
> luchtspleet klein.

Encoderprintje (VCC / GND / A / B):
  VCC → 5V (buck)                      (printje mag 2,7-18V)
  GND → GND-rail (signaal-GND)
  A   → 1k/2k deler → GPIO 14 (links) / GPIO 26 (rechts)
  B   → 1k/2k deler → GPIO 25 (links) / GPIO 27 (rechts)  [VERPLICHT!]

WAAROM DE DELER:
  Het printje wordt op 5V gevoed en zet zijn uitgang dus ook op 5V.
  ESP32-GPIO's zijn NIET 5V-tolerant. Zelfde deler als bij de HC-SR04:

  5V ──[1kΩ]──┬──[2kΩ]── GND
              │
              └──▶ ESP32 GPIO (3,33V)

A (GPIO 14, 26) levert de pulsen, met een CHANGE-interrupt: beide flanken
-> 2x resolutie. B (GPIO 25, 27) bepaalt de RICHTING.

WAAROM B NU VERPLICHT IS (issue #14):
  De teller is MET TEKEN: vooruit = +, achteruit = -. Zonder B liep hij altijd
  op, en dan kan de PID niet achteruit regelen en klopt de snelheid bij draaien
  niet. Op elke A-flank: A==B -> -1, A!=B -> +1.

  ⚠️ Alleen A aansluiten werkt NIET: B blijft dan hoog (pull-up) en de teller
     telt per cyclus +1 en -1 -> netto 0 -> de rover meet 0 snelheid.

  Draai een wiel met de hand VOORUIT -> spd moet POSITIEF zijn. Meet hij
  achterstevoren, draai dan het teken in de ISR om (of verwissel A/B).
```

### Resolutie

| | Waarde |
|---|---|
| Encoder | 12 CPR (pulsen per motoromwenteling) |
| Getelde flanken | 2 (opgaand + neergaand) |
| Gearbox | 120:1 |
| **Ticks per wielomwenteling** | **2880** (12 × 2 × 120) |
| Wielomtrek | π × 70 = 219,9 mm |
| **Resolutie** | **13,10 ticks/mm** |
| Verificatie | 10 wielomwentelingen met de hand = **28.800 ticks** |
| Richting | wiel vooruit → `spd` **positief**; achteruit → **negatief** |

---

## 📐 TCRT5000 4-Kanaals Array Montage

```
Onderkant chassis (kijk van onderen):

    Vooruit rijden →
    
    ┌─────────────────────────────────────┐
    │  L2    L1    R1    R2               │  ← Sensor volgorde
    │  █     █     █     █                │
    │  │     │     │     │                │
    │  ▼     ▼     ▼     ▼                │
    │  └─────────────────────────────────┘
    │        Zwarte lijn (15 mm breed)    │
    └─────────────────────────────────────┘

GPIO mapping:
  L2 (Linksbuiten)  → GPIO 36
  L1 (Linksbinnen)  → GPIO 39
  R1 (Rechtsbinnen) → GPIO 34
  R2 (Rechtsbuiten) → GPIO 35

Afstand sensoren: 15 mm tussen middelpunten
Hoogte boven grond: 3-5mm
```

### ✅ Voeding van de lijnsensoren — **beslissing: 3V3** (2026-11-28)

De bestelde TCRT5000-modules zijn **3-pins digitaal**: `VCC`, `GND` en `OUT`. Ze gaan
op **3V3**; `OUT` is een **binair 0/1-signaal** van 3,3 V-niveau en gaat **direct op de
GPIO** — géén deler. **De firmware leest de pin via de ADC (0/≈4095), dus binair
bruikbaar**; de eigenlijke leeswijze/threshold is **#18** (geen firmwarewijziging hier).

GPIO **34, 35, 36, 39** zijn **input-only en NIET 5V-tolerant**. De module zet zijn
uitgang op voedingsspanning af, dus op 5 V zou er tot 5 V op een 3,3 V-pin komen →
lekstroom naar de 3,3 V-rail → instabiel bord.

| Optie | Status |
|---|---|
| **3V3-voeding, digitale `OUT` direct op de GPIO** | ✅ **gekozen** |
| 5V-voeding + 1k/2k deler per kanaal (4×) | verworpen — onnodige onderdelen en alsnog een 5 V-module op een 3,3 V-board |

Zelfde regel geldt voor de **encoderprintjes** — die draaien wél op 5 V en hebben dus
wél een deler (zie de encodersectie).

### ✅ Praktijk: de uitgang is binair (issue #18)

De lijnsensor slaat in de praktijk **volledig om**: `OUT` is laag (0) of hoog (3,3 V),
met vrijwel niets ertussen. Dat past bij de **3-pins digitale module**: de comparator
op de module maakt er al een **0/1-signaal** van.

> **Let op — hardware en firmware zijn niet hetzelfde.** De **hardware** is een 3-pins
> digitale module, maar de **firmware leest de pin met `analogRead`** en ziet
> **0/≈4095**. Dat is **binair bruikbaar** (drempel `LINE_THRESHOLD`); de eigenlijke
> leeswijze/resolutie valt onder **#18**. Hier is **geen firmwarewijziging** gedaan.

Voor lijndetectie is dat genoeg — zwart/wit onderscheiden is alles wat we nodig
hebben. De gewogen `line_pos` wordt dus een **discrete stand per sensor** in plaats
van een vloeiende positie; de resolutie is niet groter dan vier sensoren.

> **Daarom bij montage testen:** op 3–5 mm boven een **witte** vloer moet de waarde
> hoog blijven en op **zwarte tape** laag. Klopt dat niet, dan is de **montagehoogte**
> verkeerd — niet de sensor.

> ⚠️ **"0" betekent niet "stuk".** Een TCRT5000 die naar het plafond kijkt krijgt geen
> reflectie en geeft **laag**. Dat is de normale rustwaarde. Een hand of papiertje
> ervoor laat hem direct **hoog** worden. Dit kostte ons een valse alarmronde: de
> eerste meting gaf 0 op alle vier en leek op een voedingsfout.

<!-- docs-test:historisch:start -->
### 🗄️ Historisch — validatiemetingen (#18, 2026-11-29; vervallen)

> **Status: historisch / vervallen.** Deze metingen horen bij de eerdere
> **analoge** aanname. Ze zijn bewaard omdat `firmware/src/pinout.h` er nog naar
> verwijst (`LINE_THRESHOLD`), maar de **hardware** is inmiddels de **3-pins
> digitale module**. De getallen hieronder zijn dus **niet** de actuele
> specificatie; de leeswijze/threshold is **#18**.

Alle vier de kanalen zijn gemeten met een testsketch (8× gemiddelde per sample,
12-bit, 11 dB attenuatie):

| Kanaal | GPIO | Min (niets/zwart) | Max (wit papier) | Bereik |
|---|---|---|---|---|
| L2 | 36 | 0 | **3566** | 3566 |
| L1 | 39 | 0 | **3568** | 3568 |
| R1 | 34 | 0 | **3559** | 3559 |
| R2 | 35 | 0 | **3540** | 3540 |

**Conclusies (destijds):**
- Alle vier werken en geven de **volle 3,3 V-slag** (0 → ~3560 counts)
- De vier liggen binnen **30 counts** van elkaar → geen uitschieter, geen slechte soldering
- `LINE_THRESHOLD 2000` was **gevalideerd**: wit geeft geïnverteerd ~535, zwart 4095 — 2000 zit ruim tussen beide

Ook op montagehoogte getest (issue #18): dezelfde vier kanalen, maar nu met het
array **dicht bij een oppervlak** — dus op de hoogte waar ze straks onder de rover
hangen.

| Kanaal | GPIO | Donker | Wit | Marge |
|---|---|---|---|---|
| L2 | 36 | **25** | **3617** | 3592 |
| L1 | 39 | **38** | **3619** | 3581 |
| R1 | 34 | **297** | **3734** | 3437 |
| R2 | 35 | **17** | **3583** | 3566 |

**Conclusie (destijds): geen aanpassing nodig.** Zwart bleef laag (17-300) en wit
zat tegen de verzadiging (3580-3730). Geïnverteerd: wit ~580, zwart ~4045 →
`LINE_THRESHOLD 2000` zat met ~1400 marge aan beide kanten.

> ⚠️ **R1 (GPIO34) had een hogere donkerwaarde: ~300 i.p.v. ~20-40.** Geen
> probleem voor de drempel, maar een lichte onbalans tussen de vier modules.

> **Kanttekening (historisch):** de exacte hoogte is niet gemeten. Bij montage op
> het echte dek is een korte hercontrole verstandig — met de rover op een **witte
> vloer met zwarte tape**.
<!-- docs-test:historisch:end -->

---

## 🔍 MPU6050 Oriëntatie

```
MPU6050 op chassis gemonteerd:

       Vooruit ↑
       
       Z-as ↑ (boven)
       │
       │   X-as → (rechts)
       │  /
       │ /
       └──→ Y-as (vooruit)

Montage: Plat op chassis, chip naar boven.
Let op: Geen magnetometer → yaw drift!
```

> ⚠️ **Deze tekening is nog een aanname.** De module heeft inmiddels **haakse headers**
> en kan dus **niet plat op het dek liggen**. Welke as straks "vooruit", "rechts" en
> "boven" is, hangt van de montage af en moet nog worden vastgelegd — zie **issue #13**.
> De kalibratie-offsets (issue #12) blijven geldig; alleen de as-mapping verandert.

### ⚠️ Kalibratie nodig — deze module heeft offsets (gemeten 2026-11-28)

| Meting (stilstand) | Waarde | Hoort |
|---|---|---|
| Accel plat (Z naar beneden) | `0.08, -0.01, 0.85` → lengte **0,85 g** | 1,00 g |
| Accel verticaal (X naar beneden) | `1.06, -0.01, -0.25` → lengte **1,09 g** | 1,00 g |
| Gyro | **−8,7 / −0,8 / −1,4 °/s** (constant) | ~0 °/s |

De vectorlengte van de zwaartekracht hoort altijd **1,00 g** te zijn. Het verschil tussen
de assen (0,85 vs 1,09) betekent **per-as offsets**.

> **Correctie (2026-11-29):** de grote gyro-offset van −8,7 °/s zit op de **X-as**, niet op
> Z. Dat is juist de as die de **roll**hoek aandrijft — dus zonder kalibratie dreef de
> roll met 8,3 °/s weg. De Z-as (die de yaw aandrijft) had maar −1,14 °/s.

**Gevolgen zonder correctie:**
- roll/pitch staan er een paar graden naast (accel-offsets)
- **yaw loopt weg** — zichtbaar in de telemetrie: `y` blijft oplopen terwijl het bord stil ligt

**✅ Geïmplementeerd in de firmware (2026-11-29, issue #12)**

De firmware meet beide soorten offsets en past ze toe vóór het complementaire
filter. De waarden staan in **NVS** en overleven dus een reboot.

**Hoe het werkt — 6-standen-methode (zelf-detecterend):**

```
1. Zet het bord op de bank, spanning erop.
2. Stuur binnen 3 s een 'C' over de seriele poort.
3. Draai het bord rustig langs deze 6 standen en HOU ELKE STAND ~2 s STIL:
      plat chip boven · plat chip onder · rechterzijde · linkerzijde
      rechtop vooruit   · rechtop achteruit
   Het bord herkent de dominante as zelf - je hoeft niets te drukken.
4. Het bord print elke opgenomen stand en slaat daarna de offsets op.
```

Uit het **paar** (+as omlaag / −as omlaag) volgen ZOWEL de offset als de
**versterking** per as:

```
scale = (plus - min) / 2        off = (plus + min) / 2
```

Dat is nodig omdat de fout niet alleen een offset is: de gemeten
zwaartekrachtlengte was 0,85 g (plat) vs 1,09 g (verticaal) — dat kan alleen als
er een pure offset óf een versterkingsfout in zit. De 6 standen scheiden die
twee.

**Gyro:** tijdens elke rustperiode worden samples gemiddeld → `gyro_off[]`.

**Deelresultaten worden bewaard:** mis je een stand, dan hoef je de volgende
ronde alleen te doen wat nog mist (niet alle 6 opnieuw). Mist er precies één
richting, dan rondt de firmware af met de aanname `schaal = gemiddelde van de
andere assen` — dat staat er dan expliciet bij.

**Verifiëren:** stuur een **`i`** over de seriele poort. De firmware print dan
1× per seconde:

```
IMU r=   0.2 p=  -0.4 y=    0.1 | acc +0.00 +0.00 +1.00 (len 1.00 g) | gyro +0.1 -0.2 +0.3 d/s
```

| Check | Verwacht | Gemeten na kalibratie |
|---|---|---|
| Vectorlengte (`len`) | **1,00 g ± 0,02** | **1,00 g** (was 0,85–1,09) ✅ |
| Gyro bij stilstand | **~0 d/s** | **−0,5 / +0,4 / 0,0** (was −8,3 op X) ✅ |
| `y` (yaw) bij stilstand | loopt niet op | **0,6 °/min** ✅ |

### ✅ Resultaat (2026-11-29)

```
accel offset [g]   : +0.0566  -0.0275  -0.1669
accel schaal       :  1.0084   0.9902   1.0289   (ideaal 1.000)
gyro offset [d/s]  :   -8.27    -1.32    -1.14
```

**Conclusie:** de schaal was bijna perfect 1,00 — de hele fout zat in **offsets**.
Vooral Z had **−0,167 g**, en dat verklaart precies de 0,85 g die plat gemeten werd
(1,00 − 0,167 = 0,83).

**Plat-test (chip naar boven, op tafel):**

```
IMU r=  -0.0 p=   2.9 y=    0.1 | acc -0.04 +0.00 +1.00 (len 1.00 g) | gyro -0.5 +0.4 0.0
```

Roll exact 0°, pitch +2,9° (de USB-stekker tilt het bord iets — `acc_x = −0,04 g`).
Vectorlengte 1,00 g, gyro ~0, yaw-drift ~1 °/min. **Kalibratie geslaagd.**

### ⚠️ Valkuil: het bord moet wel echt van stand veranderen

Twee keer achter elkaar werd alleen `-X` niet opgenomen — de gebruiker deed wel 6
bewegingen, maar één daarvan leverde geen nieuwe richting op (waarschijnlijk omdat
de USB-stekker of de draadjes die ene stand in de weg zitten). Met de
deelresultaat-opslag hoefde daarna alleen `-X` nog.

### ⚠️ Valkuil: GPIO3 = RX0 kan NIET als noodsstop

Zie de noodsstop-sectie verderop — dit kostte bijna de hele kalibratie.

> **Opnieuw kalibreren** kan altijd opnieuw met 'C'. De oude waarden worden
> overschreven.

**Waarom niet via een WS-commando (zoals eerst gepland):** de ESP32 moet
**stil liggen** tijdens de gyro-meting, en de WiFi/WS-kant draait pas ná de
kalibratie. Via de seriele poort kan het in `setup()`, vóór de Core-0-lus
begint — anders zouden twee cores tegelijk de I²C-bus aansturen.

---

## 🧪 Testpunten Checklist (na solderen)

| Test | Verwacht | Werkwijze |
|------|----------|-----------|
| **Accu-pack na BMS** | **6,0–8,4V** | Multimeter op `P+` vs `P−`, schakelaar aan |
| **Accu-draden geen sluiting** | ∞ Ω | Continuïteit `P+`–`P−` **vóór** aansluiten |
| Buck converter OUT | 5,0 V ±0,1 V (gemeten 5,0 V op 2026-12-05; eerder 5,06 V) | Multimeter op buck OUT vs GND — al gedaan, zie §[Fysiek aansluiten — voeding](#fysiek-aansluiten-voeding) |
| ESP32 VIN | 5.0V | Multimeter op ESP32 `VIN` (5 V-ingang; niet `VN` = GPIO39) |
| ESP32 3.3V pin | 3.3V | Multimeter op ESP32 3.3V pin |
| TB6612FNG VCC | 3.3V | Multimeter op TB6612 VCC pin |
| TB6612 logica-GND – `GND_VM` / `GND_AUX` | 0 Ω of ∞ Ω | Continuïteit; **0 Ω = intern doorverbonden → scheiding op het bord niet mogelijk** |
| HC-SR04 VCC | 5V | Multimeter op sensor VCC |
| HC-SR04 Echo (met divider) | <3.3V | Meten tijdens trigger |
| Batterij divider uitgang | <0.5V | Meten op **GPIO33** bij 8.4V bat |
| Encoder A (na 1k/2k deler) | 0 ↔ 3,3V wisselt | Meten op GPIO14/26, wiel langzaam met de hand draaien |
| Motor-duty bij T=100 | max 70 % (≈5,9V gemiddeld) | Firmware-clamp `MOTOR_MAX_DUTY` |
| Alle GND verbonden | 0Ω | Continuïteit metertje |
| Geen kortsluiting VCC-GND | ∞Ω | Meten voor voeding aansluiten |

---

## 📝 Soldervolgorde

1. **Headers/connectoren op breakouts** (TB6612FNG 2×8: **9 socket + 7 direct = 16**; socket: `VCC`, logica-`GND`, `STBY`, `AIN1`, `AIN2`, `PWMA`, `BIN1`, `BIN2`, `PWMB`; direct: `VM`, `GND_VM`, `GND_AUX`, `AO1`, `AO2`, `BO1`, `BO2`; MPU6050 1×8, 4× TCRT5000 via **JST-XH 3p**, HC-SR04 via JST-XH 4p)
2. **Spanningsdelers** — op de **werkbank** op breadboard/perfboard; voor de **rover** op het **carrier-board** (zie [`mounting.md` §6](mounting.md#6-delers)): 1k/2k voor US + encoders, 200k/10k (2× 100k in serie + 10k) voor de accu. Zie gotcha 23.
3. **Accu-pack bouwen**: 2 losse houders in **serie**, `BM` van de **2S BMS** op het middenpunt, dan `P+`/`P−` eruit
4. **Hoofdvoeding**: `P+` (via KCD1-schakelaar) → buck IN+ **en** → TB6612 VM; `P−` → GND — details in §[Fysiek aansluiten — voeding](#fysiek-aansluiten-voeding)
5. **Buck OUT** → ESP32 `VIN`, HC-SR04 `VCC` (×2) en encoderprintjes `VCC` (×2); **TB6612 `VCC` ← ESP32 `3V3`**
6. **Alle signaal-GND** samen (GND-rail via −sterpunt); TB6612 **vermogens-GND** (`GND_VM`, `GND_AUX`) apart naar −sterpunt
7. **Signaal draden** ESP32 → breakouts (check pinout tabel!)
8. **Motor draden** TB6612 AO1/AO2/BO1/BO2 → motoren (Romi: direct op de motorpennen)
9. **Encoder draden** encoderprintje A/B → 1k/2k deler → ESP32 GPIO 14/26 (A) en 25/27 (B). **A én B allebei** — B is verplicht voor de richting (#14)
10. **Visuele inspectie** + multimeter check (incl. geen sluiting op `P+`–`P−`)
11. **Eerste power-on** met USB (geen batterij), check 3.3V/5V rails

---

## ⚠️ Waarschuwingen & Gotchas

1. **⚠️ GPIO 0 = NOODSTOP** (de BOOT-knop op de DevKitC). Input pull-up, actief LOW. **Niet ingedrukt houden tijdens het opstarten** — GPIO0 is een strapping-pin, dan gaat het bord in download-modus.
2. **⚠️ GPIO 1 (TX0)** en **GPIO 3 (RX0)** zijn de UART: **niet als gewone input gebruiken.** GPIO3 als input instellen sloopt de seriele ontvangst (bewezen 2026-11-29 — kostte bijna de hele IMU-kalibratie). Daarom zit de noodstop nu op GPIO0.
3. **GPIO 3 (RX0)**: vrij voor de UART. Wordt NIET meer als noodstop gebruikt.
4. **GPIO 12 (US Front Echo)**: Is strapping pin (MTDI). Werkt na boot, maar **moet laag zijn tijdens boot**! Spanningsdeler zorgt ervoor.
5. **GPIO 15 (US Rear Echo)**: Is strapping pin (MTDO). Moet laag zijn tijdens boot.
6. **GPIO 14, 25, 26, 27**: Encoder pinnen - input met pull-up. **Alle signalen via 1k/2k deler** (encoderprintje draait op 5V). GPIO 34-39 zijn de enige echt input-only pinnen.
7. **GPIO 33** = **ADC1** (accu-deler, werkt normaal met WiFi) · **GPIO 32** = output/PWM (buzzer) · **GPIO 34/35/36/39** = **input-only, digitaal gebruikt** (TCRT5000; de firmware leest via de ADC, zie #18).
8. **I²C op Wire1 (GPIO 16/17)**: Wire0 (GPIO 21/22) conflict met motor driver!
9. **TB6612FNG STBY (GPIO 4)**: Moet HIGH voor motoren werken. Default LOW = motors vrij.
10. **Buck converter**: MP1584 is **vast 5 V** (geen potmeter) — nagemeten 5,0 V (2026-12-05; eerder 5,06 V). **Nooit USB + buck tegelijk** op de ESP32, en let op de polariteit van de accu (geen ompoolbeveiliging).
11. **Motorspanning**: 2S vol = 8,4 V op motoren van 3-6 V. De firmware begrenst op 70 % duty; nooit `MOTOR_MAX_DUTY` verhogen zonder de motoren te vervangen.
12. **Extended backshaft**: het Romi-motorasje moet aan de achterkant uitsteken, anders past de encodermagneet niet. Direct bij uitpakken controleren.
13. **Romi bodemvrijheid ≈ 10 mm**: de TCRT5000's moeten **onder** de bodemplaat, 3-5 mm boven de grond. Niet op het dek monteren.
14. **HC-SR04 voor**: zit geen bracket op de Romi - voorzie een randje aan het zelfgemaakte dek of print er een.
15. **⚠️ Cellen zijn ONBESCHERMD** (INR18650-35E, `Protected: No`): 8 A kortsluitstroom. Nooit kortsluiten, nooit verkeerd om, nooit mixen met een andere cel. Zie de sectie "Accu, BMS en laden".
16. **⚠️ 2S BMS `BM`-pin** moet exact op het middenpunt tussen de twee cellen. Verkeerd aangesloten = geen bescherming of beschadigd bordje.
17. **⚠️ Nooit aan een 18650 solderen** — hitte beschadigt de cel. Gebruik houdercontacten.
18. **⚠️ Laden gebeurt in de externe lader**, cellen buiten de rover. Niet via de BMS laden zonder 9 V-bron.
19. **⚠️ De ESP32 past NIET in een standaard breadboard** — eigen opgave van OTRONIC. Verbind hem met **jumperdraden** naar de opstelling i.p.v. hem erin te prikken.
20. **⚠️ Lijnsensoren op 3V3, digitaal.** De 3-pins TCRT5000-module heeft `VCC`/`GND`/`OUT`; `OUT` gaat **direct op de GPIO** (34/35/36/39), **geen deler**. Die pinnen zijn input-only en niet 5V-tolerant — zie de TCRT5000-sectie.
21. **⚠️ WiFi-taak prioriteit**: de WiFi-taak van de ESP32 draait op **prioriteit 23**. Een eigen taak met hogere prioriteit die blokkeert (zoals `pulseIn`) verhongert de WiFi → het AP wordt onzichtbaar. Onze Core-0-taak staat daarom op **5**.
22. **⚠️ GPIO3 (RX0) nooit als input** — zodra de firmware hem met `pinMode()` instelt, werkt de seriele **ontvangst** niet meer; alleen zenden blijft werken. Dit is extra gemeen omdat het *niet meteen* opvalt: tekens die al in de UART-buffer stonden worden nog gelezen, dus het lijkt te werken. Symptoom: commando's die direct bij het opstarten komen werken, commando's later niet. Zet nooit een knop/sensor op GPIO1 of GPIO3.
23. **⚠️ GEEN breadboard of losse jumpers op de rijdende rover.** Trillingen geven contactweerstand: rare ADC-waarden op de lijnsensoren, wegvallende encoderpulsen, spontane resets en valse noodstops. Op de tafel werkt alles, tijdens het rijden niet — en dan zoek je het in de code terwijl het de stekkertjes zijn. **Voor de rover: solderen** (delers in de draad + krimpkous, of een klein perfboardje), JST-connectors voor wat los moet kunnen, en trekontlasting. Het **Mini Breadboard 170** is gereedschap voor de werkbank (3V3/GND-rail + delers bouwen), geen bouwdeel. Zie issue #22 en §[Fysiek aansluiten — voeding](#fysiek-aansluiten-voeding) voor het voedingspad.
24. **⚠️ Obstakel-rem werkt RICHTINGBEWUST (issue #17)** — zit er iets binnen **10 cm** voor, dan wordt **alleen vooruit** geblokkeerd (per wiel); achteruit en draaien blijven werken, zodat je nooit vastzit. Idem achter. In de telemetrie: `obst.F` / `obst.R` / `obst.on`. Op de bank staat er altijd iets binnen 10 cm → **`Z`** op de seriele poort (of `{"obst":0}`) om de rem uit te zetten; `z` zet hem weer aan.