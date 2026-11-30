# 0002 - Communicatie-architectuur

- **Status:** voorgesteld (2026-11-30)
- **Context:** De rover moet met het ground station communiceren. Fase 1 (M1-M3)
  is één rover; later (M5) moet een zwerm werken. Het bestaande protocol is
  WebSocket-JSON rechtstreeks tussen rover en ground station.
- **Opties:**
  1. **WS JSON rechtstreeks** rover↔ground station (huidig).
  2. **MQTT-broker** op de Pi; rover en ground station pub/sub'en.
  3. **Web-UI op de ESP32 zelf** (server-gerenderde besturing).
- **Keuze en reden:** optie 1 voor M1-M3, met optie 2 als logische opvolger voor
  de zwerm (M5, #42). Optie 1 is laag-latent, heeft geen extra component nodig en
  is al gebouwd en getest. Optie 3 belast de ESP32 met UI-werk en schaalt slecht
  naar meerdere nodes.
- **Gevolgen:**
  - Berichten dragen nu al een `id` (0 = broadcast), zodat adressering/filtering
    later zonder protocolbreuk kan (#42).
  - De netwerklaag zit geïsoleerd in `comms.cpp`, zodat de overstap naar MQTT
    (optie 2) op één plek blijft.
- **Gerelateerd:** `comms.cpp`, `pinout_reference.md`, design.md, #42.
