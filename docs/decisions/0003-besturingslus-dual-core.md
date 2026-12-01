# 0003 - Besturingslus (dual-core)

- **Status:** voorgesteld (2026-11-30)
- **Context:** De ESP32 is dual-core (ESP32 DevKitC V1). De PID-regellus moet
  stabiel op 100 Hz lopen terwijl het netwerk (WiFi + WebSocket) en de veiligheid
  ook aandacht vragen. Netwerkwerk kan de regelus verstoren.
- **Opties:**
  1. **Dual-core:** Core 0 = realtime (motoren, encoders, PID, veiligheid);
     Core 1 = netwerk (WiFi-AP + WebSocket). *Huidig.*
  2. **Single-core superloop:** alles in één `loop()` na elkaar.
  3. **FreeRTOS-tasks met prioriteiten** over beide cores, fijnmaziger verdeeld.
- **Keuze en reden:** optie 1. Het houdt de regelus deterministisch gescheiden van
  netwerk-jitter, is eenvoudig te begrijpen en al bewezen (v0.1.0: Core 0 realtime
  op 1 kHz, Core 1 netwerk). Optie 3 voegt complexiteit toe die fase 1 niet nodig
  heeft.
- **Gevolgen:**
  - Gedeelde toestand tussen cores loopt via `state.*` (met het oog op
    datacommunicatie/atomiciteit). Sinds #33 concreet: commando, setpoints,
    PID-uitgave, noodstop en safety-timeout in één `ControlState`-snapshot
    achter een portMUX; geen losse 64-bit `double` meer tussen de cores. De
    overige gedeelde scalars zijn ≤32-bit en daarmee op de ESP32 atomair.
  - Netwerk- en regelcode blijven strikt gescheiden; geen zwaar werk op Core 0.
- **Gerelateerd:** `main.cpp`, `state.*`, `control.cpp`, `comms.cpp`, design.md.
