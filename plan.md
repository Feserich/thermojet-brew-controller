# Sage Barista Touch BES880: external ESP32-S3 brew-temperature controller

## Context
The stock STM32 firmware (locked) controls the Ferro Techniek thick-film "ThermoJet" heater poorly during a shot. A portafilter probe reads more than 96 °C at the start and less than 80 °C in the second half. Changing the setpoint and adding an NTC offset potentiometer did not fix it, because the problem is dynamic, not an offset. The heater has a large preheated mass at shot start. Then flow rises after pre-infusion, and the slow outlet NTC cannot keep up.

Goal: add an ESP32-S3 that takes over **only the heater drive** (P_HEATER) during a brew. It uses flow-based feedforward (anticipated from the pump command), a fast inner loop on E-FAST and a slow NTC trim. The STM32 keeps UI, brew sequence, pump, valves, steam and safety. A fail-safe hardware bypass (relay, normally closed) gives heater control back to the STM32 whenever the ESP32 is off, resetting, hung, or in bypass mode. WiFi provides parameter tuning, live view, brew logs and OTA updates, so development can continue with the housing closed. Power comes from the STM32 side of the harness (+12 V).

**Decisions:**
- **ESP32-S3** on an Arduino Nano ESP32 (control on core 1, WiFi/logging on core 0). **Built-in ADC only.** No ADS1115: NTC1 is the only temperature input, because NTC2 is the milk-pitcher sensor and not needed. NTC1 is calibrated against the portafilter probe anyway.
- **Native ESP-IDF** (v5.5.x or newer).
- **Perfboard first**, KiCad PCB later.
- Few parts, one shop (reichelt.de), with the BOM split into a measurement/logger stage and a final stage. **Go/no-go decision after phase 1.**
- **No pump control.** The pump command (W_PUMP) and optionally the pressure signal are only measured.

## Implementation step 0 (repo housekeeping + hardware documentation with schematics)
1. Replace the repo's [plan.md](plan.md) with this plan.
2. **Removed the old signal-notes file** (`docs/MCU_…md`). Its content now lives in `docs/hardware.md`.
3. **Generate readable schematic figures** (these replace the ASCII sketches of section 3 in the docs):
   - Tooling: Python + **schemdraw** (circuit symbols: resistors, relays, transistors, diodes, connectors, IC pin boxes) through `uv run --with schemdraw`, so nothing is installed system-wide. Output is SVG, with PNG produced by the installed `rsvg-convert` for viewers without SVG support. The scripts are the source of truth, so changing the design means editing a script and re-running it.
   - Files: `docs/schematics/*.py` (one script per figure) → `docs/img/*.svg` + `*.png`, plus a `docs/schematics/Makefile` (`make` regenerates all figures).
   - Figures:

     | File | Content |
     |---|---|
     | `fig1_phase1_overview` | CTL-BD ⇄ 26-pin harness ⇄ MAIN-BD with the original connection untouched. Tap wires from pins 6, 8, 12, 15, 20–22, 24–26 to the logger board (Nano ESP32). Colour-coded by signal type: power, analog, 12 V digital, 3.3 V digital. |
     | `fig2_phase1_conditioning` | Circuit: 12 V feed (polyfuse, 1N5817, caps → VIN), 47k/10k dividers, NTC RC filters, EF1 dual path (capture + RC → ADC), ZC series resistor, 3.3 V reference divider, optional PRESSURE tap. |
     | `fig3_phase2_interposer` | Interposer J1/J2 with 25 lines straight through. Pin 8 split into the CTL side and the MAIN side through RLY1 (NC = bypass path drawn clearly, NO = ESP32 path), with the pole B dummy load. |
     | `fig4_phase2_driver_watchdog` | Circuit: G6K-2P coil + BC517 + flyback, charge-pump watchdog from D10, BC547 heater sink from D9, BAT85 input clamps. |
     | `fig5_nano_pinmap` | Arduino Nano ESP32 pin box with every used pin labelled (signal, GPIO, phase). |
   - Each figure carries a title block (figure name, phase, date, "verify pin numbers on your board revision").
