# Roadmap — mini (Rover → Drone)

Elke mijlpaal begint met de **kleinste versie die waarde bewijst**, met een
**meetbare uitkomst**, de grootste **risico's** en de **spikes** (wat we eerst
moeten uitzoeken). Zie ook [`vision.md`](vision.md).

> **Productieschaal** (goedkope variant, zie issue #41) loopt als **doorlopend
> spoor** mee vanaf mijlpaal 1: elke mijlpaal levert een kostenupdate per rover.

---

## Mijlpaal 1: De rover rijdt op afstand
Grotendeels **code-klaar**. Alleen de **Romi-aandrijflijn + encoders** worden nog
verwacht (levering **2026-12-05**); alle overige onderdelen zijn binnen en het
**accupack is gebouwd** (cellen 4,00/4,00 V, pack 8,0 V, buck 5,0 V). Assemblage
(#5) wacht op de Romi; de spanningsdeler (#4/#21) is nog open.
- **Uitkomst (meetbaar):** vanaf het ground station rijdt de rover vooruit/
  achteruit en draait; de telemetrie toont de encodersnelheid en de PID **volgt
  het setpoint binnen ~10%**; de obstakelstop grijpt in; de noodstop werkt.
- **Belangrijkste onderdelen:** Romi + encoders monteren, encoder-verificatie,
  WASD-besturing, PID-tuning.
- **Risico's:** encoder-richting/CPR-omrekening, PID-instabiliteit,
  draadbreuk/soldeerwerk.
- **Spikes:** de 2880-tick-encodertest (28.800 ticks per 10 wielslagen); de PID-ramp op de bank.

## Mijlpaal 2: Autonoom op een parcours
- **Uitkomst (meetbaar):** de rover volgt zelfstandig een lijn op een eenvoudig
  parcours en stopt/omzeilt obstakels; slaagt bijv. **8 van 10 runs** zonder
  ingrijpen.
- **Belangrijkste onderdelen:** lijnvolgen, richtingbewuste obstakelstop,
  veiligheidstimeout.
- **Risico's:** lijnsensorkalibratie per ondergrond; valse obstakelmetingen
  (sonar-ruis).
- **Spikes:** regelstrategie voor lijnvolgen; sonar-ruis meten.

## Mijlpaal 3: De ruimte in kaart brengen
- **Uitkomst (meetbaar):** het ground station toont een **2D-kaart/plot** van de
  afgelegde route + waargenomen obstakels voor één kamer.
- **Belangrijkste onderdelen:** odometrie (encoders + IMU-fusie), mapping-weergave.
- **Risico's:** drift zonder absolute referentie; kaartkwaliteit.
- **Spikes:** odometrie-drift meten; eenvoudige occupancy-methode kiezen.

## Mijlpaal 4: De drone
- **Uitkomst (meetbaar):** de drone **hangt stabiel (hover)** en volgt een
  eenvoudige opdracht (bijv. opstijgen → 1 m → landen).
- **Belangrijkste onderdelen:** frame/ESC/IMU-fusie (nieuw hardwarepad).
- **Risico's:** veiligheid (lucht), regelgeving, **budget** (grootste kostenpost).
- **Spikes:** platformkeuze (kant-en-klaar vs. zelfbouw); stabilisatiefilosofie.

## Mijlpaal 5: Zwerm (richting) + productieschaal
- **Uitkomst (meetbaar):** **twee rovers** tegelijk bestuurbaar via één ground
  station/broker; `id`-adressering werkt; kostenraming per rover.
- **Belangrijkste onderdelen:** broker (MQTT) op de Pi, ESP-NOW, de goedkope
  variant (#41).
- **Risico's:** SoftAP-limiet (~4 clients), latency bij teleoperatie, complexiteit.
- **Spikes:** broker op de Pi; ESP-NOW-bereik.

---

## Gerelateerd
- Visie: [`vision.md`](vision.md) · Ontwerp: [`design.md`](design.md)
- Geparkeerd: #39 (CAD/foto's), #40 (zon), #41 (goedkope variant), #42 (zwerm)
