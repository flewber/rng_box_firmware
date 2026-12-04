# Rules for agents (firmware repo)

The rules, plan, status, tasks and decisions for this project live in
`flewber/rng_box_planning`. Read its AGENTS.md, STATUS.md and QUESTIONS.md before working
here, and claim a task there before writing code. That repo and this one are the single
source of truth for the RNG box.

Firmware-specific rules:
- No radio code or libraries; the hardware has none (D001).
- Pin map: context/integration-plan.md in the planning repo. Do not change pins without a
  decision there.
- Power: the device runs under a hard power latch (D003). Drive HOLD (GP15) high first
  thing at boot, never write flash on routine wakes, and always hibernate the panel before
  releasing HOLD.
- Keep the code publishable: the recipient will audit it (no secrets, no telemetry).
- No em-dashes in anything written for Alec.
