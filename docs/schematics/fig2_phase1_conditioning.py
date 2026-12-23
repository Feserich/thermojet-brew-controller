"""Figure 2 – Phase 1: signal conditioning and power feed on the logger perfboard."""

import schemdraw
import schemdraw.elements as elm

from common import (C_ANA, C_BOX, C_D12, C_D33, C_GND, C_OPT, C_PWR, label, line, save, title_block)

d = schemdraw.Drawing(show=False)
d.config(unit=2.5)


def pin_in(xy, text, col):
    d.add(elm.Dot(open=True).at(xy).color(col))
    label(d, (xy[0] - 0.3, xy[1]), text, halign="right", color=col)


def pin_out(xy, text, col):
    d.add(elm.Dot(open=True).at(xy).color(col))
    label(d, (xy[0] + 0.3, xy[1]), text, color=col)


def heading(xy, text):
    label(d, xy, text, fontsize=12, color=C_BOX)


def rc_to(start, rval, cval, out_text, col, out_len=1.5):
    """start → R → node (C to GND) → output. Returns node."""
    r = d.add(elm.Resistor().at(start).right().label(rval).color(col))
    n = r.end
    d.add(elm.Dot().at(n).color(col))
    d.add(elm.Capacitor().at(n).down().label(cval, loc="bottom").color(col))
    d.add(elm.Ground().color(C_GND))
    ln = d.add(elm.Line().at(n).right(out_len).color(col))
    pin_out(ln.end, out_text, col)
    return n


def divider(start, in_text, out_text, col=C_D12):
    pin_in(start, in_text, col)
    r = d.add(elm.Resistor().at(start).right().label("47k").color(col))
    n = r.end
    d.add(elm.Dot().at(n).color(col))
    d.add(elm.Resistor().at(n).down().label("15k", loc="bottom").color(col))
    d.add(elm.Ground().color(C_GND))
    ln = d.add(elm.Line().at(n).right(1.5).color(col))
    pin_out(ln.end, out_text, col)


# ---------------------------------------------------------------- column A
XA = 0.0
heading((XA - 4.5, 2.0), "Power feed (from harness)")
pin_in((XA, 0), "pin 26  +12V", C_PWR)
f = d.add(elm.Fuse().at((XA, 0)).right().label("F1\nPTC 250 mA").color(C_PWR))
dd = d.add(elm.Schottky().right().label("D1\n1N5817").color(C_PWR))
n1 = dd.end
d.add(elm.Dot().at(n1).color(C_PWR))
d.add(elm.Capacitor(polar=True).at(n1).down().label("100 µF\n25 V", loc="bottom").color(C_PWR))
d.add(elm.Ground())
l1 = d.add(elm.Line().at(n1).right(1.8).color(C_PWR))
d.add(elm.Dot().at(l1.end).color(C_PWR))
d.add(elm.Capacitor().at(l1.end).down().label("100 nF", loc="bottom").color(C_PWR))
d.add(elm.Ground())
l2 = d.add(elm.Line().at(l1.end).right(1.5).color(C_PWR))
pin_out(l2.end, "Nano VIN (6–21 V)", C_PWR)

pin_in((XA, -5.5), "pin 25  GND", C_GND)
lg = d.add(elm.Line().at((XA, -5.5)).right(4).color(C_GND))
d.add(elm.Ground().at(lg.end))
pin_out((lg.end[0], -5.5), "", C_GND)
label(d, (lg.end[0] + 0.4, -5.5), "single-point GND at Nano GND", color=C_GND)

heading((XA - 4.5, -8.0), "12 V open-collector inputs (12 V → 2.9 V)")
divider((XA, -9.5), "pin 15  FLOW_METER", "D4 (GPIO7) PCNT")
divider((XA, -15.0), "pin 12  SOL1", "D11 (GPIO38)")
divider((XA, -20.5), "pin 8  P_HEATER", "D7 (GPIO10)")
divider((XA, -26.0), "pin 6  W_PUMP", "D8 (GPIO17)")

# ---------------------------------------------------------------- column B
XB = 21.0
heading((XB - 4.5, 2.0), "Analog inputs (RC = 10 kΩ + 100 nF)")
pin_in((XB, 0), "pin 20  NTC1", C_ANA)
rc_to((XB, 0), "10k", "100 nF", "A1 (GPIO2) ADC1", C_ANA)