4. **Write `docs/hardware.md`**, the hardware modification guide, embedding the figures:
   - Harness table and signal facts (section 1 of this plan).
   - **Phase 0 measurement procedure:**
     - Identify the connector type and pitch, and confirm pin 1 orientation and pin numbering against the schematic.
     - Isolation check, step by step (meter on Ω between harness GND and L/N/PE, machine unplugged).
     - Measure the NTC1 divider and the pin 8 LED current (meter in series, how and where).
     - Flow calibration (pulses per weighed 100 g of water).
   - **Phase 1 modification:**
     - Where and how to attach the tap wires: solder to the connector pins on the PCB backside, or back-probe the housing.
     - Strain relief, routing away from the ThermoJet and steam path, Kapton insulation, board mounting.
     - First power-up checklist (VIN voltage, 3.3 V, no change in machine behaviour).
     - How to undo everything.
   - **Phase 2 modification:** building the interposer cable or board, the relay and watchdog section, bench test of the fail-safe before installing, and an installation checklist.
   - Safety notes: always unplug from mains; no USB to a PC while on mains; the thermal fuse and STM32 safety stay untouched.
5. Add `docs/measurements.md` (template tables for phase 0/1 results).

---

## 1. Hardware facts (schematics + emptynick repo)

**Intercept point:** the 26-pin harness between CTL-BD (CON11, STM32F429) and MAIN/PWR-BD (CON9). It is on the isolated low-voltage side: flyback T1, and every triac is driven through an opto (ISO1–8), so it is SELV. Verify that before connecting anything.

| Pin | Signal | Direction (from STM32) | Electrical | Use |
|---|---|---|---|---|
| 1 | NTC3 | in | analog | – (identify) |
| 2–4 | JDP3..1 | in | jug-detect switches | – |
| 5 | G_MOTOR | out | OC sink → ISO8 | – |
| 6 | **W_PUMP** | out | OC sink → ISO3, random-phase opto: STM32 phase-angle-controls the pump | **sense** (pump command, pre-infusion detection) |
| 7 | AIR_PUMP | out | – | – |
| 8 | **P_HEATER** | out | OC sink (Q8) → ISO4 LED from +12 V, **zero-cross** opto → triac Q9 | **intercept** (phase 2) |
| 9–11 | SOL4/SOL3/SOL2 | out | OC sink | – |
| 12 | **SOL1** | out | OC sink → ISO5 → coffee solenoid | **sense** = brew active |
| 15 | **FLOW_METER** | in | Hall pulses, pull-up to switched +12 V (P_CTL) | **sense** (PCNT) |
| 19 | NTC2 | in | analog, milk-pitcher NTC | – (not needed) |
| 20 | **NTC1** | in | ThermoJet outlet NTC, A-3.3V referenced; STM32 switches a range resistor (NTC1_RES) | **sense** (internal ADC1) |
| 21 | **EFAST (EF1)** | in | opto IC5 output, 3.3 V logic | **sense** (capture + ADC) |
| 22 | **50/60** | in | mains opto IC6, 3.3 V logic | **sense** = half-wave sync |
| 23 | P_CTL | out | flow-meter supply enable | – |
| 24/25/26 | +3.3V / GND / +12V | – | – | reference / GND / **supply** |

Signal facts the design relies on:
- **Heater actuation:** P_HEATER drives a zero-cross opto. The heater can only be switched in whole mains **half-waves** (10 ms at 50 Hz), so it is controlled by half-wave pulse-density modulation synced to 50/60, not by a fast PWM.
- **E-FAST is an isolated PWM link, not a direct analog value.** EFAST_PART on the mains side AC-couples the E_FAST track, peak-detects it (U1, D9), compares it against a ramp (U2/Q28 → comparator U3) and drives opto IC5. The duty cycle most likely encodes the E-fast amplitude, which follows heater-track temperature. This is confirmed by measurement in phase 1.
- **W_PUMP is the STM32's pump command** (phase-angle power), not a pressure feedback. It changes before the flow does, so it is used to anticipate flow changes.
- **Brew pressure** comes from transducer PT3 ("F9520") with amplifier U4 on the CTL board, net PRESSURE (0–3.3 V). It goes straight to the STM32 and is not on the harness. It is an optional tap with one soldered wire, for logging only.

