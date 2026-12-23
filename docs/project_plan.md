# Sage Barista Touch BES880: external ESP32-S3 brew-temperature controller

## Context
The stock STM32 firmware (locked) controls the Ferro Techniek thick-film "ThermoJet" heater poorly during a shot. A portafilter probe reads more than 96 °C at the start and less than 80 °C in the second half. Changing the setpoint and adding an NTC offset potentiometer did not fix it, because the problem is dynamic, not an offset. The heater has a large preheated mass at shot start. Then flow rises after pre-infusion, and the slow outlet NTC cannot keep up.

Goal: add an ESP32-S3 that takes over **only the heater drive** (P_HEATER) during a brew. It uses flow-based feedforward (anticipated from the pump command), a slow NTC trim and, only if phase 1 shows it is usable, a fast inner loop on E-FAST. The STM32 keeps UI, brew sequence, pump, valves, steam and safety. A fail-safe hardware bypass (relay, normally closed) gives heater control back to the STM32 whenever the ESP32 is off, resetting, hung, or in bypass mode. WiFi provides parameter tuning, live view, brew logs and OTA updates, so development can continue with the housing closed. Power comes from the STM32 side of the harness (+12 V).

**Decisions:**
- **ESP32-S3** on an Arduino Nano ESP32 (control on core 1, WiFi/logging on core 0). **Built-in ADC only.** No ADS1115: NTC1 is the only temperature input, because NTC2 is the milk-pitcher sensor and not needed. NTC1 is calibrated against the portafilter probe anyway.
- **Native ESP-IDF** (v5.5.x or newer).
- **Perfboard first**, KiCad PCB later.
- Few parts, one shop (reichelt.de; only the phase 2 DF11 cable comes from elsewhere), with the BOM split into a measurement/logger stage and a final stage. **Go/no-go decision after phase 1.**
- **No pump control.** The pump command (W_PUMP) and optionally the pressure signal are only measured.

**Documents:**
- [hardware_plan.md](hardware_plan.md): pinout, pin map, circuits (Figs. 1–5), parts lists, build and install steps.
- [measurements.md](measurements.md): phase 0/1 readings.
- [firmware_plan.md](firmware_plan.md): firmware design for all phases (tasks, HAL, signal processing, control, safety, logging, API, milestones).
- `docs/schematics/*.py` → `docs/img/*.svg|png` via `make -C docs/schematics` (schemdraw through `uv`). The scripts are the source of truth for the circuits.

---

## 1. Hardware facts
**Intercept point:** the 26-pin harness (Hirose DF11, 2 × 13, 2.0 mm) between CTL-BD (CON11, STM32F429) and MAIN/PWR-BD (CON9). It is on the isolated low-voltage side: flyback T1, and every triac is driven through an opto (ISO1–8). The isolation check passed (harness GND to L/N/PE open). Full pinout: [hardware_plan.md §1](hardware_plan.md).

Signals used: pin 6 W_PUMP, 8 P_HEATER, 12 SOL1, 15 FLOW_METER, 20 NTC1, 21 EF1, 22 50/60, 24 +3.3V (reference), 25 GND, 26 +12V.

Signal facts the design relies on:
- **Heater actuation:** P_HEATER drives a zero-cross opto (MOC3063 → triac Q6015L6, heater 35 Ω ≈ 1510 W). The heater can only be switched in whole mains **half-waves** (10 ms at 50 Hz), so it is controlled by half-wave pulse-density modulation synced to 50/60, not by a fast PWM.
- **E-FAST is an isolated PWM link, not a direct analog value.** EFAST_PART on the mains side AC-couples the E_FAST track, peak-detects it (U7, D2), compares it against a ramp (U2/Q28 → comparator U5) and drives opto IC5. The duty cycle most likely encodes the E-fast amplitude, i.e. the leakage through the heater enamel.
- **E-FAST may not be a usable heater temperature.** Ferro specifies it as overheat detection, not as a thermometer. The triac switches L, while the other heater end and the E-FAST circuit are on N, so there is almost no voltage to drive leakage while the triac is off: the value may follow heater duty as well as temperature. In the service-menu videos it stays within about ±100 counts while NTC1 moves by 25 °C, its range shifted after a heater swap, and the stock control produced similar NTC1 curves while it read 0 ([measurements.md](measurements.md)). Phase 1 decides.
- **W_PUMP is the STM32's pump command** (phase-angle power), not a pressure feedback. It changes before the flow does, so it is used to anticipate flow changes.
- **NTC1 is measured in two alternating ranges.** The STM32 switches the pull-down between R138 (2.2 kΩ) and a weak internal pull-down at about 8 Hz. The firmware uses only the R138 state (details: [hardware_plan.md §2.4](hardware_plan.md)).
- **Brew pressure** comes from transducer PT3 with amplifier U4 on the CTL board, net PRESSURE (0–3.3 V). It is not on the harness. It is an optional tap with one soldered wire, for logging only.