pin_in((XB, -5.5), "pin 24  +3.3V ref", C_ANA)
r = d.add(elm.Resistor().at((XB, -5.5)).right().label("10k").color(C_ANA))
d.add(elm.Dot().at(r.end).color(C_ANA))
d.add(elm.Resistor().at(r.end).down().label("10k", loc="bottom").color(C_ANA))
d.add(elm.Ground())
lr = d.add(elm.Line().at(r.end).right(1.8).color(C_ANA))
d.add(elm.Dot().at(lr.end).color(C_ANA))
d.add(elm.Capacitor().at(lr.end).down().label("100 nF", loc="bottom").color(C_ANA))
d.add(elm.Ground())
lr2 = d.add(elm.Line().at(lr.end).right(1.5).color(C_ANA))
pin_out(lr2.end, "A3 (GPIO4) ADC1 = ½ · 3.3 V", C_ANA)

pin_in((XB, -11.5), "optional: PRESSURE\n(CTL-BD, U4 out)", C_OPT)
rc_to((XB, -11.5), "10k", "100 nF", "D2 (GPIO5) ADC1", C_OPT)

# portafilter reference probe (optional, external jack)
YP = -23.5
heading((XB - 4.5, YP + 6.5), "Optional: portafilter probe (47k NTC, panel jack)")
label(d, (XB + 2.5, YP + 4.6), "+3V3 (Nano)", halign="center", color=C_PWR)
rp = d.add(elm.Resistor().at((XB + 2.5, YP + 4.0)).down(4.0).label("10k 0.1 %", loc="bottom").color(C_ANA))
d.add(elm.Dot().at((XB + 2.5, YP)).color(C_ANA))
d.add(elm.Line().at((XB, YP)).right(2.5).color(C_ANA))
pin_in((XB, YP), "jack TIP → NTC → jack SLEEVE = GND", C_ANA)
rc_to((XB + 2.5, YP), "1k", "100 nF", "D6 (GPIO9) ADC1", C_ANA)
label(d, (XB - 4.5, YP - 4.5),
      "Ratio V/3V3 → R_NTC = 10k · V / (3V3 − V). ≈ 20 mV/K at 93 °C, 0.2 mW self-heating.\n"
      "No probe: V ≈ 3V3 (firmware shows 'not connected'). Short: V ≈ 0.\n"
      "Plastic-body jack, sleeve not touching the housing metal. Fit only after §2.2 passes.",
      fontsize=10, valign="top", color=C_BOX)

# ---------------------------------------------------------------- column C
XC = 42.0
heading((XC - 4.5, 2.0), "3.3 V logic inputs")
pin_in((XC, 0), "pin 21  EFAST / EF1", C_D33)
j = d.add(elm.Line().at((XC, 0)).right(0.8).color(C_D33)).end
d.add(elm.Dot().at(j).color(C_D33))
r = d.add(elm.Resistor().at(j).right().label("1k").color(C_D33))
lo = d.add(elm.Line().at(r.end).right(1.5).color(C_D33))
pin_out(lo.end, "D3 (GPIO6) capture", C_D33)
jb = d.add(elm.Line().at(j).down(2.5).color(C_D33)).end
r = d.add(elm.Resistor().at(jb).right().label("10k").color(C_D33))
d.add(elm.Dot().at(r.end).color(C_D33))
d.add(elm.Capacitor().at(r.end).down().label("1 µF", loc="bottom").color(C_D33))
d.add(elm.Ground())
lo = d.add(elm.Line().at(r.end).right(1.5).color(C_D33))
pin_out(lo.end, "A0 (GPIO1) duty → analog", C_D33)

pin_in((XC, -8.0), "pin 22  50/60", C_D33)
r = d.add(elm.Resistor().at((XC, -8.0)).right().label("1k").color(C_D33))
lo = d.add(elm.Line().at(r.end).right(1.5).color(C_D33))
pin_out(lo.end, "D5 (GPIO8) zero-cross ISR", C_D33)

label(d, (XC - 4.5, -12.0),
      "All analog inputs use ADC1 (GPIO1–10); ADC2 does not work while WiFi is on.\n"
      "NTC1 is read ratiometrically: NTC1 voltage / (2 × A3 voltage).\n"
      "Pin 19 (NTC2, milk pitcher) is not used.",
      fontsize=10, valign="top", color=C_BOX)

title_block(d, "Fig. 2 – Phase 1: conditioning circuits on the logger board", "Phase 1 (logger)",
            "Resistors ¼ W metal film; capacitors ceramic.")
save(d, "fig2_phase1_conditioning")
