# Firmware design – Sage Barista Touch BES880 heater controller

This document describes the ESP32-S3 firmware for all phases: passive logger (phase 1), SHADOW and
the fail-safe interposer (phase 2), ACTIVE_BREW with the E-FAST cascade and identification
(phase 3). The project plan is in [project_plan.md](project_plan.md), the hardware (pin map, circuits,
signal facts) in [hardware_plan.md](hardware_plan.md), raw readings in [measurements.md](measurements.md).

Parts that depend on phase 1 measurements are marked **[P1]**. The design keeps them isolated: a
[P1] result changes a parameter or one small module, not the architecture.

**Status:** M0 to M4 (§15) are implemented, but not yet tested on the board. Everything marked
**[planned]** does not exist in the code yet: this is the whole of §7, §8, §10 and §11, and single
items elsewhere.

---

## 1. Principles and safety invariants

- The STM32 stays the owner of the machine. The ESP32 only replaces P_HEATER during a brew, and
  every fault ends the same way: **the relay drops and the STM32 heats.**
- Invariants, enforced in code and unit-tested where possible:
  1. The relay is energised only while the control task is alive (it toggles the kick itself,
     once per half-wave), the mode is ACTIVE_\*, a takeover is in progress and no fault is latched.
  2. The ESP heater output is off when ZC is missing for > 30 ms, NTC1 is invalid, EF1 is faulty,
     an over-temperature limit is hit, or SOL1 is open without flow for > 2 s.
  3. No flash write (NVS, LittleFS, OTA) while the relay is energised. OTA is refused while SOL1
     is active and until the log of the brew is stored.
  4. After an OTA, the new image boots in BYPASS until it is marked valid (rollback enabled).
  5. Parameters are validated against min/max on every write. Invalid or zero gains are never
     stored.
- **Boot state:** kick pin static (= relay off, see [hardware_plan.md §4.1](hardware_plan.md)), HEATER_DRV
  low. Even if HEATER_DRV glitches during boot, Q1 is on the relay-switched side and cannot reach
  the opto.

---

## 2. Toolchain and workflow

- **ESP-IDF v5.5.3** (installed via EIM in `~/.espressif`), target `esp32s3`, project root `src/`.
- **First flash** (machine unplugged): ROM download mode (bridge B1/GPIO0 to GND, tap reset), then
  `idf.py -p /dev/ttyACM0 flash monitor`. Console on USB-Serial-JTAG. After that: OTA from the web
  UI or `tools/ota.py`. Never connect USB while the machine is on mains (see
  [hardware_plan.md](hardware_plan.md) safety box).
- **WiFi credentials** for development: `src/sdkconfig.defaults.local` (gitignored) sets the Kconfig
  defaults `CONFIG_SAGE_WIFI_SSID`, `CONFIG_SAGE_WIFI_PASSWORD`, `CONFIG_SAGE_AP_PASSWORD` and
  `CONFIG_SAGE_API_TOKEN`. In the field: SoftAP provisioning page (§13).
- `idf.py flash` also writes the web UI image and thereby erases the brew logs. `idf.py app-flash`
  and OTA updates keep them.
- **Language:** C++23 for all of our own code, see §2.1.
- **Host tests:** plain CMake + Unity (FetchContent) in `src/test/host`:
  `cmake -S src/test/host -B build-host && cmake --build build-host && ctest --test-dir build-host`.
- **QEMU test:** `src/test/qemu/run.py` runs the firmware in the emulator and tests the REST API, OTA
  and rollback, see §14. Local only, not in CI.
- **CI** (GitHub Actions, only on release tags such as `v0.1.0` on `main`): `espressif/idf:v5.5.3` image builds the firmware, a second job
  runs the host tests.

### 2.1 C++ on ESP-IDF

All of our own sources are C++ (`.cpp` / `.hpp`). C remains only in third-party code: ESP-IDF
itself, its managed components, and Unity in the host tests. The IDF drivers are C APIs and are
called directly, without wrapper classes. IDF v5.5 compiles C++ as `gnu++2b`; the host tests use
C++23 as well.

**Style**
- State machines and filters are classes (`ZcDecoder`, `PlateauSorter`). Peripherals that exist
  once are a namespace with free functions (`capture::init()`), not singleton objects.
- "Not available" is an empty `std::optional`, not NAN or a magic number. Read it with `if (x)` and
  `*x`, not `x.value()`: that aborts when empty, because exceptions are off.
- Constants are `constexpr`, enums are `enum class`.

**Rules for this environment**
- **Exceptions and RTTI stay off** (IDF default). Errors are `esp_err_t` with `ESP_RETURN_ON_ERROR`.
  A failed `new` aborts, so large or optional buffers use `heap_caps_malloc` with a check.
- **No heap after init in ISRs, `ctl` and `adc`:** no `std::string`, `std::function`, `std::map` or
  growing `std::vector` there. `std::array`, `std::span` and `std::optional` are fine in tasks. The
  core 0 tasks may use the heap.
