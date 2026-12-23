# ThermoJet Brew Controller

An external ESP32-S3 controller that aims to keep the brew temperature of a **Sage / Breville Barista Touch (BES880)** stable during the shot.

The stock firmware lets the temperature at the portafilter fall from over 96 °C to below 80 °C within one shot. This project adds a small board that takes over the heater during the brew and adjusts its power to the water flow. The original electronics keep doing everything else: display, brew sequence, pump, valves, steam and safety functions.

> **Status: planning and measurement.** The hardware design is documented and the initial measurements are done, except for the flow calibration. The next step is a passive logger. The firmware in [src/](src/) reads the inputs and shows them over WiFi and on the console so far, with brew logs, live charts, calibration, parameters and updates over the network (not yet tested on the board), and nothing has controlled a real brew.

## How it works

```mermaid
flowchart LR
  STM[Original controller<br/>STM32] -->|heater command| RLY{Bypass relay}
  STM -.->|flow, temperature,<br/>pump and valve signals| ESP[ESP32-S3]
  ESP -->|heater command| RLY
  RLY --> HTR[ThermoJet heater]
```

- **Connection:** the board connects to the low-voltage cable between the machine's control board and power board.
- **Fail-safe:** without a working ESP32, the relay drops back and the original controller drives the heater.
- **WiFi:** live view, brew logs, tuning and firmware updates with the housing closed.

The project first only records signals. Whether to build the active controller is decided from those logs.

## Safety

⚠️ **Parts inside the machine are at mains voltage, which can kill.** Unplug it before opening it, and never connect the board to a PC over USB while the machine is plugged in. Read the safety notes in the [hardware plan](docs/hardware_plan.md) before starting. You modify your machine at your own risk.

## Documentation

| Document | Read it for |
|---|---|
| [Project plan](docs/project_plan.md) | goals, design decisions, control concept, roadmap |
| [Hardware plan](docs/hardware_plan.md) | pinout, circuits, parts lists, build and removal steps |
| [Firmware plan](docs/firmware_plan.md) | architecture, control algorithm, fault handling, toolchain, milestones |
| [Measurements](docs/measurements.md) | raw readings from the machine |

The scripts in [tools/](tools/) download and plot the brew logs, calibrate the temperature inputs and update the firmware. They need `uv`; `--help` shows how to use them.

The circuit figures in [docs/img/](docs/img/) are generated from the Python scripts in [docs/schematics/](docs/schematics/). To rebuild them, install `uv` and `rsvg-convert`, then run:

```sh
make -C docs/schematics
```

## Credits

The project builds on ideas from [GaggiMate](https://github.com/jniebuhr/gaggimate) and [iespresso](https://github.com/gyimesibalazs/iespresso), and on the [Barista Touch reverse-engineering notes](https://github.com/emptynick/breville-barista-touch) by emptynick.

This is a private project, not affiliated with Sage or Breville.
