# Hardware modification guide – Sage Barista Touch BES880

This guide covers what was measured, what to solder and how to undo it for the external
ESP32-S3 heater controller. The overall project plan is in [project_plan.md](project_plan.md), the raw
readings are in [measurements.md](measurements.md).

> **Safety first**
> - Always **unplug the machine from mains** before opening it or touching anything. The
>   ThermoJet, the triacs and parts of the power board (including the E-FAST circuit) are at
>   mains potential.
> - The 26-pin harness is isolated low voltage (SELV); the isolation check (§2.2) passed.
> - **Never connect USB to a PC while the machine is plugged in.** Use WiFi/OTA, or a USB
>   isolator (ADuM3160 type).
> - The heater thermal fuse and all STM32 safety functions stay untouched.

Figures are generated from `docs/schematics/*.py` (`make -C docs/schematics`), as SVG and PNG.

---

## 1. Harness

The intercept point is the 26-pin harness between the **control board CTL-BD** (STM32F429,
connector CON11) and the **main/power board** (connector CON9). The pinout comes from the
spare-parts manual schematics (BES880 Spare Parts Manual V7, kept locally and not in the repo;
circuit diagrams 1, 2, 7 and 8) and the
[emptynick reverse-engineering notes](https://github.com/emptynick/breville-barista-touch).

| Pin | Signal | Direction (from STM32) | Electrical | Use |
|---|---|---|---|---|
| 1 | NTC3 | in | analog | – |
| 2–4 | JDP3..1 | in | jug-detect switches | – |
| 5 | G_MOTOR | out | open-collector sink → ISO8 | – |
| 6 | **W_PUMP** | out | OC sink → ISO3, random-phase opto (pump phase-angle control) | sense |
| 7 | AIR_PUMP | out | – | – |
| 8 | **P_HEATER** | out | OC sink (Q8 + R41 on CTL-BD) → ISO4 (MOC3063) LED from +12 V, **zero-cross** opto → heater triac on TRIAC-BD | sense (phase 1), intercept (phase 2) |
| 9–11 | SOL4 / SOL3 / SOL2 | out | OC sink | – |
| 12 | **SOL1** | out | OC sink → ISO5 → coffee solenoid | sense = brew active |
| 13 | TEMP_DETECT | in | grinder thermostat | – |
| 14 | INTERLOCK | in | bean hopper | – |
| 15 | **FLOW_METER** | in | Hall pulses, pull-up to switched +12 V (P_CTL) | sense |
| 16–18 | P_SW / R_SW / SW_SW | in | switches | – |
| 19 | NTC2 | in | analog, milk-pitcher NTC | – |
| 20 | **NTC1** | in | ThermoJet outlet NTC, A-3.3V referenced, two alternating ranges (§2.4) | sense (ADC1) |
| 21 | **EFAST (EF1)** | in | opto IC5 output, 3.3 V logic | sense |
| 22 | **50/60** | in | mains opto IC6, 3.3 V logic | sense (zero-cross) |
| 23 | P_CTL | out | flow-meter supply enable | – |
| 24 | +3.3V | – | CTL board supply / NTC reference | ratiometric reference (ADC1), never a supply |
| 25 | GND | – | – | ground |
| 26 | +12V | – | from power board | supply for the logger |

What these signals mean:
- **P_HEATER** drives a zero-cross opto. The heater can only be switched in whole mains
  half-waves (10 ms at 50 Hz).
- **E-FAST** is most likely PWM whose duty cycle encodes the enamel leakage of the heater track
  (the mains-side circuit peak-detects the track and compares it with a ramp). Phase 1 confirms
  this by measurement.
- **W_PUMP** is the STM32's pump *command* (phase-angle power). It is not a pressure signal.
- **Brew pressure** is not on the harness. It comes from the transducer PT3 with amplifier U4
  on the CTL board (net PRESSURE, 0–3.3 V) and is an optional extra tap.

---

## 2. Phase 0 – findings

Phase 0 is complete except for the flow calibration (§2.6). Raw readings:
[measurements.md](measurements.md).

### 2.1 Connector
- **Hirose DF11**, 2 × 13 pins, 2.0 mm pitch and row spacing (housing moulded "H.R"). Housing
  DF11-26DS-2C, header DF11-26DP-2DSA. Compare the datasheet drawing before ordering parts.
- Pin numbering on CTL-BD, viewed with the UART header above the connector: odd pins on the
  bottom row, even pins on the top row, **pin 1 bottom-right, pin 25 (GND) bottom-left,
  pin 26 (+12V) top-left**. Confirmed by continuity from pin 20 to the NTC1 sensor.

### 2.2 Isolation ✔
Machine unplugged, harness pin 25 (GND) to mains plug L, N and PE: all open (OL). The harness
is SELV.

### 2.3 Heater opto and triac
ISO4 is a **MOC3063** zero-cross triac driver driving the heater triac **Q6015L6** on TRIAC-BD.
The LED anode is tied directly to +12 V on MAIN-BD with **no series resistor** (circuit diagram
2); the LED current is set only by R41 in the collector of Q8 on CTL-BD. The MOC3063 needs
I_FT ≤ 5 mA (60 mA absolute maximum, V_F ≈ 1.3 V).

Consequences for phase 2:
- **R_dummy = 1.5 kΩ / 0.5 W**, not critical: R41 already limits the STM32-side current, so
  R_dummy only gives Q8 a load and the D7 sense a pull-up.
- **The ESP path needs its own LED resistor:** R5 = 560 Ω in series with Q1 (Fig. 5),
  ≈ 19 mA, almost 4× margin. Without R5, Q1 would short the LED across 12 V.

### 2.4 NTC1
**Wiring** (circuit diagrams 2 and 8): the heater NTC sits between **A+3.3V (pin 24)** and
**NTC1 (pin 20)**. The lower half of the divider is on CTL-BD: R137 (1 kΩ) → NTC1_D and
R138 (2.2 kΩ) → NTC1_RES, both STM32 pins. There is no fixed pull-down.

**Dual range, measured continuously.** The STM32 alternates between two pull-down states at
about 8 Hz (≈ 50 ms plateaus) and samples both. Scope, pin 20 and pin 24 against GND (only the
ratio V20 / V24 is used, which cancels the scope's ≈ 6 % gain error):

| Condition | Pin 20 low / high | State A → R_NTC | NTC temperature |
|---|---|---|---|
| room, 22 °C | 0.1 V / 1.35 V | ≈ 66 kΩ (true 58 kΩ; 0.1 V is too coarse at 1 V/div) | – |
| espresso (lowest level during the shot) | 0.9 V / 2.6 V | ≈ 5.4 kΩ | **≈ 86 °C** |
| steaming | 1.7 V / 2.9 V | ≈ 1.8 kΩ | ≈ 126 °C |

- **State A (low level) = R138 (2.2 kΩ) driven low.** A real, linear resistor with good
  resolution from about 60 °C upwards. This is the firmware's temperature source.
- **State B (high level) = weak pull-down.** The implied value is not constant (51 / 28 / 26 kΩ
  cold / espresso / steam), which fits the STM32's internal pull-down. Used only for cold-start
  plausibility.
- The espresso value is rough (±5 K at 1 V/div); the portafilter probe gives the real number.

**Firmware consequence:** never average pin 20. Sample at ≥ 500 Hz, sort the samples into the
two states, discard the edges and convert state A:
R_NTC = 2.2 kΩ × (V24 − V20) / V20, with V24 from A3. The 10 kΩ / 100 nF input RC (τ = 1 ms)
settles well within a plateau. The edges also give the STM32's own sampling rhythm, which is a
useful timestamp.

**NTC parameters:** the spare NTC measured 160 kΩ in ice water and 3.7 kΩ in boiling water
(98.4 °C at 474 m) → **β = 3884, R25 = 48.6 kΩ**. These are the firmware defaults for NTC1 and
the portafilter probe. NTCs of the same nominal value vary in β enough to cause about 3 K error
at 93 °C, so:
- **Portafilter probe (the reference):** once it is on the logger (§3.3 step 6), check it in
  ice water and boiling water (100 °C at sea level, about −0.33 K per 100 m altitude) to correct
  β and the whole measuring chain: `tools/cal_ntc.py probe <reading>=0 <reading>=98.4 --apply`.
- **Machine NTC1:** its β does not need to be known. The phase 1 calibration maps the NTC1
  reading directly to the probe temperature.

Scope safety: a mains-powered scope has its ground clip on earth, so use it only with the clip
on pin 25. A battery scope (not charging, not connected to a PC) may also measure across the NTC.

### 2.5 Heater power ✔
Spare heater, cold: terminals 2–4 = **35 Ω** → 230² / 35 ≈ **1510 W** (label: 1500 W).
Terminal 1 is open to both, so it is not part of the heating track (probably the E-FAST
connection). The hot resistance differs a little; the feedforward gain is fine-tuned from logs.

### 2.6 Flow calibration (open, after phase 1 is running)
Brew into a cup on a scale with an empty portafilter (or run hot water through the group).
Then `pulses_per_ml = pulse count / grams of water`. Repeat 3× and average. The section
"Calibration" of the web UI counts the pulses, calculates the mean and stores it.

---

## 3. Phase 1 – passive logger

The machine stays 100 % stock. Every tap is high-impedance (≥ 10 kΩ), and an unpowered ESP32
cannot influence the STM32. The 47k/15k dividers bring 12 V down to 2.9 V, so no clamp diodes
are needed in phase 1.

**Why 15k:** the ESP32-S3 only guarantees a high level from 0.75 × VDD = 2.48 V. P_HEATER, SOL1 and
W_PUMP idle one opto LED drop below 12 V (about 11 V), which still gives 2.7 V. With 10k it would be
1.9 V, and the input could read as active. FLOW_METER has a pull-up of unknown value on CTL-BD: up
to about 10 kΩ is fine, so measure its high level (§3.5).

![Fig. 1 – phase 1 overview](img/fig1_phase1_overview.svg)

![Fig. 2 – phase 1 conditioning](img/fig2_phase1_conditioning.svg)

![Fig. 3 – Nano ESP32 pin map](img/fig3_nano_pinmap.svg)

### 3.1 Pin map (Nano label → ESP32-S3 GPIO)
| Nano pin | GPIO | Function | Phase |
|---|---|---|---|
| A0 | 1 | EF1 analog (ADC1), 10k + 1 µF RC | 1 |
| A1 | 2 | NTC1 (ADC1), 10k + 100 nF | 1 |
| A3 | 4 | +3.3 V reference ÷2 (ADC1), 10k/10k + 100 nF | 1 |
| D2 | 5 | PRESSURE, optional (ADC1), 10k + 100 nF | 1 |
| D3 | 6 | EF1 digital (MCPWM capture), 1k series | 1 |
| D4 | 7 | FLOW_METER (PCNT), 47k/15k divider | 1 |
| D5 | 8 | 50/60 zero-cross (MCPWM capture), 1k series | 1 |
| D6 | 9 | Portafilter probe NTC, optional (ADC1): 10k 0.1 % from Nano 3V3, 1k + 100 nF, panel jack | 1 |
| D7 | 10 | P_HEATER request (CTL side), 47k/15k divider | 1 |
| D8 | 17 | W_PUMP sense, 47k/15k divider | 1 |
| D9 | 18 | HEATER_DRV → heater sink transistor Q1 | 2 |
| D10 | 21 | HEATER_RELAY_KICK → charge-pump watchdog | 2 |
| D11 | 38 | SOL1 sense, 47k/15k divider (low = active) | 1 |
| D13 | 48 | built-in LED (status); on-board RGB also available | 1 |
| A4–A7, D0, D1, D12 | – | spare (A4/A5 reserved for an optional I²C ADC) | – |
| A2 | 3 | strapping pin, keep free | – |
| VIN / GND | – | +12 V (via polyfuse + Schottky) / harness GND | 1 |

A4–A7 are on ADC2 and do not work for analog input while WiFi is on.

### 3.2 Parts (reichelt.de, ≈ €35)
Only `ARD NANO ESP32 H` is a verified reichelt order code. The other entries are search terms;
pick a part that matches the spec column. Quantities include spares, and the 10 kΩ / 1 µF
quantities already cover phase 2.

| Qty | Part | Spec | reichelt search |
|---|---|---|---|
| 1 | Arduino Nano ESP32 with headers | ESP32-S3, VIN 6–21 V | ✔ `ARD NANO ESP32 H` |
| 1 | Polyfuse F1 | radial, I_hold ≈ 250 mA, **V_max ≥ 16 V** (30 V types are common) | "Multifuse 250mA" |
| 1 | Schottky D1 | 1N5817 | "1N 5817" |
| 1 | Electrolytic capacitor | 100 µF / 25 V, radial, **105 °C** | "100µF 25V 105°C" |
| 5 | Resistor 47 kΩ | metal film, 0.6 W (4 used) | "Metall 47K" |
| 5 | Resistor 15 kΩ | metal film, 0.6 W (4 used) | "Metall 15K" |
| 15 | Resistor 10 kΩ | metal film, 0.6 W (5 used in phase 1, 1 in phase 2) | "Metall 10K" |
| 10 | Resistor 1 kΩ | metal film, 0.6 W (3 used) | "Metall 1K" |
| 10 | Capacitor 100 nF | ceramic X7R, RM 2.5 (5 used) | "100N RM2,5" |
| 4 | Capacitor 1 µF | ceramic X7R or film, RM 5 (1 used in phase 1, 2 in phase 2) | "1µF RM5" |
| 2 | Female header 1×15 | 2.54 mm, socket for the Nano | "Buchsenleiste 1x15" |
| 1 | Perfboard | about 100×75 mm, 2.54 mm | "Lochrasterplatine" |
| 1 | Silicone wire | 0.14–0.25 mm², several colours | "Silikonlitze 0,25" |
| 1 | *Probe input:* resistor 10 kΩ 0.1 % | metal film, bias for the probe NTC | "MPR 10,0K" |
| 1 | *Probe input:* 3.5 mm mono panel jack | plastic body (the sleeve is harness GND) | "Klinkeneinbaubuchse 3,5 mm mono" |
| 1 | *Probe input:* 3.5 mm mono plug | for the probe cable | "Klinkenstecker 3,5 mm mono" |

Probe NTC: the measured spare NTC (§2.4) with a cable soldered to the plug.

Consumables and tools (buy if not at hand): multimeter, heat-shrink tubing, Kapton tape, a
small insulating box or sleeve for the board, a USB-C data cable (first flash only, machine
unplugged), and a 12 V supply of at least 0.5 A for the bench test.

### 3.3 Building the logger board
1. Solder the two 1×15 sockets for the Nano. **Leave space** on the board for the phase 2
   relay section (about 30×40 mm).
2. Build the power feed (F1, D1, 100 µF, 100 nF) and connect it to Nano **VIN**. Use a
   single GND point near the Nano GND pin.
3. Build the dividers and RC filters exactly as in Fig. 2. Keep the analog parts (NTC RCs)
   away from the digital lines.
4. Analog inputs go only to the ADC1 pins in §3.1. Keep A2 (GPIO3, a strapping pin)
   unconnected.
5. **Bench test before installing:** feed 12 V from a lab supply into the "pin 26" input.
   Check that VIN is about 11.6 V and 3V3 is 3.3 V. Apply 12 V / 0 V to each divider input
   and check that the GPIO side reads about 2.9 V / 0 V. Put a 3.3 V supply on the "pin 24"
   input (A3 should read about 1.65 V) and a potentiometer on the NTC1 input. With this 3.3 V
   present, an open SOL1 input counts as a brew and blocks settings and updates: keep it at 12 V.
   Flash the logger firmware and check readings in the web UI.
6. **Optional portafilter probe input (Fig. 2, D6):** 10 kΩ 0.1 % from Nano 3V3 to the jack
   tip, jack sleeve to GND, then 1 kΩ + 100 nF to D6. With nothing plugged in, D6 reads about
   3.3 V and the firmware shows "probe not connected". Bench check: a 4.7 kΩ resistor in the
   jack should read about 1.06 V. Then calibrate the probe in ice water and boiling water (§2.4).

### 3.4 Attaching the tap wires
Two options, both reversible:
- **Solder to the connector pins on the PCB backside** of CTL-BD (CON11) or the main board
  (CON9). Use a fine tip and as little heat as possible, and do not bridge neighbouring pins.
  This is the most robust option.
- **Back-probe the connector housing** by sliding thin wire or pin terminals alongside the
  crimp contacts. This is fine for a test, but less reliable over vibration and heat cycles.

Wire list (harness pin → logger board input): 26 +12V, 25 GND, 24 +3V3 ref, 22 50/60,
21 EF1, 20 NTC1, 15 FLOW, 12 SOL1, 8 P_HEATER, 6 W_PUMP. Optional: PRESSURE net on CTL-BD
(U4 output, after R58) → D2.

Routing and mounting:
- Twist each signal wire with a GND wire where practical, and keep the bundle short.
- Add strain relief with a cable tie at the board, plus a dab of hot glue or Kapton at the
  solder joints.
- Route **away from the ThermoJet, the steam path and the triac heatsink**. Use parts rated
  for ≥ 85 °C.
- Mount the board in an insulating sleeve or small box near CTL-BD. Kapton tape on the
  underside prevents shorts to the chassis.
- **Probe jack:** fit it in a plastic part of the housing, away from mains wiring, the steam
  path and the ThermoJet. The jack sleeve is logger GND, so it must not touch metal housing
  parts.

### 3.5 First power-up checklist
1. Do a visual check for solder bridges at the connector.
2. Plug in and switch on. The machine must start normally with no new error messages.
3. Measure Nano VIN (about 11.6 V) and 3V3 (3.3 V). Check that +12 V sags less than 0.3 V
   during a brew. Measure the idle level at D4 (while the flow meter is supplied), D7, D8 and D11:
   at least 2.5 V each.
4. Check the 50/60 signal in the web UI: "square" or "pulse" at 50 Hz. If it says "unlocked", record
   the signals with `tools/fetch_logs.py --raw`. Do the same recording once in idle, while heating
   and during a brew: it shows the waveforms of 50/60, W_PUMP and E-FAST.
5. Connect to the logger's web UI and check NTC1 against the machine's behaviour. Then
   calibrate NTC1 against the portafilter probe at 2–3 temperatures between 85 and 100 °C.
   This removes the ADC's offset and gain error and maps the NTC reading to puck temperature.
   Either add the points in the web UI, or hold each temperature steady for at least 10 s and then
   run `tools/fetch_logs.py --idle` and `tools/cal_ntc.py map logs/idle-*.csv --apply`.
6. Pull a shot and check that SOL1, flow pulses, P_HEATER and W_PUMP are all logged.
7. Close the housing and check the WiFi RSSI. The Nano ESP32 has no antenna connector, so below
   about −80 dBm the final build needs an ESP32-S3 module with u.FL and an external antenna
   (§4.2).

### 3.6 Undo
Unplug the machine, desolder the tap wires (or pull the back-probe wires), and remove the
board. Nothing else was changed.

---

## 4. Phase 2 – interposer with fail-safe heater bypass (after the go decision)

![Fig. 4 – phase 2 interposer](img/fig4_phase2_interposer.svg)

![Fig. 5 – phase 2 driver and watchdog](img/fig5_phase2_driver_watchdog.svg)

### 4.1 Principle
- Pin 8 (P_HEATER) is the **only** line that is cut.
- With the relay **de-energised** (ESP off, reset, crashed, or in BYPASS/SHADOW mode), the
  STM32 drives the heater opto exactly as before.
- With the relay **energised**, the ESP32 drives the opto through Q1 and R5, and the STM32
  output sees R_dummy as a normal load (§2.3). The request sense on D7 keeps working.
- The relay is held only while the control task toggles D10, through the charge-pump
  watchdog. A firmware hang drops the relay within ≤ 100 ms.
- The 12 V sense inputs get an additional BAT85 clamp to 3V3.

### 4.2 Additional parts (reichelt.de, ≈ €15–25)
| Qty | Part | Spec | reichelt search |
|---|---|---|---|
| 1 | Relay RLY1 | 2× changeover, 12 V coil (≈ 1.3 kΩ, 9 mA), 1 A | ✔ `G6K-2P 12V` |
| 1 | Darlington Q2 | BC517 (relay driver) | "BC 517" |
| 1 | NPN Q1 | BC547C (heater sink) | "BC 547C" |
| 6 | Schottky | BAT85 (2 charge pump, 4 input clamps) | "BAT 85" |
| 1 | Diode | 1N4148 (coil flyback) | "1N 4148" |
| 2 | Resistor 100 kΩ | R2, R4, metal film | "Metall 100K" |
| 1 | Resistor 4.7 kΩ | R3, metal film | "Metall 4,7K" |
| 1 | Resistor 1.5 kΩ | R_dummy, ≥ 0.5 W (§2.3) | "Metall 1,5K" |
| 1 | Resistor 560 Ω | R5, ISO4 LED limit, ≥ 0.5 W (§2.3) | "Metall 560" |
| – | R1 10 kΩ, 2× 1 µF | from the phase 1 order | – |
| 1 | 26-pin cable, socket on both ends | Hirose DF11 (2 × 13, 2.0 mm), **straight-through**, AWG equal to or thicker than the original harness, ≥ 2× the original length | not at reichelt: Mouser / TME / AliExpress, "DF11 26 pin 2.0mm double row cable" |
| opt. | ESP32-S3 module with u.FL + antenna | only if WiFi is too weak (§3.5) | ✔ `ESP32-S3MINI1UN8` |

### 4.3 Building the interposer
1. **Replace the harness with a cut cable** instead of crimping new connectors. Cut the
   socket-to-socket DF11 cable in the middle. One half (J1) plugs onto CON11 on CTL-BD, the
   other (J2) onto CON9 on MAIN-BD. The original harness is unplugged and stored, so the
   change stays fully reversible and needs no crimp tool and no 2.0 mm header.
   - Identify every wire at both cut ends with a continuity tester against the housing pin
     numbers. Do not rely on wire order or colour.
   - Solder 25 lines 1:1 through the board and keep pin 8 separate. Wires go straight into
     the 2.54 mm perfboard holes, so the 2.0 mm pitch does not matter.
   - Pin 26 (+12 V) and pin 25 (GND) feed the whole CTL board and the display. Keep those
     two paths short, with solid joints, and use wire at least as thick as the original.
   - Check every line J1 ↔ J2 for continuity and against its neighbours for shorts, and check
     that pin 8 is **open** between J1 and J2 while the relay is unpowered.
2. Build the relay, Q1, Q2, the charge pump and the clamps on the free area of the logger
   board, as in Fig. 5.
3. Connect the J1 pin 8 (CTL side), J2 pin 8 (MAIN side) and +12 V wires to the relay as in
   Fig. 4.

### 4.4 Bench test of the fail-safe (before installing)
Use a 12 V lab supply and an LED from +12 V into "J2 pin 8" with no extra resistor (this
simulates the ISO4 LED; R5 limits the current in ESP mode). For the bypass path (step 1), add
1.2 kΩ in series, because R41 is not on the bench:
1. **Power off:** J1 pin 8 to GND must light the LED (bypass path).
2. **ESP running, BYPASS mode:** same as 1. The relay stays off.
3. **ACTIVE test mode:** the relay clicks on. D9 high lights the LED, and J1 pin 8 no longer
   does.
4. **Watchdog:** use a test command that stops the D10 toggling, or hold D10 high or low.
   The relay must drop within ≤ 100 ms. Measure the drop-out time with a scope, or listen
   for the click.
5. **Reset and brown-out:** press reset, and remove VIN. The relay must drop every time.

### 4.5 Installation checklist
- Unplug the original harness and plug J1 onto CON11 and J2 onto CON9. Make sure nothing is
  under tension and routing is as in §3.4.
- Power on in **BYPASS** mode: the machine must behave exactly as stock (heat up, brew,
  steam).
- Switch to **SHADOW** mode and log several brews before the first ACTIVE_BREW test.
- First ACTIVE_BREW test with the portafilter probe in place. Keep a hand near the mains
  switch.

---

## 5. Credits
- Pinout and board details: Sage/Breville BES880 spare-parts manual; the
  [emptynick/breville-barista-touch](https://github.com/emptynick/breville-barista-touch)
  reverse-engineering notes.
- Control-loop ideas (reimplemented, not copied): [GaggiMate](https://github.com/jniebuhr/gaggimate)
  and [iespresso](https://github.com/gyimesibalazs/iespresso), see [project_plan.md](project_plan.md).