- **ISR code must really be in IRAM.** `IRAM_ATTR` covers only the function it is written on, and
  `sigproc/linker.lf` only the listed object files. Templates and functions defined in a header can
  be emitted elsewhere, in flash. Therefore:
  - Methods called from ISRs are defined in the `.cpp` file, never in the header. The exception is
    `Seqlock`, whose methods are forced inline.
  - Do not put `IRAM_ATTR` on templates or inline functions (section conflicts).
  - No `std::` calls in ISR code that are not guaranteed to be inlined. `SenseRecord` uses a
    sentinel instead of `std::optional` for this reason.
  - No floating point, no virtual calls (the vtable is in flash).
  - After changing ISR code, check the addresses: IRAM is `0x4037…`–`0x403d…`, flash is `0x42…`:
    `xtensa-esp32s3-elf-nm -C src/build/sage_controller.elf | grep -E "on_zc|on_sense|on_pulse|on_mid|ZcDecoder|PulseMeter|HalfwaveSense|fired|raw::edge"`
- **Static objects:** global state is `constinit` with a `constexpr` constructor. It is then ready
  before any code runs and does not depend on initialisation order. Constructors never touch
  hardware; that happens in `init()`, which can return an error. Function-local statics that need
  a runtime constructor are not allowed in ISRs (hidden lock).
- **C callbacks:** `app_main` is `extern "C"`. Task functions and driver callbacks are free
  functions; an object is passed through the `void *` argument.
- **Driver config structs:** C++ requires designated initialisers in declaration order and has no
  nested ones (`.flags.x`). Start with `cfg = {}` and assign the fields.
- **Snapshots between tasks** (`Seqlock<T>`) need a trivially copyable `T`, checked at compile time.
- **Stored or transmitted data** (NVS blob, log file, WebSocket) gets its own fixed-layout struct
  with fixed-width types and a `static_assert` on its size. `std::optional` has no defined layout
  and must not be written out.

---

## 3. Project layout

```
src/
  CMakeLists.txt  sdkconfig.defaults  partitions.csv
  main/
    main.cpp               init order, task creation with core pinning, image confirmation
    adc_task, ctl, log_task  the tasks of §4.1
    inputs, mains_tracker, sampler   inputs of a half-wave → log sample; no IDF, host-tested
    storage, status_json   NVS and LittleFS, body of /api/status
    idf_component.yml      joltwallet/littlefs (brewlog/ and net/ have their own)
  components/
    board_hal/  board_nano_esp32.hpp pin map (one header → custom PCB later), capture (MCPWM),
                raw_capture, flow, adc_sampler, din, led, outputs (safe levels only);
                heater_out and relay_kick [planned]
                (not named `hal`: that would override the ESP-IDF component)
    sigproc/    NO IDF: zero-cross decoder, NTC1 plateau sorter, NTC β + calibration map,
                flow period → rate, flow calibration, pump power, brew input; EF1 map [planned]
    control/    [planned] NO IDF: mode FSM, takeover, brew phase, flow Kalman, feedforward, PI,
                gain schedule, PDM, safety, sysid (slope fit, SIMC, EMA refit)
    config/     parameter table ↔ NVS blob ↔ JSON, seqlock snapshot for the control task
    brewlog/    sample struct and field table, SPSC ring, sample ring, brew trigger, binary file +
                CSV export; only log_store (files, ids) needs ESP-IDF
    net/        WiFi STA/AP, mDNS, httpd REST, live (WebSocket), calibration, OTA (app + www), auth
  web/          index.html, app.js, live.js (charts), cal.js (calibration), style.css, uPlot (vendored, MIT) → LittleFS image
  test/host/    Unity tests for sigproc, brewlog, config, net, main; ctl_replay CLI [planned]
  test/qemu/    REST API, logs, OTA and rollback test in the emulator
tools/          fetch_logs.py, plot_brew.py, cal_ntc.py, ota.py, later sysid.py (uv scripts);
                sage_api.py, sage_log.py shared code; test_tools.py
```

`sigproc` and `control` have no ESP-IDF dependencies, so the NTC plateau sorter, the flow math and
later the whole controller run in host tests and in the replay tool (§11).

**Partitions (16 MB flash):**

| Name | Type | Size |
|---|---|---|
| nvs | data/nvs | 24 K |
| otadata | data/ota | 8 K |
| phy_init | data/phy | 4 K |
| ota_0 | app | 3 M |
| ota_1 | app | 3 M |
| coredump | data/coredump | 64 K |
| littlefs | data/littlefs | rest (≈ 9.8 M): web UI + brew logs |

**`sdkconfig.defaults` highlights:**
- Octal PSRAM at 80 MHz; `CONFIG_SPIRAM_XIP_FROM_PSRAM=y`, so code keeps running from PSRAM while
  the flash is being written.
- `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`.
- IRAM-safe ISRs: `CONFIG_GPTIMER_ISR_CACHE_SAFE`, `CONFIG_GPTIMER_CTRL_FUNC_IN_IRAM`,
  `CONFIG_MCPWM_ISR_CACHE_SAFE`, `CONFIG_PCNT_ISR_IRAM_SAFE`,
  `CONFIG_ADC_CONTINUOUS_ISR_IRAM_SAFE`, `CONFIG_GPIO_CTRL_FUNC_IN_IRAM`. The `sigproc` modules
  used by ISRs are placed in IRAM by `sigproc/linker.lf`.
- Task WDT 1 s with panic, interrupt WDT on, brownout detector on, core dump to flash.
- FreeRTOS tick 1000 Hz. WiFi and LWIP tasks pinned to core 0.

---

## 4. Runtime architecture

### 4.1 Tasks

