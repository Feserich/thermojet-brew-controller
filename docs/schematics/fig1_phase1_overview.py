"""Figure 1 – Phase 1 overview: passive taps on the 26-pin harness."""

import schemdraw
import schemdraw.elements as elm

from common import (C_ANA, C_BOX, C_D12, C_D33, C_GND, C_OPT, C_PWR, box, label, legend, line, save,
                    title_block)

# (pin, harness signal, colour, destination on the logger board)
TAPS = [
    (26, "+12V", C_PWR, "F1 + D1 → Nano VIN"),
    (25, "GND", C_GND, "GND (single point)"),
    (24, "+3.3V (A-3.3V)", C_ANA, "10k/10k → A3 (ref)"),
    (22, "50/60 (zero-cross)", C_D33, "1k → D5"),
    (21, "EFAST / EF1", C_D33, "1k → D3  +  RC → A0"),
    (20, "NTC1 (ThermoJet)", C_ANA, "RC 10k/100n → A1"),
    (15, "FLOW_METER", C_D12, "47k/10k → D4"),
    (12, "SOL1 (brew valve)", C_D12, "47k/10k → D11"),
    (8, "P_HEATER", C_D12, "47k/10k → D7"),
    (6, "W_PUMP", C_D12, "47k/10k → D8"),
]

W = 26.0  # x of MAIN-BD box edge
DY = 1.0
TAP_X0, TAP_DX = 6.0, 1.75
LOG_TOP = -len(TAPS) * DY - 1.5
LOG_BOT = LOG_TOP - 6.0

d = schemdraw.Drawing(show=False)

# Boards
y_top = 1.2
y_bot = -len(TAPS) * DY + 0.2
box(d, -5.5, y_top, 0, y_bot)
label(d, (-2.75, y_top + 0.5), "CTL-BD (STM32)\nconnector CON11", halign="center", fontsize=12)
box(d, W, y_top, W + 5.5, y_bot)
label(d, (W + 2.75, y_top + 0.5), "MAIN / PWR-BD\nconnector CON9", halign="center", fontsize=12)
label(d, (W / 2, y_top + 0.5), "original 26-pin harness – stays plugged in, unchanged", halign="center",
      fontsize=11, color=C_BOX)

for i, (pin, name, col, dest) in enumerate(TAPS):
    y = -i * DY
    x_tap = TAP_X0 + i * TAP_DX
    line(d, (0, y), (W, y), color=col, lw=2.2)
    label(d, (-0.2, y), f"{pin:>2}  {name}", halign="right", fontsize=10)
    label(d, (W + 0.2, y), f"{pin:>2}", fontsize=10)
    d.add(elm.Dot().at((x_tap, y)).color(col))
    line(d, (x_tap, y), (x_tap, LOG_TOP), color=col, lw=1.6)
    label(d, (x_tap, LOG_TOP - 0.25), dest, rotate=90, halign="right", valign="center", fontsize=9, color=col)

label(d, (W / 2 + 4, 0.5), "other pins 1–5, 7, 9–11, 13, 14, 16–19, 23: not tapped (19 = milk-pitcher NTC2)",
      halign="center", fontsize=9, color=C_OPT)

# Logger board
box(d, TAP_X0 - 1.2, LOG_TOP, TAP_X0 + (len(TAPS) - 1) * TAP_DX + 1.2, LOG_BOT, color=C_BOX, lw=2)
label(d, (TAP_X0 - 1.0, LOG_BOT + 0.45),
      "Logger perfboard: Arduino Nano ESP32 + passive conditioning (details: Fig. 2)",
      fontsize=11)

# Optional pressure tap (soldered on the CTL board, not on the harness)
label(d, (TAP_X0 - 1.0, LOG_BOT + 1.3),
      "optional extra wire: PRESSURE net on CTL-BD (U4 output)\n→ 10k + 100 nF → D2 (logging only)",
      fontsize=9, color=C_OPT)

legend(d, W + 0.5, LOG_TOP - 1.0, [
    (C_PWR, "+12 V supply"),
    (C_GND, "ground"),
    (C_ANA, "analog"),
    (C_D12, "12 V open-collector (divider)"),
    (C_D33, "3.3 V logic"),
    (C_OPT, "optional"),
])

title_block(d, "Fig. 1 – Phase 1: passive taps on the 26-pin harness", "Phase 1 (logger)",
            "Taps are high-impedance (≥ 10 kΩ); the machine works unchanged.")
save(d, "fig1_phase1_overview")