**Prior art (checked 12/2026):**
- No open-source ThermoJet / Barista Touch controller or E-FAST decoding exists. home-barista.com users call the ThermoJet electronics "not hackable", so this project is new ground.
- [GaggiMate](https://github.com/jniebuhr/gaggimate) (Gaggia boiler machines, **CC BY-NC-SA 4.0**): source of the FF structure, FF safety scaling, anti-windup and autotune methodology. **Reimplement the ideas, do not copy code**, so our license stays free. Credit it in the docs.
- [iespresso](https://github.com/gyimesibalazs/iespresso) (ESPHome, MIT): model-based approach-from-below, ISR/timer-exact half-wave actuation, daily adaptive EMA refit, and example thermoblock-rig parameters (τ about 18 s, lookahead about 9 s) as plausibility values.
- [raffarost/espresso](https://github.com/raffarost/espresso), [thomasjakli/ESPresso](https://github.com/thomasjakli/ESPresso): simple thermoblock/triac PID examples, no flow compensation.

**Main risk:** the STM32 still watches NTC1 and EF1 while the ESP32 heats, and may raise a heater fault if they disagree with its own commands. Taking over only during the brew window (SOL1) keeps the deviation small. Watch for error screens in phase 3.

---

## 2. MCU board: Arduino Nano ESP32 (ESP32-S3), from reichelt
- **reichelt `ARD NANO ESP32 H`** (€19.80, in stock; the ESP32-S3-DevKitC-1 is sold out there until about 02/2027).
  - u-blox NORA-W106 = ESP32-S3, 16 MB flash, 8 MB PSRAM, USB-C, RGB LED.
  - **VIN 6–21 V** (on-board buck), so it is fed directly from +12 V. No buck module is needed. Confirm the range in the ABX00083 datasheet.
  - Plain ESP32-S3, so native ESP-IDF works. One-time step: enter ROM download mode (bridge B1/GPIO0 to GND, tap reset), then `idf.py flash` over USB. After that, OTA only.
  - No u.FL antenna, so **check WiFi RSSI with the housing closed in phase 1**. If it is too weak, the final PCB uses an ESP32-S3 module with u.FL (reichelt `ESP32-S3MINI1UN8`).
- **Analog inputs on the internal ADC1 only.** ADC2 (GPIO11–20, i.e. Nano A4–A7) is unusable while WiFi is on. The analog inputs are:
  - **NTC1** on A1 (GPIO2);
  - **+3.3 V reference** on A3 (GPIO4), through a 10k/10k divider, for ratiometric correction (the NTC divider is referenced to the CTL board's 3.3 V);
  - **EF1** filtered on A0 (GPIO1);
  - optionally **PRESSURE** on D2 (GPIO5).
- **Why the internal ADC is enough:**
  - NTC1 only feeds the slow trim loop; flow feedforward and E-FAST do the fast work.
  - Offset and gain errors (about ±10–20 mV after eFuse calibration) are removed by a 2–3 point calibration against the portafilter probe over 85–100 °C, which is needed anyway because the target is puck temperature.
  - 12 bit ≈ 0.8 mV/LSB. Oversampling 32–64× suppresses WiFi noise.
  - If phase 1 logs show noise or drift problems, an ADS1115 can still be added on the free A4/A5 (I²C).
- **Core split:**
  - Core 1: control task, ZC IRAM ISR, ADC sampling.
  - Core 0: WiFi, HTTP/WebSocket, logging, OTA.
  - Flash writes (log save, NVS, OTA) happen only outside a brew: the brew is buffered in PSRAM, and OTA is refused while SOL1 is active.

### Pin plan (Nano label → ESP32-S3 GPIO)
| Nano pin | GPIO | Function | Phase |
|---|---|---|---|
| A0 | 1 | EF1 analog (ADC1), 10k + 1 µF RC | 1 |
| A1 | 2 | NTC1 (ADC1), 10k + 100 nF | 1 |
| A3 | 4 | +3.3 V reference ÷2 (ADC1), 10k/10k + 100 nF | 1 |
| D2 | 5 | PRESSURE, optional (ADC1), 10k + 100 nF | 1 |
| D3 | 6 | EF1 digital (MCPWM capture), 1k series | 1 |
| D4 | 7 | FLOW_METER (PCNT), 47k/10k divider | 1 |
| D5 | 8 | 50/60 zero-cross (IRAM ISR), 1k series | 1 |
| D6 | 9 | Portafilter probe NTC, optional (ADC1): 10k 0.1 % from Nano 3V3, 1k + 100 nF, panel jack | 1 |
| D7 | 10 | P_HEATER request (CTL side), 47k/10k divider | 1 |
| D8 | 17 | W_PUMP sense, 47k/10k divider | 1 |
| D9 | 18 | HEATER_DRV → heater sink transistor | 2 |
| D10 | 21 | HEATER_RELAY_KICK → charge-pump watchdog | 2 |
| D11 | 38 | SOL1 sense, 47k/10k divider (low = active) | 1 |
| D13 | 48 | built-in LED (status); on-board RGB also available | 1 |
| A4–A7, D0, D1, D12 | – | spare (A4/A5 reserved for an optional I²C ADC) | – |
| A2 | 3 | strapping pin, keep free | – |
| VIN / GND | – | +12 V (via polyfuse + Schottky) / harness GND | 1 |

---

## 3. Wiring
The sketches below are the circuit specification for the schemdraw scripts (step 0.3). The readable figures in `docs/hardware.md` are generated from them.

### Phase 1: passive taps only (no interposer, no relay, the machine stays 100 % stock)
```
 26-pin harness (CTL-BD ⇄ MAIN-BD) ── thin silicone wires soldered to the connector pins
 on the PCB backside (reversible) or back-probed into the connector housing:

   26 +12V ──[polyfuse 250mA]──[1N5817]──┬── Nano VIN      (100 µF/25 V + 100 nF to GND)
   25 GND  ───────────────────────────────┴── Nano GND   (single-point GND)
   20 NTC1 ──10k──┬── A1 (100 nF)
   24 +3V3 ──10k──┬── A3  (10k + 100 nF to GND → ½ ref)
   21 EF1  ──1k─── D3           and ──10k──┬── A0 (1 µF)
   22 50/60──1k─── D5
   15 FLOW ──47k──┬── D4   12 SOL1 ──47k──┬── D11  8 P_HEATER ──47k──┬── D7   6 W_PUMP ──47k──┬── D8
                 10k to GND             10k                         10k                     10k
   optional: CTL-BD net PRESSURE (U4 out, after R58) ──10k──┬── D2 (100 nF)
   optional: Nano 3V3 ──10k 0.1%──┬──1k──┬── D6 (100 nF)     portafilter probe (47k NTC)
                                  └── panel jack TIP ; SLEEVE ── GND
```
- The dividers bring 12 V down to 2.1 V, so no clamp diodes are needed in phase 1.
- Every tap is high-impedance (≥ 10k). An unpowered ESP cannot disturb the STM32.
- Lay out the perfboard with free space for the phase 2 relay section.

### Phase 2: interposer + heater bypass (only after the go decision)
```
 CTL-BD ──[J1 26p]══ 25 lines 1:1 ══[J2 26p]── MAIN-BD
   pin 8 CTL side ──► RLY1 NC ── COM ──► pin 8 MAIN side (ISO4 LED)
                      RLY1 NO ◄── collector BC547 (emitter GND, base 4.7k ← D9)      heater sink
   RLY1 pole B: CTL-side pin 8 ── NO ── R_dummy ── +12 V   (STM32 output keeps a normal load)

 Relay coil (12 V, from harness +12 V, no 5 V rail needed):
   +12V ── G6K-2P coil ── collector BC517 (Darlington), emitter GND, 1N4148 across coil
 Charge-pump watchdog (relay holds only while the control task toggles D10 at 100 Hz):
   D10 ──1µF──┬──BAT85──►──┬── 10k ── base BC517
              └──BAT85──◄ GND   └── 1 µF ∥ 100k to GND     (drops < ~50 ms after toggling stops)
 12 V sense inputs additionally get a BAT85 clamp to 3V3.
```
- R_dummy = 1.5 kΩ / 0.5 W. R41 on CTL-BD limits the STM32-side current, so the value is not critical.
- The ISO4 (MOC306x) LED has **no series resistor on MAIN-BD**. The ESP path therefore needs R5 = 560 Ω in series with Q1 (≈ 19 mA, above I_FT of every MOC306x).
- J1/J2 are a mating header and housing for the original 26-pin connector, whose type is determined in phase 0.

### Power rationale
- Use +12 V (pin 26), not the 3.3 V rail. The CTL board's own 3.3 V buck (U1) supplies the STM32, SDRAM and display, and is the NTC reference. WiFi current peaks would load it and add noise to the STM32's readings.
- About 100 mA at 12 V is negligible. Measure that +12 V sags less than 0.3 V during a brew.
- **No USB to a PC while the machine is on mains** unless the GND-vs-mains isolation check passed. Normal development goes over WiFi/OTA.

---

## 4. BOM (reichelt.de)
Items marked ✔ were checked on reichelt (12/2026). For the others, the generic part is standard reichelt stock, given as a search term.

### Phase 0 + 1: measure + passive logger (about €30)
| Qty | Part | reichelt | ≈ € |
|---|---|---|---|
| 1 | Arduino Nano ESP32 with headers | ✔ `ARD NANO ESP32 H` | 19.80 |
| 1 | Polyfuse 250 mA radial | search "Multifuse 250mA" | 0.50 |
| 1 | Schottky 1N5817 | search "1N 5817" | 0.10 |
| 1 | Elko 100 µF / 25 V | search "100µF 25V radial" | 0.20 |
| 5 | 47 kΩ metal film | search "Metall 47K" | 0.50 |
| 10 | 10 kΩ metal film (incl. spares) | search "Metall 10K" | 1.00 |
| 3 | 1 kΩ metal film | search "Metall 1K" | 0.30 |
| 5 | 100 nF ceramic | search "100N RM2,5" | 0.50 |
| 1 | 1 µF ceramic/film | search "1µF RM5" | 0.20 |
| 2 | Female header 1×15 (socket for the Nano) | search "Buchsenleiste 1x15" | 1.00 |
| 1 | Perfboard about 100×75 mm | search "Lochrasterplatine" | 3.00 |
| 1 | Silicone wire 0.14–0.25 mm², several colours | search "Silikonlitze 0,25" | 5.00 |

Tools you need anyway: a multimeter. An oscilloscope or logic analyzer is nice for phase 0. Without one, the Nano itself measures EF1 duty/frequency, flow pulses and zero-cross timing in phase 1.
Portafilter probe: keep your existing sensor and log it separately (match timestamps).

### Phase 2: final solution (only after the go decision, about €15–20 more)
| Qty | Part | reichelt | ≈ € |
|---|---|---|---|
| 1 | Relay 2×UM, 12 V coil, 9 mA, 1 A | ✔ `G6K-2P 12V` | 2.30 |
| 1 | Darlington BC517 (relay driver) | search "BC 517" | 0.10 |
| 1 | NPN BC547C (heater sink) | search "BC 547C" | 0.05 |
| 6 | Schottky BAT85 (charge pump + input clamps) | search "BAT 85" | 0.60 |
| 1 | 1N4148 (coil flyback) | search "1N 4148" | 0.05 |
| set | 1 µF ×2, 100 kΩ ×2, 4.7 kΩ, 1.5 kΩ (R_dummy), 560 Ω (R5) | search "Metall …" | 0.50 |
| 2 | 26-pin header + housing + crimps matching the original (type tbd. in phase 0) | tbd. | 5–10 |
| opt. | ESP32-S3 module with u.FL + antenna, only if WiFi is too weak | ✔ `ESP32-S3MINI1UN8` | 4.35 |
| later | KiCad PCB (external fab) | – | – |

Mount the board near the CTL board, away from the ThermoJet and the steam path. Use parts rated for ≥ 85 °C, silicone wire, and Kapton insulation.

---

## 5. Control concept
Modes (set over WiFi, stored in NVS):
1. **BYPASS**: passive logging (the only mode possible in phase 1).
2. **SHADOW**: controller output computed and logged next to the STM32's P_HEATER.
3. **ACTIVE_BREW**: the relay switches to the ESP32 on the SOL1 active edge and back on release. Steam, hot water and idle stay with the STM32.
4. (Later) ACTIVE_EXT: also take over the pre-heat phase.

The STM32 keeps the whole brew sequence (pre-infusion, pump power, shot length / volume). The ESP32 only follows it.

Controller (once per half-wave on core 1, synced to 50/60):
- **Feedforward from flow** (same structure as GaggiMate `Heater::calculateDisturbanceFeedforwardGain`, reimplemented):
  - `P_ff = [ρ·c_p·(T_set − T_inlet)·Q + P_loss] / η`, converted to duty with `Kff = 1 / P_heater_rated`. The heater label says 1500 W; measure the cold resistance of the spare heater to confirm.
  - Active only while SOL1 is open and flow is above a threshold.
  - **FF safety scaling by temperature error** (GaggiMate idea): full FF below the setpoint, reduced to about 70 % around the setpoint, 0 when more than 1 °C above it, with exponential smoothing. This directly targets the too-hot start of the shot.
  - **W_PUMP anticipation:** the pump-duty step at the end of pre-infusion raises FF *before* the flow meter sees the higher flow, which compensates the heater's dead time.
- **Flow estimate:** from the **pulse period** (MCPWM/PCNT timestamps) instead of counts per window. That gives a fast response even at low pre-infusion flow, smoothed by a small 1-D Kalman filter (an idea from GaggiMate's `SimpleKalmanFilter`).
- **Inner fast loop:** PI on the E-FAST-derived heater temperature, once characterized.
- **Outer slow trim:** PI on NTC1 (internal ADC, oversampled, calibrated), limited authority. Anti-windup by **conditional integration**: stop integrating while the output is saturated in the same direction as the error (as in GaggiMate `SimplePID::update`).
- **Gain scheduling by flow:** a flow-through heater is not an integrator like a boiler. It behaves as first order with dead time, and both the dead time and the time constant scale roughly with internal volume divided by flow. PI gains are therefore interpolated from a small table indexed by flow.
- **Start-of-shot overshoot handling:** handled by the FF scaling above, plus an optional power-reduction profile for the first N seconds of pre-infusion.
- **Actuator:** half-wave PDM (Bresenham), 1 % resolution, decision applied in the ZC ISR. iespresso confirms that 1 % equals one half-cycle, and that main-loop "slow PWM" jitters, so actuation runs in the ISR or on a hardware timer.
- **Safety:**
  - NTC1 limits, plus a plausibility check of NTC1 against E-FAST and heater power (sensor open or short, frozen value).
  - EF1 limit.
  - No flow or no ZC means heater off.
  - Any fault stops the relay kick, so the relay drops and the STM32 takes over.
  - Task WDT + RTC WDT, and the hardware charge pump as the last line.

### Tuning / identification (adapted from GaggiMate autotune + iespresso adaptive tune)
- **No dry step test.** GaggiMate steps the heater to full power on an idle boiler. On a thick-film flow heater without flow that is dangerous: E-FAST exists precisely for dry-heating protection. Identification therefore uses data **with water flowing**:
  1. Offline in `tools/sysid.py` from phase 1 brew logs (passive: the stock STM32's heater pattern acts as the excitation).
  2. Later on the device, during a **flush/hot-water identification run** in ACTIVE mode: the ESP32 applies duty steps while water flows, and logs NTC1/E-FAST.
- **Method, reused from GaggiMate's `Autotune`:**
  - Least-squares slope over a moving window.
  - Reaction confirmed only after N consecutive samples above a noise threshold (gives the dead time L).
  - Steady slope or gain, then the time constant.
  - **SIMC rules** (Skogestad 2003) for FOPDT: `Kc = τ/(k·(τc+L))`, `Ti = min(τ, 4(τc+L))`, `τc ≈ L`. Run once per flow bin, which gives the gain schedule.
- **Safety nets, reused:** never store zero or implausible gains (keep the old NVS values on failure), clamp gains, and abort on sensor fault or over-temperature.
- **Adaptive refit (iespresso idea):** after each brew, refit the model parameters from the log and blend them into the stored ones with an EMA of about 30 %, only if the fit quality is good. This tracks scale build-up and mains voltage.

---

## 6. Firmware architecture (native ESP-IDF, `firmware/`)
```
firmware/
  CMakeLists.txt  sdkconfig.defaults  partitions.csv   # 2× OTA app + LittleFS; octal PSRAM enabled
  main/idf_component.yml          # joltwallet/littlefs, espressif/mdns, espressif/led_strip
  main/main.c                     # init, task creation with core pinning
  main/board_nano_esp32.h         # pin map above (one header → easy move to a custom PCB later)
  components/hal/                 # adc_oneshot+cali (oversampling, ratiometric), pcnt flow,
                                  # zc IRAM ISR + gptimer, mcpwm_cap EF1, gpio sense, heater_out, relay_kick
  components/control/             # PURE C, no IDF deps: mode FSM, brew/phase detector, flow Kalman,
                                  # feedforward (+safety scaling), PI (conditional integration), gain schedule,
                                  # PDM, safety, identification (slope fit + SIMC) → host-testable
  components/net/                 # wifi STA + AP fallback, mdns "sage-ctl.local", esp_http_server
                                  # + websocket live stream, REST /api/params /api/mode /api/logs, OTA upload
  components/brewlog/             # 20 Hz samples in PSRAM ring → CSV on LittleFS after the brew
  components/config/              # params struct ↔ NVS, JSON (cJSON)
  web/                            # small HTML/JS UI (live chart, param form) → LittleFS image
  test/host/                      # Unity tests for components/control
```
- Phase 1 firmware = hal + net + brewlog + config, mode BYPASS only. The control component is added in phase 2/3.
- `tools/` (Python): `fetch_logs.py`, `plot_brew.py`, `sysid.py` (fit a first-order-plus-dead-time model for tuning).
- `hardware/`: perfboard wiring + BOM, KiCad later.
- `docs/`: `hardware.md` (modification guide with figures), `measurements.md` (phase 0/1 results), `schematics/` (schemdraw scripts + Makefile), `img/` (generated SVG/PNG).

---

## 7. Phased roadmap
0. **Measure (machine unplugged when soldering; phase 1 parts only):**
   - Confirm the 26-pin pinout and connector type.
   - Isolation check: harness GND to L/N/PE must be open.
   - Pin 8 LED current.
   - NTC1 divider values.
   - **NTC1 range switching:** the STM32 changes the NTC1 pull-down (R137 / R138 via NTC1_D / NTC1_RES) on the CTL board; the scope shows pin 20 alternating continuously between **two pull-down states** (≈ 8–9 Hz, ≈ 50 ms plateaus; 2.88 V / 1.52 V across the cold NTC). The 1 ms RC can stay; the firmware samples at ≥ 500 Hz, sorts the samples into the two states and converts the lower-level state (R138 = 2.2 kΩ driven low, linear) to temperature; the other state is a non-linear weak pull-down (likely the STM32 internal one) and is used only as a plausibility check. Never average across the two states.
   - Cold heater resistance (unplugged, at the heater tabs), which gives the real heater power `P = U²/R` for Kff.
   - Flow calibration in pulses/ml.
1. **Passive logger (phase 1 BOM):**
   - Record brews together with the portafilter probe.
   - Characterize E-FAST (duty vs temperature), the stock heater pattern, and the W_PUMP / flow timing around pre-infusion.
   - Check WiFi RSSI with the housing closed.
   - **→ Go/no-go decision.**
2. **Phase 2 BOM:** interposer + relay bypass + charge-pump watchdog. OTA, then SHADOW, then close the housing.
3. **ACTIVE_BREW:** feedforward (flow + W_PUMP anticipation) + NTC trim, then the E-FAST inner loop. Tune from logs.
4. **Extensions:** pre-heat takeover, pressure logging/diagnostics, KiCad PCB, MQTT/Home Assistant.

## 8. Verification
- **Docs (step 0):** `make -C docs/schematics` regenerates all five figures without errors. Each figure is checked visually against the section 3 spec (pin numbers, NC/NO path, divider values). No references to the old signal-notes file remain.
- **Host:** Unity tests for PI, feedforward, PDM, mode FSM and safety rules.
- **Bench** (12 V lab supply on VIN, function generator on ZC/flow/EF1, potentiometer on the NTC inputs):
  - Readings and counts are correct.
  - ZC-to-output latency stays stable under WiFi load.
  - Phase 2: the relay drops on reset, brownout, a firmware hang (test hook stops the kick) and power loss.
  - OTA works.
- **Phase 1 in machine:** the machine behaves exactly as stock, and logged signals match the expected waveforms.
- **SHADOW:** ESP output vs STM32 request over several brews.
- **ACTIVE_BREW:**
  - The portafilter probe stays within ±1–2 °C of the setpoint over the full shot.
  - No STM32 error screens.
  - Cutting ESP32 power mid-brew hands control back to the STM32.