| Task | Core | Prio | Trigger | Job |
|---|---|---|---|---|
| ZC / capture ISRs | 1 | ISR (IRAM) | signal edges | timestamps, notify `ctl` on ZC |
| GPTimer ISR | 1 | ISR (IRAM) | ZC + ½ half-wave | sample P_HEATER level; set HEATER_DRV [planned] |
| `ctl` | 1 | 20 | ZC notify, 30 ms timeout | read the inputs once per half-wave, log sample; control step and relay kick [planned] |
| `adc` | 1 | 18 | ADC DMA frame (10 ms) | demux, plateau sorter, analog snapshot |
| `log` | 0 | 10 | 20 Hz | drain SPSC ring → PSRAM, brew start/stop, file write after brew in small steps |
| `httpd` + `ws_push` | 0 | 5 | requests / 10 Hz | REST API, live stream |
| `health` | 0 | 2 | 1 Hz | LED, console dump, WiFi connection, OTA valid-marking; fault ring [planned] |

`ctl`, `adc` and `log` are subscribed to the task WDT; `log` not during a file system call, because
that can take longer than 1 s.

### 4.2 Data flow

```mermaid
flowchart LR
  subgraph core1[Core 1]
    ISR[ZC / capture ISRs] -->|seqlock snapshots| CTL[ctl task]
    ADC[adc task<br/>plateau sorter] -->|seqlock snapshot| CTL
    CTL -->|output bit| GPT[GPTimer ISR<br/>HEATER_DRV]
    CTL -->|toggle| KICK[RELAY_KICK]
  end
  subgraph core0[Core 0]
    LOG[log task] --> PSRAM[(PSRAM brew ring)]
    PSRAM --> FS[(LittleFS)]
    NET[httpd / ws_push]
    CFG[config]
  end
  CTL -->|20 Hz samples<br/>SPSC ring| LOG
  CFG -->|seqlock snapshot,<br/>read at half-wave| CTL
  NET <--> CFG
  NET <--> FS
  LOG -->|latest sample| NET
```

- ISRs and the `adc` task write single-writer snapshots (seqlock). The writer masks interrupts
  during the copy, otherwise `ctl` could preempt `adc` mid-write and spin forever. `ctl` reads
  all of them once at the start of a half-wave, then calls `controller.step(in, params) → out`.
- Samples go to a lock-free single-producer/single-consumer ring in internal RAM; `log` on core 0
  drains it.
- Parameters: core 0 publishes the whole set through a seqlock, `ctl` copies it once at the start
  of a half-wave. The controller never sees a half-written parameter set.

### 4.3 Half-wave timeline (50 Hz, 10 ms)

1. ZC edge at t0 → capture ISR stores the timestamp and notifies `ctl`.
2. `ctl` wakes (target latency < 200 µs, measured on the bench) and runs the control step.
3. At t0 + 5 ms, the GPTimer ISR sets HEATER_DRV for the **next** zero crossing and samples the
   P_HEATER request level.

The MOC3063 is a zero-cross opto: changing its LED mid-half-wave neither fires nor cuts the triac.
Setting the output at mid-half-wave therefore makes the timing independent of the still unknown
phase offset of the 50/60 opto **[P1]**.

If no ZC arrives within 30 ms, `ctl` runs a timeout step: heater off, no kick, so the relay drops.

### 4.4 Flash rule
- Every ISR is in IRAM and uses IRAM-safe drivers.
- `ctl` never touches flash or NVS. The control library works only on RAM.
- Flash writes happen only from core 0 and only while the relay is off. With XIP from PSRAM,
  they do not stall core 1 either.

---

## 5. HAL: signal by signal

Pin map and conditioning: [hardware_plan.md §3.1](hardware_plan.md) and Fig. 2.

| Signal | GPIO | Peripheral | HAL output |
|---|---|---|---|
| 50/60 ZC | 8 | MCPWM group 0 capture ch0, both edges | t_zc, half-wave period, mains Hz, polarity parity, missing-ZC flag |
| W_PUMP | 17 | MCPWM group 0 capture ch1, both edges | per half-wave: delay ZC → firing, low time → pump power |
| P_HEATER request | 10 | MCPWM group 0 capture ch2 + level sampled by GPTimer | STM32 request bit per half-wave, duty over 1 s / 10 s |
| EF1 digital | 6 | MCPWM group 1 capture ch0 | frequency, duty, edge timeout |
| FLOW | 7 | PCNT (count, glitch filter) + MCPWM group 1 capture ch1 (period) | total pulses, last period, pulse age |
| SOL1 | 38 | GPIO, 20 ms debounce in `ctl` | brew active (low = active, only while V24 > 2.5 V) |
| EF1 analog | 1 | ADC1 continuous | RC-averaged duty (cross-check of the capture) |
| NTC1 | 2 | ADC1 continuous | via plateau sorter (§6.1) |
| +3.3 V ref ÷2 | 4 | ADC1 continuous | V24 for ratiometric NTC1 |
| PRESSURE (opt.) | 5 | ADC1 continuous | volts → bar (2-point calibration) |
| Probe NTC (opt.) | 9 | ADC1 continuous | °C or "not connected" (> 3.2 V) |
| HEATER_DRV | 18 | GPIO, set in GPTimer ISR | phase 2 |
| RELAY_KICK | 21 | GPIO, toggled by `ctl` every half-wave (100 Hz) | phase 2 |
| LEDs | 48; RGB 46 / 0 / 45 (active low) | GPIO | status (RGB driven open-drain: GPIO0 is also the BOOT pin B1) |

