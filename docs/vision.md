# Visie — mini (Rover → Drone)

## Probleem
Geen marktprobleem, maar een **leerbehoefte**. Er is een gestructureerd, veilig en
plezierig familieproject nodig waarin:

- de kinderen (5, 7, 9) kennismaken met elektronica, programmeren en sensoren;
- de ouder gestructureerd leert een project te draaien waarin een **LLM zoveel
  mogelijk uitvoerend werk** doet, op een verantwoorde manier.

## Doelgroep
- **Primair:** het gezin. De ouder is eigenaar/architect; de kinderen bouwen mee,
  denken mee, leveren creativiteit en pakken kleine klusjes op — de 7- en
  9-jarige zelfstandig, de 5-jarige met begeleiding.
- **Secundair (later):** andere gezinnen, en kopers van bouwpakketten bij een
  latere productieschaal.

## Gewenste eindproducten (gefaseerd)
1. **Zelfrijdende rover** — bestuurbaar vanaf het ground station als basis; daarna
   obstakels vermijden en een ruimte in kaart brengen.
2. **Drone** — het familieproject groeit door naar vliegen.
3. **Zwerm** — meerdere rovers/drones die samenwerken (hoofd-node + slaven).
4. **Productieschaal** — geschikt maken om (zo goedkoop mogelijk) per rover/drone
   te bouwen.

> Fase 1 (de rover) is nu leidend; de rest is richting, niet planning.

## Leerdoelen
- **Kinderen:** basis van elektronica, programmeren en sensoren; leren door te
  doen; ruimte voor eigen creativiteit (o.a. grafisch ontwerp).
- **Ouder:** gestructureerd een project doorlopen én leren om een LLM verantwoord
  in te zetten.

## Aannames
- Er is **geen deadline**: "zo lang als nodig, wanneer het uitkomt".
- Het meeste werk doet de ouder; **grote stappen** (die het meest opleveren) doen
  we samen.
- Fase 1 gebruikt **de bestaande hardware**; er is geen nieuwe aankoop nodig om te
  beginnen.
- De LLM automatiseert weinig-leerzame taken; **keuzes en uitleg blijven bij de
  ouder**.

## Risico's
- **Veiligheid:** Li-ion-cellen, draaiende motoren en solderen met kinderen van
  5–9 jaar. Een volwassene begeleidt altijd; de fysieke noodstop is GPIO0 (BOOT).
- **Leerdoel vs. automatisering:** te veel delegeren → kinderen (en ouder) leren
  vooral *kijken* in plaats van *doen*.
- **Scope-creep:** drone, zwerm en productie naast de rover. Regel: eerst de rover
  af.
- **Grafiek-spoor te breed:** dashboard, creatief ontwerp én visueel programmeren
  tegelijk is te veel → faseren (eerst dashboard + creatief ontwerp, visueel
  programmeren pas als de rover betrouwbaar rijdt).
- **Budget:** het budget is **overschreden**: **€167,66 gebruikt + ≈€22,45 te
  bestellen ≈ €190** tegen een doel van **~€150** (**≈+27%**). Elke uitbreiding
  moet worden afgewogen; de **goedkope variant (#41)** loopt als mitigerend spoor
  mee.
- **Fysieke afwerking:** de Romi-aandrijflijn + encoders zijn **binnen**
  (geverifieerd **2026-12-05**, #1 gesloten). Alleen montage/verificatie
  (**#5 → #10 → #6 → {#14/#15/#9}**, poort **#48**) schuift nog; er zijn geen
  open levertijden meer.

## Constraints
- **Budget:** ~€150 **totaal voor het hele project tot nu toe** (inclusief de al
  bestelde Romi/accu-onderdelen); overschrijden alleen in overleg en met een goede
  afweging. **Stand 2026-12-06:** **€167,66 gebruikt + ≈€22,45 te bestellen
  ≈ €190** (**≈+27%**); de goedkope variant (#41) is het mitigerende spoor.
- **Hardware (bestaand):** ESP32 DevKitC V1, TB6612FNG, 2× HC-SR04, MPU-6050,
  4× TCRT5000, 2S 18650 + MP1584 buck, Pololu Romi + encoders.
- **Communicatie:** Nederlands voor docs, Engels voor code en commits
  (Conventional Commits).
- **Merk:** logo in alle publicaties; copyleft-licenties; logo = merk voorbehouden.
- **Proces:** LLM-werk gaat via branches en PR's; `main` is beschermd.
