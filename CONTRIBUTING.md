# Contributing to Rover-Drone Project

Welcome! This project is a family learning project. Contributions from family members are encouraged!

## Quick Start

```bash
# Clone repo
git clone <repo-url>
cd rover-drone

# Build firmware
cd firmware
pio run

# Native unit tests (pure logica, geen hardware nodig)
pio test -e native

# Test ground station (syntax + tests tegen de nep-rover)
cd ../groundstation
python3 -m py_compile ws_test.py dashboard.py sim_rover.py
python3 -m pytest -q
```

> De repo staat op `mrkwst/rover-drone-project`. De CI draait bij elke push:
> firmware bouwen, `pio check`, de native unit-tests (`pio test -e native`),
> de Python-syntax + `pytest` (tegen de nep-rover) en een bestanden-check.

## Commit Convention

Use [Conventional Commits](https://www.conventionalcommits.org/):

```
<type>(<scope>): <subject>

<body>

<footer>
```

### Types
| Type | Description |
|------|-------------|
| `feat` | New feature |
| `fix` | Bug fix |
| `docs` | Documentation only |
| `style` | Formatting, no code change |
| `refactor` | Code restructuring |
| `test` | Adding tests |
| `chore` | Maintenance, build, deps |
| `safety` | Safety-critical changes |

### Examples
```
feat(firmware): add PID auto-tune mode
fix(groundstation): handle WS reconnection
docs: update pinout reference card
safety(firmware): add watchdog timeout
```

## Branch Strategy

Dit is een **familieproject**, geen team-repo. In de praktijk werken we direct op
`main` (kleine, vaak docs-only commits), en de CI controleert elke push. De
onderstaande structuur is er voor als er grotere wijzigingen komen:

```
main          → de werkbranch; kleine commits mogen direct
feature/*     → grotere features (mag, hoeft niet)
bugfix/*      → bugfixes
safety/*      → veiligheidskritische fixes
```

## Pull Request Process

Voor grotere wijzigingen (of als je wilt oefenen met PR's):

1. Maak een branch vanaf `main`
2. Duidelijke commits (Conventional Commits)
3. Lokaal testen (`pio run`, `python -m py_compile`)
4. PR openen tegen `main`
5. Vul het PR-template in
6. Zelf-reviewen, dan mergen

> Kleine fixes en documentatie gaan bij dit project direct naar `main` — de CI
> vangt een kapotte build toch wel op.

## Safety First

**This controls physical hardware.** Always consider:

- Emergency stop must work (button, timeout, WS disconnect)
- Battery critical voltage = immediate motor stop
- Command timeout (500ms) = emergency stop
- Battery < 6.6V = hard stop
- No changes to motor control without review

## Hardware Changes

For hardware modifications:
1. Update `docs/wiring.md` and `docs/pinout_reference.md`
2. Update `firmware/src/pinout.h` if GPIO changes
3. Test on breadboard first
4. Verify with multimeter before powering ESP32

## Code Style

- **C++**: Arduino style, 2-space indent
- **Python**: PEP 8, type hints where useful
- **Comments**: Explain *why*, not *what*
- **Safety comments**: Prefix with `SAFETY:`

## Releasing (versiebeheer)

- **Versienummer:** [SemVer](https://semver.org). `FW_VERSION` in
  `firmware/src/version.h` is de **bron van waarheid** en verschijnt in de
  telemetrie als `fw` (issue #36).
- **Changelog:** houd `CHANGELOG.md` bij ([Keep a Changelog](https://keepachangelog.com/)).
- **Checklist om te taggen:**
  1. CI groen
  2. `FW_VERSION` gelijk aan het tagnummer (bv. beide `0.1.0`)
  3. `CHANGELOG.md` bijgewerkt (`Unreleased` → versie + datum)
  4. Status-tabel in de README klopt
- **Tag + release:**
  ```bash
  git tag -a v0.1.0 -m "v0.1.0"
  git push origin v0.1.0
  gh release create v0.1.0 --generate-notes
  ```

## Testing

Before PR:
```bash
# Firmware
cd firmware && pio run

# Firmware: pure logica, native (geen hardware)
cd firmware && pio test -e native

# Ground station
cd groundstation && python3 -m py_compile ws_test.py dashboard.py sim_rover.py
cd groundstation && python3 -m pytest -q       # tests tegen de nep-rover (#25)

# Docs check
ls README.md docs/wiring.md docs/pinout_reference.md
```

## Questions?

Ask in GitHub Discussions or open an issue with `question` label.