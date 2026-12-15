# NeuroReflex

A 3-minute focus check for the [UNA Watch](https://unawatch.com) that tells you how to train today.
Entry for the UNA App Development Competition, October 2026.

Release notes: [CHANGELOG.md](CHANGELOG.md).

![NeuroReflex](previews/neuroreflex.gif)

It runs the **PVT-B**, the 3-minute Psychomotor Vigilance Task used in sleep and fatigue
research (Basner & Dinges, 2011). The screen turns green at random moments and you tap as fast as you can.

- **Your normal, not an average.** The first 3 tests learn your personal reaction time
  (median of your last 7 rested tests). After that every test is judged against it.
  A **Baseline reset** starts that calibration again without deleting the trend.
- **A decision, not a number.**
  - **PRIMED**: 4% or more faster than your normal with few lapses. Go hard today.
  - **NORMAL**: train as planned.
  - **DRAINED**: slower than the threshold (default 10%, adjustable 4–15%), or 20%+ of
    taps were lapses (500 ms or more). Easy day or rest.
- **Your threshold.** SETTINGS holds the DRAINED threshold at 4–15 % in 1 % steps;
  it is saved in `history.bin` and applies to future tests. Past verdicts keep the
  colour they were given.
- **Trend.** Your last 14 tests, one bar each, coloured by that day's call.
- **Details.** Median, every tap, lapses and early presses. After a restart, HISTORY
  opens any saved run and shows its median, delta, lapses and early presses; the
  per-tap strip belongs to the live result only.
- **Screen stays lit.** A test sends a 15 s backlight pulse at every wait, so the
  screen never goes dark mid-test; leaving the test restores the normal 5 s timeout.

| Button | Action |
|---|---|
| R1 | start / again / next page |
| any of L1, L2, R1 | tap on green |
| L1 on intro | saved tests |
| L2 on intro | settings |
| L1 / L2 on a result | previous / next page |
| L1 / L2 in HISTORY | previous / next saved run |
| R1 in HISTORY | open that run's details |
| R2 | back (result → intro, settings/history → intro); R2 on intro exits |

Settings: L1 lowers, R1 raises the DRAINED threshold; L2 asks twice before resetting
the baseline. The app uses no sensors: buttons, screen, vibration, buzzer, and the
watch's storage for history (`history.bin`, NRR2). The thresholds are personal
settings, not clinically validated.

## How it works

| Path | What |
|---|---|
| `Software/Libs/Sources/PvtEngine.cpp` | PVT-B trial engine and scoring; pure C++ |
| `Software/Libs/Sources/Readiness.cpp` | personal baseline, drift guard, threshold, the call |
| `Software/Libs/Sources/HistoryFile.cpp` | NRR2 flash image, checksum, NRR1 migration |
| `Software/Libs/Sources/Presenter.cpp` | screen logic: buttons in, a drawable frame out |
| `Software/Libs/Sources/Service.cpp` | service process: haptics, buzzer, saves and loads the history |
| `Software/Apps/LVGL-GUI/` | LVGL GUI process |
| `Software/Apps/LVGL-GUI/simulator/WatchHost.cpp` | PC simulator window showing the display inside the watch |

## Build

Needs the [UNA SDK](https://github.com/UNAWatch/una-sdk) with `UNA_SDK` pointing at it (forward slashes).

```powershell
# watch image (.uapp), with the SDK's ARM toolchain on PATH
cmake -S Software/Apps/NeuroReflex-CMake -B Software/Apps/NeuroReflex-CMake/build -G Ninja
cmake --build Software/Apps/NeuroReflex-CMake/build

# host tests
cmake -S Tests/Host -B Tests/Host/build
cmake --build Tests/Host/build --config Debug
Tests/Host/build/Debug/neuroreflex-host-tests.exe

# PC simulator (32-bit, uses the SDL2 TouchGFX ships)
python Tests/Sim/watch/fetch_watch.py          # optional: the watch frame around the display
cmake -S Software/Apps/LVGL-GUI/simulator -B Software/Apps/LVGL-GUI/simulator/build -A Win32
cmake --build Software/Apps/LVGL-GUI/simulator/build --config Debug
```

Simulator keys: `1` L1, `2` L2, `3` R1, `4` R2, `Esc` quit. `Tests/Sim/drive.ps1 -Full` runs a whole
session and checks the NRR2 file, backlight timeline, saved history and a restart;
`Tests/Sim/look.ps1` captures every screen with a seeded history.

`Output/` holds the released build (`NeuroReflex_1.1.0.uapp`, store ID `CF435D255DF26B52`).

## Licence

MIT, see [LICENSE](LICENSE). Poppins is under the SIL Open Font License. The watch photo in the
previews and simulator belongs to UNA Watch Ltd.