**Prior art (checked 12/2026):**
- No open-source ThermoJet / Barista Touch controller or E-FAST decoding exists. home-barista.com users call the ThermoJet electronics "not hackable", so this project is new ground.
- [GaggiMate](https://github.com/jniebuhr/gaggimate) (Gaggia boiler machines, **CC BY-NC-SA 4.0**): source of the FF structure, FF safety scaling, anti-windup and autotune methodology. **Reimplement the ideas, do not copy code**, so our license stays free. Credit it in the docs.
- [iespresso](https://github.com/gyimesibalazs/iespresso) (ESPHome, MIT): model-based approach-from-below, ISR/timer-exact half-wave actuation, daily adaptive EMA refit, and example thermoblock-rig parameters (τ about 18 s, lookahead about 9 s) as plausibility values.
- [raffarost/espresso](https://github.com/raffarost/espresso), [thomasjakli/ESPresso](https://github.com/thomasjakli/ESPresso): simple thermoblock/triac PID examples, no flow compensation.

**Main risk:** the STM32 still watches NTC1 and EF1 while the ESP32 heats, and may raise a heater fault if they disagree with its own commands. Taking over only during the brew window (SOL1) keeps the deviation small. Watch for error screens in phase 3.

---

## 2. MCU board: Arduino Nano ESP32 (ESP32-S3)
- **reichelt `ARD NANO ESP32 H`** (€19.80; the ESP32-S3-DevKitC-1 is sold out there until about 02/2027).
  - u-blox NORA-W106 = ESP32-S3, 16 MB flash, 8 MB PSRAM, USB-C, RGB LED.
  - **VIN 6–21 V** (on-board buck), so it is fed directly from +12 V. No buck module is needed.
  - Plain ESP32-S3, so native ESP-IDF works. One-time step: enter ROM download mode (bridge B1/GPIO0 to GND, tap reset), then `idf.py flash` over USB. After that, OTA only.
  - No u.FL antenna, so **check WiFi RSSI with the housing closed in phase 1**. If it is too weak, the final PCB uses an ESP32-S3 module with u.FL (reichelt `ESP32-S3MINI1UN8`).
- **Analog inputs on ADC1 only** (ADC2 is unusable while WiFi is on). Pin map: [hardware_plan.md §3.1](hardware_plan.md).
- **Why the internal ADC is enough:**
  - NTC1 only feeds the slow trim loop; flow feedforward does the fast work (plus E-FAST, if usable).
  - Offset and gain errors (about ±10–20 mV after eFuse calibration) are removed by a 2–3 point calibration against the portafilter probe over 85–100 °C, which is needed anyway because the target is puck temperature.
  - NTC1 is read ratiometrically against the CTL board's 3.3 V (pin 24 on A3).
  - 12 bit ≈ 0.8 mV/LSB. Averaging within each 50 ms NTC1 plateau suppresses WiFi noise.
  - If phase 1 logs show noise or drift problems, an ADS1115 can still be added on the free A4/A5 (I²C).

**Power:** use +12 V (pin 26), not the 3.3 V rail. The CTL board's 3.3 V buck (U1) supplies the STM32, SDRAM and display, and is the NTC reference; WiFi current peaks would load it and add noise to the STM32's readings. About 100 mA at 12 V is negligible; check that +12 V sags less than 0.3 V during a brew.

**Wiring and parts:**
- Phase 1 (passive taps, ≈ €35): Figs. 1–3, [hardware_plan.md §3](hardware_plan.md).
- Phase 2 (interposer, relay bypass, charge-pump watchdog, ≈ €15–25 more): Figs. 4–5, [hardware_plan.md §4](hardware_plan.md).

---

## 3. Control concept
Modes (set over WiFi, stored in NVS):
1. **BYPASS**: passive logging (the only mode possible in phase 1).
2. **SHADOW**: controller output computed and logged next to the STM32's P_HEATER.
3. **ACTIVE_BREW**: the relay switches to the ESP32 on the SOL1 active edge and back on release. Steam, hot water and idle stay with the STM32.
4. (Later) ACTIVE_EXT: also take over the pre-heat phase.

The STM32 keeps the whole brew sequence (pre-infusion, pump power, shot length / volume). The ESP32 only follows it.

Controller (once per half-wave, synced to 50/60; equations and parameters in [firmware_plan.md §8](firmware_plan.md)):
- **Feedforward from flow** (structure as in GaggiMate, reimplemented): heater power needed to bring the measured flow from inlet to set temperature, plus losses.
  - **Safety scaling by temperature error:** full FF below the setpoint, reduced near it, 0 above it. This targets the too-hot start of the shot.
  - **W_PUMP anticipation:** the pump step at the end of pre-infusion raises the flow estimate *before* the flow meter sees it, which compensates the heater's dead time.
- **Flow estimate** from the pulse period, smoothed by a small Kalman filter driven by the pump command.
- **Outer slow trim:** PI on NTC1 with limited authority and conditional-integration anti-windup.
- **Inner fast loop (optional):** PI on the E-FAST heater temperature, only if phase 1 shows that E-FAST follows temperature and not just heater duty. Otherwise E-FAST is only an over-temperature limit.
- **Gain scheduling by flow:** PI gains interpolated from a small table indexed by flow.
- **Actuator:** half-wave pulse-density modulation, timed by a hardware timer, never a main-loop "slow PWM".
- **Safety:** sensor, EF1, flow, ZC and over-temperature checks; any fault stops the relay kick, so the relay drops and the STM32 takes over. Watchdogs, plus the hardware charge pump as the last line ([firmware_plan.md §10](firmware_plan.md)).

**Tuning / identification** (adapted from GaggiMate autotune and iespresso adaptive tune, details in [firmware_plan.md §11](firmware_plan.md)):
- **No dry step test:** identification uses data with water flowing, first offline from phase 1 brew logs (`tools/sysid.py`), later in on-device flush runs.
- First-order-plus-dead-time fit per flow bin, then SIMC rules (Skogestad 2003) give the gain schedule. Implausible results are never stored.
- **Adaptive refit:** after each brew, refit from the log and blend into the stored parameters (EMA) if the fit is good.

---

## 4. Firmware architecture (native ESP-IDF, `src/`)
Full design (tasks, HAL, signal processing, control, safety, logging, API, milestones): [firmware_plan.md](firmware_plan.md).

- **Components:** `board_hal` (peripherals), `sigproc` and `control` (C++ without IDF dependencies, host-testable), `config` (parameters ↔ NVS/JSON), `brewlog` (PSRAM buffer → LittleFS), `net` (WiFi, REST/WebSocket, OTA). Web UI in `src/web/`, host tests and a log-replay tool in `src/test/host/`.
- **Core split:** core 1 runs the ISRs, ADC processing and the per-half-wave control task; core 0 runs WiFi, web, logging and OTA.
- **Fail-safe rules:** the control task kicks the relay watchdog itself; no flash writes while the relay is on; OTA images start in BYPASS until marked valid.
- **Phase 1 firmware** = board_hal + sigproc + config + brewlog + net, mode BYPASS only. The control component is added in phases 2/3.
- `tools/` (Python): `fetch_logs.py`, `plot_brew.py`, `cal_ntc.py`, `sysid.py`, `ota.py`.
- `hardware/`: KiCad project later.

---

## 5. Phased roadmap
0. **Measure** ✔ (results in [measurements.md](measurements.md)):
   - ✔ Connector: Hirose DF11, 2 × 13, 2.0 mm; pin numbering confirmed.
   - ✔ Isolation check: harness GND to L/N/PE open.
   - ✔ Heater opto MOC3063, triac Q6015L6; R_dummy and R5 sized from the datasheet, no LED current measurement needed.
   - ✔ NTC1: two alternating pull-down states at about 8 Hz; R138 state used. Spare NTC β = 3884, R25 = 48.6 kΩ.
   - ✔ Heater 35 Ω cold ≈ 1510 W.
   - Open: flow calibration in pulses/ml (needs the phase 1 logger).
1. **Passive logger (phase 1 BOM):**
   - Record brews together with the portafilter probe; calibrate NTC1 against it.
   - Characterize E-FAST (duty vs temperature, compared at similar NTC1 but different heater duty), the stock heater pattern, and the W_PUMP / flow timing around pre-infusion.
   - Check WiFi RSSI with the housing closed.
   - **→ Go/no-go decision.**
2. **Phase 2 BOM:** interposer + relay bypass + charge-pump watchdog. OTA, then SHADOW, then close the housing.
3. **ACTIVE_BREW:** feedforward (flow + W_PUMP anticipation) + NTC trim, then the E-FAST inner loop if phase 1 supports it. Tune from logs.
4. **Extensions:** pre-heat takeover, pressure logging/diagnostics, KiCad PCB, MQTT/Home Assistant.

## 6. Verification
- **Host:** Unity tests for PI, feedforward, PDM, mode FSM and safety rules.
- **Bench** (12 V lab supply on VIN, function generator on ZC/flow/EF1, potentiometer on the NTC inputs):
  - Readings and counts are correct.
  - ZC-to-output latency stays stable under WiFi load.
  - Phase 2: the relay drops within ≤ 100 ms on reset, brownout, a firmware hang (test hook stops the kick) and power loss.
  - OTA works.
- **Phase 1 in machine:** the machine behaves exactly as stock, and logged signals match the expected waveforms.
- **SHADOW:** ESP output vs STM32 request over several brews.
- **ACTIVE_BREW:**
  - The portafilter probe stays within ±1–2 °C of the setpoint over the full shot.
  - No STM32 error screens.
  - Cutting ESP32 power mid-brew hands control back to the STM32.
