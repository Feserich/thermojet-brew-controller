# Hardware modification guide – Sage Barista Touch BES880

This guide covers what to measure, what to solder and how to undo it for the external
ESP32-S3 heater controller. The overall project plan is in [../plan.md](../plan.md).

> **Safety first**
> - Always **unplug the machine from mains** before opening it or touching anything. The
>   ThermoJet, the triacs and parts of the power board (including the E-FAST circuit) are at
>   mains potential.
> - The 26-pin harness should be isolated low voltage (SELV). **Confirm this yourself** with the
>   isolation check in phase 0 before you connect anything.
> - **Never connect USB to a PC while the machine is plugged in.** Use WiFi/OTA, or a USB
>   isolator (ADuM3160 type).
> - The heater thermal fuse and all STM32 safety functions stay untouched.

Figures are generated from `docs/schematics/*.py` (`make -C docs/schematics`). Each figure
exists as SVG (sharp, zoomable) and PNG.

---

## 1. Harness facts

The intercept point is the 26-pin harness between the **control board CTL-BD** (STM32F429,
connector CON11) and the **main/power board** (connector CON9). The pinout comes from the
spare-parts manual schematics (BES880 Spare Parts Manual V7, kept locally and not in the repo; circuit
diagrams 1, 2, 7 and 8) and the
[emptynick reverse-engineering notes](https://github.com/emptynick/breville-barista-touch).

| Pin | Signal | Direction (from STM32) | Electrical | Use |
|---|---|---|---|---|
| 1 | NTC3 | in | analog | – (identify) |
| 2–4 | JDP3..1 | in | jug-detect switches | – |
| 5 | G_MOTOR | out | open-collector sink → ISO8 | – |
| 6 | **W_PUMP** | out | OC sink → ISO3, random-phase opto (pump phase-angle control) | sense |
| 7 | AIR_PUMP | out | – | – |
| 8 | **P_HEATER** | out | OC sink (Q8 + R41 on CTL-BD) → ISO4 (MOC306x) LED from +12 V, **zero-cross** opto → heater triac on TRIAC-BD | sense (phase 1), intercept (phase 2) |
| 9–11 | SOL4 / SOL3 / SOL2 | out | OC sink | – |
| 12 | **SOL1** | out | OC sink → ISO5 → coffee solenoid | sense = brew active |
| 13 | TEMP_DETECT | in | grinder thermostat | – |
| 14 | INTERLOCK | in | bean hopper | – |
| 15 | **FLOW_METER** | in | Hall pulses, pull-up to switched +12 V (P_CTL) | sense |
| 16–18 | P_SW / R_SW / SW_SW | in | switches | – |
| 19 | NTC2 | in | analog, milk-pitcher NTC | – (not needed) |
| 20 | **NTC1** | in | ThermoJet outlet NTC, A-3.3V referenced; STM32 switches a range resistor | sense (ADC1) |
| 21 | **EFAST (EF1)** | in | opto IC5 output, 3.3 V logic | sense |
| 22 | **50/60** | in | mains opto IC6, 3.3 V logic | sense (zero-cross) |
| 23 | P_CTL | out | flow-meter supply enable | – |
| 24 | +3.3V | – | CTL board supply / NTC reference | ratiometric reference (ADC1), never a supply |
| 25 | GND | – | – | ground |
| 26 | +12V | – | from power board | supply for the logger |

What these signals mean:
- **P_HEATER** drives a zero-cross opto. The heater can only be switched in whole mains
  half-waves (10 ms at 50 Hz).
- **E-FAST** is most likely PWM whose duty cycle encodes the E-fast amplitude, which follows
  heater-track temperature. The mains-side circuit AC-couples the track, peak-detects it,
  compares it with a ramp and drives opto IC5. Phase 1 confirms this by measurement.
- **W_PUMP** is the STM32's pump *command* (phase-angle power). It is not a pressure signal.
- **Brew pressure** is not on the harness. It comes from the transducer PT3 with amplifier U4
  on the CTL board (net PRESSURE, 0–3.3 V) and is an optional extra tap.

---

## 2. Phase 0 – measurements (machine unplugged unless stated)

Write all results into [measurements.md](measurements.md).

### 2.1 Identify the connector
1. Remove the covers and locate the 26-pin harness between CTL-BD and the main board.
2. Photograph both connector ends. Note the **manufacturer/series and the pitch** (measure 10
   pitches with a caliper), and whether it is single- or double-row.
3. Find **pin 1**, which is usually marked by a triangle or "1" on the PCB silkscreen. Confirm
   the numbering by continuity:
   - pin 25 (GND) has continuity to the large GND copper and to the metal of the USB/debug
     connector on CTL-BD;
   - pin 26 (+12V) reads about 12 V and pin 24 about 3.3 V once powered (§2.3).

Findings (2026-12):
- **2 × 13 pins, 2.0 mm pitch, 2.0 mm row spacing** (18.1 mm over 10 pins).
- The harness housing is moulded "H.R" (probably a partly legible "HRS"), which together with the 2.0 × 2.0 mm
  grid points to **Hirose DF11**: housing DF11-26DS-2C, crimp contacts DF11-2428SC (AWG 24–28)
  or DF11-2022SC (AWG 20–22), PCB header DF11-26DP-2DSA. Compare the datasheet drawing with the
  part before ordering, and check the wire gauge to pick the contact.
- Pin numbering **confirmed**: viewed with the UART header above the connector, "1"/"2" are
  printed at the lower right. Odd pins are on the bottom row and even pins on the top row, with
  pin 1 bottom-right and **pin 25 (GND) bottom-left, pin 26 (+12V) top-left**. Pin 20 has continuity to
  the NTC1 sensor.

### 2.2 Isolation check (safety-critical)
With the machine **unplugged**, measure
resistance with the multimeter on the highest Ω range:

| From | To | Expected |
|---|---|---|
| harness pin 25 (GND) | mains plug L | open (> 20 MΩ) |
| harness pin 25 (GND) | mains plug N | open (> 20 MΩ) |
| harness pin 25 (GND) | mains plug PE / chassis | open or very high |

If any reading is low, **stop**: the harness is not SELV, and the plan has to change.

### 2.3 Voltages (machine plugged in, housing open, hands off)
Back-probe the connector with thin needle probes, with the black lead on pin 25:
- pin 26: about 12 V; pin 24: about 3.3 V;
- pin 20 (NTC1): a voltage that changes as the machine heats up.

### 2.4 Pin-8 heater opto (no measurement needed)
ISO4 is a **MOC3063** zero-cross triac driver (confirmed on the board; it drives the heater
triac Q6015L6 on TRIAC-BD). Its LED anode is tied directly to +12 V on
MAIN-BD with **no series resistor** (circuit diagram 2). The LED current is set only by R41,
which sits in the collector of Q8 on CTL-BD (circuit diagram 8; no value printed). From the
datasheet, the LED needs at least I_FT to fire the triac reliably: 15 mA (MOC3061), 10 mA
(MOC3062) or 5 mA (MOC3063), with 60 mA absolute maximum and V_F ≈ 1.3 V.

Consequences for phase 2:
- **R_dummy is not critical.** R41 already limits the STM32-side current, so R_dummy only gives
  Q8 a load and the D7 sense a pull-up. Use **1.5 kΩ / 0.5 W**.
- **The ESP path needs its own LED resistor.** Q1 in Fig. 4 has R5 = 560 Ω in series
  (≈ 19 mA, above I_FT of every MOC306x variant). Without R5, Q1 would short the LED across 12 V.
- With the MOC3063 (I_FT ≤ 5 mA), R5 = 560 Ω gives almost 4× margin.

### 2.5 NTC1 divider
NTC1 was assumed to be a 47 kΩ NTC; the spare measures as a ≈ 50 kΩ / β ≈ 3950 type (below).
NTCs of the same nominal value differ in β: values from about 3950 to 4250 K are common. At 93 °C, using β = 3950 for a part that is really 4100 gives about **3 K** error,
which is the size of the problem this project is trying to fix. Datasheet values are therefore
only a starting point:
- **Measured on the spare NTC:** 160 kΩ in ice water, 3.7 kΩ in boiling water → **β = 3884,
  R25 = 48.6 kΩ**. The water boiled at 98.4 °C: at 474 m altitude the standard pressure is 95.8 kPa. Check:
  this predicts 58 kΩ at 21 °C, against 22 °C on the room thermometer. These are the firmware
  defaults for NTC1 and the probe.
- **Portafilter probe (the reference):** start with β = 3884, R25 = 48.6 kΩ. Once the probe is plugged into the
  logger (§3.2), check it in **ice water (0 °C)** and **boiling water** (100 °C at sea level,
  about −0.33 K per 100 m altitude). This corrects β and every error in the measuring chain in
  one step, and takes about 10 minutes.
- **Machine NTC1:** its β does not need to be known. The phase 1 calibration maps the NTC1
  reading directly to the probe temperature.

Wiring (circuit diagrams 2 and 8): the heater NTC sits between **A+3.3V (pin 24)** and **NTC1
(pin 20)**. Its connector on MAIN-BD (NTC1, pin 2 = A+3.3V, pin 1 = NTC1) has nothing else on it.
The lower half of the divider is on CTL-BD: R137 → NTC1_D (C48 to AGND) and R138 → NTC1_RES,
both STM32 pins. No fixed pull-down is drawn, so the pull-down is most likely whichever pin the
STM32 drives low, while it reads the other one with the ADC. Swapping the roles (or driving
both low) changes the range.

**Findings so far (multimeter):**
- R137 = 1 kΩ (102), R138 = 2.2 kΩ (222), measured on CTL-BD.
- Unpowered, NTC unplugged: NTC1 net → GND ≈ 4.2 kΩ / 3.9 kΩ (both polarities), A+3.3V → GND
  ≈ 10.8 kΩ / 8 kΩ. These are paths through the unpowered STM32 and the dead 3.3 V rail. A fixed
  4 kΩ pull-down is ruled out by the powered readings: it would give a steady ≈ 3.1 V across
  the cold NTC.
- Powered, cold, 22 °C (NTC 58 kΩ): ≈ 2.1 V across the NTC, **unstable by ±20 mV**; with 108 kΩ
  in parallel ≈ 2.0 V. A fixed divider would need a 2.3 V supply to give these readings, so it does
  not fit. A **pulsed** pull-down does: R138 (2.2 kΩ) driven low about 65 % of the time and
  released the rest, with the meter averaging. Both readings give the same duty (66 % / 64 %).

**Scope result (cold, 22 °C, across the NTC, battery-powered scope):** a square wave between
**2.88 V and 1.52 V**, about 8–9 Hz (period ≈ 110–125 ms), about 43 % of the time at the high
level (≈ 50 ms plateaus). The weighted average, 0.43 × 2.88 + 0.57 × 1.52 ≈ 2.10 V, matches the
multimeter. Neither level is 0 V, so the STM32 switches between **two different pull-downs** on
every cycle, instead of switching one pull-down on and off.

**Dual range, measured continuously.** The STM32 alternates between two divider states about
8 times per second and samples both. A "range switch" therefore never shows as a step.

**Scope, pin 20 and pin 24 against GND** (pin 24 reads 3.1 V on the scope and 3.3 V on the
multimeter, so the scope reads about 6 % low; only the ratio V20 / V24 is used, which cancels that):

| Condition | Pin 20 low / high | State A: R138 = 2.2 kΩ → R_NTC | NTC temperature (R25 = 48.6 kΩ, β = 3884) |
|---|---|---|---|
| room, 22 °C | 0.1 V / 1.35 V | ≈ 66 kΩ (true 58 kΩ; 0.1 V is too coarse at 1 V/div) | – |
| espresso (lowest level during the shot) | 0.9 V / 2.6 V | ≈ 5.4 kΩ | **≈ 86 °C** |
| steaming | 1.7 V / 2.9 V | ≈ 1.8 kΩ | ≈ 126 °C |

- **State A (low pin 20 level) = R138 (2.2 kΩ) driven low.** It fits the room-temperature
  reading (expected 0.11 V) and gives plausible steam temperatures. This state is a real resistor
  and is linear. The firmware uses it as the main temperature source; it has good resolution from
  about 60 °C upwards.
- **State B (high pin 20 level) = weak pull-down.** The implied value is not constant: 51 kΩ cold, 28 kΩ
  during espresso, 26 kΩ while steaming. That behaviour fits the STM32's internal pull-down
  (a MOS device, nominally about 40 kΩ, not a linear resistor), which the STM32 most likely uses
  for the low-temperature range. The logger only uses it for cold-start plausibility.
- The espresso value is a rough estimate (±5 K at 1 V/div). The heater NTC reads about **86 °C**
  at the coldest point of the shot; the puck is colder still. The portafilter probe gives the
  real number.

Scope safety: a mains-powered scope has its ground clip on earth. Use one only with the clip on
pin 25. A battery scope (not on its charger, not connected to a PC) may also measure across
the NTC.

**Consequence for the logger:** the plateaus are about 50 ms long, so the existing 10 kΩ / 100 nF RC
(τ = 1 ms, settled after about 5 ms) can stay. The firmware must not average pin 20. It samples
at ≥ 500 Hz, sorts the samples into the two states, discards the edges and converts **state A
(lower level, R138 = 2.2 kΩ)** to temperature: R_NTC = 2.2 kΩ × (V24 − V20) / V20, with V24 from A3. The edges also give the STM32's own sampling
rhythm, which is a useful timestamp.

### 2.6 NTC1 range switching
The STM32 may change the NTC1 pull-down on CTL-BD (R137 / R138, see §2.5) to change the
measuring range. First multimeter test: no jump seen at switch-on, hot water, espresso or steaming. When it switches, the pin 20 voltage jumps at the
**same** temperature. Check whether and when this happens, either with a scope / logging
multimeter on pin 20, with a multimeter in **DC volts** across the two NTC1 wires (see below),
or later in the phase 1 logs:
- during heat-up from cold;
- while idling hot;
- during a brew and during steaming.

Measuring across the NTC wires works because the NTC is one half of the divider. When R138 is
switched in, the current through the NTC changes, so the voltage across it jumps while the
temperature (and the NTC resistance) stays the same. A smooth change is temperature; a step
within one reading is a range switch. Notes:
- Use **DC volts**, never Ω, while the machine is on. Ohms mode measures the NTC, not the
  divider, so it cannot see the switching, and it injects current into the circuit.
- The meter's 10 MΩ input does not disturb the reading. No ground connection is needed.
- A multimeter updates only 2–3 times per second. If the reading flickers or wanders between
  two values instead of jumping once, the STM32 is switching faster than the meter can follow,
  and a scope or the phase 1 logger is needed.
- Treat the exposed wires as part of the machine until the isolation check (§2.2) has passed.
  Keep them insulated and clip the probes on while the machine is unplugged.

Write down the voltage just before and just after each jump. The firmware uses this to detect
the active range and pick the right conversion curve.

### 2.7 Heater power ✔
Measured cold on the spare heater: terminals 2–4 = **35 Ω** → 230² / 35 ≈ **1510 W**, which
matches the 1500 W label. Terminal 1 is open to both 2 and 4, so it is not part of the heating
track (it is probably the E-FAST or sense connection). A thick-film track changes resistance
with temperature, so the hot power can differ a little; the controller's feedforward gain is
fine-tuned from the logs anyway.

### 2.8 Flow calibration (after phase 1 is running)
Brew into a cup on a scale with an empty portafilter (or run hot water through the group).
Then `pulses_per_ml = pulse count / grams of water`. Repeat 3× and average.

---

## 3. Phase 1 – passive logger

The machine stays 100 % stock. Every tap is high-impedance, and an unpowered ESP32 cannot
influence the STM32.

![Fig. 1 – phase 1 overview](img/fig1_phase1_overview.svg)

![Fig. 2 – phase 1 conditioning](img/fig2_phase1_conditioning.svg)

![Fig. 5 – Nano ESP32 pin map](img/fig5_nano_pinmap.svg)

### 3.1 Parts (reichelt.de)
| Qty | Part | reichelt |
|---|---|---|
| 1 | Arduino Nano ESP32 with headers | `ARD NANO ESP32 H` |
| 1 | Polyfuse 250 mA radial | "Multifuse 250mA" |
| 1 | 1N5817 | "1N 5817" |
| 1 | 100 µF / 25 V electrolytic | "100µF 25V radial" |
| 5 | 47 kΩ | "Metall 47K" |
| 10 | 10 kΩ (incl. spares) | "Metall 10K" |
| 3 | 1 kΩ | "Metall 1K" |
| 5 | 100 nF ceramic | "100N RM2,5" |
| 1 | 1 µF | "1µF RM5" |
| 2 | Female header 1×15 | "Buchsenleiste 1x15" |
| 1 | Perfboard about 100×75 mm | "Lochrasterplatine" |
| 1 | Silicone wire 0.14–0.25 mm², several colours | "Silikonlitze 0,25" |
| 1 | *Optional probe input:* 10 kΩ 0.1 % metal film | "MPR 10,0K" (0.1 %) |
| 1 | *Optional probe input:* 3.5 mm mono panel jack, plastic body | "Klinkeneinbaubuchse 3,5 mm mono" |
| 1 | *Optional probe input:* 3.5 mm mono plug for the probe cable | "Klinkenstecker 3,5 mm mono" |

### 3.2 Building the logger board
1. Solder the two 1×15 sockets for the Nano. **Leave space** on the board for the phase 2 relay section (about 30×40 mm).
2. Build the power feed (F1, D1, 100 µF, 100 nF) and connect it to Nano **VIN**. Use a
   single GND point near the Nano GND pin.
3. Build the dividers and RC filters exactly as in Fig. 2. Keep the analog parts (NTC RCs)
   away from the digital lines.
4. Analog inputs go only to ADC1 pins (A0, A1, A3, D2 = GPIO1, 2, 4, 5). A4–A7 are on ADC2
   and do not work for analog input while WiFi is on. Keep A2 (GPIO3, a strapping pin)
   unconnected.
5. **Bench test before installing:** feed 12 V from a lab supply into the "pin 26" input.
   Check that VIN is about 11.6 V and 3V3 is 3.3 V. Apply 12 V / 0 V to each divider input
   and check that the GPIO side reads about 2.1 V / 0 V. Put a 3.3 V supply on the "pin 24"
   input (A3 should read about 1.65 V) and a potentiometer on the NTC1 input. Flash the logger firmware and check
   readings in the web UI.
6. **Optional portafilter probe input (Fig. 2, D6):** 10 kΩ 0.1 % from Nano 3V3 to the jack tip,
   jack sleeve to GND, then 1 kΩ + 100 nF to D6. The probe's NTC plugs into the jack. With
   nothing plugged in, D6 reads about 3.3 V and the firmware shows "probe not connected".
   Bench check: a 4.7 kΩ resistor in the jack should read about 1.06 V. Then calibrate the probe
   in ice water and boiling water (§2.5).

### 3.3 Attaching the tap wires
Two options, both reversible:
- **Solder to the connector pins on the PCB backside** of CTL-BD (CON11) or the main board
  (CON9). Use a fine tip and as little heat as possible, and do not bridge neighbouring pins.
  This is the most robust option.
- **Back-probe the connector housing** by sliding thin wire or pin terminals alongside the
  crimp contacts. This is fine for a test, but less reliable over vibration and heat cycles.

Wire list (harness pin → logger board input): 26 +12V, 25 GND, 24 +3V3 ref, 22 50/60,
21 EF1, 20 NTC1, 15 FLOW, 12 SOL1 (→ D11), 8 P_HEATER, 6 W_PUMP. Optional: PRESSURE net on CTL-BD
(U4 output, after R58) → D2. Pin 19 (NTC2, milk pitcher) is not tapped.

Routing and mounting:
- Twist each signal wire with a GND wire where practical, and keep the bundle short.
- Add strain relief with a cable tie at the board, plus a dab of hot glue or Kapton at the
  solder joints.
- Route **away from the ThermoJet, the steam path and the triac heatsink**.
- Mount the board in an insulating sleeve or small box near CTL-BD. Kapton tape on the
  underside prevents shorts to the chassis.
- **Probe jack:** fit it in a plastic part of the housing, away from mains wiring, the steam
  path and the ThermoJet. The jack sleeve is logger GND: it must not touch metal housing parts.
  Fit the jack only after the isolation check (§2.2) has passed, because it brings harness GND
  to the outside of the machine.

### 3.4 First power-up checklist
1. Do a visual check for solder bridges at the connector.
2. Plug in and switch on. The machine must start normally with no new error messages.
3. Measure Nano VIN (about 11.6 V) and 3V3 (3.3 V).
4. Connect to the logger's WiFi or web UI and check NTC1 against the machine's behaviour.
   Then calibrate NTC1 against the portafilter probe (plugged into the probe jack, so both are
   logged on the same time base) at 2–3 temperatures between 85 and
   100 °C. This removes the ADC's offset and gain error and maps the NTC reading to puck
   temperature.
5. Pull a shot and check that SOL1, flow pulses, P_HEATER and W_PUMP are all logged.
6. Close the housing and check the WiFi RSSI. The Nano ESP32 has no antenna connector, so below
   about −80 dBm the final build needs an ESP32-S3 module with u.FL and an external antenna
   (see the plan's parts list).

### 3.5 Undo
Unplug the machine, desolder the tap wires (or pull the back-probe wires), and remove the
board. Nothing else was changed.

---

## 4. Phase 2 – interposer with fail-safe heater bypass (after the go decision)

![Fig. 3 – phase 2 interposer](img/fig3_phase2_interposer.svg)

![Fig. 4 – phase 2 driver and watchdog](img/fig4_phase2_driver_watchdog.svg)

### 4.1 Principle
- Pin 8 (P_HEATER) is the **only** line that is cut.
- With the relay **de-energised** (ESP off, reset, crashed, or in BYPASS/SHADOW mode), the
  STM32 drives the heater opto exactly as before.
- With the relay **energised**, the ESP32 drives the opto through Q1, and the STM32 output
  sees R_dummy as a normal load. The request sense on D7 keeps working.
- The relay is held only while the control task toggles D10, through the charge-pump
  watchdog. A firmware hang drops the relay within about 100 ms.

### 4.2 Additional parts (reichelt.de)
| Qty | Part | reichelt |
|---|---|---|
| 1 | Relay 2×UM, 12 V coil, 1 A | `G6K-2P 12V` |
| 1 | BC517 | "BC 517" |
| 1 | BC547C | "BC 547C" |
| 6 | BAT85 | "BAT 85" |
| 1 | 1N4148 | "1N 4148" |
| 2 | 1 µF | "1µF RM5" |
| 2 | 100 kΩ | "Metall 100K" |
| 1 | 4.7 kΩ | "Metall 4,7K" |
| 1 | R_dummy 1.5 kΩ 0.5 W (§2.4) | "Metall 1,5K" |
| 1 | R5 560 Ω 0.5 W (ISO4 LED limit, Fig. 4) | "Metall 560" |
| 2 | 26-pin header + housing + crimps matching the original | Hirose DF11, 26 pos., see §2.1 |

### 4.3 Building the interposer
1. Make a **short adapter cable or board** with one connector of each gender (J1 mates with
   the harness from CTL-BD, J2 plugs into CON9). Connect 25 lines 1:1 and leave pin 8
   separate. Check every line with a continuity tester, and check pin 8 is **open** between
   J1 and J2 while the relay is unpowered.
2. Build the relay, Q1, Q2, the charge pump and the clamps on the free area of the logger
   board, as in Fig. 4.
3. Connect the J1 pin 8 (CTL side), J2 pin 8 (MAIN side) and +12 V wires to the relay as in
   Fig. 3.

### 4.4 Bench test of the fail-safe (before installing)
With a 12 V lab supply and an LED from +12 V into "J2 pin 8", with no extra resistor (this
simulates the ISO4 LED, which has none on MAIN-BD; R5 limits the current in ESP mode). For
the bypass path (step 1), add 1.2 kΩ in series, because R41 is not on the bench:
1. **Power off:** J1 pin 8 to GND must light the LED (bypass path).
2. **ESP running, BYPASS mode:** same as 1. The relay stays off.
3. **ACTIVE test mode:** the relay clicks on. D9 high lights the LED, and J1 pin 8 no longer
   does.
4. **Watchdog:** use a test command that stops the D10 toggling, or hold D10 high or low.
   The relay must drop within ≤ 100 ms. Measure the drop-out time with a scope, or listen
   for the click.
5. **Reset and brown-out:** press reset, and remove VIN. The relay must drop every time.

### 4.5 Installation checklist
- Install the interposer between the harness and CON9. Make sure nothing is under tension
  and routing is as in §3.3.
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
  and [iespresso](https://github.com/gyimesibalazs/iespresso), see [../plan.md](../plan.md).
