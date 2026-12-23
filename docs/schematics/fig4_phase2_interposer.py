"""Figure 3 – Phase 2: interposer with heater bypass relay on pin 8 (P_HEATER)."""

import schemdraw
import schemdraw.elements as elm

from common import (C_BOX, C_D12, C_ESP, C_OPT, C_PWR, box, label, legend, line, save, title_block)

C_BYP = "#2e7d32"  # bypass path (relay de-energised)

d = schemdraw.Drawing(show=False)
W = 26.0
Y_BUS, Y_P2, Y_P1 = 4.0, 3.0, 2.0
Y_CTL = -7.5

# Connectors
box(d, -5.0, 5.5, 0, -13.0)
label(d, (-2.5, 6.3), "J1 (26-pin cable half)\nto CTL-BD CON11\n(STM32 side)", halign="center")
box(d, W, 5.5, W + 5.0, -13.0)
label(d, (W + 2.5, 6.3), "J2 (26-pin cable half)\nto MAIN-BD CON9\n(heater opto side)", halign="center")

# 25 straight-through lines
line(d, (0, Y_BUS), (W, Y_BUS), color=C_OPT, lw=5)
label(d, (W / 2, Y_BUS + 0.55), "pins 1–7 and 9–26: straight through 1:1 (25 wires)", halign="center",
      color=C_OPT)
label(d, (-0.2, Y_BUS), "1–7, 9–26", halign="right")
label(d, (W + 0.2, Y_BUS), "1–7, 9–26")

# Relay (scaled so the terminals are readable). Pole A: p2 / t3 (NC) / t4 (NO). Pole B: p1 / t1 (NC) / t2 (NO).
R0 = (8.0, 0.0)
rly = d.add(elm.Relay(switch="dpdt").at(R0).scale(2.5).color(C_BOX))
A = rly.absanchors
label(d, (A["in1"][0] - 0.2, -2.5), "coil", halign="right", fontsize=10)
label(d, (A["p2"][0] - 0.15, 0.35), "A-COM", halign="right", fontsize=9)
label(d, (A["t4"][0] - 0.15, -5.35), "A-NO", halign="right", fontsize=9)
label(d, (A["t3"][0] - 0.15, -5.35), "A-NC", halign="right", fontsize=9)
label(d, (A["p1"][0] + 0.15, 0.35), "B-COM", fontsize=9)
label(d, (A["t2"][0] + 0.15, -5.35), "B-NO", fontsize=9)
label(d, (A["t1"][0] + 0.15, -5.35), "B-NC (n.c.)", fontsize=9)
box(d, R0[0] - 1.4, 0.75, A["t1"][0] + 2.8, -6.2, color=C_BOX, ls="--", lw=1.0)
label(d, (A["t1"][0] + 2.9, 0.8), "RLY1  Omron G6K-2P 12 V\ndrawn de-energised\n= BYPASS (STM32 heats)", fontsize=10)

# CTL side of pin 8
label(d, (-0.2, Y_CTL), "8  P_HEATER\n(CTL side)", halign="right")
n_ctl = (3.0, Y_CTL)
line(d, (0, Y_CTL), n_ctl, color=C_BYP, lw=3)
d.add(elm.Dot().at(n_ctl).color(C_BYP))
# bypass path: CTL -> A-NC (t3) -> A-COM (p2) -> MAIN
line(d, n_ctl, (A["t3"][0], Y_CTL), color=C_BYP, lw=3)
line(d, (A["t3"][0], Y_CTL), A["t3"], color=C_BYP, lw=3)
line(d, A["p2"], (A["p2"][0], Y_P2), color=C_BYP, lw=3)
line(d, (A["p2"][0], Y_P2), (W, Y_P2), color=C_BYP, lw=3)
label(d, (W + 0.2, Y_P2), "8  P_HEATER\n(MAIN side, ISO4 LED)")

# Pole B: CTL side -> B-COM ; B-NO -> R_dummy -> +12 V (load for the STM32 output in ESP mode)
line(d, n_ctl, (n_ctl[0], Y_P1), color=C_D12, lw=1.8)
line(d, (n_ctl[0], Y_P1), (A["p1"][0], Y_P1), color=C_D12, lw=1.8)
line(d, (A["p1"][0], Y_P1), A["p1"], color=C_D12, lw=1.8)
rd = d.add(elm.Resistor().at(A["t2"]).down().color(C_D12))
label(d, (rd.center[0] + 0.7, rd.center[1]), "R_dummy 1.5 kΩ\n(R41 on CTL-BD\nlimits the current)", color=C_D12, fontsize=10)
d.add(elm.Line().down(0.6).color(C_PWR))
label(d, (rd.end[0], rd.end[1] - 1.0), "+12 V (pin 26)", halign="center", color=C_PWR)

# Pole A NO -> ESP sink
line(d, A["t4"], (A["t4"][0], -11.0), color=C_ESP, lw=2.4)
label(d, (A["t4"][0], -11.3), "→ BC547 collector\n(ESP heater sink, Fig. 5)", halign="center", valign="top",
      color=C_ESP)

# Coil
d.add(elm.Line().at(A["in1"]).up(0.8).color(C_PWR))
label(d, (A["in1"][0], 1.25), "+12 V", halign="center", color=C_PWR)
line(d, A["in2"], (A["in2"][0], -11.0), color=C_ESP, lw=1.8)
label(d, (A["in2"][0] - 0.3, -11.3), "→ BC517 collector\n(watchdog driver, Fig. 5)", halign="right",
      valign="top", color=C_ESP)

# Request sense stays as in phase 1
line(d, n_ctl, (n_ctl[0], -11.0), color=C_D12, lw=1.8)
label(d, (n_ctl[0] - 0.3, -11.3), "47k/15k → D7\n(STM32 request sense)", halign="right", valign="top",
      color=C_D12, fontsize=10)

legend(d, W - 6.0, -8.5, [
    (C_BYP, "bypass path: relay off → STM32 drives heater opto"),
    (C_ESP, "ESP path: relay on → BC547 drives heater opto"),
    (C_D12, "STM32 output keeps a normal load (R_dummy) + sense"),
    (C_OPT, "all other harness lines unchanged"),
])

title_block(d, "Fig. 4 – Phase 2: interposer with fail-safe heater bypass (pin 8)", "Phase 2 (control)",
            "Relay unpowered / ESP reset / firmware hang → bypass.")
save(d, "fig4_phase2_interposer")
