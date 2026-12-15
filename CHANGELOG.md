# Changelog

## NeuroReflex 1.1.0

### Highlights

- **Session-Scoped Backlight:** Keeps the display illuminated throughout active PVT-B tests using self-expiring 15 s pulses re-armed on each trial, then restores the normal 5 s timeout on completion, abort, or exit. Menus remain unforced to preserve battery.
- **Persistent Result Details (`NRR2`):** Full summary stats (median RT, delta vs. normal, lapses, early presses, trials, and state) are now persisted across all 14 history slots. View saved runs anytime after closing the app via **History (`L1`) → Details (`R1`)**.
- **Accidental-Exit Protection:** `R2` on the Result screen now returns to Intro rather than exiting immediately (`R2` on Intro exits).
- **Adjustable `DRAINED` Threshold:** Tune sensitivity from **4% to 15%** in 1% steps (default 10%) under **Settings (`L2`)**. Saved across restarts; applies to future tests while keeping historical verdicts intact.
- **Baseline Drift Guard + Non-Destructive Reset:** `DRAINED` runs are automatically excluded from dragging down your rolling 7-test resting normal. You can also manually restart 3-test calibration from Settings (2-press `L2` confirmation) while keeping all previous bars visible on the Trend view.

### Controls

| Screen | L1 | L2 | R1 | R2 |
|---|---|---|---|---|
| **Intro** | History | Settings | Start | Exit |
| **History (Trend)** | Prev run | Next run | Details | Intro |
| **History (Details)** | Prev run | Next run | — | Trend |
| **Settings** | −1% | Reset baseline (2×) | +1% | Intro |
| **Result** | Prev page | Next page | Again | Intro |

### Upgrade & Compatibility

- **Automatic Migration:** Existing `1.0.0` (`NRR1`) history upgrades in place to `NRR2` with checksum validation. Migrated entries show `--` for fields not recorded in 1.0.0.
- **Minimum Kernel Version:** `1.4.0`
- **Artifact:** `NeuroReflex_1.1.0.uapp` (190,956 bytes)