- ZC, W_PUMP and P_HEATER share MCPWM group 0, so their timestamps come from one timer and are
  phase-exact relative to ZC. EF1 and FLOW only need periods and use group 1.
- One GPIO can feed several peripherals through the GPIO matrix (FLOW → PCNT and capture).
- **ZC decoder:** locks on either plausible 50/60 waveform **[P1]**: a square wave at mains
  frequency (both edges are crossings) or one pulse per half-wave (rising edge). It rejects bounce
  and single spikes. The offset between edge and true crossing is not corrected.
  - A square wave with a duty outside 34–66 % does not lock, because its edges cannot both be
    crossings. The status then shows `zc_mode` "unlocked" next to the captured frequency and duty.
- **Raw recording** (`raw_capture`): `GET /api/raw.csv` records every edge of the five captured
  signals (up to 1024 each) and every ADC sample for 2 s. This is the scope for **[P1]** in the
  machine, where the console cannot be connected.
- 12 V senses (W_PUMP, P_HEATER, SOL1, FLOW) are active low after the 47k/15k dividers. Without the
  supply of the machine they read as active. SOL1 is therefore ignored while the harness +3.3 V is
  missing: otherwise a board on USB alone would refuse settings and updates because of a "brew".
- **ADC:** ADC1 only (ADC2 is unusable with WiFi). Five channels round-robin at 5 kHz total, so
  1 kHz per channel, DMA frames of 10 ms. eFuse curve-fitting calibration
  (`adc_cali_raw_to_voltage`).

---

## 6. Signal processing (`sigproc`, C++ without ESP-IDF)

### 6.1 NTC1 plateau sorter
Background: the STM32 alternates two pull-down states at about 8 Hz
([hardware_plan.md §2.4](hardware_plan.md)). Pin 20 must never be averaged across states.

- Per sample: ratio `r = V20 / V24`, with V24 = 2 × A3.
- **Edge:** |Δr| over 2 samples > 0.05. Blank 5 ms after each edge (input RC τ = 1 ms), average
  the rest of the plateau.
- Accept plateaus of 25–90 ms. Plateaus alternate; in each pair the lower one is **state A**
  (R138 = 2.2 kΩ driven low). No alternation for > 500 ms → fault `NTC1_SORT_LOST`.
- Output per state-A plateau (~8 Hz): `R_NTC = 2200 Ω × (1 − r) / r`, timestamp at the plateau
  centre, sample count, standard deviation. State B only gives a cold-start plausibility value.
- Edge timestamps also give the STM32's own NTC sampling rhythm, which is logged.

### 6.2 Temperatures
- **NTC:** `T = 1 / (1/T25 + ln(R/R25)/β) − 273.15`. Defaults β = 3884, R25 = 48.6 kΩ
  ([hardware_plan.md §2.4](hardware_plan.md)).
- **NTC1 → puck temperature:** `T_puck = T_ntc + offset + slope·x + curve·x²` with
  `x = T_ntc − 93 °C`, least squares over 2–3 points (probe vs T_ntc), stored as `cal.ntc1_map_*`.
  - Outside 80–105 °C, the correction of the nearest end applies. All three values 0 = not
    calibrated, T_puck is then not available.
  - `tools/cal_ntc.py map` finds the steady sections of a log and fits a line, or a parabola with
    `--quadratic`. The UI captures points (mean of the last 5 s) and fits a line. Points less than
    3 K apart only give the offset.
  - The map belongs to `ntc1_beta_k` and `ntc1_r25_ohm`: after a change of these, calibrate again.
- **Lead compensation (optional):** `T_fast = T + τ_ntc · dT/dt`, derivative low-pass filtered.
  τ_ntc is identified from phase 1 logs **[P1]**; 0 = off.
- **Probe:** same β formula, bias 10 kΩ 0.1 % from Nano 3V3 (nominal 3.30 V). The ice/boiling
  calibration corrects both the reference and β (`tools/cal_ntc.py probe`). Ice water (160 kΩ) gives 3.11 V, at the very top
  of the ADC range: check that it does not saturate, otherwise use a warmer second point.

### 6.3 Flow
- Rate from the pulse period: `Q = 1 / (period · ppml)`. That gives a fresh value with every
  pulse, even at low pre-infusion flow.
- Between pulses the rate is bounded by `1 / (age · ppml)`, so it decays smoothly to zero when the
  flow stops.
- `ppml` comes from the flow calibration ([hardware_plan.md §2.6](hardware_plan.md)) **[P1]**; until then the
  UI shows pulses/s. The UI counts the pulses of a run and divides them by the weight of the water;
  the result is the mean of the runs.

### 6.4 E-FAST
- Duty and frequency from the capture; the analog average is a cross-check.
- Only if phase 1 shows that E-FAST follows temperature and not just heater duty: a map
  `duty → T_heater` (table, linear interpolation) is filled in **[P1]**. The map is specific to one
  heater, so it must be redone after a heater swap. Until
  then, the duty is logged raw and used only for limit checks.

### 6.5 W_PUMP
- Per half-wave: firing delay after ZC → conduction angle θ → relative pump power
  `p = 1 − θ/π + sin(2θ)/(2π)`.
