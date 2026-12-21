"""Figure 5 – Arduino Nano ESP32 (ABX00083) pin assignment."""

import schemdraw
import schemdraw.elements as elm

from common import (C_ANA, C_D12, C_D33, C_ESP, C_GND, C_OPT, C_PWR, label, legend, save, title_block)

# Header order, top to bottom with the USB-C connector at the top (component side up).
# (pin label, unique anchor, function text, colour)
LEFT = [
    ("D13", "L_D13", "GPIO48 · status LED", C_OPT),
    ("3V3", "L_3V3", "3.3 V out · not used", C_OPT),
    ("B0", "L_B0", "GPIO46 · not used", C_OPT),
    ("A0", "L_A0", "GPIO1 · EF1 analog (RC 10k/1 µF)  [P1]", C_D33),
    ("A1", "L_A1", "GPIO2 · NTC1 (ADC1, RC 10k/100 nF)  [P1]", C_ANA),
    ("A2", "L_A2", "GPIO3 · strapping pin – keep free", C_OPT),
    ("A3", "L_A3", "GPIO4 · +3.3 V ref ÷ 2 (ADC1)  [P1]", C_ANA),
    ("A4", "L_A4", "GPIO11 · spare (ADC2 – no analog with WiFi)", C_OPT),
    ("A5", "L_A5", "GPIO12 · spare (reserved: optional I²C)", C_OPT),
    ("A6", "L_A6", "GPIO13 · spare", C_OPT),
    ("A7", "L_A7", "GPIO14 · spare", C_OPT),
    ("VBUS", "L_VBUS", "USB 5 V · leave open", C_OPT),
    ("B1", "L_B1", "GPIO0 · BOOT: bridge to GND once for first flash", C_OPT),
    ("GND", "L_GND", "GND ← harness pin 25 (single point)", C_GND),
    ("VIN", "L_VIN", "+12 V via F1 + D1 ← harness pin 26", C_PWR),
]
RIGHT = [
    ("D12", "R_D12", "GPIO47 · spare", C_OPT),
    ("D11", "R_D11", "GPIO38 · SOL1 sense (pin 12)  [P1]", C_D12),
    ("D10", "R_D10", "GPIO21 · HEATER_RELAY_KICK → charge pump  [P2]", C_ESP),
    ("D9", "R_D9", "GPIO18 · HEATER_DRV → Q1 BC547  [P2]", C_ESP),
    ("D8", "R_D8", "GPIO17 · W_PUMP sense (pin 6)  [P1]", C_D12),
    ("D7", "R_D7", "GPIO10 · P_HEATER request sense (pin 8)  [P1]", C_D12),
    ("D6", "R_D6", "GPIO9 · portafilter probe NTC, optional (ADC1)  [P1]", C_ANA),
    ("D5", "R_D5", "GPIO8 · 50/60 zero-cross (pin 22)  [P1]", C_D33),
    ("D4", "R_D4", "GPIO7 · FLOW_METER, PCNT (pin 15)  [P1]", C_D12),
    ("D3", "R_D3", "GPIO6 · EF1 digital capture (pin 21)  [P1]", C_D33),
    ("D2", "R_D2", "GPIO5 · PRESSURE, optional (ADC1)  [P1]", C_ANA),
    ("GND", "R_GND", "GND", C_GND),
    ("RST", "R_RST", "reset · leave open", C_OPT),
    ("D0/RX", "R_D0", "GPIO44 · spare (console via USB)", C_OPT),
    ("D1/TX", "R_D1", "GPIO43 · spare", C_OPT),
]

d = schemdraw.Drawing(show=False)
# Ic pins are drawn bottom-up, so reverse the top-down lists.
pins = [elm.IcPin(name=n, anchorname=a, side="left") for n, a, _, _ in reversed(LEFT)]
pins += [elm.IcPin(name=n, anchorname=a, side="right") for n, a, _, _ in reversed(RIGHT)]
ic = d.add(elm.Ic(pins=pins, pinspacing=0.9, edgepadW=3.2, edgepadH=0.8, leadlen=1.0)
           .at((0, 0)).label("Arduino Nano ESP32 (ESP32-S3, ABX00083) – USB-C at the top", loc="top", fontsize=12))

for _, a, t, c in LEFT:
    x, y = ic.absanchors[a]
    label(d, (x - 0.3, y), t, halign="right", color=c, fontsize=10)
for _, a, t, c in RIGHT:
    x, y = ic.absanchors[a]
    label(d, (x + 0.3, y), t, color=c, fontsize=10)

bb = d.get_bbox()
legend(d, bb.xmin + 0.5, bb.ymin - 0.6, [
    (C_ANA, "analog"),
    (C_D12, "12 V signal via 47k/10k divider"),
    (C_D33, "3.3 V logic"),
    (C_ESP, "phase 2 outputs"),
    (C_PWR, "power"),
    (C_OPT, "spare / not used"),
])
label(d, (bb.xmin + 12.0, bb.ymin - 0.6),
      "[P1] = needed for the phase 1 logger, [P2] = added in phase 2.\n"
      "Header order follows the classic Nano layout – check it against the\n"
      "official ABX00083 pinout before soldering.", fontsize=10, valign="top")

title_block(d, "Fig. 3 – Arduino Nano ESP32 pin assignment", "Phase 1 + 2")
save(d, "fig3_nano_pinmap")
