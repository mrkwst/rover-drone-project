# Sprint 01 — Mijlpaal 1: de rover rijdt op afstand

- **Mijlpaal:** M1 — zie [`roadmap.md`](../roadmap.md) en [`vision.md`](../vision.md)
- **Status:** ⏳ **wacht op levering** — de Romi/accu-onderdelen zijn nog onderweg.
  Zodra ze er zijn gaan de `blocked`-issues naar `ready` en start de rijtest.

## Sprintdoel (meetbaar)
Vanaf het ground station rijdt de rover vooruit/achteruit en draait; de telemetrie
toont de encodersnelheid; de PID **volgt het setpoint binnen ~10%**; de
obstakelstop grijpt in; de noodstop werkt. Poort: **#48**.

## Werk

### 1. Aandrijving + encoders (hardware)
| Issue | Taak | Status |
|---|---|---|
| #5 | Chassis-assemblage (Romi) | `blocked` · area:hardware |
| #10 | Encoder-verificatie — 28.800 ticks | `blocked` · area:hardware |
| #14 | Encoder-richting via kanaal B | `ready` · area:firmware |

### 2. Voeding + harness (hardware)
| Issue | Taak | Status |
|---|---|---|
| #11 | Accu-pack + 2S BMS | `blocked` · area:hardware |
| #21 | Accu-monitor kalibreren | `blocked` · area:hardware, area:firmware |
| #22 | Definitieve bekabeling solderen | `blocked` · area:hardware |
| #6 | Elektronica op het chassis monteren | `blocked` · area:hardware |

### 3. Rijden, PID, veiligheid (firmware)
| Issue | Taak | Status |
|---|---|---|
| #9 | WiFi/WS + WASD rijden | `blocked` · area:firmware, area:groundstation |
| #15 | PID tunen (ramp-test) | `ready` · area:firmware |
| #17 | Obstakelstop richtingbewust | `ready` · area:firmware |
| #37 | STBY-fix (motoren aan bij rijden) | `ready` · area:firmware |
| #38 | PID-in-manual-fix | `ready` · area:firmware |
| #26 | Windup-fix | `ready` · area:firmware |

### 4. Poort + integratie
| Issue | Taak | Status |
|---|---|---|
| #48 | **Rijtest M1 eind-tot-eind** (nieuw) | `blocked` · area:firmware |
| #19 | Dashboard (verificatie op Windows) | `ready` · area:groundstation |

## Volgorde
1. **#5 → #10 → #14** — aandrijving + encoders kloppend
2. **#11 → #21 → #22 → #6** — voeding + harness
3. **#9 → #15 → #17 → #37/#38/#26** — rijden, PID, veiligheid
4. **#48** — eind-tot-eind poort; daarna **#19** op Windows

## Definition of done (sprint)
- [ ] Rover rijdt via WASD; encodersnelheid klopt met de hand (28.800 ticks)
- [ ] PID volgt setpoint binnen ~10% (bank: gebruik `spd.outL/outR`)
- [ ] Obstakelstop (richtingbewust) en noodstop werken; motortimeout werkt
- [ ] Definitieve harness (geen jumpers); accu-monitor gekalibreerd
- [ ] #48 afgerond met resultatenverslag

## Notities
- **Labels:** deze sprint gebruikt `ready`/`blocked` + `area:*`. De bestaande
  `sprint-*`- en functielabels (firmware/hardware/safety) blijven staan.
- **Board:** de kolommen (Sprint backlog / In Progress / Done) bijwerken vereist de
  `gh project`-scope; de sprint is ook zonder board leesbaar via dit bestand.
- **Productiespoor (#41):** kostenupdate per rover hoort bij afronding van M1.