- A gate pulse counts for the half-wave in which it starts, even if it runs past the captured
  crossing, which can be earlier than the one of the mains. Full power is a line that is held low,
  or a pulse that starts less than 1/8 half-wave before the crossing and ends more than 1/8 after
  it. Compare this with a raw recording **[P1]**.
- If phase 1 shows half-wave skipping instead of phase-angle control, only this function changes
  **[P1]**.

---

## 7. Modes and state machine [planned]

So far the firmware is always in BYPASS.

Persistent mode (NVS): **BYPASS** · **SHADOW** · **ACTIVE_BREW** · later **ACTIVE_EXT**.
Non-persistent **TEST** mode for bench work: manual relay and duty, only while SOL1 is inactive,
auto-exit after 60 s.

| Mode | Relay | What runs |
|---|---|---|
| BYPASS | off | sensing and logging (the only mode in phase 1) |
| SHADOW | off | full controller, output only logged next to the STM32's request |
| ACTIVE_BREW | on during the brew | ESP controls the heater between SOL1 edges |
| TEST | manual | bench tests ([hardware_plan.md §4.4](hardware_plan.md)) |

ACTIVE_BREW sub-states:

```mermaid
stateDiagram-v2
  [*] --> IDLE
  IDLE --> TAKEOVER: SOL1 active (debounced) and no fault
  TAKEOVER --> RUN: 3 half-waves (relay operate time)
  RUN --> HANDBACK: SOL1 released / max takeover time / fault
  TAKEOVER --> HANDBACK: fault
  HANDBACK --> IDLE: relay off
  HANDBACK --> FAULT: fault latched
  FAULT --> IDLE: SOL1 released and condition gone
```

- **TAKEOVER:** relay on. For the first 3 half-waves HEATER_DRV mirrors the STM32 request, so
  there is no gap while the contacts move (~3 ms).
- **RUN:** the ESP controls. Bumpless start: the integrators are initialised from the STM32's mean
  duty over the last 2 s.
- **HANDBACK:** SOL1 released, max takeover time (default 120 s) reached, or any fault → relay off.
- **FAULT latch:** cleared at the next SOL1 release once the condition is gone. 3 faults within 10
  brews → mode is forced to BYPASS and stored.

**Brew phase detector** (for logs, FF anticipation and the start profile): `PREINF` (low pump
power), `RAMP` (pump power step), `MAIN`, `END` (SOL1 released). Thresholds from phase 1 **[P1]**.

---

## 8. Control algorithm [planned] (`control`, C++ without ESP-IDF, once per half-wave)

1. **Flow Kalman (1-D, pump-driven prediction).** State Q.
   - Predict `Q⁺ = Q + α·(f(p) − Q)`: `f(p)` is the expected flow at pump power p (table, learned
     as the median of past brews per phase), α comes from the flow-line time constant.
   - Update with the period-based rate; measurement noise grows with quantisation at low flow.
   - This is the **W_PUMP anticipation**: the pump step at the end of pre-infusion moves the
     estimate before the flow meter sees the higher flow, which compensates the heater dead time.
2. **Feedforward:** `P_ff = (ρ·c_p·(T_set − T_in)·Q + P_loss) / η`, `d_ff = P_ff / P_heater`
   (P_heater ≈ 1510 W measured cold, fine-tuned from logs). Active only while SOL1 is open and
   Q > Q_min. Same structure as GaggiMate `Heater::calculateDisturbanceFeedforwardGain`.
3. **FF safety scaling** on `e = T_set − T_est`: 1.0 for e ≥ 0, `s_set` (0.7) just above the
   setpoint, linear to 0 at e ≤ −1 K (break points are parameters), smoothed with an EMA
   (τ ≈ 1 s). This directly targets the too-hot start of the shot. Idea from GaggiMate,
   reimplemented, not copied.
4. **Outer loop (NTC trim):** PI on `T_set − T_puck(NTC1)`, output limited to ±`trim_max`
   (default 20 % duty).
   - Anti-windup by conditional integration: no integration while the output is saturated in the
     direction of the error.
   - The I term is stored as an output contribution, so gain changes are bumpless.
5. **Inner loop (optional, phase 3b, only if phase 1 shows E-FAST is usable):** PI on the E-FAST heater temperature,
   tracking `T_heater_target = g(T_set, Q) + outer correction`. Selected by
   `ctrl_structure = FF_TRIM | CASCADE`.
6. **Gain schedule:** Kp / Ti per flow bin (default bins 0, 1, 2, 4 ml/s), linearly interpolated.
   Rationale: a flow-through heater behaves as first order with dead time, and both dead time and
   time constant scale roughly with internal volume divided by flow. Values from SIMC (§11).
7. **Start profile (optional):** up to 4 (t, duty cap) points from the SOL1 start.
8. **Sum and clamp:** `d = clamp(s·d_ff + u_pi, 0, d_max)`, then the profile cap and the safety
   inhibit.
9. **PDM:** sigma-delta at half-wave resolution (`acc += d; on = acc ≥ 1; acc −= on`), with a
   DC-balance rule: fired positive minus fired negative half-waves stay within ±1, using the ZC
   polarity parity.

All tunables are parameters (§9) with defaults. Gain defaults are conservative placeholders until
identification.

---

## 9. Parameters and config

- One **field table** (group, name, unit, member, min, max; `config/params.cpp`) drives NVS
  storage, JSON, validation and the generated web form. All parameters are `float`. Adding one is a
  struct member with its default and one table line.
