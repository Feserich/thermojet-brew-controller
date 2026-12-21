"""Figure 4 – Phase 2: relay driver with charge-pump watchdog, heater sink, input clamps."""

import schemdraw
import schemdraw.elements as elm

from common import (C_BOX, C_D12, C_D33, C_ESP, C_GND, C_PWR, label, save, title_block)

d = schemdraw.Drawing(show=False)
d.config(unit=2.5)


def pin_in(xy, text, col):
    d.add(elm.Dot(open=True).at(xy).color(col))
    label(d, (xy[0] - 0.3, xy[1]), text, halign="right", color=col)


def heading(xy, text):
    label(d, xy, text, fontsize=12, color=C_BOX)


# ------------------------------------------------------------ A: relay driver + charge pump
heading((-6.0, 6.5), "A) RLY1 coil driver with charge-pump watchdog")
pin_in((0, 0), "D10 (GPIO21)\ntoggled 100 Hz\nby control task", C_ESP)
c1 = d.add(elm.Capacitor().at((0, 0)).right().label("C1 1 µF").color(C_ESP))
p = c1.end
d.add(elm.Dot().at(p).color(C_ESP))
d.add(elm.Schottky().at(p).down().reverse().label("D2\nBAT85", loc="bottom").color(C_ESP))
d.add(elm.Ground())
d3 = d.add(elm.Schottky().at(p).right().label("D3 BAT85").color(C_ESP))
h = d3.end
d.add(elm.Dot().at(h).color(C_ESP))
d.add(elm.Capacitor().at(h).down().label("C2\n1 µF", loc="bottom").color(C_ESP))
d.add(elm.Ground())
h2 = d.add(elm.Line().at(h).right(1.8).color(C_ESP)).end
d.add(elm.Dot().at(h2).color(C_ESP))
d.add(elm.Resistor().at(h2).down().label("R2\n100k", loc="bottom").color(C_ESP))
d.add(elm.Ground())
rb = d.add(elm.Resistor().at(h2).right().label("R1 10k").color(C_ESP))
q2 = d.add(elm.BjtNpn(circle=True).anchor("base").at(rb.end).label("Q2\nBC517\nDarlington", loc="right"))
d.add(elm.Ground().at(q2.emitter))
coil_bot = d.add(elm.Line().at(q2.collector).up(0.8)).end
coil = d.add(elm.Inductor2(loops=4).at(coil_bot).up().label("RLY1 coil\nG6K-2P 12 V\n(≈ 1.3 kΩ, 9 mA)", loc="bottom"))
top = d.add(elm.Line().at(coil.end).up(0.6)).end
d.add(elm.Vdd().at(top).label("+12 V (pin 26)").color(C_PWR))
# flyback diode across coil (cathode to +12 V)
fl_top = d.add(elm.Line().at((coil.end[0], coil.end[1] + 0.3)).left(2.2)).end
d.add(elm.Dot().at((coil.end[0], coil.end[1] + 0.3)))
fd = d.add(elm.Diode().at(fl_top).down(coil.end[1] + 0.3 - coil_bot[1]).reverse().label("D4\n1N4148", loc="top"))
d.add(elm.Line().at(fd.end).to(coil_bot))
d.add(elm.Dot().at(coil_bot))

label(d, (-6.0, -6.6),
      "How it works: every edge on D10 pumps charge through C1/D3 into C2. While the control task keeps toggling,\n"
      "C2 holds ≈ 2 V and Q2 keeps the relay on (ESP controls the heater). If the firmware hangs, resets, or the\n"
      "pin sticks high or low, R2 discharges C2 within ≈ 50–100 ms → Q2 off → relay drops → STM32 bypass.\n"
      "Do NOT drive D10 from a hardware PWM (LEDC): it would keep running when the CPU hangs.",
      fontsize=10, valign="top")

# ------------------------------------------------------------ B: heater sink
XB = 30.0
heading((XB - 6.0, 6.5), "B) Heater sink (ESP path, RLY1 pole A NO)")
pin_in((XB, 0), "D9 (GPIO18)\nHEATER_DRV", C_ESP)
r = d.add(elm.Resistor().at((XB, 0)).right().label("R3 4.7k").color(C_ESP))
d.add(elm.Dot().at(r.end).color(C_ESP))
d.add(elm.Resistor().at(r.end).down().label("R4\n100k", loc="bottom").color(C_ESP))
d.add(elm.Ground())
lb = d.add(elm.Line().at(r.end).right(0.8).color(C_ESP)).end
q1 = d.add(elm.BjtNpn(circle=True).anchor("base").at(lb).label("Q1\nBC547C", loc="right"))
d.add(elm.Ground().at(q1.emitter))
rl = d.add(elm.Resistor().at(q1.collector).up(3.0).label("R5 560 Ω\n0.5 W", loc="bottom").color(C_ESP))
lc = rl.end
d.add(elm.Dot(open=True).at(lc).color(C_ESP))
label(d, (lc[0] + 0.3, lc[1]), "→ RLY1 A-NO (Fig. 4)\n= ISO4 LED (MOC306x)\n≈ 19 mA, R5 = only limit\n(none on MAIN-BD)", color=C_ESP)
label(d, (XB - 6.0, -6.6),
      "D9 high → Q1 sinks the ISO4 LED current → the heater triac fires\n"
      "at the next zero crossing. The firmware switches D9 once per half-wave\n"
      "(pulse-density modulation). R4 keeps Q1 off during boot.\n"
      "R5: (12 − 1.3 − 0.2) V / 560 Ω ≈ 19 mA > I_FT of MOC3061 (15 mA), < 60 mA max.",
      fontsize=10, valign="top")

# ------------------------------------------------------------ C: input clamps
XC = 30.0
YC = -14.0
heading((XC - 6.0, YC + 4.5), "C) Input clamp, phase 2 (on D4, D7, D8, D11)")
pin_in((XC, YC), "47k/10k divider node\n(Fig. 2)", C_D12)
ln = d.add(elm.Line().at((XC, YC)).right(3.0).color(C_D12))
n = (XC + 1.5, YC)
d.add(elm.Dot().at(n).color(C_D12))
d.add(elm.Schottky().at(n).up().label("BAT85", loc="bottom").color(C_D12))
label(d, (n[0], YC + 3.0), "+3V3 (Nano)", halign="center", color=C_PWR)
d.add(elm.Dot(open=True).at(ln.end).color(C_D12))
label(d, (ln.end[0] + 0.3, YC), "GPIO input", color=C_D33)

title_block(d, "Fig. 5 – Phase 2: relay driver with watchdog, heater sink, input clamps", "Phase 2 (control)",
            "Charge-pump values to be verified on the bench (base hold / drop-out time).")
save(d, "fig5_phase2_driver_watchdog")
