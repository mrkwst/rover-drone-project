# 0001 - OpenCode agent-workflow in deze repo

- **Status:** geaccepteerd (2026-11-30)
- **Context:** We willen op een verantwoorde manier een LLM (OpenCode-agents)
  inzetten voor dit familieproject. De globale agents/commands staan in
  `~/projects/project_assistant/opencode-setup` (V2). Deze repo heeft alleen de
  **projectspecifieke** bestanden en GitHub-instellingen nodig. Er bestond al
  eigen CI, issue-templates, een PR-template en hardware-docs die niet
  overschreven mochten worden. Tot nu toe werd alles direct op `main` gecommit.
- **Opties:**
  1. Template-CI en -bestanden kopiëren → past niet (Python-template vs.
     PlatformIO/pytest/Unity-CI).
  2. Alleen een `AGENTS.md` toevoegen → mist afdwingbare grenzen (push naar `main`).
  3. Projectspecifieke setup: `AGENTS.md` + `opencode.json` met permissies,
     docs-skeletten en labels, zonder bestaande bestanden aan te raken.
- **Keuze en reden:** optie 3. `AGENTS.md` stuurt elke agent met de juiste
  `pio`/`pytest`-commando's en veiligheidsregels (dit project bestuurt fysieke
  hardware). `opencode.json` blokkeert pushes naar `main` en force-pushes **vanuit
  OpenCode**; de terminal van de gebruiker mag bewust nog steeds kleine commits
  direct op `main` doen. Docs-skeletten (`vision`/`design`/`roadmap` + ADR-template)
  worden door de gebruiker/architect gevuld, niet met verzonnen inhoud.
- **Gevolgen:**
  - Agents werken voortaan via branches en PR's; één issue = één PR.
  - `main` is beschermd: PR verplicht, verplichte checks **Build Firmware**,
    **Firmware Native Unit Tests**, **Ground Station Tests** en
    **Documentation Check**; force-push en branch-deletion geblokkeerd; ook voor
    admins (geen bypass). `Lint Firmware Code` staat bewust buiten de verplichte
    checks (CI-tolerant).
  - Nieuwe status-/gebiedslabels: `ready`, `blocked`, `needs-refinement`,
    `in-progress` en `area:firmware|groundstation|hardware|docs|sim|autonomy`.
  - Docs in het Nederlands; code en commits in het Engels (Conventional Commits).
  - Dit document vervangt de eenmalige opdracht `AGENT_WORKFLOW_SETUP.md`.
- **Gerelateerd:** `AGENTS.md`, `opencode.json`, `docs/vision.md`.