- Parameters are added together with the code that uses them. So far: the NTC and probe models, the
  NTC1 map and ppml in `cal`. The other rows of the table below are [planned].
- **NVS:** one blob with CRC, holding a (name hash, value) pair per field. After a firmware change,
  new fields get defaults and existing ones are kept. A renamed field starts from its default.
- **Export/import** as JSON via `/api/params`, so tuning sets can be versioned in git. An import is
  all or nothing and may be partial; unknown names and values out of range are refused.
- **Network settings** (hostname, WiFi, AP password, API token, NTP server) are stored separately, so an export
  never contains secrets.

| Group | Contents (defaults) |
|---|---|
| `brew` | T_set (93 °C), T_in (20 °C), Q_min, d_max (100 %), max takeover time (120 s) |
| `ff` | P_heater (1510 W), η, P_loss, scaling break points (s_set 0.7, −1 K) |
| `pi` | gain table per flow bin, trim_max (20 %), ctrl_structure |
| `kalman` | α, process / measurement noise, `f(p)` table |
| `profile` | start-profile points (off) |
| `cal` | NTC1 map, probe β / R25, ppml, pressure, EF1 map, τ_ntc |
| `safety` | limits from §10 |

---

## 10. Safety and faults [planned]

| Fault | Condition (defaults) | Action |
|---|---|---|
| ZC_LOST | no ZC > 30 ms, or mains outside 45–65 Hz | heater off, relay drop (`ctl` runs on timeout only, no kick) |
| NTC1_OPEN / NTC1_SHORT | R outside 300 Ω – 500 kΩ | handback |
| NTC1_SORT_LOST | no plateau alternation > 500 ms | handback |
| NTC1_FROZEN | change < 0.05 K over 10 s while d > 30 % and Q > Q_min | handback |
| NTC1_IMPLAUSIBLE | NTC1 trend disagrees with E-FAST and delivered heater energy (phase 3, model from **[P1]**) | handback |
| OVER_TEMP | T_puck > 102 °C or T_ntc > 110 °C | heater off, handback |
| EF1_LOST / EF1_LIMIT | no edges > 200 ms / duty beyond limit **[P1]** | handback |
| NO_FLOW | SOL1 active, no pulse > 2 s while in RUN | handback |
| REF_RANGE | V24 outside 3.0–3.6 V | handback |
| TAKEOVER_TIMEOUT | RUN > 120 s | handback |
| PARAM_INVALID | parameters fail validation | refuse ACTIVE |
| WDT / brownout / panic | task WDT, interrupt/RTC WDT, brownout | reset → kick stops → relay drops in hardware |

- Each fault is recorded with timestamp and a snapshot in a small NVS fault ring (written after the
  handback, never during it) and shown in the UI.
- The hardware charge pump ([hardware_plan.md §4](hardware_plan.md), Fig. 5) is the last line: any hang drops
  the relay within ≤ 100 ms.
- Test hook `POST /api/test/stop_kick` (TEST mode only) for the drop-out test in
  [hardware_plan.md §4.4](hardware_plan.md).

---

## 11. Identification and tuning [planned]

No dry step tests: on a thick-film flow heater without flow that is dangerous; E-FAST exists
precisely for dry-heating protection. Identification always uses data with water flowing.

- **Offline first:** `tools/sysid.py` on phase 1 logs, with the stock heater pattern as the
  excitation. FOPDT fit per flow bin: least-squares slope over a moving window, dead time L from N
  consecutive samples above the noise threshold, then gain k and time constant τ.
- **SIMC** (Skogestad 2003): `τc = L`, `Kc = τ / (k·(τc + L))`, `Ti = min(τ, 4(τc + L))` → gain
  table, written via `/api/params`.
- **On device (phase 3):** identification run during a flush or hot water through the group in
  ACTIVE mode. Duty steps while water flows; aborted on any fault or OVER_TEMP. Results are
  accepted only with fit quality R² > 0.9 and gains within limits (gains are clamped, never zero);
  otherwise the old values stay.
- **Adaptive refit** (iespresso idea): after each brew, refit k (and τ) from the log and blend it
  into NVS with an EMA of 30 %, only if the fit is good. Never inside a brew. This tracks scale
  build-up and mains voltage.
- **`ctl_replay`** (host CLI in `src/test/host`): runs the control library over a phase 1 CSV
  (flow, pump, NTC1, STM32 duty) and writes the controller's output next to the logged one. With a
  simple FOPDT plant model it also gives a closed-loop simulation before the first ACTIVE test.

---

## 12. Logging

- **Sample** (20 Hz, 108 B, `brewlog/sample.hpp`): time; SOL1; flow (pulses, pulses/s, ml/s); W_PUMP
  power (mean since the last sample), firing delay and low time; masks of the STM32 request and of
  the pump firing for the half-waves since the last sample (5–6); request duty over 1 s and delay;
  mains frequency, 50/60 signal as captured, decoder mode, polarity and timeouts; NTC1 (R, T_ntc, T_puck, plateau statistics); probe T; EF1
  duty (mean), frequency and average; pressure; V24. Values that are not available are NAN, in the CSV
  empty.
  - Added together with the code that produces them: mode / sub-state / brew phase, ESP output
    mask, filtered flow, controller internals (d_ff, s, P, I, d), fault bits. A new field is
    a struct member and a line in the table in `sample.cpp`.
