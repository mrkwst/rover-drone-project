# Sprint 01 — Mijlpaal 1: de rover rijdt op afstand

- **Mijlpaal:** M1 — zie [`roadmap.md`](../roadmap.md) en [`vision.md`](../vision.md)
- **Status:** 🟡 **deels klaar** — alleen de **Romi-aandrijflijn + encoders** worden
  nog verwacht (levering **2026-12-05**); de overige onderdelen zijn binnen en het
  **accupack is gebouwd**. Assemblage (#5) wacht op de Romi; de spanningsdeler
  (#4/#21) is nog open. Zodra de Romi er is gaan de `blocked`-issues naar `ready`
  en start de rijtest.

## Sprintdoel (meetbaar)
Vanaf het ground station rijdt de rover vooruit/achteruit en draait; de telemetrie
toont de encodersnelheid; de PID **volgt het setpoint binnen ~10%**; de
obstakelstop grijpt in; de noodstop werkt. Poort: **#48**.

## Werk

### 1. Aandrijving + encoders (hardware)
| Issue | Taak | Status |
|---|---|---|
| #5 | Chassis-assemblage (Romi) | `blocked` · area:hardware |
| #10 | Encoder-verificatie — 2880 ticks/slag (28.800 per 10 slagen) | `blocked` · area:hardware |
| #14 | Encoder-richting via kanaal B | `blocked` · area:firmware |

### 2. Voeding + harness (hardware)
| Issue | Taak | Status |
|---|---|---|
| #11 | Accu-pack + 2S BMS | `in-progress` · area:hardware |
| #21 | Accu-monitor kalibreren | `blocked` · area:hardware, area:firmware |
| #22 | Definitieve bekabeling solderen | `blocked` · area:hardware |
| #6 | Elektronica op het chassis monteren | `blocked` · area:hardware |

### 3. Rijden, PID, veiligheid (firmware)
| Issue | Taak | Status |
|---|---|---|
| #9 | WiFi/WS + WASD rijden | `blocked` · area:firmware, area:groundstation |
| #15 | PID tunen (ramp-test) | `blocked` · area:firmware |
| #17 | Obstakelstop richtingbewust | `blocked` · area:firmware |
| #37 | STBY-fix (motoren aan bij rijden) | `blocked` · area:firmware |
| #38 | PID-in-manual-fix | `blocked` · area:firmware |
| #26 | Windup-fix | `blocked` · area:firmware |

### 4. Poort + integratie
| Issue | Taak | Status |
|---|---|---|
| #48 | **Rijtest M1 eind-tot-eind** (nieuw) | `blocked` · area:firmware |
| #19 | Dashboard (verificatie op Windows) | `blocked` · area:groundstation |

## Volgorde
1. **#5 → #10 → #14** — aandrijving + encoders kloppend
2. **#11 → #21 → #22 → #6** — voeding + harness
3. **#9 → #15 → #17 → #37/#38/#26** — rijden, PID, veiligheid
4. **#48** — eind-tot-eind poort; daarna **#19** op Windows

## Definition of done (sprint)
- [ ] Rover rijdt via WASD; encodersnelheid klopt met de hand (2880 ticks/slag, 28.800 per 10 slagen)
- [ ] PID volgt setpoint binnen ~10% (bank: gebruik `spd.outL/outR`)
- [ ] Obstakelstop (richtingbewust) en noodstop werken; motortimeout werkt
- [ ] Definitieve harness (geen jumpers); accu-monitor gekalibreerd
- [ ] #48 afgerond met resultatenverslag

## Notities
- **Accupack (pack-deel):** gebouwd en gemeten — cellen 4,00/4,00 V, pack 8,0 V,
  buck 5,0 V. **#11 blijft `in-progress`**: aankoppelen (deler #4/#21, USB eruit,
  eerste accutest) is nog open.
- **Labels:** deze sprint gebruikt `ready`/`blocked` + `area:*`. De bestaande
  `sprint-*`- en functielabels (firmware/hardware/safety) blijven staan.
- **Board:** de kolommen (Sprint backlog / In Progress / Done) bijwerken vereist de
  `gh project`-scope; de sprint is ook zonder board leesbaar via dit bestand.
- **Productiespoor (#41):** kostenupdate per rover hoort bij afronding van M1.
