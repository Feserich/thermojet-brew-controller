# Measurements log

Results from phase 0 (hardware checks) and phase 1 (passive logging). The procedures are in
[hardware.md](hardware.md) §2.

## Phase 0

### Connector
| Item | Value | Notes / photo |
|---|---|---|
| Manufacturer / series | most likely **Hirose DF11** (housing moulded "H.R", probably a partly legible "HRS") | housing DF11-26DS-2C, header DF11-26DP-2DSA; check against the datasheet drawing before ordering |
| Pitch (mm) | **2.0** | 18.1 mm over 10 pins (= 9 pitches) → 2.01 mm |
| Rows | **2 × 13**, row spacing **2.0 mm** | re-measured |
| Pin 1 location confirmed | **yes**: pin 20 has continuity to the NTC1 sensor | CTL-BD header (by the UART header and pressure sensor): "1" = bottom row, "2" = top row at the **right** end, so odd pins are on the bottom row and even pins on the top row; pins 25/26 should be at the left end |
| Board revision (CTL-BD part no.) | | |

### Isolation check (machine unplugged)
| From | To | Reading | OK? |
|---|---|---|---|
| pin 25 GND | plug L | | |
| pin 25 GND | plug N | | |
| pin 25 GND | PE / chassis | | |

### Voltages (machine on)
| Pin | Signal | Idle | Heating | During brew |
|---|---|---|---|---|
| 26 | +12V | | | |
| 24 | +3.3V | | | |
| 20 | NTC1 | | | |
| 24 → A3 | 3.3 V ref (ADC reading) | | | |
| 21 | EF1 (avg / duty) | | | |
| 22 | 50/60 (frequency, duty) | | | |

### Component values
| Item | Value | Notes |
|---|---|---|
| ISO4 part number | MOC3063 | I_FT max 5 mA, zero-cross |
| Heater triac (Q9, TRIAC-BD) | Littelfuse Q6015L6 | 600 V / 15 A, TO-220 isolated; heater ≈ 6.5 A RMS |
| Heater triac behaviour (scope) | whole half-waves skipped | zero-cross burst control confirmed working |
| R41 (CTL-BD) SMD code | | optional, not needed |
| NTC at room temperature (spare, on its own) | 58 kΩ at 22 °C (room thermometer) | fits R25 ≈ 50 kΩ (β 3950–4100), or 47k if the thermometer reads ~2 K high; ice + boiling points decide |
| NTC spare in ice water (0 °C) | | 47k/3950 → 158 kΩ, 47k/4100 → 165 kΩ, 50k/3950 → 168 kΩ |
| NTC spare in boiling water (≈ 100 °C) | | 47k/4100 → 3.0 kΩ, 47k/3950 → 3.3 kΩ, 50k/3950 → 3.5 kΩ |
| → β = ln(R0 / R100) / 9.811e-4 ; R25 = R0 / exp(β · 3.070e-4) | | |
| Portafilter probe via D6: reading in ice water / boiling water | | → corrected β (start 3950) |
| NTC1: R(pin 20 → pin 24) | | room temp. ___ °C |
| NTC1: R(pin 20 → pin 25) | | |
| **Note:** readings below taken with an extra **100 kΩ across the NTC** (since removed? y/n) | | values corrected for it; repeat without it |
| NTC1 voltage across the NTC, machine on from cold (NTC 22 °C, 58 kΩ ∥ 100 kΩ = 37 kΩ) | 2.4 V | pull-down ≈ 14 kΩ (provisional) |
| NTC1 voltage, espresso | 1.0 V | NTC ≈ 6.4 kΩ ≈ 76–80 °C (STM32 sees ≈ 80–82 °C because of the 100 kΩ) |
| NTC1 voltage, steaming | 0.7 V | NTC ≈ 3.9 kΩ ≈ 91–97 °C |
| R137 (CTL-BD, NTC1 → NTC1_D) | 1 kΩ, code 102 | measured in circuit, unpowered |
| R138 (CTL-BD, NTC1 → NTC1_RES) | 2.2 kΩ, code 222 | measured in circuit, unpowered |
| NTC1 net → GND, unpowered, NTC unplugged | 4.16 kΩ / 3.93 kΩ (swapped probes) | paths through the unpowered STM32, not a fixed resistor |
| A+3.3V (NTC1 pin 2) → GND, unpowered | 10.75 kΩ / 8 kΩ (swapped probes) | unpowered 3.3 V rail |
| Across NTC, powered, cold, 22 °C, bare | ≈ 2.1 V, unstable ±20 mV | |
| Across NTC, powered, cold, 22 °C, 108 kΩ in parallel | ≈ 2.0 V | static divider does not fit (would need V_s = 2.3 V); pulsed R138 at ≈ 65 % duty fits both readings |
| → conclusion | | multimeter readings across the NTC are averages; the 14 kΩ and the temperatures above are **not valid**. Scope needed (hardware.md §2.5) |
| NTC1 range switching observed? | **no** (multimeter, 2–3 readings/s) | switch-on, switch-off, hot water, espresso, steaming: smooth changes only |
| Heater label power | 1500 W | |
| Spare heater cold resistance | 1–2: OL, 1–4: OL, **2–4: 35 Ω** | → P ≈ 1510 W ✔ |
| Flow meter pulses per ml (3 runs) | | mean: |

## Phase 1 – brew logs

| Date | Log file | Recipe (dose / yield / time) | Portafilter probe min / max (°C) | NTC1 min / max | Notes |
|---|---|---|---|---|---|
| | | | | | |

### E-FAST characterisation
| Condition | EF1 frequency | EF1 duty | NTC1 (°C) | Notes |
|---|---|---|---|---|
| cold, idle | | | | |
| heating | | | | |
| brew, steady flow | | | | |

### NTC1 calibration (internal ADC vs. portafilter probe)
| Point | Portafilter probe (°C) | NTC1 ADC (mV, ratiometric) | NTC1 range | Notes |
|---|---|---|---|---|
| 1 (~85 °C) | | | | |
| 2 (~93 °C) | | | | |
| 3 (~100 °C) | | | | |

### WiFi
| Housing | RSSI (dBm) | Notes |
|---|---|---|
| open | | |
| closed | | |