- **Brew buffer:** PSRAM ring with the last 13 min, so the 10 s pre-roll is always there. The brew
  ends 30 s after SOL1 release, to capture the NTC tail, or when the next brew starts. A brew longer
  than 5 min is cut off there.
- **File:** `log` writes `/littlefs/logs/<id>.log`: header, firmware version, parameters at the start
  of the brew and field list as JSON, samples. Files of older firmware versions therefore stay
  readable. Writing pauses while SOL1 is active; the file gets its name only when it is complete.
  ~175 KB for a 40 s brew; the oldest files are deleted above 80 % fill (more than 40 brews). The
  ids continue after a deletion and after `idf.py flash`.
- **Idle ring:** the last 30 min at 2 Hz in PSRAM (heat-up, steam), downloadable on demand.
- CSV is generated on the fly at download time, so the flash format stays compact. `t_s` is the time
  since the start of the brew, in the idle ring relative to the latest sample. In `stm32_mask` and
  `pump_mask`, bit 0 is the newest of the `halfwaves` half-waves.
- **Date:** the start of the brew in UTC is in the file header, if an NTP server is set (§13) and has
  answered before the log is stored. The samples only have the time since boot (`t_ms`).

---

## 13. Network and UI

- **WiFi:** STA with NVS credentials. After 30 s without a connection (at once without
  credentials), WPA2 SoftAP `sage-ctl-XXXX` with a provisioning page at
  `http://192.168.4.1/setup`. It closes when the connection is back. mDNS `sage-ctl.local`.
- **Auth:** every state-changing request needs the API token (`Authorization: Bearer …`, stored in
  NVS), because the device switches a 1.5 kW heater. The only exception is `PUT /api/net` while the
  device is reachable only over the SoftAP: the AP password is enough there, so that the token can
  be set.
- **AP password and token** are random unless set in Kconfig. They are generated at the first boot
  and printed on the USB console at every boot. **Note them before closing the housing.**
- **Clock:** from the NTP server in the network settings (`ntp_server`, for example the home server;
  Kconfig default `CONFIG_SAGE_NTP_SERVER`). An IP address or a name in the DNS of the router, not a
  `.local` name. Empty by default: the device then contacts no server and the logs have no date.
- Requests that write to the flash are refused (409) while SOL1 is active. The calibration requests
  only change RAM and work during a brew, because they need flowing water; the result is stored
  afterwards with `PUT /api/params`. An upload
  that is running when a brew starts is aborted.

| Endpoint | Purpose |
|---|---|
| `GET /api/status` | live values, mode, state of the 50/60 signal and latency; faults [planned] |
| `GET` / `PUT /api/params` | parameter set as JSON |
| `GET /api/params/schema` | names, units, defaults and limits, for the web form |
| `GET` / `PUT /api/net` | network settings (`GET` without the secrets) |
| `GET` / `PUT /api/mode` | mode [planned] |
| `GET /api/logs`, `GET /api/logs/{id}.csv`, `DELETE /api/logs/{id}` | brew logs |
| `GET /api/logs/{id}.json` | start time, firmware version, parameters and field list of a brew log |
| `GET /api/idle.csv` | idle ring |
| `GET /api/raw.csv` | record the input signals for 2 s, then `t_ms,signal,value`; blocks the server for that time |
| `GET /api/fields` | names, units and types of the values in a sample |
| `GET /api/cal` | calibration runs and points since boot, and the parameters that follow from them |
| `POST` / `DELETE /api/cal/ntc_point` | capture an NTC1 calibration point (probe input, or `probe_c` in the body) / remove the last one |
| `POST /api/flowcal/{start\|stop}`, `DELETE /api/flowcal/run` | flow calibration run, `stop` with the weight in `grams` / remove the last one |
| `POST /api/ota` | app image upload |
| `PUT /api/www/{name}` | replace one file of the web UI (an image of the partition would erase the brew logs) |
| `GET /api/diag` | version, partition, image state, heap, RSSI, reset reason; later task stats, fault ring |
| `GET /api/coredump` | last core dump [planned]; until then `idf.py coredump-info` over USB |
| `POST /api/test/*` | TEST mode commands (relay, duty, stop_kick) [planned] |
| `WS /ws` | live samples at 10 Hz (binary, same struct as the log, described by `/api/fields`) |

- The server handles one request at a time. During a CSV download or an upload the live stream
  pauses.
- **Web UI** (LittleFS): live charts of the last 3 min (uPlot), status tiles, parameter form generated from the field table, log list with download, calibration
  helpers, OTA upload. Mode switch [planned].
- **OTA:** written with `esp_ota_*`; checksum and project name are checked before the switch. The
  `health` task marks the image valid after 60 s without interruption in which the inputs are read
  and WiFi is connected; until then the mode is BYPASS (§1) and a further update is refused.
  - After a brew, an update is refused (409) until the log is stored, about 30 s, because the restart
    would lose it.
  - Any reset before that goes back to the previous image. An image that runs but never gets WiFi
    is removed by switching the machine off and on.
  - `tools/ota.py app` uploads and waits for the confirmation, `tools/ota.py www` updates the web
    UI.

---

## 14. Testing

