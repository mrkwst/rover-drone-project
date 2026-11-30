# 0004 - Lokalisatie voor de kaart (M3)

- **Status:** voorgesteld (2026-11-30)
- **Context:** Mijlpaal 3 laat de rover een ruimte **in kaart brengen**. Daarvoor
  is een schatting van de positie/oriëntatie nodig. De rover heeft encoders
  (odometrie) en een MPU-6050 (gyro/accel).
- **Opties:**
  1. **Odometrie op encoders alleen.**
  2. **Odometrie + IMU-fusie** (complementair filter).
  3. **Externe referentie** (AprilTag/UWB) voor absolute positie.
- **Keuze en reden:** optie 2, met optie 1 als basislijn. Encoders alleen driften
  bij het draaien (slip); een gyro corrigeert de oriëntatie goedkoop. Optie 3 is
  nauwkeuriger maar overkill (en duurder) voor één kamer.
- **Gevolgen:**
  - De bestaande `imu.*` (Wire1) en `encoder.*` worden gecombineerd; de fusie is
    pure logica en hoort in `control_logic.h` met native tests.
  - Kalibratie van de MPU (bias) wordt belangrijker; hergebruik de bestaande
    NVS-calibratie.
- **Gerelateerd:** `encoder.*`, `imu.*`, `control_logic.h`, roadmap M3.