- **Host (Unity):** plateau sorter (synthetic square wave with noise and edges), NTC conversion,
  flow rate and decay, zero-cross decoder, brew input, half-wave history and sampler, sample clock,
  rings, brew trigger, log file and CSV. [planned]: Kalman, feedforward and scaling, PI conditional
  integration and bumpless gain change, PDM duty accuracy and DC balance, mode FSM transitions
  (fault latch, "3 faults → BYPASS"), every safety rule, SIMC and fit rejection.
- **Tools:** `tools/test_tools.py` tests the calibration fits and the plot with synthetic logs.
- **Replay** [planned]: `ctl_replay` on phase 1 logs, plotted with `tools/plot_brew.py`.
- **QEMU** (`src/test/qemu/run.py`, about 3 min plus the build): the real `main.cpp`, `net` and
  `config` with the emulated Ethernet card instead of WiFi and stubs for `ctl` and `adc`. Checks the
  REST API, the clock, refused images, the lock during a brew, the calibration requests, the log of
  a simulated brew and its download with `fetch_logs.py`, the raw recording (without signals), the
  live stream, an OTA update and a rollback. It covers neither WiFi, ADC, captures and timing nor
  octal PSRAM. Restarts are cold starts of the emulator, so warm restarts after an update must be
  tested on the board. QEMU sometimes rejects an access to its own system timer, which looks like a
  crash; `run.py` recognises this and repeats the test. Once: `python $IDF_PATH/tools/idf_tools.py
  install qemu-xtensa` and the system package `libslirp`.
- **Rollback on the board:** `idf.py -B build-bad -D ROLLBACK_TEST=1 build` gives an image that crashes 10 s after
  boot. `tools/ota.py app src/build-bad/sage_controller.bin` must report the rollback.
- **Bench** (12 V supply on VIN; function generator on ZC, flow, EF1, W_PUMP; potentiometer on
  NTC1; a square wave switching between two resistors to emulate the NTC1 dual range):
  - Readings and counts are correct.
  - ZC → `ctl` and ZC → GPTimer latency under WiFi load, log download and OTA: jitter < 200 µs
    (logic analyser).
  - A flash write during TEST does not disturb the heater output.
  - Relay drop tests from [hardware_plan.md §4.4](hardware_plan.md).
- **Machine:** phase 1 (stock behaviour, plausible logs), SHADOW (ESP vs STM32 duty over several
  brews), ACTIVE_BREW (probe within ±1–2 °C, no error screens, power cut mid-brew hands back).

---

## 15. Milestones

Each milestone ends with an acceptance check (✔).

**Phase 1 – logger**
- **M0 Skeleton** (implemented): IDF project, partitions, sdkconfig, board header, LED heartbeat, host test build,
  CI. ✔ `idf.py build` and `ctest` pass.
- **M1 Inputs** (implemented): ZC, captures, flow, ADC + plateau sorter, probe; console dump of a snapshot.
  ✔ correct on the bench with a function generator.
- **M2 Config + net** (implemented): parameter table / NVS / JSON, WiFi STA/AP, mDNS, REST status/params, OTA with
  rollback, LittleFS web. ✔ OTA round trip, and rollback after a deliberately bad image.
- **M3 Logging + UI** (implemented): samples, brew trigger, files, CSV, idle ring, WebSocket live chart.
  ✔ a simulated brew (SOL1 via a switch) produces a correct CSV.
- **M4 Tools + calibration** (implemented): `fetch_logs.py`, `plot_brew.py`, `cal_ntc.py`, flow calibration.
  ✔ in the machine: stock behaviour, logs of several brews with the probe.
- **Phase 1 analysis [P1]:** ZC waveform and offset, E-FAST encoding and duty → T map, W_PUMP
  waveform, ppml, NTC1 lag τ_ntc, FOPDT per flow bin, WiFi RSSI. Fill the results into this
  document, then the **go/no-go decision**.

**Phase 2 – interposer**
- **M5 Outputs + modes:** heater output via GPTimer, relay kick, BYPASS / SHADOW / TEST, fault
  framework, stop-kick hook. ✔ all bench tests in [hardware_plan.md §4.4](hardware_plan.md) pass.
- **M6 Control library + SHADOW:** `sigproc` and `control` complete with host tests, `ctl_replay`
  on phase 1 logs, SHADOW in the machine. ✔ ESP duty tracks the STM32 duty plausibly, and the
  feedforward predicts the observed temperature drop.

**Phase 3 – active**
- **M7 ACTIVE_BREW (FF + NTC trim):** takeover/handback, bumpless start, fault handback.
  ✔ probe within ±2 °C, no error screens, power-cut test passes.
- **M8 Cascade (optional, depends on the phase 1 E-FAST result):** E-FAST inner loop. ✔ tighter tracking than M7 on the same recipe.
- **M9 Identification + adaptive refit.** ✔ gains reproduced within ±20 % over repeated runs; bad
  fits rejected.

**Phase 4 – extensions:** ACTIVE_EXT pre-heat takeover, pressure diagnostics, MQTT / Home
Assistant, custom PCB (only a new board header).

---

## 16. Credits
Control ideas reimplemented, not copied: [GaggiMate](https://github.com/jniebuhr/gaggimate)
(feedforward structure, FF safety scaling, anti-windup, autotune) and
[iespresso](https://github.com/gyimesibalazs/iespresso) (half-wave actuation, adaptive refit).
See [project_plan.md](project_plan.md).
